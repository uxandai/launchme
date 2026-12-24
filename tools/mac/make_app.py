#!/usr/bin/env python3
"""Puts a macOS build (cmake/LinuxApp.cmake on a Mac) into Launchme.app.

Usage: tools/mac/make_app.py [--zip] [build folder] [output folder]     (default: build-mac, build-mac/app)

--zip also packs it as a release asset, launchme-<version>-macos-<arm64|x64>.zip.

The program's libraries (Homebrew's, SDL3, ONNX Runtime) are copied into Contents/Frameworks with everything
they need themselves, so the app does not depend on Homebrew. What the program reads beside itself is in
Contents/Resources, linked from Contents/MacOS. Signed ad hoc: it runs on this Mac; giving it to others
takes a Developer ID and Apple's notarisation, and Homebrew's FFmpeg is GPL (docs/macos-port.md).
"""
import hashlib
import platform
import plistlib
import re
import shutil
import subprocess
import sys
import tempfile
import zipfile
from pathlib import Path

SOURCE = Path(__file__).resolve().parents[2]
PROGRAMS = ["launchme", "launchme-browser", "launchme-openbnet", "launchme-xbox"]  # Contents/MacOS; the stores' helpers when built.
RESOURCES = ["assets", "companion-model", "licenses", "plugin-packages"]


def run(*command):
    return subprocess.run([str(part) for part in command], check=True, capture_output=True, text=True).stdout


def references(binary):
    """The libraries a Mach-O file loads, without its own name."""
    own = run("otool", "-D", binary).splitlines()[1:]
    return [line.split(" (")[0].strip() for line in run("otool", "-L", binary).splitlines()[1:]
            if line.startswith("\t") and line.split(" (")[0].strip() not in own]


def rpaths(binary):
    return re.findall(r"cmd LC_RPATH\n.*\n\s+path (.+) \(offset", run("otool", "-l", binary))


def located(reference, binary, places):
    """The file a reference means, or None for the system's own."""
    if reference.startswith(("/usr/lib/", "/System/")):
        return None
    if reference.startswith("/"):
        candidates = [Path(reference)]
    else:
        name = reference.split("/", 1)[1]
        folders = [Path(path.replace("@loader_path", str(binary.parent)).replace("@executable_path", str(places[0]))) for path in rpaths(binary)]
        candidates = [folder / name for folder in (folders if reference.startswith("@rpath/") else [binary.parent]) + places]
    for candidate in candidates:
        if candidate.exists():
            return candidate
    raise SystemExit(f"{binary.name} needs {reference}: not found")


def bundle_libraries(programs, frameworks, build):
    """Copies every library, then points each reference at the copy."""
    places = [build, build / "onnxruntime", build / "_deps/sdl3-build"]
    copied, waiting = {}, [(program, program) for program in programs]  # The file in the app, the original it came from.
    while waiting:
        target, origin = waiting.pop()
        changes = []
        for reference in references(origin):
            library = located(reference, origin, places)
            if library is None:
                continue
            real = library.resolve()
            name = Path(reference).name
            if copied.setdefault(name, real) != real:
                raise SystemExit(f"two different libraries are called {name}: {copied[name]} and {real}")
            copy = frameworks / name
            if not copy.exists():
                shutil.copyfile(real, copy)
                copy.chmod(0o755)
                run("strip", "-S", copy)  # Its debug symbols carry the build folder's path.
                run("install_name_tool", "-id", f"@rpath/{name}", copy)
                waiting.append((copy, library if library.parent != real.parent and "@" not in reference else real))
            changes += ["-change", reference, f"@rpath/{name}"]
        for path in rpaths(target):
            changes += ["-delete_rpath", path]
        changes += ["-add_rpath", "@executable_path/../Frameworks"]
        subprocess.run(["install_name_tool", *changes, str(target)], check=True, capture_output=True)
    return len(copied)


def bundle_plugins(packages, frameworks):
    """The built-in plugins load the app's libraries as well, not Homebrew's."""
    for package in sorted(packages.glob("*.zip")):
        with tempfile.TemporaryDirectory() as folder:
            with zipfile.ZipFile(package) as archive:
                names = archive.namelist()
                archive.extractall(folder)
            for module in Path(folder).glob("*.so"):
                changes = []
                for reference in references(module):
                    if reference.startswith(("/usr/lib/", "/System/")):
                        continue
                    name = Path(reference).name
                    if not (frameworks / name).exists():
                        raise SystemExit(f"{package.name} needs {name}: not in the app")
                    changes += ["-change", reference, f"@rpath/{name}"]  # Found by the program's own rpath.
                run("strip", "-S", "-x", module)
                subprocess.run(["install_name_tool", *changes, str(module)], check=True, capture_output=True)
                run("codesign", "--force", "--sign", "-", module)
            package.unlink()
            with zipfile.ZipFile(package, "w", zipfile.ZIP_DEFLATED) as archive:
                for name in names:
                    if not name.endswith("/"):
                        archive.write(Path(folder) / name, name)


