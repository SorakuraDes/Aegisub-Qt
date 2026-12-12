"""Deploy the Windows x64 MSVC build and audit its app-local PE dependencies."""

import argparse
import hashlib
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import zipfile


ROOT = Path(__file__).resolve().parents[3]
TOOLS = ROOT / ".build-tools"
OUTPUT = TOOLS / "dist" / "aegisub-qt-portable"
AUDIT = TOOLS / "stage28b"
EXE = "aegisub-qt.exe"
CRT_DLL = re.compile(r"(?:concrt|msvcp|vccorlib|vcruntime|vcomp)\d.*\.dll")
WX_DLL = re.compile(r"(?:lib)?wx.*\.dll", re.IGNORECASE)
IMPORT = re.compile(r"^\s{4}([^\s/\\]+\.dll)\s*$", re.IGNORECASE | re.MULTILINE)
API_SET = re.compile(r"(?:api|ext)-ms-win-[a-z0-9-]+-l\d+-\d+-\d+\.dll")
LOW_INTEGRITY_MARKERS = ("low mandatory level", "s-1-16-4096", "低强制级别", "低強制層級")
# Explicit OS imports. A DLL found in System32 alone may be a globally installed
# redistributable, and must not satisfy an app-local import.
SYSTEM_DLLS = set("""
    advapi32 authz avrt bcrypt bcryptprimitives cfgmgr32 clbcatq comctl32 comdlg32
    crypt32 cryptbase d2d1 d3d9 d3d11 d3d12 d3dcompiler_47 dcomp dnsapi dsound
    dwmapi dwrite dxcore dxgi gdi32 gdi32full glu32 hid imagehlp imm32 iphlpapi kernel32
    kernelbase mmdevapi mpr mprapi msacm32 msvcrt mswsock ncrypt netapi32 ntdll
    ole32 oleacc oleaut32 opengl32 powrprof propsys psapi rpcrt4 secur32 setupapi
    shcore shell32 shlwapi user32 userenv ucrtbase usp10 uxtheme version win32u
    winhttp wininet winmm winspool wintrust wldap32 ws2_32 wtsapi32 xaudio2_9
""".split())


def native(command, env):
    return subprocess.run(command, env=env, stdout=subprocess.PIPE,
                          stderr=subprocess.STDOUT, text=True, errors="replace")


def run(command, env):
    result = native(command, env)
    if result.returncode:
        raise RuntimeError(f"{command[0]} exited {result.returncode}\n{result.stdout}")
    return result.stdout


def visual_studio(env):
    vswhere = (Path(env.get("PROGRAMFILES(X86)", "")) / "Microsoft Visual Studio"
               / "Installer" / "vswhere.exe")
    if not vswhere.is_file():
        raise RuntimeError("vswhere.exe not found; pass --dumpbin and --crt-dir.")
    found = run([vswhere, "-latest", "-products", "*", "-requires",
                 "Microsoft.VisualStudio.Component.VC.Tools.x86.x64",
                 "-property", "installationPath"], env).strip()
    if not found:
        raise RuntimeError("Visual Studio C++ tools not found; pass --dumpbin and --crt-dir.")
    return Path(found) / "VC"


def find_crt_in_redist_dir(redist_dir):
    if not redist_dir.is_dir():
        return None
    if re.fullmatch(r"Microsoft\.VC.*\.CRT", redist_dir.name, re.IGNORECASE):
        return redist_dir
    for pattern in ("x64/Microsoft.VC*.CRT", "Microsoft.VC*.CRT"):
        candidates = sorted(path for path in redist_dir.glob(pattern) if path.is_dir())
        if candidates:
            return candidates[-1]
    return None


