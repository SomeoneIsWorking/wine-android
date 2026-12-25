"""The host app: Wine's WineActivity under tests/host/AndroidManifest.xml, debug-signed.

Built with the SDK's own tools (javac, d8, aapt2, zipalign, apksigner); Wine's Gradle package
would name the app org.winehq.wine and needs a network-fetched Gradle plugin.
"""

from __future__ import annotations

import shutil
import zipfile
from pathlib import Path

from .config import ANDROID_API, BUILD, HOST_DIR, WINE_SRC, Toolchains
from .process import run

BUILD_DIR = BUILD / "host-apk"
APK = BUILD_DIR / "winehost.apk"
DEBUG_KEYSTORE = Path.home() / ".android/debug.keystore"


def build(tc: Toolchains) -> None:
    if BUILD_DIR.exists():
        shutil.rmtree(BUILD_DIR)
    classes = BUILD_DIR / "classes"
    dex = BUILD_DIR / "dex"
    classes.mkdir(parents=True)
    dex.mkdir()
    run(
        [
            "javac", "-source", "11", "-target", "11", "-nowarn",
            "-classpath", tc.android_jar,
            "-d", classes,
            *sorted((WINE_SRC / "dlls/wineandroid.drv").glob("*.java")),
            *sorted((HOST_DIR / "java").rglob("*.java")),
        ]
    )
    run(
        [
            tc.build_tools / "d8", "--release", "--min-api", str(ANDROID_API),
            "--lib", tc.android_jar, "--output", dex,
            *sorted(classes.rglob("*.class")),
        ]
    )
    linked = BUILD_DIR / "linked.apk"
    run(
        [
            tc.build_tools / "aapt2", "link", "-o", linked,
            "--manifest", HOST_DIR / "AndroidManifest.xml",
            "-I", tc.android_jar,
        ]
    )
    with zipfile.ZipFile(linked, "a", zipfile.ZIP_DEFLATED) as apk:
        apk.write(dex / "classes.dex", "classes.dex")
    aligned = BUILD_DIR / "aligned.apk"
    run([tc.build_tools / "zipalign", "-f", "-p", "4", linked, aligned])
    run(
        [
            tc.build_tools / "apksigner", "sign",
            "--ks", DEBUG_KEYSTORE, "--ks-pass", "pass:android",
            "--out", APK, aligned,
        ]
    )