def icon(target):
    with tempfile.TemporaryDirectory() as folder:
        picture, iconset = Path(folder) / "icon.png", Path(folder) / "launchme.iconset"
        run("sips", "-s", "format", "png", SOURCE / "res/launchme.ico", "--out", picture)
        iconset.mkdir()
        for size in (16, 32, 128, 256, 512):
            run("sips", "-z", size, size, picture, "--out", iconset / f"icon_{size}x{size}.png")
            run("sips", "-z", size * 2, size * 2, picture, "--out", iconset / f"icon_{size}x{size}@2x.png")
        run("iconutil", "-c", "icns", iconset, "-o", target)


def main():
    folders = [argument for argument in sys.argv[1:] if argument != "--zip"]
    zipped = "--zip" in sys.argv
    build = Path(folders[0] if folders else SOURCE / "build-mac").resolve()
    output = Path(folders[1] if len(folders) > 1 else build / "app").resolve()
    if not (build / "launchme").is_file():
        raise SystemExit(f"no launchme in {build}")
    cmake = (SOURCE / "CMakeLists.txt").read_text()
    numbers = version = re.search(r"^project\(launchme VERSION ([0-9.]+)", cmake, re.M).group(1)
    if suffix := re.search(r'^set\(LAUNCHME_PRERELEASE "([a-z0-9.]+)"\)', cmake, re.M):
        version += "-" + suffix.group(1)  # A pre-release: 1.3.0-beta.
    app = output / "Launchme.app"
    if app.exists():
        shutil.rmtree(app)
    contents = app / "Contents"
    macos, resources, frameworks = contents / "MacOS", contents / "Resources", contents / "Frameworks"
    for folder in (macos, resources, frameworks):
        folder.mkdir(parents=True)
    for name in PROGRAMS:
        if (build / name).is_file():
            shutil.copy2(build / name, macos / name)
            run("strip", "-S", macos / name)
    for name in RESOURCES:
        if (build / name).is_dir():
            shutil.copytree(build / name, resources / name)
            (macos / name).symlink_to(Path("../Resources") / name)
    shutil.copy2(SOURCE / "LICENSE", resources / "LICENSE.txt")
    icon(resources / "launchme.icns")
    with open(contents / "Info.plist", "wb") as file:
        plistlib.dump({
            "CFBundleIdentifier": "app.launchme.launcher", "CFBundleName": "Launchme", "CFBundleDisplayName": "Launchme",
            "CFBundleExecutable": "launchme", "CFBundleIconFile": "launchme", "CFBundlePackageType": "APPL",
            "CFBundleShortVersionString": numbers, "CFBundleVersion": numbers, "CFBundleInfoDictionaryVersion": "6.0",
            "LSMinimumSystemVersion": "14.0", "LSApplicationCategoryType": "public.app-category.games",
            "NSHighResolutionCapable": True, "NSSupportsAutomaticGraphicsSwitching": True,
            "NSMicrophoneUsageDescription": "Launchme uses the microphone when you talk to the companion.",
            "NSBluetoothAlwaysUsageDescription": "Launchme shows and pairs your controllers.",
            # A game started from here asks in the launcher's name (LAN play of an nxnative game).
            "NSLocalNetworkUsageDescription": "A game you started looks for other players on your network.",
            "NSBonjourServices": ["_http._tcp"],
        }, file)
    count = bundle_libraries([macos / name for name in PROGRAMS if (macos / name).exists()], frameworks, build)
    bundle_plugins(resources / "plugin-packages", frameworks)
    # Inside out: every library and helper, then the app itself.
    helpers = [path for path in resources.rglob("*") if path.is_file() and not path.is_symlink() and path.read_bytes()[:4] in (b"\xcf\xfa\xed\xfe", b"\xca\xfe\xba\xbe")]
    for path in [*frameworks.iterdir(), *helpers, *(macos / name for name in PROGRAMS[1:] if (macos / name).exists()), app]:
        run("codesign", "--force", "--sign", "-", path)
    run("codesign", "--verify", "--deep", "--strict", app)
    size = sum(path.stat().st_size for path in app.rglob("*") if path.is_file() and not path.is_symlink())
    print(f"{app} ({version}): {count} libraries, {size / 1e6:.0f} MB")
    if zipped:  # The release's asset: its name is what a running Launchme looks for (src/platform/updater.cpp).
        machine = "arm64" if platform.machine() == "arm64" else "x64"
        package = output / f"launchme-{version}-macos-{machine}.zip"
        package.unlink(missing_ok=True)
        run("ditto", "-c", "-k", "--keepParent", app, package)
        print(f"{package}: SHA-256 {hashlib.sha256(package.read_bytes()).hexdigest()}")


if __name__ == "__main__":
    main()
