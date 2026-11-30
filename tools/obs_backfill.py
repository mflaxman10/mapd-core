#!/usr/bin/env python3
"""Observation backfill harness — METAR (IEM) + USGS stream gauges.

Bulk-archive pull -> normalized parquet -> heavydb COPY. Checkpointed
per-station (high-water completion markers in <out>/.ckpt/) so a
restart never re-pulls. Idempotent: station files are written atomic-
then-COPY'd; reruns overwrite the same table rows only where the slice
is identical (COPY appends — dedupe happens at load time via DELETE
WHERE station overlap is NOT automatic: operators should DROP the table
before a full re-backfill. Incremental forward flow is obs_update.py).

Networks:
  metar — IEM asos.py per-station CSV, full period of record.
  usgs  — nwis IV service, sub-daily discharge/gage-height/water-temp,
          in chunks of ~90 days per request.

Contract discipline matches extract_climate.py: parquet artifacts +
SQL registration scripts, float64 throughout, UTC everywhere.
"""
import argparse, json, os, sys, time
from datetime import datetime, timedelta, timezone

import numpy as np
import pandas as pd
import requests
from tqdm import tqdm

UA = {"User-Agent": "firescore-obs-ingest/0.1 (contact: mike@firescore.ai)"}

# CA bounding-box-ish scope for USGS sub-daily (metaplan open question 1
# default: CA+adjacent states). METAR scope: CA majors for phase 1.
USGS_STATES = ["ca", "nv", "or"]
USGS_PARAMS = {"00060": "discharge_cfs", "00065": "gage_height_ft", "00010": "water_temp_c"}
METAR_STATIONS_CA = [
    "SFO", "OAK", "SJC", "SMF", "LAX", "SAN", "FAT", "BFL", "RDD", "ACV",
    "MRY", "SBA", "PSP", "SCK", "MCE", "CIC", "SNS", "STS", "UKI", "RDD",
]

def ckpt_path(out, network, station):
    return os.path.join(out, ".ckpt", network, station)

def ckpt_done(out, network, station):
    return os.path.exists(ckpt_path(out, network, station))

def ckpt_write(out, network, station, rows):
    p = ckpt_path(out, network, station)
    os.makedirs(os.path.dirname(p), exist_ok=True)
    open(p, "w").write(json.dumps({"rows": rows, "at": datetime.now(timezone.utc).isoformat()}))

# ---------------------------------------------------------------- METAR
METAR_COLS = {
    # IEM csv name -> (output col, cast)  — units native per metaplan
    "tmpf": "tmpf", "dwpf": "dwpf", "relh": "relh", "drct": "drct",
    "sknt": "sknt", "gust": "gust", "alti": "alti", "mslp": "mslp",
    "p01i": "p01i", "vsby": "vsby",
    "skyc1": "skyc1", "skyc2": "skyc2", "wxcodes": "wxcodes", "metar": "metar",
    "lon": "lon", "lat": "lat", "elevation": "elev",
}

def fetch_metar_station(station, year0=1995):
    """Full period of record for one station in decadal chunks."""
    frames = []
    now = datetime.now(timezone.utc)
    y0 = year0
    while y0 <= now.year:
        y1 = min(y0 + 9, now.year)
        endmonth, endday = (12, 31) if y1 < now.year else (now.month, now.day)
        url = (f"https://mesonet.agron.iastate.edu/cgi-bin/request/asos.py"
               f"?station={station}&data=all&year1={y0}&month1=1&day1=1"
               f"&year2={y1}&month2={endmonth}&day2={endday}&tz=Etc%2FUTC&format=comma"
               f"&latlon=yes&elev=yes&missing=null&trace=0.0001&direct=no&report_type=3")
        r = requests.get(url, headers=UA, timeout=180)
        r.raise_for_status()
        rows = [l for l in r.text.splitlines() if l and not l.startswith("#")]
        if len(rows) > 1:
            from io import StringIO
            df = pd.read_csv(StringIO("\n".join(rows)))
            frames.append(df)
        y0 = y1 + 1
    if not frames:
        return pd.DataFrame()
    df = pd.concat(frames, ignore_index=True)
    df = df.rename(columns={"valid": "ts", "station": "station"})
    df["ts"] = pd.to_datetime(df["ts"], utc=True)
    keep = {"station": df["station"], "ts": df["ts"]}
    for src, dst in METAR_COLS.items():
        if src in df.columns:
            keep[dst] = df[src]
    out = pd.DataFrame(keep)
    for c in ["tmpf","dwpf","relh","drct","sknt","gust","alti","mslp","p01i","vsby","lon","lat","elev"]:
        if c in out.columns:
            out[c] = pd.to_numeric(out[c], errors="coerce").astype("float64")
    return out.drop_duplicates(subset=["station", "ts"])

# ---------------------------------------------------------------- USGS
def fetch_usgs_site_meta(state):
    url = (f"https://nwis.waterservices.usgs.gov/nwis/iv/?format=json"
           f"&stateCd={state}&parameterCd=00060&siteStatus=active&period=P1D")
    d = requests.get(url, headers=UA, timeout=120).json()
    sites = {}
    for s in d["value"]["timeSeries"]:
        si = s["sourceInfo"]
        no = si["siteCode"][0]["value"]
        geo = si["geoLocation"]["geogLocation"]
        sites[no] = {"site_no": no, "name": si["siteName"],
                     "lon": float(geo["longitude"]), "lat": float(geo["latitude"])}
    return sites

