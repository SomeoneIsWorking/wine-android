"""The guard on a device somebody uses, and what a session does when somebody starts to use it.

  uv run --frozen python -m unittest tests/session/test_session.py
"""

from __future__ import annotations

import contextlib
import json
import os
import sys
import tempfile
import threading
import time
import unittest
from pathlib import Path
from unittest import mock

from tools.wine_android import device, frame_cost, occupancy
from tools.wine_android.config import Toolchains
from tools.wine_android.session import frames, run, wine_checks

FAKE_ADB = Path(__file__).with_name("fake_adb.py")
LAUNCHER = "com.huawei.android.launcher/com.huawei.android.launcher.drawer.DrawerLauncher"
GAME = "com.Earthkwak.Platformer/com.unity3d.player.UnityPlayerActivity"


def power(at: int, ago: int, awake: bool = True) -> str:
    return (f"  mWakefulness={'Awake' if awake else 'Asleep'}\n"
            f" mLastUserActivityTime(excludingAttention)={at}\n"
            f"  lastUserActivityTime={at} ({ago} ms ago)\n"
            f"  lastUserActivityTimeNoChangeLights=1 (9 ms ago)\n")


def stacks(app: str, display: int = 0) -> str:
    return (f"RootTask id=1908 bounds=[0,0][2800,1840] displayId={display} userId=0\n"
            f"  taskId=1908: {app} bounds=[0,0][2800,1840] userId=0 visible=true "
            f"topActivity=ComponentInfo{{{app}}}\n"
            "RootTask id=1 bounds=[0,0][2800,1840] displayId=0 userId=0\n"
            f"  taskId=7: {LAUNCHER} visible=false topActivity=ComponentInfo{{{LAUNCHER}}}\n")


class FakeDevice(unittest.TestCase):
    def setUp(self) -> None:
        self.folder = Path(self.enterContext(tempfile.TemporaryDirectory()))
        self.enterContext(mock.patch.dict(os.environ, FAKE_DEVICE=str(self.folder)))
        self.enterContext(mock.patch.object(run, "REPO", self.folder))
        self.enterContext(mock.patch.object(device, "BUILD", self.folder))
        self.device = device.Device(None)
        self.device.adb = [sys.executable, str(FAKE_ADB)]
        self.tell("events", 'add device 1: /dev/input/event3\n  name:     "touchscreen"\n')
        self.tell("stacks", stacks(LAUNCHER))
        self.tell("power", power(900_000, 600_000))
        self.tell("volume", "0")

    def tell(self, name: str, text: str) -> None:
        (self.folder / name).write_text(text)

    def commands(self) -> list[str]:
        record = self.folder / "commands"
        return record.read_text().splitlines() if record.exists() else []


class Guard(FakeDevice):
    def test_acts_on_a_device_left_alone(self) -> None:
        self.device.act("input tap 1 1")
        self.assertEqual(self.commands(), ["input tap 1 1"])

    def test_mutes_before_it_acts(self) -> None:
        self.tell("volume", "5")
        self.device.act("input tap 1 1")
        self.assertEqual(self.commands(), ["input keyevent 164", "input tap 1 1"])

    def test_leaves_a_device_that_stays_loud(self) -> None:
        self.tell("volume", "5")
        self.tell("no-mute", "")
        with self.assertRaisesRegex(SystemExit, "sound does not go off"):
            self.device.act("input tap 1 1")
        self.assertEqual(self.commands(), ["input keyevent 164"])

    def touch(self) -> None:
        with (self.folder / "events").open("a") as events:
            events.write("/dev/input/event3: EV_ABS       ABS_MT_POSITION_X    000001f4\n")

    def test_leaves_a_device_somebody_touches(self) -> None:
        self.tell("power", power(900_000, 60_000))
        self.touch()
        with self.assertRaisesRegex(occupancy.InUse, "someone touches it"):
            self.device.act("input tap 1 1")
        self.assertEqual(self.commands(), [])

    def test_an_activity_without_a_touch_is_nobodys(self) -> None:
        self.tell("power", power(900_000, 60_000))
        self.device.act("input tap 1 1")
        self.assertEqual(self.commands(), ["input tap 1 1"])

    def test_input_that_cannot_be_listened_to_leaves_the_device_alone(self) -> None:
        self.tell("power", power(900_000, 60_000))
        self.tell("events", "")
        with self.assertRaisesRegex(occupancy.InUse, "cannot be listened to"):
            self.device.act("input tap 1 1")

    def test_leaves_a_device_with_an_app_on_its_screen(self) -> None:
        self.tell("stacks", stacks(GAME))
        with self.assertRaisesRegex(occupancy.InUse, "com.Earthkwak.Platformer is on its screen"):
            self.device.act("input tap 1 1")

    def test_an_app_on_a_hidden_display_is_nobodys(self) -> None:
        self.tell("stacks", stacks(GAME, display=7))
        self.device.act("input tap 1 1")

    def test_its_own_input_is_no_use(self) -> None:
        self.device.act("input tap 1 1")
        self.tell("power", power(900_000, 1_000))
        self.touch()
        self.device.act("input tap 2 2")
        self.tell("power", power(901_000, 500))
        with self.assertRaises(occupancy.InUse):
            self.device.act("input tap 3 3")

    def test_a_note_from_before_a_restart_does_not_count(self) -> None:
        self.device.act("input tap 1 1")
        self.tell("power", power(20_000, 1_000))
        self.touch()
        with self.assertRaises(occupancy.InUse):
            self.device.act("input tap 2 2")

    def test_an_unknown_answer_leaves_the_device_alone(self) -> None:
        self.tell("power", "mWakefulness=Awake")
        with self.assertRaises(occupancy.InUse):
            self.device.act("input tap 1 1")


