"""Exercise installed artifacts in a separate job without installing the Qt SDK."""
from pathlib import Path
import argparse
import json
import hashlib
import plistlib
import os
import subprocess
import sys
import tempfile
import time
import zipfile


def run(*args, **options):
    return subprocess.run(args, check=True, timeout=120, **options)


def verify(root, manifest=None):
    if manifest:
        if manifest["notices"] not in manifest["files"]:
            raise RuntimeError("Missing dependency and license notices")
        for name, digest in manifest["files"].items():
            path = root / name
            if not path.resolve().is_relative_to(root.resolve()) or path.is_symlink():
                raise RuntimeError("Unexpected package path")
            if hashlib.sha256(path.read_bytes()).hexdigest() != digest:
                raise RuntimeError(f"Changed package file {name}")
        if root.suffix == ".app":
            info = plistlib.loads((root / "Contents/Info.plist").read_bytes())
            assert info["CFBundleDocumentTypes"][0]["LSItemContentTypes"] == ["org.commonscad.drawing"]
            assert info["UTExportedTypeDeclarations"][0]["UTTypeTagSpecification"]["public.filename-extension"] == ["cad2d"]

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
        run(binary / ("cadapp" + suffix), "--smoke", "-platform", "offscreen", native, resources / "examples/Bracket.cad2d")
        run(cli, "convert", native, pdf)
        if len(json.loads(native.read_bytes())["geometry"]) != 10 or not pdf.read_bytes().startswith(b"%PDF"):
            raise RuntimeError("Installed workflow did not round-trip the plate")
    run(sys.executable, "tests/protocol/check.py", binary)
    if os.environ.get("CAD_VERIFY_INTERCHANGE") == "1":
        run(sys.executable, "tests/protocol/client.py", binary)
        run(sys.executable, "tests/protocol/interchange.py", binary)
        run(sys.executable, "tests/benchmarks/plots.py", binary)


def check_accessibility(app):
    native = (["powershell.exe", "-NoProfile", "-NonInteractive", "-File",
               "tests/gui/windows-accessibility.ps1"] if os.name == "nt" else
              ["xcrun", "swift", "tests/gui/mac-accessibility.swift"])
    with subprocess.Popen([app], env={**os.environ, "QT_ACCESSIBILITY":"1"}) as gui:
        try:
            result = subprocess.run([*native, str(gui.pid)], timeout=90)
            if gui.poll() is not None:
                raise RuntimeError("The installed application terminated early")
            if result.returncode != 77 or sys.platform != "darwin":
                result.check_returncode()
        finally:
            gui.terminate()
            gui.wait(timeout=10)


def exercise(target, dist):
    if os.environ.get("GITHUB_ACTIONS") != "true" or os.environ.get("CAD_RUNNER_TYPE") != "github-hosted":
        raise RuntimeError("Installer tests require a disposable GitHub-hosted runner")
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        manifest_file, = dist.glob(f"*-{target}-manifest.json")
        manifest = json.loads(manifest_file.read_bytes())
        if manifest["platform"] != target or not manifest["files"]:
            raise RuntimeError("Mismatched package inventory")
        if target == "windows-x64":
            import winreg
            archive, = dist.glob("*-windows-x64-portable.zip")
            portable = root / "Portable CAD"
            with zipfile.ZipFile(archive) as bundle:
                for item in bundle.namelist():
                    if not (portable / item).resolve().is_relative_to(portable.resolve()):
                        raise RuntimeError("Unexpected ZIP path")
                bundle.extractall(portable)
            verify(portable, manifest)
            setup, = dist.glob("*-windows-x64-setup.exe")
            # NSIS requires an unquoted /D= path as the final argument.
            installed = root / "InstalledCAD"
            if " " in str(installed):
                raise RuntimeError("NSIS smoke test needs a space-free temporary root")
            run(setup, "/S", "/D=" + str(installed))
            sentinel = installed / "user.cad2d"
            sentinel.write_bytes(b"user data")
            try:
                key = r"Software\Classes\CommonsCAD.Drawing\shell\open\command"
                assert winreg.QueryValue(winreg.HKEY_CURRENT_USER, key) == f'"{installed / "cadapp.exe"}" "%1"'
                verify(installed, manifest)
                check_accessibility(installed / "cadapp.exe")
            finally:
                run(installed / "Uninstall.exe", "/S")
            for _ in range(100):
                if not (installed / "Uninstall.exe").exists():
                    break
                time.sleep(.1)
            try:
                winreg.QueryValue(winreg.HKEY_CURRENT_USER, key)
            except FileNotFoundError:
                pass
            else:
                raise RuntimeError("Drawing handler survived removal")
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
                verify(app, manifest)
                check_accessibility(app / "Contents/MacOS/cadapp")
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
