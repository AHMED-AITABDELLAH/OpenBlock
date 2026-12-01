#!/usr/bin/env python3
"""scripts/verify_seeded_libs.py — verify every cached forge library against
the SHA1 recorded in install_profile.json / version.json. Deletes mismatching
files so the installer re-downloads a known-good copy (the seed script does
not check hashes; a wrong-build jar poisons processor outputs downstream)."""
import hashlib, json, os, sys

WORK = "/tmp/ob-forge-smoke/tmp/forge-install/forge-work"
CACHE = "/tmp/ob-forge-smoke/cache/libraries"


def lib_rel(name):
    parts = name.split(":")
    g, a, v = parts[0], parts[1], parts[2]
    cls = parts[3] if len(parts) > 3 and ":" not in parts[3] else ""
    ext = "jar"
    if "@" in parts[-1]:
        ext = parts[-1].split("@")[1]
    fn = f"{a}-{v}"
    if cls:
        fn += f"-{cls}"
    fn += "." + ext
    rel = f"{g.replace('.', '/')}/{a}/{v}/{fn}"
    return rel


def sha1_of(p):
    h = hashlib.sha1()
    with open(p, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def main():
    libs = {}
    for fname in ("install_profile.json", "version.json"):
        d = json.load(open(os.path.join(WORK, fname)))
        for lib in d.get("libraries", []):
            libs.setdefault(lib["name"], lib)

    checked = mismatched = missing = 0
    for name, lib in sorted(libs.items()):
        art = (lib.get("downloads") or {}).get("artifact") or {}
        expected = art.get("sha1")
        rel = lib_rel(name)
        p = os.path.join(CACHE, rel)
        if not os.path.exists(p):
            missing += 1
            print(f"MISSING {name}")
            continue
        if not expected:
            continue
        checked += 1
        actual = sha1_of(p)
        if actual != expected:
            mismatched += 1
            print(f"MISMATCH {name}\n  expected {expected}\n  actual   {actual} -> deleting")
            os.remove(p)
    print(f"checked={checked} mismatched={mismatched} missing={missing}")
    sys.exit(1 if mismatched else 0)


if __name__ == "__main__":
    main()