class Run(FakeDevice):
    def session(self) -> run.Session:
        return run.Session(self.device, "test")

    def result(self, session: run.Session) -> str:
        return (session.out / "result.txt").read_text()

    def test_a_broken_check_does_not_keep_the_next(self) -> None:
        def broken(_: run.Session) -> None:
            raise RuntimeError("no such window")

        session = self.session()
        ran = session.run({"one": broken, "two": lambda held: held.found("two", "pass", "60 fps")})
        self.assertTrue(ran)
        self.assertRegex(self.result(session), r"one +fail +the check broke off: no such window\ntwo +pass")

    def test_a_touch_ends_the_run_and_puts_things_back(self) -> None:
        order = []

        def touched(held: run.Session) -> None:
            held.on_end("the size", lambda: order.append("size"))
            held.on_end("the app", lambda: order.append("app"), disturbs=True)
            with (self.folder / "events").open("a") as events:
                events.write("/dev/input/event3: EV_ABS       ABS_MT_POSITION_X    000001f4\n")
            time.sleep(20)

        self.tell("volume", "5")
        session = self.session()
        started = time.monotonic()
        ran = session.run({"one": touched, "two": lambda _: order.append("two")})
        self.assertFalse(ran)
        self.assertLess(time.monotonic() - started, 10)
        self.assertEqual(order, ["size"])
        self.assertEqual(self.commands(), ["input keyevent 164", "cmd media_session volume --stream 3 --set 5"])
        said = self.result(session)
        self.assertRegex(said, "one +not run +the device is in use: someone touched it")
        self.assertRegex(said, "two +not run")
        self.assertIn("LEFT, someone may use the device: the app", said)

    def test_an_opened_app_ends_the_run(self) -> None:
        def opened(_: run.Session) -> None:
            self.tell("stacks", stacks(GAME))
            time.sleep(20)

        session = self.session()
        self.assertFalse(session.run({"one": opened}))
        self.assertIn("com.Earthkwak.Platformer is on its screen", self.result(session))

    def test_its_own_pad_is_nobody(self) -> None:
        def pad(_: run.Session) -> None:
            with (self.folder / "events").open("a") as events:
                events.write(f'add device 2: /dev/input/event9\n  name:     "{run.PAD_NAME}"\n'
                             "/dev/input/event9: EV_KEY       BTN_GAMEPAD          DOWN\n")
            time.sleep(1)

        self.assertTrue(self.session().run({"one": pad}))


class FakeGame:
    """Hades with the layer in it: writes a batch of frames every 20 ms into the layer's folder, with a pass
    of about 9 ms."""

    def __init__(self, folder: Path) -> None:
        self.folder = folder
        self.settings = dict(line.split("=") for line in (folder / "settings").read_text().splitlines())
        self._ended = threading.Event()
        self._thread = threading.Thread(target=self._play)

    def _play(self) -> None:
        with (self.folder / "batches.jsonl").open("a") as out:
            turn = 0
            while not self._ended.wait(0.02):
                work = {"name": "pass 1920x1080", "ms": 9.1 + 0.001 * (turn % 3)}
                batch = {"variant": "A", "frames": 60, "wallMs": 16.7, "coreMhz": 0, "memoryMhz": 0,
                         "celsius": 0, "watts": 0, "busyPercent": 0, "missed": 0,
                         "works": [work | {"runs": 1, "draws": 530, "triangles": 1000}], "threads": []}
                out.write(json.dumps(batch) + "\n")
                out.flush()
                turn += 1
            out.write('{"variant":"A","fra')

    def __enter__(self) -> FakeGame:
        self._thread.start()
        return self

    def __exit__(self, *_: object) -> None:
        self._ended.set()
        self._thread.join()