def toolchain(args, env):
    vc = None

    def get_vc():
        nonlocal vc
        if vc is None:
            vc = visual_studio(env)
        return vc

    if not args.dumpbin:
        vctools_dir = env.get("VCToolsInstallDir")
        if vctools_dir:
            candidate = Path(vctools_dir) / "bin/Hostx64/x64/dumpbin.exe"
            if candidate.is_file():
                args.dumpbin = candidate
        if not args.dumpbin:
            which_dumpbin = shutil.which("dumpbin.exe", path=env.get("PATH"))
            if which_dumpbin:
                args.dumpbin = Path(which_dumpbin)
        if not args.dumpbin:
            vc_dir = get_vc()
            version = (vc_dir / "Auxiliary/Build/Microsoft.VCToolsVersion.default.txt").read_text().strip()
            args.dumpbin = vc_dir / "Tools/MSVC" / version / "bin/Hostx64/x64/dumpbin.exe"

    if not args.crt_dir:
        vctools_redist = env.get("VCToolsRedistDir")
        if vctools_redist:
            args.crt_dir = find_crt_in_redist_dir(Path(vctools_redist))
        if not args.crt_dir:
            redist_root = get_vc() / "Redist/MSVC"
            release_dirs = []
            if redist_root.is_dir():
                for path in redist_root.iterdir():
                    if re.fullmatch(r"\d+(?:\.\d+)+", path.name):
                        release_dirs.extend(p for p in path.glob("x64/Microsoft.VC*.CRT") if p.is_dir())
                if not release_dirs:
                    release_dirs = [p for p in redist_root.glob("*/x64/Microsoft.VC*.CRT") if p.is_dir()]
            args.crt_dir = max(
                release_dirs,
                key=lambda path: tuple(int(part) for part in path.parents[1].name.split("."))
                if re.fullmatch(r"\d+(?:\.\d+)+", path.parents[1].name) else (0,),
                default=None,
            )

    if not args.dumpbin or not args.dumpbin.is_file() or not args.crt_dir or not args.crt_dir.is_dir():
        raise RuntimeError("MSVC dumpbin or x64 app-local CRT not found; pass --dumpbin and --crt-dir.")


def copy(source, target):
    if not source.is_file():
        raise RuntimeError(f"Missing packaging input: {source}")
    target.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(source, target)


def copy_data(build, package):
    for name in (EXE, "default_config.json", "default_config_platform.json"):
        copy(build / "src/qt_ui" / name, package / name)

    languages = (ROOT / "po/LINGUAS").read_text(encoding="utf-8").splitlines()
    for code in sorted(code for line in languages for code in line.partition("#")[0].split()):
        rel = Path("po") / code / "LC_MESSAGES/aegisub.mo"
        copy(build / rel, package / rel)
    if not (package / "po/zh_CN/LC_MESSAGES/aegisub.mo").is_file():
        raise RuntimeError("The Simplified Chinese catalog is required.")

    for directory in ("automation/autoload", "automation/include"):
        scripts = sorted(source for source in (ROOT / directory).rglob("*")
                         if source.is_file() and source.suffix in {".lua", ".moon"})
        if not scripts:
            raise RuntimeError(f"No Automation scripts found in {directory}")
        for source in scripts:
            copy(source, package / source.relative_to(ROOT))
    qt_autoload_dir = ROOT / "src/qt_ui/automation/autoload"
    if qt_autoload_dir.is_dir():
        for source in sorted(qt_autoload_dir.rglob("*")):
            if source.is_file() and source.suffix in {".lua", ".moon"}:
                copy(source, package / "automation/autoload" / source.relative_to(qt_autoload_dir))
    for dictionary in sorted((ROOT / "dictionaries").glob("*.dic")):
        affix = dictionary.with_suffix(".aff")
        if affix.is_file():
            for source in (dictionary, affix):
                copy(source, package / "dictionaries" / source.name)
    for source in sorted((ROOT / "dictionaries").glob("*")):
        if source.is_file() and source.name.upper().startswith(("COPYING", "LICENSE", "LICENCE", "NOTICE", "README")):
            copy(source, package / "dictionaries" / source.name)

    for name in ("COPYING", "LICENCE", "LICENSE"):
        if (ROOT / name).is_file():
            copy(ROOT / name, package / name)
    for name in ("LICENSE", "README.md"):
        copy(ROOT / "src/qt_ui/icons" / name, package / "licenses/Material-Symbols" / name)
    (package / "aegisub-qt.portable").touch()
    (package / "qt.conf").write_bytes(b"[Paths]\nPrefix=.\nPlugins=.\nQmlImports=qml\nTranslations=translations\n")


def deploy(qt, package, env):
    qt_bin = qt / "bin"
    deploy_env = dict(env, PATH=str(qt_bin) + os.pathsep + env["PATH"])
    command = [qt_bin / "windeployqt.exe", "--qtpaths", qt_bin / "qtpaths.exe",
               "--release", "--qmldir", ROOT / "src/qt_ui", "--qml-deploy-dir", package / "qml",
               "--skip-plugin-types", "generic,qmltooling",
               "--include-plugins", "qwindows,qsvg,qsvgicon,qwindowsvistastyle",
               "--no-compiler-runtime", package / EXE]
    result = native(command, deploy_env)
    (AUDIT / "windeployqt.log").write_text(result.stdout, encoding="utf-8", newline="\n")
    if result.returncode:
        raise RuntimeError(f"windeployqt failed. See {AUDIT / 'windeployqt.log'}")
    required = (
        "platforms/qwindows.dll", "imageformats/qsvg.dll", "iconengines/qsvgicon.dll",
        "styles/qwindowsvistastyle.dll", "qml/QtQuick/qmldir", "qml/QtQuick/Controls/qmldir",
        "qml/QtQuick/Controls/Material/qmldir", "qml/QtQuick/Layouts/qmldir",
        "qml/QtQuick/Dialogs/qmldir", "qml/QtQuick/Window/qmldir", "translations/qt_zh_CN.qm",
    )
    for name in required:
        if not (package / name).is_file():
            raise RuntimeError(f"windeployqt did not deploy {name}")


