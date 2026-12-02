#!/usr/bin/env python3
"""Capture oracle answers from PostGIS. Runs each probe in its own psql
call (errors are per-probe data, never abort the batch). Writes
answers_postgres.csv: key, status, value — plus server_version.txt and
postgis_version.txt for the manifest. Never edit output by hand.

Usage: python3 capture_postgres.py probes.sql outdir [connstr]
"""

import csv
import subprocess
import sys
import os

CONN = "host=localhost port=5439 user=postgres password=oracle dbname=postgres"

def run_psql(sql, conn):
    env = dict(os.environ, PGCONNECT_TIMEOUT="10")
    p = subprocess.run(["psql", conn, "-A", "-t", "-F", "|", "-c", sql],
                       capture_output=True, text=True, env=env)
    return p

def norm(v):
    v = v.strip()
    if v in ("t", "true"): return "TRUE"
    if v in ("f", "false"): return "FALSE"
    return v

def main():
    probes = [l.strip() for l in open(sys.argv[1]) if l.strip()]
    outdir = sys.argv[2]
    conn = sys.argv[3] if len(sys.argv) > 3 else CONN
    os.makedirs(outdir, exist_ok=True)
    rows = []
    for sql in probes:
        p = run_psql(sql, conn)
        key = sql.split("'")[1]
        if p.returncode == 0 and p.stdout.strip():
            line = p.stdout.strip().splitlines()[0]
            parts = line.split("|", 1)
            val = norm(parts[1]) if len(parts) == 2 else norm(parts[0])
            rows.append((key, "ok", val))
        else:
            err = (p.stderr or p.stdout).strip().splitlines()
            rows.append((key, "error", err[0][:200] if err else "unknown"))
    with open(os.path.join(outdir, "answers_postgres.csv"), "w", newline="") as f:
        w = csv.writer(f)
        w.writerow(["key", "status", "value"])
        w.writerows(rows)
    for q, fn in (("SELECT version();", "server_version.txt"),
                  ("SELECT PostGIS_Version();", "postgis_version.txt")):
        p = run_psql(q, conn)
        open(os.path.join(outdir, fn), "w").write(p.stdout.strip() + "\n")
    ok = sum(1 for r in rows if r[1] == "ok")
    print("%d/%d probes ok -> %s" % (ok, len(rows), outdir))

if __name__ == "__main__":
    main()
