"""The session's checks of openSU's open Android records, over its control channel (openSU
docs/guide/environment.md, Control channel): 56, 57, 58, 59 and 61."""

from __future__ import annotations

import json
import re
import subprocess
import time
import urllib.error
import urllib.request
import xml.etree.ElementTree as ElementTree
from collections.abc import Callable
from dataclasses import dataclass, field
from pathlib import Path

from ..occupancy import InUse
from .run import PAD_NAME, Repeated, Session

PACKAGE = "io.github.someoneisworking.opensu"
CHANNEL_PORT = 7311
PICKERS = {"com.android.documentsui", "com.google.android.documentsui", "com.huawei.filemanager"}
LOOSE_FOLDER = "opensu-loose-rom"
SHADER = "crt/crt-1tap-bloom.slangp"
FRAMES = re.compile(r"(\d+) frames in ([\d.]+) s \(([\d.]+)/s\), ms p50/p95/p99: frame ([^,]+)")
STORAGE_NAMES = re.compile(r"MatePad|BKY|Dahili|Internal", re.IGNORECASE)

# A HID gamepad: 16 buttons, then two sticks of a byte an axis
PAD_DESCRIPTOR = bytes.fromhex(
    "05010905a1010509190129101500250175019510810205010930093109320935"
    "1581257f750895048102c0")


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


def _nodes(session: Session) -> list[dict[str, str]]:
    path = f"/sdcard/{LOOSE_FOLDER}.xml"
    said = session.device.query(f"uiautomator dump {path} >/dev/null 2>&1; cat {path}; rm -f {path}")
    return [dict(node.attrib) for node in ElementTree.fromstring(said[said.index("<"):]).iter("node")]


def _tap(session: Session, node: dict[str, str]) -> None:
    left, top, right, bottom = map(int, re.findall(r"\d+", node["bounds"]))
    session.device.act(f"input tap {(left + right) // 2} {(top + bottom) // 2}")
    time.sleep(1.5)


def _pick_folder(session: Session) -> None:
    """Walks the system's folder picker to the pushed folder and allows openSU to read it."""
    for _ in range(10):
        nodes = [node for node in _nodes(session) if node.get("enabled") == "true"]
        if not any(node["package"] in PICKERS for node in nodes):
            return

        def first(test: Callable[[dict[str, str]], object]) -> dict[str, str] | None:
            return next((node for node in nodes if test(node)), None)

        agree = first(lambda node: node["resource-id"].endswith("/button1"))
        asked = first(lambda node: node["resource-id"].endswith(("/alertTitle", "/message")))
        named = [node for node in nodes if node["text"] == LOOSE_FOLDER]
        row = next((node for node in named if node["resource-id"].endswith("android:id/title")), None)
        storage = first(lambda node: node["resource-id"].endswith("android:id/title")
                        and STORAGE_NAMES.search(node["text"]))
        menu = first(lambda node: node["class"].endswith("ImageButton") and node["content-desc"])
        if agree and (asked or (named and not row)):
            _tap(session, agree)
        elif next_step := row or storage or menu:
            _tap(session, next_step)
        else:
            break
    session.shot("57-picker")
    raise RuntimeError("the system's folder picker did not come to the folder (57-picker.png); "
                       "do this one by finger")


def loose_rom(session: Session, app: OpenSu, rom: Path) -> None:
    """57: a folder with one loose ROM is added and its game shows."""
    device = session.device
    folder = f"/sdcard/{LOOSE_FOLDER}"
    session.on_end("the test ROM folder removed", lambda: device.shell(f"rm -rf {folder}"))
    device.shell(f"mkdir -p {folder}")
    device.push(rom, f"{folder}/{rom.name}")
    games = int(str(app.ask("/state").get("games")))
    app.act("/settings/open", "Library/Add a ROM folder")
    device.occupancy.own_apps |= PICKERS  # before it opens: the watch may look at any moment
    try:
        app.act("/input", "a")
        time.sleep(2)
        _pick_folder(session)
    finally:
        for picker in PICKERS:
            device.shell(f"am force-stop {picker}")
        device.occupancy.own_apps -= PICKERS
    state = app.wait("one more game", lambda state: int(str(state.get("games"))) > games, 30)
    session.shot("57-added")
    session.found("7 openSU 57, loose ROM", "pass",
                  f"{games} -> {state['games']} games, toast \"{state.get('toast')}\"")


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
    if "yes" not in device.query("if [ -x /system/bin/hid ]; then echo yes; fi"):
        raise RuntimeError("this system has no hid tool; do this one with a real controller")
    middle = "input tap 1400 300"
    device.act(middle)
    time.sleep(2)
    touched = _side(session, "61-touched")
    pad = subprocess.Popen([*device.adb, "shell", "hid", "-"], stdin=subprocess.PIPE, text=True)
    assert pad.stdin
    try:
        def say(**command: object) -> None:
            pad.stdin.write(json.dumps({"id": 1, **command}) + "\n")
            pad.stdin.flush()

        say(command="register", name=PAD_NAME, vid=0x1209, pid=0x0001, bus="usb",
            descriptor=list(PAD_DESCRIPTOR))
        time.sleep(3)
        device.occupancy.check()
        with device.occupancy.lock:
            for buttons in (1, 0, 1, 0):
                say(command="report", report=[buttons, 0, 0, 0, 0, 0])
                time.sleep(0.3)
            device.occupancy.own_step_done()
        time.sleep(2)
        padded = _side(session, "61-pad")
        device.act(middle)
        time.sleep(2)
        again = _side(session, "61-touched-again")
    finally:
        pad.stdin.close()
        pad.wait(timeout=10)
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
