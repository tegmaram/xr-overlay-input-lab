#!/usr/bin/env python3
"""Build a statically patched, re-signed THE WARRR APK.

Patch addresses are resolved by method name from the IL2CPP dump (dump.cs) via
patch_targets.json, so game updates only need a new dump (warrr.py update does
this automatically). Falls back to the verified 1.26 offsets if no dump exists.

No root is required: libil2cpp.so is patched on the PC, libwarrr_layer.so and
the implicit OpenXR layer manifest are added, then the APK is zipaligned and
signed with APK Signature Scheme v3.
"""
import json, os, re, shutil, struct, subprocess, sys, tempfile, zipfile

ROOT = os.path.dirname(os.path.abspath(__file__))
WORKSPACE = os.path.dirname(ROOT)
DEFAULT_SRC = os.path.join(WORKSPACE, "THE WARRR 1.26.apk")
DEFAULT_OUT = os.path.join(ROOT, "THE_WARRR_1.26_stealth.apk")
LIB_ENTRY = "lib/arm64-v8a/libil2cpp.so"

# Legacy 1.26 table, used only if no resolved/targets data is available.
LEGACY_126 = [
    ("FairPlay::get_Failed", 0x1989630, 0),
    ("FairPlay::get_Elsewhere", 0x1989754, 0),
    ("FairPlay::get_Checked", 0x1989878, 1),
    ("FairPlay::Update", 0x1989bc0, "void"),
    ("FairPlay::OnApplicationPause", 0x19905c8, "void"),
    ("GameCheck::get_Done", 0x1993118, 1),
    ("GameCheck::get_Over", 0x1993178, 1),
    ("GameCheck::get_Bad", 0x1993230, 0),
    ("GameCheck::get_Unsure", 0x19932e4, 0),
    ("GameCheck::Begin", 0x1993808, "void"),
    ("<CheckGame>d__97::MoveNext", 0x193e710, "false_w0"),
    ("SessionRules::get_Unlocked", 0x19cb418, 1),
    ("SessionRules::get_Allowed", 0x19cb50c, 1),
    ("SessionRules::IsMod", 0x19d209c, 1),
    ("SessionRules::IsDev", 0x19d32c4, 1),
    ("SessionRules::IsTrial", 0x19d333c, 1),
    ("SessionRules::Barred", 0x19d37a0, 0),
    ("SessionRules::Blocked", 0x19d569c, 0),
    ("SessionRules::TryUnlock", 0x19d55cc, 1),
    ("Reports::Submit", 0x19bd3e0, "void"),
    ("Postbox::Post", 0x19b2408, "void"),
]


def env_with_java():
    e = os.environ.copy()
    jh = e.get("JAVA_HOME") or "/home/erik/Documents/gilla/toolchain/jdk/jdk-21.0.13.1+2"
    if os.path.isdir(jh):
        e["JAVA_HOME"] = jh
        e["PATH"] = os.path.join(jh, "bin") + os.pathsep + e.get("PATH", "")
    return e


def find_sdk_tool(name, env=None):
    """Locate aapt/zipalign/apksigner inside ANDROID_HOME / common toolchains."""
    cands = []
    for base in [(env or os.environ).get("ANDROID_HOME"), (env or os.environ).get("ANDROID_SDK_ROOT"),
                 "/home/erik/Documents/gilla/toolchain/android/sdk"]:
        if base:
            cands.append(os.path.join(base, "build-tools", "34.0.0", name))
            cands.append(os.path.join(base, "build-tools", "35.0.0", name))
            bt = os.path.join(base, "build-tools")
            if os.path.isdir(bt):
                for ver in sorted(os.listdir(bt), reverse=True):
                    cands.append(os.path.join(bt, ver, name))
    which = shutil.which(name)
    if which:
        return which
    for c in cands:
        if os.path.exists(c):
            return c
    return name


