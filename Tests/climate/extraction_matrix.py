#!/usr/bin/env python3
"""Extraction pipeline end-to-end matrix — maraathi production validation.

Fires extraction jobs through the real webserver endpoint, validates heavydb
truth per case, prints a pass/fail matrix. Covers modes (mean/timeseries/
climatology), multi-var, forecast cubes, and error paths that must fail
cleanly. Run on maraathi:  python3 extraction_matrix.py

Validated 9/9 green 2026-11-30. Harness gotchas learned the hard way:
  - heavydb single-column output has NO pipe separators — parse bare lines
  - heavysql splits input on newlines, not semicolons — one statement per line
"""
import json, subprocess, sys, time, urllib.request, urllib.error, http.cookiejar

BASE = "http://localhost:6273"
HEAVYSQL = "/data/heavyai/install-render-20261128-geocat/bin/heavysql"
LA = [-118.7, 33.7, -117.6, 34.3]
LA_SMALL = [-118.5, 33.9, -118.0, 34.3]
BRANDENBURG = [13.0, 52.0, 14.5, 53.0]

cj = http.cookiejar.MozillaCookieJar()
opener = urllib.request.build_opener(urllib.request.HTTPCookieProcessor(cj))

def post(path, body):
    req = urllib.request.Request(BASE + path, data=json.dumps(body).encode(),
                                 headers={"Content-Type": "application/json"}, method="POST")
    try:
        with opener.open(req, timeout=30) as r:
            return json.loads(r.read())
    except urllib.error.HTTPError as e:
        return {"http_error": e.code, "body": e.read()[:300].decode(errors="replace")}

def get(path):
    with opener.open(BASE + path, timeout=30) as r:
        return json.loads(r.read())

def sqlraw(q):
    p = subprocess.run([HEAVYSQL, "-p", "HyperInteractive", "-u", "admin"],
                       input=q, capture_output=True, text=True, timeout=120)
    return p.stdout + p.stderr

def sqlpiped(q):
    return [l for l in sqlraw(q).splitlines() if "|" in l]

def cols(table):
    out = sqlraw(f"SELECT column_name FROM information_schema.columns WHERE table_name = '{table}';")
    return [l.strip() for l in out.splitlines()
            if l.strip() and not l.startswith("User admin") and l.strip() != "column_name"]

def drop(table):
    sqlraw(f"DROP TABLE IF EXISTS {table};")

def stats(table, col):
    rows = sqlpiped(f"SELECT count(*) c, avg({col}) m, min({col}) lo, max({col}) hi FROM {table};")
    if len(rows) < 2: return None
    vals = rows[1].split("|")
    return {"c": int(vals[0]), "m": float(vals[1]), "lo": float(vals[2]), "hi": float(vals[3])}

def run_case(name, spec, expect_fail=False, validate=None, timeout_s=420):
    table = spec["table"]
    drop(table)
    r = post("/stac/items/extract", spec)
    jid = r.get("job_id")
    if not jid:
        ok = expect_fail
        print(f"[{'PASS' if ok else 'FAIL'}] {name}: no job_id (rejected upfront): {str(r)[:140]}")
        return ok
    deadline = time.time() + timeout_s
    state, detail = "?", ""
    while time.time() < deadline:
        try:
            j = get(f"/stac/items/extract/{jid}")
            state, detail = j.get("state", "?"), str(j.get("detail", ""))
        except Exception as e:
            state, detail = "poll-error", str(e)
        if state in ("done", "failed"):
            break
        time.sleep(8)
    if expect_fail:
        ok = state == "failed"
        print(f"[{'PASS' if ok else 'FAIL'}] {name}: state={state} detail={detail[:110]}")
        drop(table)
        return ok
    if state != "done":
        print(f"[FAIL] {name}: state={state} detail={detail[:130]}")
        drop(table)
        return False
    try:
        problems = validate(table) if validate else []
    except Exception as e:
        problems = [f"validation exception: {e}"]
    print(f"[{'FAIL' if problems else 'PASS'}] {name}" + (": " + "; ".join(problems) if problems else ""))
    drop(table)
    return not problems

def v_era5(t):
    s = stats(t, "t2m")
    if not s or s["c"] == 0: return ["no rows"]
    if s["c"] % 12 != 0: return [f"row count {s['c']} not multiple of 12"]
    if not (0 < s["m"] < 30): return [f"mean {s['m']} implausible for LA annual"]
    if "tp" not in cols(t): return ["tp column missing"]
    sp = stats(t, "tp")
    if sp is None or sp["lo"] < 0: return [f"tp stats wrong: {sp}"]
    mon = sqlpiped(f"SELECT month_num mo, avg(t2m) m FROM {t} GROUP BY month_num ORDER BY month_num;")
    if len(mon) >= 13:
        jan = float(mon[1].split("|")[1]); aug = float(mon[8].split("|")[1])
        if not jan < aug: return [f"jan {jan} !< aug {aug} — seasonal cycle wrong"]
    return []