def audit_dependencies(args, package, env):
    system = Path(env["SYSTEMROOT"]) / "System32"
    search_dirs = [args.qt_dir / "bin", *args.dll_dir]
    pending = sorted(path for path in package.rglob("*") if path.suffix.lower() in {".dll", ".exe"})
    imports = {}
    missing = set()
    wx = set()
    raw_log = AUDIT / "dumpbin-dependents.log"
    with raw_log.open("w", encoding="utf-8", newline="\n") as raw:
        while pending:
            path = pending.pop(0)
            relative = path.relative_to(package).as_posix()
            if WX_DLL.fullmatch(path.name):
                wx.add(relative)
            output = run([args.dumpbin, "/nologo", "/dependents", path], env)
            if "Summary" not in output:
                raise RuntimeError(f"Unexpected dumpbin output for {relative}")
            raw.write(f"=== {relative} ===\n{output}\n")
            edges = {}
            for name in sorted({name.lower() for name in IMPORT.findall(output)}):
                if WX_DLL.fullmatch(name):
                    wx.add(f"{relative} -> {name}")
                adjacent = path.parent / name
                local = package / name
                if local.is_file():
                    edges[name] = local.relative_to(package).as_posix()
                elif adjacent.is_file():
                    edges[name] = adjacent.relative_to(package).as_posix()
                elif API_SET.fullmatch(name):
                    edges[name] = "Windows API set"
                elif name.removesuffix(".dll") in SYSTEM_DLLS and (system / name).is_file():
                    edges[name] = "Windows System32"
                else:
                    directories = [args.crt_dir] if CRT_DLL.fullmatch(name) else search_dirs
                    source = next((directory / name for directory in directories
                                   if (directory / name).is_file()), None)
                    if source and not WX_DLL.fullmatch(name):
                        copy(source, local)
                        pending.append(local)
                        edges[name] = name
                    else:
                        edges[name] = "MISSING"
                        missing.add(f"{relative} -> {name}")
            imports[relative] = edges
    dlls = sorted(path for path in imports if path.lower().endswith(".dll"))
    lines = [f"PE images scanned: {len(imports)}", f"Packaged DLLs: {len(dlls)}",
             f"Unresolved imports: {len(missing)}", f"wx DLLs/imports: {len(wx)}",
             "", "Packaged DLLs", *dlls, "", "Resolved imports"]
    for path, edges in sorted(imports.items()):
        lines.append(path)
        lines.extend(f"  {name} -> {target}" for name, target in edges.items())
    (AUDIT / "dll-audit.txt").write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")
    if missing or wx:
        raise RuntimeError("Dependency audit failed:\n" + "\n".join(sorted(missing | wx)))
    return len(imports), len(dlls)


def has_low_integrity_label(path, env):
    if not shutil.which("icacls", path=env.get("PATH")):
        return None, "icacls not found"
    result = native(["icacls", str(path)], env)
    if result.returncode:
        return None, result.stdout
    lowered = result.stdout.lower()
    return any(marker in lowered for marker in LOW_INTEGRITY_MARKERS), result.stdout


def ensure_medium_integrity(package_dir, exe_path, env):
    if sys.platform != "win32":
        return None
    is_low, output = has_low_integrity_label(exe_path, env)
    if is_low is None:
        warning = f"WARNING: Could not verify integrity level for {exe_path}: {output.strip()}"
        print(warning, file=sys.stderr)
        return warning + "\n"
    if not is_low:
        return None

    # Reset existing files/subdirectories first, then set inheritable Medium IL
    # on the package root so runtime data created alongside the exe stays Medium.
    reset_tree = native(["icacls", str(package_dir), "/setintegritylevel", "M", "/T", "/C", "/Q"], env)
    reset_root = native(["icacls", str(package_dir), "/setintegritylevel", "(OI)(CI)M", "/Q"], env)
    still_low, recheck_output = has_low_integrity_label(exe_path, env)
    if still_low is False and reset_tree.returncode == 0 and reset_root.returncode == 0:
        note = f"Integrity level: reset Low Mandatory Level to Medium on {package_dir}"
        print(note)
        return note + "\n"

    warning = (
        f"WARNING: {exe_path} still has Low Mandatory Level; portable builds launched "
        f"with Low IL cannot save files to Desktop/Documents. Run from a Medium-IL shell: "
        f'icacls "{package_dir}" /setintegritylevel M /T && icacls "{package_dir}" /setintegritylevel (OI)(CI)M'
    )
    print(warning, file=sys.stderr)
    detail = "\n".join(part.strip() for part in (reset_tree.stdout, reset_root.stdout, recheck_output) if part.strip())
    if detail:
        (AUDIT / "integrity-warning.log").write_text(
            f"{warning}\n\n{detail}\n", encoding="utf-8", newline="\n"
        )
    return warning + "\n"


