"""The session's checks of openSU's open Android records, over its control channel (openSU
docs/guide/environment.md, Control channel): 56, 57, 58, 59 and 61."""

from __future__ import annotations

import json
import re
import shlex
import subprocess
import time
import urllib.error
import urllib.parse
import urllib.request
from collections.abc import Callable
from dataclasses import dataclass, field
from pathlib import Path

from ..occupancy import InUse
from .pad import controller
from .run import Repeated, Session

PACKAGE = "io.github.someoneisworking.opensu"
CHANNEL_PORT = 7311
SHADER = "crt/crt-1tap-bloom.slangp"
FRAMES = re.compile(r"(\d+) frames in ([\d.]+) s \(([\d.]+)/s\), ms p50/p95/p99: frame ([^,]+)")


@dataclass(frozen=True)
class Apks:
    """The same release-signed build twice: the debuggable one lets its log be read."""

    plain: Path
    debuggable: Path

    @property
    def version_code(self) -> int:
        code = version_code(self.plain)
        if version_code(self.debuggable) != code:
            raise RuntimeError("the two packages are not of one version")
        return code


@dataclass
class OpenSu:
    """openSU on the device, reached through a forwarded port of this machine."""

    session: Session
    port: int = 0
    settings: dict[str, object] = field(default_factory=dict)

    def act(self, path: str, body: str) -> dict[str, object]:
        """A request that changes what the screen shows, unless someone uses the device."""
        with self.session.device.occupancy.lock:
            self.session.device.occupancy.check()
            try:
                return self.ask(path, body)
            finally:
                self.session.device.occupancy.own_step_done()

    def ask(self, path: str, body: str | None = None) -> dict[str, object]:
        request = urllib.request.Request(f"http://127.0.0.1:{self.port}{path}",
                                         None if body is None else body.encode())
        try:
            with urllib.request.urlopen(request, timeout=20) as answer:
                said = answer.read().decode()
        except urllib.error.HTTPError as refusal:
            raise RuntimeError(f"openSU refused {path} {body}: {refusal.read().decode()[:300]}") from refusal
        return json.loads(said) if said.startswith("{") else {}

    def wait(self, what: str, holds: Callable[[dict[str, object]], object], seconds: float) -> dict[str, object]:
        deadline = time.monotonic() + seconds
        state: dict[str, object] = {}
        while time.monotonic() < deadline:
            try:
                state = self.ask("/state")
            except OSError:  # still starting
                state = {}
            if state and holds(state):
                return state
            time.sleep(1)
        raise RuntimeError(f"not within {seconds} s: {what}; its toast: {state.get('toast')}")

    def start(self) -> None:
        self.session.device.act(f"am start -n {PACKAGE}/.ShellActivity")
        self.wait("openSU's library", lambda state: state.get("libraryLoading") is False, 90)

    def play(self, game: str) -> None:
        """Launches a game and waits until it has run for some seconds."""
        self.act("/game/launch", game)

        def in_front(state: dict[str, object]) -> bool:
            if state.get("toastIsError"):
                raise RuntimeError(f"{game} did not start: {state['toast']}")
            return bool(state.get("inGame"))

        self.wait(f"{game} in front", in_front, 120)  # a missing core is downloaded first
        time.sleep(5)
        if not in_front(self.ask("/state")):
            raise RuntimeError(f"{game} ended at once")

    def get_shader_pack(self) -> None:
        """libretro's shader presets (54 MB), as Settings downloads them, where they are missing."""
        if self.has_shader():
            return
        self.act("/settings/open", "Emulators/Shader presets")
        self.act("/input", "a")
        self.wait("the shader pack", lambda _: self.has_shader(), 300)

    def has_shader(self) -> bool:
        return bool(self.session.as_app(PACKAGE, f"find . -path '*/slang/{SHADER}'").strip())

    def close_game(self) -> None:
        if self.ask("/state").get("gameIds"):
            self.act("/game/close", "")
            self.wait("the game closed", lambda state: not state.get("gameIds"), 30)

    def log(self) -> str:
        return self.session.as_app(PACKAGE, "cat files/opensu.log 2>/dev/null; exit 0")