def parse_dump_rvas(dump_path):
    """Map (class, method, argc) -> RVA from Il2CppDumper dump.cs."""
    lines = open(dump_path, encoding="utf-8", errors="replace").read().splitlines()
    out = {}
    cur = ""
    for i, l in enumerate(lines):
        m = re.match(r"^(?:public|internal|private|protected)?\s*(?:static\s+|sealed\s+|abstract\s+|partial\s+)*(?:class|struct|enum)\s+([A-Za-z0-9_.<>`]+)", l)
        if m:
            cur = m.group(1)
        if "// RVA:" in l and i + 1 < len(lines):
            r = re.search(r"RVA: (0x[0-9A-Fa-f]+)", l)
            sig = lines[i + 1].strip()
            mm = re.search(r"([A-Za-z0-9_.<>`]+)\s*\((.*)\)", sig)
            if not (r and mm):
                continue
            name = mm.group(1)
            params = mm.group(2).strip()
            argc = 0 if not params else len([p for p in params.split(",") if p.strip()])
            out[(cur, name, argc)] = int(r.group(1), 16)
    return out


def resolve_targets(dump_path):
    """Return list (key, va, kind, class, method) from patch_targets.json + dump."""
    targets_path = os.path.join(ROOT, "patch_targets.json")
    if not (os.path.exists(targets_path) and os.path.exists(dump_path)):
        return None
    spec = json.load(open(targets_path))
    rvas = parse_dump_rvas(dump_path)
    resolved, missing = [], []
    for t in spec["targets"]:
        rva = rvas.get((t["class"], t["method"], int(t.get("argc", 0))))
        if rva is None:
            missing.append(t)
        else:
            resolved.append({"key": t["key"], "class": t["class"], "method": t["method"],
                             "argc": int(t.get("argc", 0)), "kind": t["kind"], "va": rva})
    if missing:
        raise RuntimeError("Patch targets not found in dump: " +
                           ", ".join(f"{m['class']}::{m['method']}" for m in missing))
    return resolved


def load_elf_load_segments(data):
    """Parse ELF64 PT_LOAD segments -> [(file_off, vaddr, filesz)]."""
    if data[:4] != b"\x7fELF" or data[4] != 2 or data[5] != 1:
        raise RuntimeError("libil2cpp.so is not ELF64 little-endian")
    e_phoff = struct.unpack_from("<Q", data, 0x20)[0]
    e_phentsize = struct.unpack_from("<H", data, 0x36)[0]
    e_phnum = struct.unpack_from("<H", data, 0x38)[0]
    segs = []
    for i in range(e_phnum):
        off = e_phoff + i * e_phentsize
        p_type, p_flags = struct.unpack_from("<II", data, off)
        if p_type != 1:  # PT_LOAD
            continue
        p_offset = struct.unpack_from("<Q", data, off + 0x08)[0]
        p_vaddr = struct.unpack_from("<Q", data, off + 0x10)[0]
        p_filesz = struct.unpack_from("<Q", data, off + 0x20)[0]
        if p_filesz:
            segs.append((p_offset, p_vaddr, p_filesz))
    if not segs:
        raise RuntimeError("No PT_LOAD segments in libil2cpp.so")
    return segs


def va2off(v, segs):
    for fo, va, sz in segs:
        if va <= v < va + sz:
            return fo + (v - va)
    raise ValueError(f"VA {v:#x} outside mapped segments")


def encode(kind):
    if kind == "void":
        return struct.pack("<I", 0xD65F03C0)              # ret
    if kind == "false_w0":
        return struct.pack("<II", 0x52800000, 0xD65F03C0)  # mov w0,#0; ret
    if kind in (0, 1, "0", "1"):
        k = int(kind)
        mov = 0x52800000 | (k & 1) << 5                    # mov w0,#0/1
        return struct.pack("<II", mov, 0xD65F03C0)
    raise ValueError(kind)


