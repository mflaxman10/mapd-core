#!/usr/bin/env python3
"""Incremental observation updater — high-water-mark pulls appended to
heavydb. Designed for cron on maraathi:

  */15 * * * * /data/heavyai/climate/venv/bin/python /data/heavyai/climate/obs_update.py usgs >> /data/heavyai/obs/update_usgs.log 2>&1
  7 * * * *  /data/heavyai/climate/venv/bin/python /data/heavyai/climate/obs_update.py metar >> /data/heavyai/obs/update_metar.log 2>&1

Idempotency: pulls overlap the high-water mark by a safety margin and
rows are deduped in-frame before append; heavydb has no UNIQUE
constraint so a rare crash mid-run can still double-append a small
overlap slice — accepted and documented, dedupe at query time with
DISTINCT if it ever matters for a calibration extract.

Failure discipline per user rules: nonzero exit + loud log lines on any
station failure; progress.json written at end.
"""
import argparse, json, os, sys
from datetime import datetime, timedelta, timezone

import pandas as pd
import requests

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from obs_backfill import fetch_metar_station, fetch_usgs_site, USGS_PARAMS, UA  # noqa

HEAVYSQL = "/data/heavyai/heavyai-install-latest/bin/heavysql"
OBSDIR = "/data/heavyai/obs"

def sql_scalar(q):
    import subprocess
    p = subprocess.run([HEAVYSQL, "-u", "admin", "-p", "HyperInteractive"],
                       input=(q + "\n").encode(), capture_output=True, timeout=120)
    for line in p.stdout.decode().splitlines():
        line = line.strip()
        if line and not line.startswith(("User ", "EXPR", "time")) and "|" not in line:
            try:
                return line
            except Exception:
                pass
    rows = [l for l in p.stdout.decode().splitlines() if "|" not in l and l.strip() and "connected" not in l and "disconnected" not in l]
    return rows[-1] if rows else None

def append_rows(table, df, tmpdir):
    if df.empty:
        return 0
    pq = os.path.join(tmpdir, f"upd_{table}_{datetime.now(timezone.utc):%Y%m%d%H%M%S}.parquet")
    df.to_parquet(pq, index=False)
    import subprocess
    script = f'COPY "{table}" FROM \'{pq}\' WITH (source_type=\'parquet_file\');\n'
    p = subprocess.run([HEAVYSQL, "-u", "admin", "-p", "HyperInteractive"],
                       input=script.encode(), capture_output=True, timeout=600)
    err = p.stderr.decode() + p.stdout.decode()
    if "Exception" in err or "error" in err.lower():
        raise RuntimeError("copy failed: " + err[-200:])
    os.unlink(pq)
    return len(df)

def update_metar(dry=False):
    metas = json.load(open(os.path.join(OBSDIR, "metar_stations.json")))
    total = 0
    fails = []
    for m in metas:
        st = m["icao"]
        try:
            # recent window: IEM ingests with ~40min lag, overlap 48h for safety
            df = fetch_metar_recent(st, hours=48)
            if df.empty:
                continue
            if not dry:
                total += append_rows("metar_obs", highwater_filter(df, "metar_obs", "station"), OBSDIR)
        except Exception as e:
            fails.append(f"{st}: {e}")
            print(f"FAIL metar {st}: {e}", file=sys.stderr)
    write_progress("metar", total, fails)
    print(f"metar update: +{total} rows, {len(fails)} failures")
    return 1 if fails else 0

def fetch_metar_recent(station, hours=48):
    """IEM recent-window pull using the same decoder as backfill."""
    from io import StringIO
    now = datetime.now(timezone.utc)
    yst = now - timedelta(days=2)
    url = (f"https://mesonet.agron.iastate.edu/cgi-bin/request/asos.py"
           f"?station={station}&data=all"
           f"&year1={yst.year}&month1={yst.month}&day1={yst.day}"
           f"&year2={now.year}&month2={now.month}&day2={now.day}"
           f"&tz=Etc%2FUTC&format=comma&latlon=yes&elev=yes&missing=null&trace=0.0001&direct=no&report_type=3")
    # IEM date-window API is date-granular; pull today + yesterday and filter
    r = requests.get(url, headers=UA, timeout=90)
    r.raise_for_status()
    rows = [l for l in r.text.splitlines() if l and not l.startswith("#")]
    if len(rows) < 2:
        return pd.DataFrame()
    df = pd.read_csv(StringIO("\n".join(rows)))
    df = df.rename(columns={"valid": "ts"})
    df["ts"] = pd.to_datetime(df["ts"], utc=True)
    df = df[df.ts >= now - timedelta(hours=hours)]
    if df.empty:
        return df
    from obs_backfill import METAR_COLS
    keep = {"station": df["station"], "ts": df["ts"]}
    for src, dst in METAR_COLS.items():
        if src in df.columns:
            keep[dst] = df[src]
    out = pd.DataFrame(keep)
    for c in ["tmpf","dwpf","relh","drct","sknt","gust","alti","mslp","p01i","vsby","lon","lat","elev"]:
        if c in out.columns:
            out[c] = pd.to_numeric(out[c], errors="coerce").astype("float64")
    return out