class FrameCost(FakeDevice):
    """The step that measures Hades' GPU frame, with re-harness's own frame_cost.py reading its runs."""

    def setUp(self) -> None:
        super().setUp()
        self.app = self.folder / "app"
        self.app.mkdir()
        self.tell("clock", "750000000\n")
        self.layer = self.folder / "built.so"
        self.layer.write_bytes(b"\x7fELF layer")
        tc = Toolchains.from_env()
        self.tools = wine_checks.Tools("scrcpy", Path(), Path(), Path(), frame_cost.Tool(tc.frame_cost, tc.ndk))
        self.starts: list[dict[str, str]] = []
        self.play = FakeGame
        self.enterContext(mock.patch.object(wine_checks, "_first_room", self.first_room))

    @contextlib.contextmanager
    def first_room(self, _session: run.Session, _tools: wine_checks.Tools, env: dict[str, str]):
        layer = Path(env["WINE_VULKAN_LAYER"])
        self.assertEqual(layer.read_bytes(), self.layer.read_bytes())
        with self.play(layer.parent) as game:
            self.starts.append(game.settings)
            time.sleep(0.1)
            yield

    def measure(self) -> tuple[run.Session, str]:
        session = run.Session(self.device, "test")
        session.run({"frame-cost": lambda held: wine_checks.hades_frame_cost(held, self.tools, self.layer)})
        return session, (session.out / "result.txt").read_text()

    def test_its_run_is_fetched_and_read(self) -> None:
        session, said = self.measure()
        self.assertRegex(said, r"1 Hades' GPU frame +pass +hades-frame: a frame takes 16.70 ms")
        whole = (session.out / "hades-frame.txt").read_text()
        self.assertIn("clock 750 MHz", whole)
        self.assertRegex(whole, r"9\.\d+ ms +54.5%  pass 1920x1080")
        self.assertEqual([{"program": "Hades.exe", "pictures": "0", "order": "1"}], self.starts)
        self.assertFalse((session.out / "hades-frame" / "libframe_cost.so").exists())
        self.assertFalse((self.app / frame_cost.FOLDER).exists())

    def test_a_refusal_is_told(self) -> None:
        def refused(folder: Path) -> contextlib.nullcontext[FakeGame]:
            (folder / "refused").write_text("Maleoon 910 writes no timestamps on queue family 0\n")
            return contextlib.nullcontext(FakeGame(folder))

        with mock.patch.object(self, "play", refused):
            self.assertIn("refused to measure: Maleoon 910 writes no timestamps", self.measure()[1])

    def test_a_wine_without_the_hook_is_told(self) -> None:
        with mock.patch.object(self, "play", lambda folder: contextlib.nullcontext(FakeGame(folder))):
            self.assertIn("the installed Wine may lack win32u's vulkan_layer.c", self.measure()[1])


class Figures(unittest.TestCase):
    def test_intervals_of_the_busiest_layer(self) -> None:
        block = "layerName = wine client window#{}\npresent2present histogram is as below:\n{}\n"
        said = block.format(1, "16ms=1 33ms=0") + block.format(2, "15ms=1 16ms=214 33ms=196 34ms=1")
        found = frames.intervals(said, "wine client window")
        self.assertEqual((found.total, found.late), (412, 197))
        self.assertAlmostEqual(found.rate, 41.5, delta=0.3)
        self.assertFalse(found.steady_60())
        self.assertTrue(frames.Intervals({15: 1, 16: 610, 33: 1}).steady_60())

    def test_the_panels_rate(self) -> None:
        said = ("    mActiveModeId=3\n      DisplayMode{id=0, width=2800, refreshRate=60.000004, group=0}\n"
                "      DisplayMode{id=3, width=2800, refreshRate=120.00001, group=0}\n")
        self.assertEqual(frames.panel_rate(said), 120)


if __name__ == "__main__":
    unittest.main()