def build():
    src_apk = os.environ.get("WARRR_SRC_APK", DEFAULT_SRC)
    out_apk = os.environ.get("WARRR_OUT_APK", DEFAULT_OUT)
    if not os.path.exists(src_apk):
        raise RuntimeError(f"Original APK not found: {src_apk} (run warrr.py update to download it)")

    dump_path = os.path.join(ROOT, "meta", "dump", "dump.cs")
    resolved = None
    try:
        resolved = resolve_targets(dump_path)
    except Exception as e:
        print(f"[warn] auto-resolve failed ({e}); using resolved_patches.json if present")
    resolved_json = os.path.join(ROOT, "resolved_patches.json")
    if resolved is None and os.path.exists(resolved_json):
        resolved = json.load(open(resolved_json)).get("patches")
    if resolved:
        patches = [(p["key"], int(p["va"]), p["kind"]) for p in resolved]
        print(f"[patch] resolved {len(patches)} targets by name from dump.cs")
    else:
        patches = [(n, va, k) for n, va, k in LEGACY_126]
        print(f"[patch] using legacy 1.26 RVA table ({len(patches)} targets)")

    tmp = tempfile.mkdtemp(prefix="warrr_patch_")
    try:
        with zipfile.ZipFile(src_apk) as z:
            data = bytearray(z.read(LIB_ENTRY))
        segs = load_elf_load_segments(bytes(data[:0x4000]))
        diff = data[:]
        manifest = []
        for name, va, kind in patches:
            off = va2off(va, segs)
            old = bytes(diff[off:off + 8])
            new = encode(kind)
            diff[off:off + len(new)] = new
            manifest.append({"symbol": name, "va": hex(va), "file_off": hex(off),
                             "old": old.hex(), "new": new.hex()})
        for m in manifest:
            off = int(m["file_off"], 16)
            assert bytes(diff[off:off + len(bytes.fromhex(m["new"]))]).hex() == m["new"], m
        patched_lib = os.path.join(tmp, "libil2cpp.so")
        open(patched_lib, "wb").write(diff)

        if os.path.exists(out_apk):
            os.unlink(out_apk)
        shutil.copy2(src_apk, out_apk)
        rel = os.path.join("lib", "arm64-v8a")
        os.makedirs(os.path.join(tmp, rel), exist_ok=True)
        shutil.copy2(patched_lib, os.path.join(tmp, rel, "libil2cpp.so"))
        zip_entries = [os.path.join(rel, "libil2cpp.so")]
        layer_so = os.path.join(ROOT, "layer", "build", "libwarrr_layer.so")
        layer_json = os.path.join(ROOT, "layer", "layer.json")
        if os.path.exists(layer_so) and os.path.exists(layer_json):
            shutil.copy2(layer_so, os.path.join(tmp, rel, "libwarrr_layer.so"))
            zip_entries.append(os.path.join(rel, "libwarrr_layer.so"))
            adir = os.path.join(tmp, "assets", "openxr", "1", "api_layers", "implicit.d")
            os.makedirs(adir, exist_ok=True)
            shutil.copy2(layer_json, os.path.join(adir, "warrr_layer.json"))
            zip_entries.append(os.path.join("assets", "openxr", "1", "api_layers", "implicit.d", "warrr_layer.json"))
            print("Including OpenXR layer: libwarrr_layer.so + implicit layer manifest")
        subprocess.run(["zip", "-q", "-9", out_apk] + zip_entries, cwd=tmp, check=True)

        aligned = os.path.join(tmp, "aligned.apk")
        env = env_with_java()
        subprocess.run([find_sdk_tool("zipalign", env), "-f", "-p", "4", out_apk, aligned], check=True, env=env)
        shutil.move(aligned, out_apk)
        ks = os.environ.get("WARRR_KEYSTORE", os.path.join(ROOT, "mod.keystore"))
        if not os.path.exists(ks):
            subprocess.run([find_sdk_tool("keytool", env), "-genkeypair", "-keystore", ks, "-alias", "mod",
                            "-keyalg", "RSA", "-keysize", "2048", "-validity", "10000",
                            "-storepass", "modpass", "-keypass", "modpass", "-dname", "CN=WarrrMod"],
                           check=True, env=env)
        subprocess.run([find_sdk_tool("apksigner", env), "sign", "--ks", ks,
                        "--ks-key-alias", "mod", "--ks-pass", "pass:modpass",
                        "--key-pass", "pass:modpass", out_apk], check=True, env=env)
        subprocess.run([find_sdk_tool("apksigner", env), "verify", out_apk], check=True, env=env)
        open(os.path.join(ROOT, "patch_manifest.json"), "w").write(json.dumps(manifest, indent=2))
        open(resolved_json, "w").write(json.dumps({"count": len(resolved) if resolved else len(patches),
                                                   "patches": resolved or [{"key": n, "va": hex(va), "kind": k} for n, va, k in patches]}, indent=2))
        print(f"Built {out_apk}")
        print(f"Patched {len(manifest)} methods")
        for m in manifest:
            print(f"  {m['symbol']:32s} {m['va']} -> {m['new']}")
        return {"out": out_apk, "src": src_apk, "patches": len(manifest), "manifest": manifest}
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


def main():
    build()


if __name__ == "__main__":
    main()
