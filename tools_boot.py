#!/usr/bin/env python3
"""Portable toolchain bootstrap for the XR overlay toolkit.

Every external tool (JDK 21, Android build-tools 34, Android NDK r27c,
.NET 8 runtime) is auto-detected from PATH / common locations and, if missing,
downloaded once into ./.tools/. Nothing needs to be installed manually.
"""
import os, platform, shutil, stat, subprocess, sys, tarfile, urllib.request, zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent
TOOLS = ROOT / ".tools"

BUILD_TOOLS_URL = "https://dl.google.com/android/repository/build-tools_r34-linux.zip"
NDK_URL = "https://dl.google.com/android/repository/android-ndk-r27c-linux.zip"
ADOPTIUM_JDK = "https://api.adoptium.net/v3/binary/latest/21/ga/linux/{arch}/jdk/hotspot/normal/eclipse"
DOTNET_INSTALL = "https://dot.net/v1/dotnet-install.sh"


def _arch():
    m = platform.machine().lower()
    if m in ("x86_64", "amd64"):
        return "x64"
    if m in ("aarch64", "arm64"):
        return "aarch64"
    return m


def _download(url, dest, label):
    dest = Path(dest)
    dest.parent.mkdir(parents=True, exist_ok=True)
    tmp = dest.with_suffix(dest.suffix + ".part")
    print(f"[tools] downloading {label} -> {dest} ...")
    req = urllib.request.Request(url, headers={"User-Agent": "Mozilla/5.0 (XR-Overlay-Lab bootstrap)"})
    with urllib.request.urlopen(req, timeout=120) as r, open(tmp, "wb") as f:
        total = int(r.headers.get("Content-Length") or 0)
        done = 0
        last = 0
        while True:
            buf = r.read(1024 * 1024)
            if not buf:
                break
            f.write(buf)
            done += len(buf)
            if done - last >= 50 * 1024 * 1024:
                last = done
                print(f"[tools]   {done/1048576:.0f}/{total/1048576:.0f} MB")
    tmp.replace(dest)
    return dest


def _unzip(zpath, dest_dir):
    dest_dir = Path(dest_dir)
    dest_dir.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(zpath) as z:
        z.extractall(dest_dir)
    return dest_dir


def _chmod_x(path):
    try:
        p = Path(path)
        p.chmod(p.stat().st_mode | stat.S_IXUSR | stat.S_IXGRP | stat.S_IXOTH)
    except Exception:
        pass


# ---------------------------------------------------------------------------
# Java
# ---------------------------------------------------------------------------
def _java_works(home):
    if not home:
        return False
    for rel in ("bin/java", "Contents/Home/bin/java"):
        if (Path(home) / rel).exists():
            return True
    return False


def find_java_home(auto=True):
    cands = []
    if os.environ.get("JAVA_HOME"):
        cands.append(os.environ["JAVA_HOME"])
    j = shutil.which("java")
    if j:
        real = Path(j).resolve()
        cands.append(str(real.parent.parent))
    cands += [str(TOOLS / "jdk"), str(Path.home() / "Documents/gilla/toolchain/jdk/jdk-21.0.13.1+2")]
    for c in cands:
        if _java_works(c):
            return c
    if not auto:
        return None
    if platform.system() != "Linux":
        raise RuntimeError("Automatic JDK download is supported on Linux only; install Java 21 and set JAVA_HOME")
    url = ADOPTIUM_JDK.format(arch=_arch())
    jdk_dir = TOOLS / "jdk"
    if jdk_dir.exists():
        shutil.rmtree(jdk_dir, ignore_errors=True)
    tgz = TOOLS / "jdk.tar.gz"
    _download(url, tgz, "JDK 21 (Temurin)")
    print("[tools] extracting JDK ...")
    with tarfile.open(tgz, "r:gz") as t:
        members = t.getmembers()
        top = members[0].name.split("/")[0] if members else None
        t.extractall(TOOLS)
    tgz.unlink(missing_ok=True)
    if top and (TOOLS / top).exists():
        if jdk_dir.exists():
            shutil.rmtree(jdk_dir, ignore_errors=True)
        (TOOLS / top).rename(jdk_dir)
    if not _java_works(str(jdk_dir)):
        raise RuntimeError("JDK download/extract failed")
    return str(jdk_dir)


def java_env():
    env = os.environ.copy()
    jh = find_java_home()
    if jh:
        root = Path(jh)
        binp = root / "bin" if (root / "bin" / "java").exists() else root / "Contents" / "Home" / "bin"
        env["JAVA_HOME"] = str(root if (root / "bin" / "java").exists() else root / "Contents" / "Home")
        env["PATH"] = str(binp) + os.pathsep + env.get("PATH", "")
    return env


# ---------------------------------------------------------------------------
# Android build-tools
# ---------------------------------------------------------------------------
def _dir_has_build_tools(d):
    return d and all((Path(d) / n).exists() for n in ("aapt", "zipalign", "apksigner"))


def _search_build_tools(root):
    root = Path(root)
    if not root.exists():
        return None
    if _dir_has_build_tools(root):
        return str(root)
    for p in root.rglob("zipalign"):
        d = p.parent
        if _dir_has_build_tools(d):
            return str(d)
    return None


