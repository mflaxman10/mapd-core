#!/usr/bin/env python3
"""Load observation parquet artifacts into heavydb. Self-sufficient:
DDL derives from parquet schema directly; .sql sidecars are ignored.
Runs ON maraathi — heavysql and artifact paths are local there.

Reload semantics are full-drop: COPY appends, so a re-run without the
drop would duplicate every row.
"""
import argparse, glob, json, os, subprocess, sys

HEAVYSQL = "/data/heavyai/heavyai-install-latest/bin/heavysql"

def run_sql(script):
    p = subprocess.run([HEAVYSQL, "-u", "admin", "-p", "HyperInteractive"],
                       input=script.encode(), capture_output=True, timeout=1800)
    err = p.stderr.decode() + p.stdout.decode()
    return [l for l in err.splitlines() if "exception" in l.lower() or "error" in l.lower()]

def sqltype(t):
    s = str(t)
    if s.startswith(("double", "float")): return "DOUBLE"
    if s.startswith("int"): return "BIGINT"
    if s.startswith("timestamp"): return "TIMESTAMP"
    return "TEXT"

def load_network(obsdir, network):
    table = f"{network}_obs"
    pqs = sorted(p for p in glob.glob(os.path.join(obsdir, f"{network}_*.parquet"))
                 if not os.path.basename(p).startswith("._"))
    if not pqs:
        print(f"no artifacts for {network}", file=sys.stderr)
        return
    import pyarrow.parquet as papq
    schema = papq.read_schema(pqs[0])
    cols = []
    for f in schema:
        t = sqltype(f.type)
        if f.name in ("metar", "qc_flag") and t == "TEXT":
            t = "TEXT ENCODING NONE"   # long/unbounded strings, never grouped
        cols.append(f'"{f.name}" {t}')
    ddl = f'CREATE TABLE IF NOT EXISTS "{table}" ({", ".join(cols)})'
    copies = [f'COPY "{table}" FROM \'{p}\' WITH (source_type=\'parquet_file\')' for p in pqs]
    print(f"{network}: {len(copies)} artifact COPYs")
    script = (f'DROP TABLE IF EXISTS "{table}";\n' + ddl + ";\n"
              + ";\n".join(copies) + ";\n")
    for f in run_sql(script)[:3]:
        print("load error:", f[:160], file=sys.stderr)

    meta_path = os.path.join(obsdir, f"{network}_stations.json")
    if not os.path.exists(meta_path):
        return
    metas = json.load(open(meta_path))
    if network == "metar":
        ddl2 = ('DROP TABLE IF EXISTS metar_stations;\n'
                'CREATE TABLE metar_stations (icao TEXT, name TEXT, '
                'lon DOUBLE, lat DOUBLE, elev DOUBLE, geom POINT);\n')
        rows = []
        for m in metas:
            if m.get("lon") is None:
                continue
            elev = m["elev"] if m.get("elev") is not None else "NULL"
            rows.append("SELECT '%s','%s',%f,%f,%s,ST_GeomFromText('POINT(%f %f)',4326)" % (
                m["icao"], m["icao"], m["lon"], m["lat"], elev, m["lon"], m["lat"]))
        script2 = ddl2 + "INSERT INTO metar_stations\n" + "\nUNION ALL\n".join(rows) + ";\n"
    else:
        ddl2 = ('DROP TABLE IF EXISTS usgs_stations;\n'
                'CREATE TABLE usgs_stations (site_no TEXT, name TEXT, '
                'lon DOUBLE, lat DOUBLE, geom POINT);\n')
        rows = []
        for m in metas:
            if m.get("lon") is None:
                continue
            name = str(m.get("name", "")).replace("'", "''")[:120]
            rows.append("SELECT '%s','%s',%f,%f,ST_GeomFromText('POINT(%f %f)',4326)" % (
                m["site_no"], name, m["lon"], m["lat"], m["lon"], m["lat"]))
        script2 = ddl2 + "INSERT INTO usgs_stations\n" + "\nUNION ALL\n".join(rows) + ";\n"
    if rows:
        for f in run_sql(script2)[:3]:
            print("stations error:", f[:160], file=sys.stderr)
        print(f"{network}: stations table loaded ({len(rows)})")

def main():
    p = argparse.ArgumentParser()
    p.add_argument("--obsdir", default="/data/heavyai/obs")
    p.add_argument("--network", default="both", choices=["metar", "usgs", "both"])
    a = p.parse_args()
    nets = ["metar", "usgs"] if a.network == "both" else [a.network]
    for n in nets:
        load_network(a.obsdir, n)

if __name__ == "__main__":
    main()
