"""Stage native Qt runtime, smoke-test installed programs and package the staged tree."""
from pathlib import Path
import os
import plistlib
import hashlib
import json
import re
import shutil
import subprocess
import sys

def run(*args):
    subprocess.run(args, check=True, timeout=300)

stage = Path("stage/release").resolve()
dist = Path("dist").resolve()
dist.mkdir(exist_ok=True)
version = re.search(r"project\(CommonsCAD VERSION ([\d.]+)", Path("CMakeLists.txt").read_text())[1]
platform = sys.argv[1]
name = f"cadapp-{version}-{platform}"
app = stage / "cadapp.app"
windows = platform == "windows-x64"
binary = stage if windows else app / "Contents/MacOS"
if windows:
    run("windeployqt", "--release", "--compiler-runtime", "--include-plugins", "qoffscreen,qwindows",
        *stage.glob("cadapp*.exe"))
    for plugin in ("qoffscreen.dll","qwindows.dll"):
        if not (stage / "platforms" / plugin).is_file():
            raise RuntimeError(f"Qt platform missing from the Windows package: {plugin}")
else:
    # The CLI and MCP plot without a window. Stage that platform before dependency rewriting.
    plugins = Path(subprocess.check_output(["qmake", "-query", "QT_INSTALL_PLUGINS"],
                                           text=True).strip())
    offscreen = app / "Contents/PlugIns/platforms/libqoffscreen.dylib"
    offscreen.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(plugins / "platforms" / offscreen.name, offscreen)
    run("plutil", "-replace", "LSMinimumSystemVersion", "-string",
        os.environ.get("MACOSX_DEPLOYMENT_TARGET", "14.0"), app / "Contents/Info.plist")
    plist = app / "Contents/Info.plist"
    info = plistlib.loads(plist.read_bytes())
    drawing_type = "org.commonscad.drawing"
    info["CFBundleDocumentTypes"] = [dict(CFBundleTypeName="CommonsCAD Drawing",
        CFBundleTypeRole="Editor", LSHandlerRank="Alternate", LSItemContentTypes=[drawing_type])]
    info["UTExportedTypeDeclarations"] = [dict(UTTypeIdentifier=drawing_type,
        UTTypeConformsTo=["public.json"], UTTypeDescription="CommonsCAD Drawing",
        UTTypeTagSpecification={"public.filename-extension":["cad2d"]})]
    plist.write_bytes(plistlib.dumps(info))
    run("macdeployqt", app, f"-executable={offscreen}", *[f"-executable={binary / x}" for x in ("cadapp-cli", "cadapp-mcp")],
        "-always-overwrite", "-codesign=-")
    for exe in binary.glob("cadapp*"):
        linkage = subprocess.check_output(["otool", "-L", exe], text=True)
        print(linkage)
        for dependency in linkage.splitlines()[1:]:
            if not dependency.strip().startswith(("@rpath/", "@executable_path/", "@loader_path/",
                                                  "/usr/lib/", "/System/Library/")):
                raise RuntimeError(f"Unbundled library in {exe.name}: {dependency}")
        run("lipo", exe, "-verify_arch", "arm64" if platform.endswith("arm64") else "x86_64")
    run("codesign", "--verify", "--deep", "--strict", app)
for key in ("QT_PLUGIN_PATH", "DYLD_LIBRARY_PATH", "QML2_IMPORT_PATH"):
    os.environ.pop(key, None)
os.environ["PATH"] = os.pathsep.join(p for p in os.environ["PATH"].split(os.pathsep)
                                     if "qt" not in p.lower())
run(binary / ("cadapp.exe" if windows else "cadapp"), "-platform", "offscreen", "--smoke")
run(sys.executable, "tests/protocol/check.py", binary)
measurement = subprocess.check_output(
    [sys.executable, "tests/benchmarks/context.py", binary, "--tokens"], timeout=300)
print(measurement.decode())
logs = Path("build/release/Testing/Temporary")
logs.mkdir(parents=True, exist_ok=True)
(logs / f"context-{platform}.json").write_bytes(measurement)
# Inventory the deployed runtime after signing, before wrapping it in an installer.
payload = stage if windows else app
inventory = {p.relative_to(payload).as_posix(): hashlib.sha256(p.read_bytes()).hexdigest()
             for p in sorted(payload.rglob("*")) if p.is_file() and not p.is_symlink()}
manifest = {"platform":platform, "version":version, "files":inventory,
            "notices":"THIRD_PARTY_NOTICES.md" if windows else "Contents/Resources/THIRD_PARTY_NOTICES.md"}
(dist / (name+"-manifest.json")).write_text(json.dumps(manifest, indent=2, sort_keys=True), encoding="utf8")
if windows:
    shutil.make_archive(str(dist / (name+"-portable")), "zip", stage)
    files = sorted(stage.rglob("*"), reverse=True)
    with open("packaging/windows/remove-files.nsh","w", encoding="utf-8-sig") as script:
        for path in files:
            command = "Delete" if path.is_file() else "RMDir"
            script.write(f'{command} "$INSTDIR\\{path.relative_to(stage)}"\n')
    run(r"C:\Program Files (x86)\NSIS\makensis.exe", f"/DPACKAGE={name}", "packaging/windows/setup.nsi")
else:
    (stage / "Applications").symlink_to("/Applications")
    run("hdiutil", "create", "-volname", "CommonsCAD", "-srcfolder", stage,
        "-format", "UDZO", dist / (name+".dmg"))
