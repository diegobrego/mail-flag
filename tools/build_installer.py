"""Builds the browser installer site: one merged firmware image per board, an ESP Web Tools
manifest for each, and the installer page.

    python tools/build_installer.py [--out _site] [--skip-build] [--repo owner/name]

Run it with a Python that has PlatformIO installed (PlatformIO's own penv works). On GitHub
Actions the workflow in .github/workflows/installer.yml runs it and publishes the result to
GitHub Pages.
"""

import argparse
import json
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent

# Build environment, ESP Web Tools chip family, name shown to people.
BOARDS = [
    ("xiao_s3", "ESP32-S3", "Seeed Studio XIAO ESP32S3"),
    ("supermini", "ESP32-C3", "ESP32-C3 SuperMini"),
    ("xiao_c3", "ESP32-C3", "Seeed Studio XIAO ESP32C3"),
    ("devkitm", "ESP32-C3", "ESP32-C3-DevKitM-1"),
]

# Where each piece goes in flash. Same on the ESP32-C3 and ESP32-S3 (see partitions.csv).
OFFSETS = [("0x0", "bootloader.bin"), ("0x8000", "partitions.bin"), ("0xe000", "boot_app0.bin"),
           ("0x10000", "firmware.bin")]


def pio_home() -> Path:
    return Path(os.environ.get("PLATFORMIO_CORE_DIR", Path.home() / ".platformio"))


def firmware_version() -> str:
    m = re.search(r'-DFW_VERSION=\\"([^\\"]+)\\"', (ROOT / "platformio.ini").read_text(encoding="utf-8"))
    return m.group(1) if m else "dev"


def run(cmd):
    print("+", " ".join(str(c) for c in cmd), flush=True)
    subprocess.run(cmd, check=True, cwd=ROOT)


def merge(env: str, chip: str, out: Path):
    build = ROOT / ".pio" / "build" / env
    boot_app0 = pio_home() / "packages" / "framework-arduinoespressif32" / "tools" / "partitions" / "boot_app0.bin"
    esptool = pio_home() / "packages" / "tool-esptoolpy" / "esptool.py"
    args = [sys.executable, str(esptool), "--chip", chip.lower().replace("-", ""), "merge_bin", "-o", str(out)]
    for offset, name in OFFSETS:
        args += [offset, str(boot_app0 if name == "boot_app0.bin" else build / name)]
    run(args)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default="_site")
    ap.add_argument("--skip-build", action="store_true", help="use the existing .pio/build output")
    ap.add_argument("--repo", default=os.environ.get("GITHUB_REPOSITORY", ""), help="owner/name for links")
    a = ap.parse_args()

    out = (ROOT / a.out).resolve()
    if out.exists():
        shutil.rmtree(out)
    (out / "firmware").mkdir(parents=True)
    version = firmware_version()

    for env, chip, title in BOARDS:
        if not a.skip_build:
            run([sys.executable, "-m", "platformio", "run", "-e", env])
        merge(env, chip, out / "firmware" / f"{env}.bin")
        manifest = {
            "name": f"Mail Flag for {title}",
            "version": version,
            "new_install_prompt_erase": True,
            "builds": [{"chipFamily": chip, "parts": [{"path": f"{env}.bin", "offset": 0}]}],
        }
        (out / "firmware" / f"{env}.json").write_text(json.dumps(manifest, indent=2), encoding="utf-8")

    repo_url = f"https://github.com/{a.repo}" if a.repo else "."
    page = (ROOT / "installer" / "index.html").read_text(encoding="utf-8")
    page = page.replace("{{REPO_URL}}", repo_url).replace("{{VERSION}}", version)
    (out / "index.html").write_text(page, encoding="utf-8")
    shutil.copy(ROOT / "preview" / "splash.gif", out / "splash.gif")
    (out / ".nojekyll").write_text("", encoding="utf-8")
    print(f"installer site for version {version} written to {out}")


if __name__ == "__main__":
    main()
