#!/usr/bin/env python3
"""Availability matrix runner — probes malformed inputs against a
SACRIFICIAL heavydb instance, restarting after each crash. The restart
behavior is the measurement: a probe that kills the server is an
availability defect regardless of what a correct error would be.

Runs ON the target host. Usage:
  python3 availability_matrix.py probes_availability.sql outdir \\
      <heavysql> <port> <relaunch-cmd...>

Output: availability_results.csv — key, status, value, restarts_needed.
Status SERVER-DOWN means the probe (or its predecessor's aftershock)
killed or wedged the instance.
"""

import csv
import os
import subprocess
import sys
import time

def alive(heavysql, port):
    try:
        p = subprocess.run(
            [heavysql, "-s", "localhost", "--port", str(port),
             "-u", "admin", "-p", "HyperInteractive", "--quiet"],
            input="SELECT 1;\n", capture_output=True, text=True, timeout=15)
        return p.returncode == 0 and "1" in p.stdout
    except Exception:
        return False

def relaunch(cmd):
    subprocess.Popen(" ".join(cmd) + " < /dev/null > /tmp/av-relaunch.log 2>&1 &",
                     shell=True, executable="/bin/bash")
    for _ in range(24):  # up to ~2min for boot+extension scan
        time.sleep(5)
        # can't probe from inside the wait loop cheaply; caller re-checks
        return

def main():
    probes = [l.strip() for l in open(sys.argv[1])
              if l.strip() and l.strip().startswith("SELECT")]
    outdir, heavysql, port = sys.argv[2], sys.argv[3], int(sys.argv[4])
    relaunch_cmd = sys.argv[5:]
    os.makedirs(outdir, exist_ok=True)
    rows = []
    restarts = 0

    def ensure_up():
        nonlocal restarts
        if alive(heavysql, port):
            return True
        if not relaunch_cmd:
            return False
        subprocess.Popen(
            "(setsid nohup %s < /dev/null > /tmp/av-relaunch.log 2>&1 &)" % " ".join(relaunch_cmd),
            shell=True, executable="/bin/bash")
        deadline = time.time() + 180
        while time.time() < deadline:
            time.sleep(8)
            if alive(heavysql, port):
                restarts += 1
                return True
        return False

    for sql in probes:
        key = sql.split("'")[1]
        if not ensure_up():
            rows.append((key, "HOST-UNRECOVERABLE", "", restarts))
            break
        try:
            p = subprocess.run(
                [heavysql, "-s", "localhost", "--port", str(port),
                 "-u", "admin", "-p", "HyperInteractive", "--quiet"],
                input=sql + "\n", capture_output=True, text=True, timeout=45)
        except subprocess.TimeoutExpired:
            rows.append((key, "timeout", "", restarts))
            continue
        out, err = p.stdout or "", p.stderr or ""
        time.sleep(1)
        if not alive(heavysql, port):
            rows.append((key, "SERVER-DOWN", (err.strip().splitlines() or [""])[-1][:150], restarts))
            continue
        if p.returncode == 0 and out.strip():
            lines = [l for l in out.strip().splitlines() if l.strip()]
            val = lines[-1].split("|")[-1] if lines else ""
            rows.append((key, "ok", val.strip(), restarts))
        else:
            msg = next((l for l in (err.strip().splitlines() or out.strip().splitlines())
                        if "xception" in l or "rror" in l), "unknown")
            rows.append((key, "controlled-error", msg[:150], restarts))
    with open(os.path.join(outdir, "availability_results.csv"), "w", newline="") as f:
        w = csv.writer(f)
        w.writerow(["key", "status", "value", "restarts_before"])
        w.writerows(rows)
    summ = {}
    for r in rows:
        summ[r[1]] = summ.get(r[1], 0) + 1
    print("done:", ", ".join("%s %d" % (k, v) for k, v in sorted(summ.items())),
          "| restarts:", restarts)

if __name__ == "__main__":
    main()