def version_code(apk: Path) -> int:
    """openSU's version code from its package's name: openSU-0.7.2-744-g<commit>-android.apk."""
    found = re.match(r"openSU-(\d+)\.(\d+)\.(\d+)(?:-(\d+)-g[0-9a-f]+)?-android", apk.name)
    if not found:
        raise RuntimeError(f"{apk.name} is not named as openSU's packaging names one")
    major, minor, patch, commits = (int(part or 0) for part in found.groups())
    return ((major * 100 + minor) * 100 + patch) * 1000 + commits


def install(session: Session, apks: Apks, app: OpenSu) -> None:
    """Puts the new build over the installed one, which keeps the player's settings and saves."""
    device = session.device
    device.occupancy.own_apps.add(PACKAGE)
    before = re.search(r"versionCode=(\d+)", device.query(f"dumpsys package {PACKAGE}"))
    if not before or int(before[1]) > apks.version_code:
        raise RuntimeError(f"installed is {before and before[1]}, the new build {apks.version_code}")
    session.on_end("openSU's plain build installed", lambda: device.install(apks.plain), disturbs=True)
    device.install(apks.debuggable)
    after = re.search(r"versionCode=(\d+)", device.query(f"dumpsys package {PACKAGE}"))
    session.on_end("the port to openSU closed", lambda: device.forget_port(app.port))
    app.port = device.forward(CHANNEL_PORT)
    app.start()
    app.settings = app.ask("/settings")
    kept = {key: app.settings.get(key) for key in ("romFolders", "findRomFolders", "embeddedRunner")}
    session.on_end("openSU's ROM folders and runner setting",
                   lambda: app.ask("/settings", json.dumps(kept)))
    session.found("6 openSU installed", "pass" if after and int(after[1]) == apks.version_code else "fail",
                  f"version code {before[1]} -> {after and after[1]}, {app.ask('/state').get('games')} games")


def _granted_folder(app: OpenSu) -> str:
    """A ROM folder of the internal storage that the player already let openSU read, as a path."""
    roots = app.ask("/settings").get("romFolders")
    for root in roots if isinstance(roots, list) else []:
        tree = urllib.parse.unquote(str(root)).rpartition("/tree/")[2]
        if tree.startswith("primary:") and len(tree) > len("primary:"):
            return "/sdcard/" + tree.removeprefix("primary:")
    raise RuntimeError("the player let openSU read no ROM folder; a new one is theirs to allow")


def loose_rom(session: Session, app: OpenSu, rom: Path) -> None:
    """57: a ROM lying loose in a ROM folder shows. Access to a folder is only ever the player's to give."""
    device = session.device
    placed = shlex.quote(f"{_granted_folder(app)}/{rom.name}")
    device.shell(f"[ ! -e {placed} ]")
    session.on_end("the test ROM removed", lambda: device.shell(f"rm -f {placed}"))
    device.push(rom, f"{_granted_folder(app)}/{rom.name}")
    device.act(f"am force-stop {PACKAGE}")
    app.start()
    app.act("/details/open", rom.stem)
    session.shot("57-listed")
    session.found("7 openSU 57, loose ROM", "pass", f"{rom.name} is in the library (57-listed.png)")


def _frame_lines(session: Session, seconds: float) -> list[str]:
    """What the runner says of its frames over some seconds, the first line, of the start, left out."""
    session.device.shell("logcat -c")
    time.sleep(seconds)
    said = session.device.query("logcat -d | grep 'frames in' || true")
    lines = [found[0] for found in FRAMES.finditer(said)][1:]
    if not lines:
        raise RuntimeError("the runner said nothing of its frames")
    return lines


def _slowest(lines: list[str]) -> float:
    return min(float(found[3]) for line in lines if (found := FRAMES.search(line)))


def shader_frames(session: Session, app: OpenSu, game: str) -> None:
    """56: the core keeps its rate under crt-1tap-bloom."""
    session.on_end(f"{game}'s shader setting",
                   lambda: app.ask("/game/setting", f"{game} > video.shader > default"))
    session.on_end("the game closed", app.close_game, disturbs=True)
    app.get_shader_pack()
    app.ask("/game/setting", f"{game} > video.shader > {SHADER}")
    app.play(game)
    lines = _frame_lines(session, 45)
    session.shot("56-shader")
    (session.out / "56-frames.txt").write_text("\n".join(lines) + "\n")
    session.found("6 openSU 56, crt-1tap-bloom", "pass" if _slowest(lines) >= 59 else "fail",
                  f"slowest {_slowest(lines)}/s; last: {lines[-1]}")