def fetch_usgs_site(site_no, year0=1995):
    """Sub-daily IV history in 90-day chunks. Parameter codes in long format."""
    frames = []
    start = datetime(year0, 1, 1)
    end = datetime.now(timezone.utc).replace(tzinfo=None)
    pbar_desc = f"usgs {site_no}"
    while start < end:
        stop = min(start + timedelta(days=90), end)
        params = ",".join(USGS_PARAMS)
        url = (f"https://nwis.waterservices.usgs.gov/nwis/iv/?format=json"
               f"&sites={site_no}&startDT={start:%Y-%m-%d}&endDT={stop:%Y-%m-%d}"
               f"&parameterCd={params}")
        try:
            r = requests.get(url, headers=UA, timeout=120)
            if r.status_code == 200:
                d = r.json()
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
                        "qc_flag": ",".join(sorted({q for v in vals for q in v.get("qualifiers", [])})) or "",
                    })
                    f["site_no"] = site_no
                    frames.append(f)
        except Exception as e:
            print(f"warn {site_no} {start:%Y-%m-%d}: {e}", file=sys.stderr)
        start = stop + timedelta(days=1)
    if not frames:
        return pd.DataFrame()
    df = pd.concat(frames, ignore_index=True)
    df["value"] = df["value"].astype("float64")
    return df.drop_duplicates(subset=["site_no", "ts", "parameter"])

# ---------------------------------------------------------------- main
def sql_register(table, pq, df, out):
    def sqltype(dt):
        s = str(dt)
        if s.startswith("float"): return "DOUBLE"
        if s.startswith("int"): return "BIGINT"
        if s.startswith("datetime"): return "TIMESTAMP"
        return "TEXT"
    def coltype(c):
        t = sqltype(df[c].dtype)
        if c == "metar" and t == "TEXT":
            return "TEXT ENCODING NONE"  # long raw report, never grouped
        return t
    cols = ", ".join(f'"{c}" {coltype(c)}' for c in df.columns)
    txt = (f'CREATE TABLE IF NOT EXISTS "{table}" ({cols});\n'
           f'COPY "{table}" FROM \'{pq}\' WITH (source_type=\'parquet_file\');\n')
    path = os.path.join(out, f"{os.path.basename(pq)}.sql")
    open(path, "w").write(txt)
    return path

def main():
    p = argparse.ArgumentParser()
    p.add_argument("network", choices=["metar", "usgs"])
    p.add_argument("--stations", default=None, help="comma list; default = scoped set")
    p.add_argument("--out", required=True)
    p.add_argument("--year0", type=int, default=1995)
    p.add_argument("--limit", type=int, default=None, help="proof-slice cap")
    p.add_argument("--shard", default=None, help="N/M — worker N of M parallel shards (stations partitioned deterministically)")
    a = p.parse_args()
    os.makedirs(a.out, exist_ok=True)

    if a.network == "metar":
        stations = a.stations.split(",") if a.stations else METAR_STATIONS_CA
        stations = list(dict.fromkeys(stations))
        if a.limit: stations = stations[:a.limit]
        metas = []
        for st in tqdm(stations, desc="metar backfill", dynamic_ncols=True):
            if ckpt_done(a.out, "metar", st):
                continue
            try:
                df = fetch_metar_station(st, a.year0)
            except Exception as e:
                print(f"FAIL {st}: {e}", file=sys.stderr); continue
            if df.empty:
                print(f"empty {st}", file=sys.stderr); continue
            pq = os.path.join(a.out, f"metar_{st}.parquet")
            df.to_parquet(pq, index=False)
            sql_register("metar_obs", pq, df, a.out)
            ckpt_write(a.out, "metar", st, len(df))
            lon, lat = df["lon"].dropna().iloc[0], df["lat"].dropna().iloc[0]
            elev = df["elev"].dropna().iloc[0] if df["elev"].notna().any() else None
            metas.append({"icao": st, "lon": lon, "lat": lat, "elev": elev,
                          "rows": len(df), "t0": str(df.ts.min()), "t1": str(df.ts.max())})
        json.dump(metas, open(os.path.join(a.out, "metar_stations.json"), "w"), indent=1)
        print(f"OK metar {len(metas)} stations")
    else:
        metas = {}
        for state in USGS_STATES:
            metas.update(fetch_usgs_site_meta(state))
        stations = a.stations.split(",") if a.stations else sorted(metas)
        if a.shard:
            n, m = a.shard.split("/")
            stations = sorted(stations)[int(n) - 1::int(m)]
        if a.limit: stations = stations[:a.limit]
        smetas = []
        for st in tqdm(stations, desc="usgs backfill", dynamic_ncols=True):
            if ckpt_done(a.out, "usgs", st):
                continue
            df = fetch_usgs_site(st, a.year0)
            if df.empty:
                print(f"empty {st}", file=sys.stderr); continue
            pq = os.path.join(a.out, f"usgs_{st}.parquet")
            df.to_parquet(pq, index=False)
            sql_register("usgs_obs", pq, df, a.out)
            ckpt_write(a.out, "usgs", st, len(df))
            m = metas.get(st, {"site_no": st})
            m["rows"] = len(df)
            smetas.append(m)
        json.dump(smetas, open(os.path.join(a.out, "usgs_stations.json"), "w"), indent=1)
        print(f"OK usgs {len(smetas)} stations")

if __name__ == "__main__":
    main()
