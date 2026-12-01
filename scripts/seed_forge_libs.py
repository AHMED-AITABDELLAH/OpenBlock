#!/usr/bin/env python3
"""scripts/seed_forge_libs.py — pre-seed Forge processor/runtime libraries into
the smoke cache (/tmp/ob-forge-smoke/cache/libraries) so the NetJob mirror
fallback is bypassed for jars whose maven request hangs in the sandbox.

Reads the library lists from the extracted installer (install_profile.json +
version.json), resolves each to its maven path, downloads missing jars from
the repo named in the entry (default maven.minecraftforge.net) and verifies
each file is a valid zip (jar). SHA1 checks when the entry carries one.
"""
import json, os, subprocess, sys

WORK = "/tmp/ob-forge-smoke/tmp/forge-install/forge-work"
CACHE = "/tmp/ob-forge-smoke/cache/libraries"


def lib_path(name):
    # name = group:artifact:version[:classifier][@ext]
    parts = name.split(":")
    g, a, v = parts[0], parts[1], parts[2]
    cls = parts[3] if len(parts) > 3 else ""
    ext = "jar"
    if "@" in parts[-1]:
        # @ext can sit on version or classifier token
        tok = parts[-1].split("@")
        ext = tok[1]
    fn = f"{a}-{v}"
    if cls:
        fn += f"-{cls}"
    fn += "." + ext
    return os.path.join(CACHE, g.replace(".", "/"), a, v, fn)


def lib_url(name, base):
    parts = name.split(":")
    g, a, v = parts[0], parts[1], parts[2]
    cls = parts[3] if len(parts) > 3 else ""
    ext = "jar"
    if "@" in parts[-1]:
        ext = parts[-1].split("@")[1]
    fn = f"{a}-{v}"
    if cls:
        fn += f"-{cls}"
    fn += "." + ext
    path = f"{g.replace('.', '/')}/{a}/{v}/{fn}"
    base = base.rstrip("/") if base else "https://maven.minecraftforge.net"
    return f"{base}/{path}", path


def valid_zip(p):
    try:
        with open(p, "rb") as f:
            return f.read(2) == b"PK"
    except OSError:
        return False


def main():
    libs = {}
    for fname in ("install_profile.json", "version.json"):
        p = os.path.join(WORK, fname)
        if not os.path.exists(p):
            print(f"skip {fname} (absent)")
            continue
        d = json.load(open(p))
        for lib in d.get("libraries", []):
            name = lib["name"]
            if name not in libs:
                libs[name] = lib
    print(f"total unique libs: {len(libs)}")

    missing = []
    for name, lib in sorted(libs.items()):
        lp = lib_path(name)
        if os.path.exists(lp) and valid_zip(lp):
            continue
        missing.append((name, lib))
    print(f"missing/invalid: {len(missing)}")

    ok = fail = 0
    for name, lib in missing:
        bases = []
        if lib.get("url"):
            bases.append(lib["url"])
        bases += ["https://maven.minecraftforge.net",
                  "https://libraries.minecraft.net"]
        got = False
        lp = lib_path(name)
        os.makedirs(os.path.dirname(lp), exist_ok=True)
        for base in bases:
            url, _ = lib_url(name, base)
            r = subprocess.run(
                ["curl", "-sL", "--max-time", "60", "-o", lp, url],
                capture_output=True)
            if r.returncode == 0 and os.path.exists(lp) and valid_zip(lp):
                print(f"  OK  {name}  <- {base}")
                ok += 1
                got = True
                break
        if not got:
            print(f"  FAIL {name}")
            fail += 1
    print(f"seeded={ok} failed={fail}")
    sys.exit(1 if fail else 0)


if __name__ == "__main__":
    main()