def _side(session: Session, name: str) -> bytes:
    """The left fifth of the screen, where the touch controls' pad lies, as raw pixels."""
    raw = subprocess.run([*session.device.adb, "exec-out", "screencap"], check=True,
                         capture_output=True).stdout
    width, height = (int.from_bytes(raw[at:at + 4], "little") for at in (0, 4))
    pixels = raw[len(raw) - width * height * 4:]
    session.shot(name)
    return b"".join(pixels[y * width * 4:y * width * 4 + width // 5 * 4] for y in range(0, height, 8))


def _changed(one: bytes, other: bytes) -> float:
    """The share of sampled pixels that clearly differ, in percent."""
    places = range(1, len(one), 16)
    return 100 * sum(abs(one[at] - other[at]) > 24 for at in places) / len(places)


def pad_hides_touch(session: Session) -> None:
    """61: in the running game a pad's button hides the touch controls, a tap brings them back."""
    device = session.device
    middle = "input tap 1400 300"
    device.act(middle)
    time.sleep(2)
    touched = _side(session, "61-touched")
    with controller(device) as pad:
        pad.play((1, 0, 0), (0, 0, 0), (1, 0, 0), hold=0.3)
        time.sleep(2)
        padded = _side(session, "61-pad")
        device.act(middle)
        time.sleep(2)
        again = _side(session, "61-touched-again")
    hidden, back = _changed(touched, padded), _changed(touched, again)
    session.found("6 openSU 61, pad hides touch", "pass" if hidden > 1 and back < hidden / 4 else "look",
                  f"left side changed {hidden:.1f}% at the pad's button, {back:.1f}% after the tap "
                  "(61-*.png)")


def embedded_runner(session: Session, app: OpenSu, game: str) -> None:
    """59: the game draws inside openSU's own window at the core's rate."""
    app.close_game()
    app.ask("/settings", json.dumps({"embeddedRunner": True}))
    app.play(game)
    lines = _frame_lines(session, 30)
    session.shot("59-embedded")
    stacks = session.device.query("dumpsys activity activities | grep -c RetroActivity || true").strip()
    session.found("6 openSU 59, embedded runner", "pass" if _slowest(lines) >= 59 and stacks == "0" else "fail",
                  f"slowest {_slowest(lines)}/s, {stacks} windows of the runner's own; last: {lines[-1]}")
    app.close_game()


def lossy_stream(session: Session, app: OpenSu, game: str) -> None:
    """58: a stream over the tablet's Wi-Fi keeps its rate under loss that is the link's own."""
    app.close_game()
    band = re.search(r"Frequency: (\d+)", session.device.query("dumpsys wifi | grep mWifiInfo"))
    said_before = len(app.log())
    app.play(game)
    time.sleep(90)
    session.shot("58-stream")
    said = [line for line in app.log()[said_before:].splitlines() if "[stream]" in line]
    (session.out / "58-stream.txt").write_text("\n".join(said) + "\n")
    steady = [line for line in said if "at any rate" in line]
    session.found("7 openSU 58, lossy Wi-Fi", "pass" if steady else "look",
                  f"Wi-Fi at {band and band[1]} MHz; " + (steady[-1] if steady else
                  "the link showed no steady loss; 58-stream.txt has the rates"))
    app.close_game()


def opensu(session: Session, apks: Apks, rom: Path, stream_game: str | None) -> None:
    app = OpenSu(session)
    install(session, apks, app)
    device = session.device
    game = rom.stem
    checks: list[tuple[str, Callable[[], None]]] = [
        ("7 openSU 57, loose ROM", lambda: loose_rom(session, app, rom)),
        ("6 openSU 56, crt-1tap-bloom", lambda: shader_frames(session, app, game)),
        ("6 openSU 61, pad hides touch", lambda: pad_hides_touch(session)),
        ("6 openSU 59, embedded runner", lambda: embedded_runner(session, app, game)),
    ]
    if stream_game:
        checks.append(("7 openSU 58, lossy Wi-Fi", lambda: lossy_stream(session, app, stream_game)))
    else:
        session.found("7 openSU 58, lossy Wi-Fi", "not run", "no --stream-game was named")
    with Repeated(lambda: device.act("input keyevent KEYCODE_WAKEUP"), 60):
        for name, check in checks:
            try:
                check()
            except InUse:
                raise
            except (Exception, SystemExit) as error:
                session.found(name, "fail", f"the check broke off: {' '.join(str(error).split())[:300]}")
