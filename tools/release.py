#!/usr/bin/env python3
"""
Compile l'APK release et la copie, nommée par version, à côté du dépôt :

    python tools/release.py              # → ../Firmament-<versionName>.apk
    python tools/release.py --install    # puis adb install -r sur le téléphone branché

La clé de signature vient de local.properties ou des variables d'environnement
(FIRMAMENT_KEYSTORE, FIRMAMENT_KEYSTORE_PASSWORD, FIRMAMENT_KEY_ALIAS) ; sans elle,
Gradle signe avec la clé de debug et l'annonce.
"""
import argparse
import os
import re
import shutil
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--install", action="store_true", help="installer l'APK avec adb après la copie")
    args = parser.parse_args()

    gradle = (ROOT / "app" / "build.gradle.kts").read_text(encoding="utf-8")
    version = re.search(r'versionName\s*=\s*"([^"]+)"', gradle).group(1)

    gradlew = ROOT / ("gradlew.bat" if os.name == "nt" else "gradlew")
    subprocess.run([str(gradlew), "assembleRelease", "--console=plain"], cwd=ROOT, check=True)

    apk = ROOT / "app" / "build" / "outputs" / "apk" / "release" / "app-release.apk"
    dest = ROOT.parent / f"Firmament-{version}.apk"
    shutil.copy2(apk, dest)
    print(f"APK : {dest}")

    if args.install:
        subprocess.run(["adb", "install", "-r", str(dest)], check=True)


if __name__ == "__main__":
    main()