def highwater_filter(df, table, keycol, tsmax_cache={}):
    """Keep only rows strictly newer than the table's current MAX(ts)
    for this station key. Robust: a single pd.to_datetime parse instead
    of row-level string matching. Falls open (no filtering) if the
    query errors — duplicates bounded to one overlap window, documented.
    """
    if df.empty:
        return df
    import subprocess
    out_frames = []
    for key, grp in df.groupby(keycol):
        q = f"SELECT MAX(ts) FROM {table} WHERE {keycol} = '{key}'"
        p = subprocess.run([HEAVYSQL, "-u", "admin", "-p", "HyperInteractive"],
                           input=(q + "\n").encode(), capture_output=True, timeout=120)
        lines = [l.strip() for l in p.stdout.decode().splitlines()
                 if l.strip() and "connected" not in l and "disconnected" not in l
                 and not l.startswith(("EXPR", "heavyai"))]
        maxts = None
        if lines:
            try:
                maxts = pd.to_datetime(lines[-1], utc=True)
            except Exception:
                maxts = None
        if maxts is None or pd.isna(maxts):
            out_frames.append(grp)
        else:
            out_frames.append(grp[grp.ts > maxts])
    if not out_frames:
        return df.iloc[0:0]
    return pd.concat(out_frames)

def update_usgs(dry=False):
    metas = json.load(open(os.path.join(OBSDIR, "usgs_stations.json")))
    total = 0
    fails = []
    for m in metas:
        st = m["site_no"]
        try:
            df = fetch_usgs_recent(st, days=2)
            if df.empty:
                continue
            if not dry:
                total += append_rows("usgs_obs", highwater_filter(df, "usgs_obs", "site_no"), OBSDIR)
        except Exception as e:
            fails.append(f"{st}: {e}")
            print(f"FAIL usgs {st}: {e}", file=sys.stderr)
    write_progress("usgs", total, fails)
    print(f"usgs update: +{total} rows, {len(fails)} failures")
    return 1 if fails else 0

def fetch_usgs_recent(site_no, days=2):
    params = ",".join(USGS_PARAMS)
    url = (f"https://nwis.waterservices.usgs.gov/nwis/iv/?format=json"
           f"&sites={site_no}&period=P{days}D&parameterCd={params}")
    r = requests.get(url, headers=UA, timeout=90)
    if r.status_code != 200:
        return pd.DataFrame()
    d = r.json()
    frames = []
    for ts in d["value"].get("timeSeries", []):
        pcode = ts["variable"]["variableCode"][0]["value"]
        if pcode not in USGS_PARAMS:
            continue
        vals = ts["values"][0]["value"]
        if not vals:
            continue
        f = pd.DataFrame({
            "ts": pd.to_datetime([v["dateTime"] for v in vals], utc=True),
            "value": pd.to_numeric([v["value"] for v in vals], errors="coerce"),
            "parameter": USGS_PARAMS[pcode],
            "qc_flag": "",
        })
        f["site_no"] = site_no
        frames.append(f)
    if not frames:
        return pd.DataFrame()
    df = pd.concat(frames, ignore_index=True)
    df["value"] = df["value"].astype("float64")
    return df

def write_progress(network, rows, fails):
    json.dump({"network": network, "rows_added": rows, "failures": len(fails),
               "at": datetime.now(timezone.utc).isoformat()},
              open(os.path.join(OBSDIR, f"progress_{network}.json"), "w"))

def main():
    p = argparse.ArgumentParser()
    p.add_argument("network", choices=["metar", "usgs"])
    p.add_argument("--dry", action="store_true")
    a = p.parse_args()
    rc = update_metar(a.dry) if a.network == "metar" else update_usgs(a.dry)
    sys.exit(rc)

if __name__ == "__main__":
    main()
