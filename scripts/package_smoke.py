"""Exercise installed artifacts in a separate job without installing the Qt SDK."""
from pathlib import Path
import argparse
import json
import os
import subprocess
import sys
import tempfile
import time
import zipfile


def run(*args, **options):
    return subprocess.run(args, check=True, timeout=120, **options)


def verify(root):
    binary = root / "Contents/MacOS" if root.suffix == ".app" else root
    resources = root / "Contents/Resources" if root.suffix == ".app" else root
    suffix = ".exe" if os.name == "nt" else ""
    for item in ("cadapp", "cadapp-cli", "cadapp-mcp"):
        if not (binary / (item + suffix)).is_file():
            raise RuntimeError(f"Missing program {item}")
    for item in ("THIRD_PARTY_NOTICES.md", "licenses/LGPL-3", "licenses/GPL-3", "licenses/DejaVuSans.txt",
                 "automation/resources.json", "automation/api.schema.json",
                 "examples/dimensioned-plate.json", "examples/plan.json", "examples/bracket.json",
                 "examples/shop-sheet.json", "examples/Bracket.cad2d"):
        if not (resources / item).is_file():
            raise RuntimeError(f"Missing package resource {item}")
    run(binary / ("cadapp" + suffix), "--smoke", "-platform", "offscreen")
    cli = binary / ("cadapp-cli" + suffix)
    with tempfile.TemporaryDirectory() as folder:
        native = Path(folder) / "plate 01.cad2d"
        pdf = native.with_suffix(".pdf")
        run(cli, "run", resources / "examples/dimensioned-plate.json", "--json",
            "--save-new", native, "--workspace", "memory", "--allow", "inspect,edit")
        run(cli, "validate", native)
        run(cli, "convert", native, pdf)
        if len(json.loads(native.read_bytes())["geometry"]) != 10 or not pdf.read_bytes().startswith(b"%PDF"):
            raise RuntimeError("Installed workflow did not round-trip the plate")
    run(sys.executable, "tests/protocol/check.py", binary)
    if os.environ.get("CAD_VERIFY_INTERCHANGE") == "1":
        run(sys.executable, "tests/protocol/client.py", binary)
        run(sys.executable, "tests/protocol/interchange.py", binary)


def exercise(target, dist):
    if os.environ.get("GITHUB_ACTIONS") != "true" or os.environ.get("CAD_RUNNER_TYPE") != "github-hosted":
        raise RuntimeError("Installer tests require a disposable GitHub-hosted runner")
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        if target == "windows-x64":
            archive, = dist.glob("*-windows-x64-portable.zip")
            portable = root / "Portable CAD"
            with zipfile.ZipFile(archive) as bundle:
                for item in bundle.namelist():
                    if not (portable / item).resolve().is_relative_to(portable.resolve()):
                        raise RuntimeError("Unexpected ZIP path")
                bundle.extractall(portable)
            verify(portable)
            setup, = dist.glob("*-windows-x64-setup.exe")
            # NSIS requires an unquoted /D= path as the final argument.
            installed = root / "InstalledCAD"
            if " " in str(installed):
                raise RuntimeError("NSIS smoke test needs a space-free temporary root")
            run(setup, "/S", "/D=" + str(installed))
            sentinel = installed / "user.cad2d"
            sentinel.write_bytes(b"user data")
            try:
                verify(installed)
            finally:
                run(installed / "Uninstall.exe", "/S")
            for _ in range(100):
                if not (installed / "Uninstall.exe").exists():
                    break
                time.sleep(.1)
            if sentinel.read_bytes() != b"user data" or set(installed.iterdir()) != {sentinel}:
                raise RuntimeError("Uninstaller left product files or changed user data")
        else:
            image, = dist.glob(f"*-{target}.dmg")
            mount = root / "volume"
            run("hdiutil", "verify", image)
            run("hdiutil", "attach", image, "-nobrowse", "-readonly", "-mountpoint", mount)
            try:
                app = mount / "cadapp.app"
                if not (mount / "Applications").is_symlink():
                    raise RuntimeError("DMG is missing the Applications shortcut")
                run("codesign", "--verify", "--deep", "--strict", app)
                verify(app)
            finally:
                run("hdiutil", "detach", mount)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--stage", type=Path)
    mode.add_argument("--artifact", choices=["windows-x64", "macos-arm64", "macos-x64"])
    args = parser.parse_args()
    if args.stage:
        verify(args.stage.resolve())
    else:
        exercise(args.artifact, Path("dist").resolve())
