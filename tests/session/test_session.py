"""The guard on a device somebody uses, and what a session does when somebody starts to use it.

  uv run --frozen python -m unittest tests/session/test_session.py
"""

from __future__ import annotations

import os
import sys
import tempfile
import time
import unittest
from pathlib import Path
from unittest import mock

from tools.wine_android import device, occupancy
from tools.wine_android.session import frames, run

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

    def tell(self, name: str, text: str) -> None:
        (self.folder / name).write_text(text)

    def commands(self) -> list[str]:
        record = self.folder / "commands"
        return record.read_text().splitlines() if record.exists() else []


class Guard(FakeDevice):
    def test_acts_on_a_device_left_alone(self) -> None:
        self.device.act("input tap 1 1")
        self.assertEqual(self.commands(), ["input tap 1 1"])

    def test_leaves_a_device_used_lately(self) -> None:
        self.tell("power", power(900_000, 60_000, awake=False))
        with self.assertRaisesRegex(occupancy.InUse, "last used 60 s ago"):
            self.device.act("input tap 1 1")
        self.assertEqual(self.commands(), [])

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
        self.device.act("input tap 2 2")
        self.tell("power", power(901_000, 500))
        with self.assertRaises(occupancy.InUse):
            self.device.act("input tap 3 3")

    def test_a_note_from_before_a_restart_does_not_count(self) -> None:
        self.device.act("input tap 1 1")
        self.tell("power", power(20_000, 1_000))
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

        session = self.session()
        started = time.monotonic()
        ran = session.run({"one": touched, "two": lambda _: order.append("two")})
        self.assertFalse(ran)
        self.assertLess(time.monotonic() - started, 10)
        self.assertEqual(order, ["size"])
        volume = "cmd media_session volume --stream 3"
        self.assertEqual(self.commands(), [f"{volume} --get", f"{volume} --set 0", f"{volume} --set 5"])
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