def find_build_tools(auto=True):
    cands = []
    for base in (os.environ.get("ANDROID_HOME"), os.environ.get("ANDROID_SDK_ROOT")):
        if base:
            bt = Path(base) / "build-tools"
            if bt.exists():
                for ver in sorted(bt.iterdir(), reverse=True):
                    cands.append(str(ver))
    for envn in ("WARRR_BUILD_TOOLS",):
        if os.environ.get(envn):
            cands.append(os.environ[envn])
    w = shutil.which("zipalign")
    if w:
        cands.append(str(Path(w).resolve().parent))
    # Optional pre-existing local SDK (if present); otherwise auto-downloaded.
    legacy_bt = Path.home() / "Documents/gilla/toolchain/android/sdk/build-tools"
    if legacy_bt.exists():
        for ver in sorted(legacy_bt.iterdir(), reverse=True):
            cands.append(str(ver))
    cands += [str(TOOLS / "build-tools"), str(TOOLS / "android" / "build-tools")]
    for c in cands:
        d = _search_build_tools(c)
        if d:
            return d
    if not auto:
        return None
    if platform.system() != "Linux":
        raise RuntimeError("Automatic Android build-tools download is supported on Linux only; set ANDROID_HOME")
    zp = TOOLS / "build-tools-34.zip"
    _download(BUILD_TOOLS_URL, zp, "Android build-tools 34")
    print("[tools] extracting build-tools ...")
    _unzip(zp, TOOLS / "build-tools-34")
    zp.unlink(missing_ok=True)
    d = _search_build_tools(TOOLS / "build-tools-34") or _search_build_tools(TOOLS / "build-tools")
    if not d:
        raise RuntimeError("Android build-tools extract failed")
    if (TOOLS / "build-tools").exists():
        shutil.rmtree(TOOLS / "build-tools", ignore_errors=True)
    # Normalise to .tools/build-tools for stable lookup
    src = Path(d)
    target = TOOLS / "build-tools"
    if src.resolve() != target.resolve():
        try:
            if target.exists():
                shutil.rmtree(target, ignore_errors=True)
            shutil.move(str(src), str(target))
            target = TOOLS / "build-tools"
        except Exception:
            target = src
    for n in ("aapt", "zipalign", "apksigner", "dexdump"):
        p = target / n
        if p.exists():
            _chmod_x(p)
    return str(target)


def find_sdk_tool(name, auto=True):
    d = find_build_tools(auto=auto)
    if d:
        p = Path(d) / name
        if p.exists():
            _chmod_x(p)
            return str(p)
    w = shutil.which(name)
    return w or name


# ---------------------------------------------------------------------------
# Android NDK
# ---------------------------------------------------------------------------
def _dir_has_ndk(base):
    if not base:
        return None
    base = Path(base)
    for pre in ("toolchains/llvm/prebuilt/linux-x86_64/bin", "toolchains/llvm/prebuilt/linux-aarch64/bin"):
        d = base / pre
        if (d / "aarch64-linux-android29-clang++").exists():
            return str(d)
    return None


def find_ndk_bin(auto=True):
    if os.environ.get("WARRR_NDK_BIN") and (Path(os.environ["WARRR_NDK_BIN"]) / "aarch64-linux-android29-clang++").exists():
        return os.environ["WARRR_NDK_BIN"]
    roots = [os.environ.get("ANDROID_NDK_HOME"), os.environ.get("ANDROID_NDK_ROOT"),
             os.environ.get("ANDROID_NDK"), str(Path.home() / "Documents/gilla/toolchain/android/ndk")]
    for base in (os.environ.get("ANDROID_HOME"), os.environ.get("ANDROID_SDK_ROOT")):
        if base and (Path(base) / "ndk").exists():
            for v in sorted((Path(base) / "ndk").iterdir(), reverse=True):
                roots.append(str(v))
    if TOOLS.exists():
        for p in TOOLS.glob("*ndk*"):
            roots.append(str(p))
    roots += [str(TOOLS / "ndk")]
    for r in roots:
        b = _dir_has_ndk(r)
        if b:
            return b
    if not auto:
        return None
    if platform.system() != "Linux":
        raise RuntimeError("Automatic NDK download is supported on Linux only; set ANDROID_NDK_HOME")
    zp = TOOLS / "ndk-r27c.zip"
    _download(NDK_URL, zp, "Android NDK r27c (~633 MB)")
    print("[tools] extracting NDK ...")
    _unzip(zp, TOOLS)
    zp.unlink(missing_ok=True)
    for p in TOOLS.glob("android-ndk-*"):
        if (TOOLS / "ndk").exists():
            shutil.rmtree(TOOLS / "ndk", ignore_errors=True)
        p.rename(TOOLS / "ndk")
    b = _dir_has_ndk(TOOLS / "ndk")
    if not b:
        raise RuntimeError("NDK extract failed")
    return b


# ---------------------------------------------------------------------------
# .NET runtime (Il2CppDumper)
# ---------------------------------------------------------------------------
def find_dotnet(auto=True):
    cands = [os.environ.get("DOTNET"), shutil.which("dotnet"),
             str(TOOLS / "dotnet" / "dotnet"),
             str(Path.home() / ".local/share/Steam/steamapps/common/sbox/bin/dotnet/dotnet"),
             str(Path.home() / ".dotnet" / "dotnet")]
    for c in cands:
        if c and os.path.exists(c):
            return c
    if not auto:
        return None
    if platform.system() != "Linux":
        raise RuntimeError("Automatic .NET install is supported on Linux only; install .NET 8 and set DOTNET")
    install = TOOLS / "dotnet-install.sh"
    _download(DOTNET_INSTALL, install, ".NET install script")
    os.chmod(install, 0o755)
    dest = TOOLS / "dotnet"
    print("[tools] installing .NET 8 runtime ...")
    p = subprocess.run(["bash", str(install), "--channel", "8.0", "--install-dir", str(dest)],
                       text=True, capture_output=True)
    if p.returncode != 0:
        raise RuntimeError(".NET install failed:\\n" + (p.stdout or "")[-1000:] + (p.stderr or "")[-1000:])
    exe = dest / "dotnet"
    if not exe.exists():
        raise RuntimeError(".NET install did not produce .tools/dotnet/dotnet")
    return str(exe)