def v_temp_plausible(lo, hi):
    def v(t):
        s = stats(t, "temperature_2m")
        if not s or s["c"] == 0: return ["no rows"]
        if not (lo < s["m"] < hi): return [f"mean {s['m']} outside {lo}..{hi}"]
        return []
    return v

def v_gfs_ts(t):
    if "time" not in cols(t): return [f"no time column: {cols(t)}"]
    rows = sqlpiped(f'SELECT count(*) c, count(distinct "time") nt FROM {t};')
    if len(rows) < 2: return ["count query failed"]
    nvals, nt = rows[1].split("|")[:2]
    if int(nvals) == 0: return ["no rows"]
    if int(nt) < 10: return [f"only {nt} distinct times — expected hourly-ish over 2 days"]
    s = stats(t, "temperature_2m")
    if not s or not (0 < s["m"] < 35): return [f"mean implausible {s}"]
    return []

def v_gfs_mv(t):
    c = cols(t)
    missing = [v for v in ("temperature_2m", "precipitation_surface") if v not in c]
    if missing: return [f"missing {missing}"]
    s = stats(t, "temperature_2m")
    if not s or not (5 < s["m"] < 35): return [f"mean implausible: {s}"]
    sp = stats(t, "precipitation_surface")
    if sp is None or sp["lo"] < 0: return [f"precip stats wrong: {sp}"]
    return []

def v_imerg(t):
    s = stats(t, "precipitation_surface")
    if not s or s["c"] == 0: return ["no rows"]
    if s["lo"] < 0: return [f"negative precip rate {s['lo']}"]
    return []

CASES = [
    ("era5 climatology multivar",
     {"dataset": "era5", "mode": "climatology", "bbox": LA_SMALL, "vars": "t2m,tp",
      "years": "1991-2020", "table": "xm_era5_clim"}, False, v_era5, 420),
    ("hrrr mean",
     {"dataset": "hrrr-analysis", "mode": "mean", "bbox": LA, "vars": "temperature_2m",
      "start": "2026-11-24", "end": "2026-11-27", "table": "xm_hrrr_mean"}, False, v_temp_plausible(5, 35), 420),
    ("gfs timeseries",
     {"dataset": "gfs-analysis", "mode": "timeseries", "bbox": LA_SMALL, "vars": "temperature_2m",
      "start": "2026-11-25", "end": "2026-11-27", "table": "xm_gfs_ts"}, False, v_gfs_ts, 420),
    ("gfs mean multivar",
     {"dataset": "gfs-analysis", "mode": "mean", "bbox": LA, "vars": "temperature_2m,precipitation_surface",
      "start": "2026-11-22", "end": "2026-11-27", "table": "xm_gfs_mv"}, False, v_gfs_mv, 420),
    ("imerg mean",
     {"dataset": "imerg-analysis", "mode": "mean", "bbox": LA, "vars": "precipitation_surface",
      "start": "2026-11-22", "end": "2026-11-27", "table": "xm_imerg"}, False, v_imerg, 420),
    ("aifs forecast",
     {"dataset": "ecmwf-aifs-single", "mode": "mean", "bbox": LA, "vars": "temperature_2m",
      "start": "2026-11-29", "end": "2026-12-05", "table": "xm_aifs"}, False, v_temp_plausible(0, 35), 420),
    ("icon-eu forecast",
     {"dataset": "dwd-icon-eu", "mode": "mean", "bbox": BRANDENBURG, "vars": "temperature_2m",
      "start": "2026-11-29", "end": "2026-12-03", "table": "xm_icon"}, False, v_temp_plausible(-20, 15), 420),
    ("forecast timeseries rejected",
     {"dataset": "ecmwf-aifs-single", "mode": "timeseries", "bbox": LA, "vars": "temperature_2m",
      "start": "2026-11-29", "end": "2026-12-02", "table": "xm_err1"}, True, None, 120),
    ("out-of-coverage bbox rejected",
     {"dataset": "dwd-icon-eu", "mode": "mean", "bbox": LA, "vars": "temperature_2m",
      "start": "2026-11-29", "end": "2026-12-02", "table": "xm_err2"}, True, None, 180),
]

def main():
    post("/session/create", {"username": "admin", "password": "HyperInteractive"})
    results = {}
    for name, spec, xfail, validate, tmo in CASES:
        results[name] = run_case(name, spec, expect_fail=xfail, validate=validate, timeout_s=tmo)
    print()
    npass = sum(1 for v in results.values() if v)
    print(f"MATRIX: {npass}/{len(results)} pass")
    sys.exit(0 if npass == len(results) else 1)

if __name__ == "__main__":
    main()
