#!/usr/bin/env python3
"""Seal the oracle capture: manifest with reference identity + sha256 of
every stored file (cuGeo oracle_manifest pattern). Never hand-edit
answers; regenerate and reseal instead.

Usage: python3 seal.py <outdir>
"""

import hashlib
import json
import os
import sys

def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()

def main():
    outdir = sys.argv[1]
    manifest = {"reference": {}, "files": {}}
    for fn in ("server_version.txt", "postgis_version.txt"):
        p = os.path.join(outdir, fn)
        if os.path.exists(p):
            manifest["reference"][fn.replace("_version.txt", "")] = open(p).read().strip()
    for fn in sorted(os.listdir(outdir)):
        if fn in ("manifest.json",):
            continue
        p = os.path.join(outdir, fn)
        if os.path.isfile(p):
            manifest["files"][fn] = sha256(p)
    with open(os.path.join(outdir, "manifest.json"), "w") as f:
        json.dump(manifest, f, indent=2, sort_keys=True)
    print("sealed %d files" % len(manifest["files"]))

if __name__ == "__main__":
    main()
