#!/usr/bin/env python3
"""Capture heavydb answers — runs ON the target host (scp probes.sql first).
One heavysql call per probe: per-probe errors are data, and a crash of
the server on one probe doesn't corrupt the results of others (the
crash itself is the availability finding).

Usage on host: python3 capture_heavydb.py probes.sql outdir <heavysql-path> <port>
Writes answers_heavydb.csv: key, status, value.
"""

import csv
import os
import subprocess
import sys

def run_sql(sql, heavysql, port):
    p = subprocess.run(
        [heavysql, "-s", "localhost", "--port", str(port),
         "-u", "admin", "-p", "HyperInteractive", "--quiet"],
        input=sql + "\n", capture_output=True, text=True, timeout=60)
    return p

def norm(v):
    v = v.strip()
    if v in ("t", "true"): return "TRUE"
    if v in ("f", "false"): return "FALSE"
    return v

def main():
    probes = [l.strip() for l in open(sys.argv[1]) if l.strip()]
    outdir, heavysql, port = sys.argv[2], sys.argv[3], int(sys.argv[4])
    os.makedirs(outdir, exist_ok=True)
    rows = []
    crashed = 0
    for sql in probes:
        key = sql.split("'")[1]
        try:
            p = run_sql(sql, heavysql, port)
        except subprocess.TimeoutExpired:
            rows.append((key, "timeout", ""))
            continue
        errtext = (p.stderr or "") + (p.stdout or "")
        if "Failed to open transport" in errtext or "Connection refused" in errtext:
            rows.append((key, "SERVER-DOWN", ""))
            crashed += 1
            continue
        if p.returncode == 0 and p.stdout.strip():
            lines = [l for l in p.stdout.strip().splitlines() if "|" in l or l.strip()]
            # heavysql quiet output: last non-empty line is the value row
            val = None
            for l in reversed(lines):
                if l.strip() and not l.startswith(("User ", "Err")):
                    val = l.split("|")[-1] if "|" in l else l.strip()
                    break
            if val is not None:
                rows.append((key, "ok", norm(val)))
            else:
                rows.append((key, "error", "no output"))
        else:
            err = errtext.strip().splitlines()
            msg = next((l for l in err if "xception" in l or "rror" in l), err[-1] if err else "unknown")
            rows.append((key, "error", msg[:200]))
    with open(os.path.join(outdir, "answers_heavydb.csv"), "w", newline="") as f:
        w = csv.writer(f)
        w.writerow(["key", "status", "value"])
        w.writerows(rows)
    ok = sum(1 for r in rows if r[1] == "ok")
    print("%d/%d probes ok, %d server-down -> %s" % (ok, len(rows), crashed, outdir))

if __name__ == "__main__":
    main()