def write_zip(package_dir, zip_out):
    zip_out.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile(
        prefix=zip_out.stem + "-", suffix=".zip.tmp", dir=zip_out.parent, delete=False
    ) as tmp:
        tmp_path = Path(tmp.name)
    try:
        with zipfile.ZipFile(tmp_path, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=6) as archive:
            for path in sorted(p for p in package_dir.rglob("*") if p.is_file()):
                arcname = f"{package_dir.name}/{path.relative_to(package_dir).as_posix()}"
                archive.write(path, arcname)
        tmp_path.replace(zip_out)
    finally:
        if tmp_path.exists():
            tmp_path.unlink()

    digest = hashlib.sha256(zip_out.read_bytes()).hexdigest()
    sha_path = zip_out.with_name(zip_out.name + ".sha256")
    sha_path.write_text(f"{digest}  {zip_out.name}\n", encoding="utf-8", newline="\n")
    return sha_path, digest


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--qt-dir", required=True, type=Path, help="matching Qt 6 x64 MSVC kit")
    parser.add_argument("--build-dir", default=ROOT / "build", type=Path)
    parser.add_argument("--dumpbin", type=Path)
    parser.add_argument("--crt-dir", type=Path, help="x64 Microsoft.VC*.CRT redistributable directory")
    parser.add_argument("--dll-dir", action="append", default=[], type=Path,
                        help="additional explicit third-party DLL directory")
    parser.add_argument("--zip-out", type=Path, help="optional portable zip output path (also writes .sha256)")
    args = parser.parse_args()
    if sys.platform != "win32" or sys.maxsize <= 2**32:
        parser.error("Run with 64-bit Python on Windows.")
    args.qt_dir = args.qt_dir.resolve()
    args.build_dir = args.build_dir.resolve()
    args.dll_dir = [path.resolve() for path in args.dll_dir]
    if args.dumpbin:
        args.dumpbin = args.dumpbin.resolve()
    if args.crt_dir:
        args.crt_dir = args.crt_dir.resolve()
    if args.zip_out:
        args.zip_out = args.zip_out.resolve()
    AUDIT.mkdir(parents=True, exist_ok=True)
    OUTPUT.parent.mkdir(parents=True, exist_ok=True)
    if OUTPUT.is_symlink() or OUTPUT.is_junction() or OUTPUT.parent.resolve() != OUTPUT.parent:
        raise RuntimeError("Refusing to replace a redirected output directory.")
    with tempfile.TemporaryDirectory(prefix="portable-", dir=OUTPUT.parent) as scratch:
        work = Path(scratch)
        env = dict(os.environ, TEMP=scratch, TMP=scratch, VSLANG="1033")
        toolchain(args, env)
        package = work / OUTPUT.name
        copy_data(args.build_dir, package)
        deploy(args.qt_dir, package, env)
        images, dlls = audit_dependencies(args, package, env)
        files = [path for path in package.rglob("*") if path.is_file()]
        size = sum(path.stat().st_size for path in files)
        previous = work / "previous"
        if OUTPUT.exists():
            OUTPUT.rename(previous)
        try:
            package.rename(OUTPUT)
        except OSError:
            if previous.exists():
                previous.rename(OUTPUT)
            raise
    integrity_note = ensure_medium_integrity(OUTPUT, OUTPUT / EXE, os.environ) or ""
    zip_note = ""
    if args.zip_out:
        sha_path, digest = write_zip(OUTPUT, args.zip_out)
        zip_note = f"ZIP: {args.zip_out} ({args.zip_out.stat().st_size} bytes, sha256={digest}, {sha_path.name})\n"
    summary = (f"{len(files)} files, {size} bytes ({size / 2**20:.2f} MiB)\n"
               f"{images} PE images, {dlls} DLLs, 0 unresolved imports, 0 wx DLLs/imports\n"
               f"{integrity_note}")
    (AUDIT / "package-summary.txt").write_text(summary, encoding="utf-8", newline="\n")
    print(f"{OUTPUT}\n{summary}{zip_note}", end="")


if __name__ == "__main__":
    try:
        main()
    except (OSError, RuntimeError) as error:
        sys.exit(str(error))
