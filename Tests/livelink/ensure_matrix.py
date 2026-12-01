#!/usr/bin/env python3
"""Live-link ensure-gate end-to-end matrix — maraathi production validation.

Fires the firescore-api ensure gates + webserver guard paths that the
lidar/raster live-link work depends on, and asserts the failure modes that
each hardening change was made for. Run on maraathi:
    python3 ensure_matrix.py

Covers:
  1. connection-name alias   — webserver "default" must resolve to the env
                               chain (was a 404 "no such s3 connection")
  2. bbox semantics          — clipped COPC transcode produces a distinct
                               .b<hash> mirror and echoes the bbox
  3. schema contract         — lidar columns carry full dimension_names
                               union (19 cols incl. scan_angle/overlap)
  4. geoparquet crash guard  — a direct geoparquet livelink must return an
                               error (422 if the footer probe reads it),
                               never a heavydb crash — alive check follows
  5. token key persistence   — api.tokenkey exists + is reused (HMAC
                               tokens survive restarts)
  6. exact-key listing       — a `x.parquet.schema.json` sidecar must NOT
                               be fetched as a second parquet (gated on the
                               C++ fix fix/geoparquet-detect-crash; reports
                               BLOCKED-UNBUILT until that build lands)

Harness gotchas learned the hard way:
  - heavydb single-column output has NO pipe separators — parse bare lines
  - heavysql splits input on newlines, not semicolons, AND rejects
    multi-statement input ("multiple SQL statements not allowed") —
    one statement per sqlraw() call
  - boto3 lives in /data/heavyai/firescore-api/venv, not system python
  - the api token comes from POST /api/v1/s3/session (unauthenticated,
    loopback-bound)
"""
import json, subprocess, sys, urllib.request, urllib.error, http.cookiejar

BASE = "http://localhost:6273"
API = "http://localhost:6275"
HEAVYSQL = "/data/heavyai/heavyai-install-latest/bin/heavysql"
VENV_PY = "/data/heavyai/firescore-api/venv/bin/python"
# Fixtures live under tests/livelink/ — NEVER under the mirror prefix:
# mirror-gc reaps unreferenced objects there and killed the laz source
# mid-suite once (bbox transcode then 502s NoSuchKey).
TEST_COPC = "s3://firescore-data/tests/livelink/UT_StatewideSouth.copc.laz"
TEST_GEOPQ = "s3://firescore-data/tests/livelink/geoparquet.parquet"
TEST_RASTER = "s3://firescore-data/tests/livelink/dsm-2m.tif"
IN_TILE_BBOX = "-112.504,38.154,-112.498,38.155"

cj = http.cookiejar.MozillaCookieJar()
opener = urllib.request.build_opener(urllib.request.HTTPCookieProcessor(cj))

def post(path, body, base=BASE):
    req = urllib.request.Request(base + path, data=json.dumps(body).encode(),
                                 headers={"Content-Type": "application/json"},
                                 method="POST")
    try:
        with opener.open(req, timeout=180) as r:
            return json.loads(r.read())
    except urllib.error.HTTPError as e:
        return {"http_error": e.code, "body": e.read()[:400].decode(errors="replace")}
    except Exception as e:
        return {"http_error": -1, "body": str(e)[:200]}

def api_get(path, token):
    req = urllib.request.Request(API + path, headers={"X-API-Key": token})
    try:
        with opener.open(req, timeout=300) as r:
            return json.loads(r.read())
    except urllib.error.HTTPError as e:
        return {"http_error": e.code, "body": e.read()[:400].decode(errors="replace")}

def mint_token():
    r = post("/api/v1/s3/session", {"connection": "default"}, base=API)
    return r.get("token", "")

def sqlraw(q):
    p = subprocess.run([HEAVYSQL, "heavyai", "-p", "HyperInteractive", "-u", "admin"],
                       input=q, capture_output=True, text=True, timeout=120)
    return p.stdout + p.stderr

results = []
def check(name, ok, detail=""):
    results.append((name, bool(ok), detail))
    print(f"{'PASS' if ok else 'FAIL'}  {name:42s} {detail}", flush=True)

# --- session ---------------------------------------------------------------
post("/session/create", {"username": "admin", "password": "HyperInteractive"})
token = mint_token()
check("mint s3 session token", token.startswith("v1."), token[:24])

# --- 1. connection-name alias ------------------------------------------------
r = api_get(f"/api/v1/raster/ensure?uri={TEST_RASTER}"
            f"&connection=default", token)
check("raster/ensure conn=default (no 404)", "uri" in r or "mirrored" in r,
      str(r)[:120])

r = api_get(f"/api/v1/lidar/ensure?uri={TEST_COPC}&connection=default", token)
full_uri = r.get("uri", "")
check("lidar/ensure conn=default (no 404)", bool(full_uri), str(r)[:120])

# --- 2. bbox semantics -------------------------------------------------------
r2 = api_get(f"/api/v1/lidar/ensure?uri={TEST_COPC}&connection=default&bbox={IN_TILE_BBOX}",
             token)
clip_uri = r2.get("uri", "")
check("lidar/ensure bbox -> distinct .b<hash> key",
      bool(clip_uri) and clip_uri != full_uri and ".b" in clip_uri.rsplit("/", 1)[-1],
      clip_uri.rsplit("/", 1)[-1])
# gate echoes bbox as a parsed list — normalize either form to the string
bbox_echo = r2.get("bbox")
if isinstance(bbox_echo, list):
    bbox_echo = ",".join(f"{v:g}" for v in bbox_echo)
check("lidar/ensure bbox echoed (cached too)",
      bbox_echo == IN_TILE_BBOX, str(r2.get("bbox", ""))[:60])

# --- 3. schema contract ------------------------------------------------------
# The clipped mirror is post-union-code; the full mirror may predate it.
clip_cols = r2.get("columns", [])
names = [c["name"] for c in clip_cols]
check("lidar schema has dim union (>=16 cols)",
      len(clip_cols) >= 16, f"{len(clip_cols)} cols")
check("lidar schema carries dropped dims",
      all(d in names for d in ("scan_angle", "overlap", "synthetic")),
      ",".join(n for n in ("scan_angle", "overlap", "synthetic") if n in names))
check("lidar schema geom=POINT",
      any(c["name"] == "geom" and "POINT" in c["type"].upper() for c in clip_cols),
      ",".join(names[:4]))

# --- 4. geoparquet crash guard (heavydb must survive) ------------------------
r = post("/stac/items/livelink",
         {"s3_uri": TEST_GEOPQ, "connection": "default",
          "table": "geopq_guard_probe"})
check("geoparquet livelink errors (no crash)",
      r.get("http_error") in (422, 400, 500, 502), str(r)[:160])
alive = "lidar_copc_livelink" in sqlraw("SHOW TABLES;")
check("heavydb alive after guard", alive, "")

# --- 5. token key persistence ------------------------------------------------
p = subprocess.run(["stat", "-c", "%a", "/data/heavyai/firescore-api/api.tokenkey"],
                   capture_output=True, text=True)
check("api.tokenkey exists mode<=600",
      p.returncode == 0 and int(p.stdout.strip()) <= 600, p.stdout.strip())

# --- 6. exact-key listing (gated on C++ build) --------------------------------
# A sidecar under a colliding prefix next to a known parquet. Import MUST
# skip the sidecar — pre-fix builds fail 'magic bytes not found in footer'.
VENV = VENV_PY
def s3py(code):
    # boto3 needs /data/heavyai/aws.env — the api sources it via
    # _load_aws_env; bare subprocesses must source it too. Code goes via
    # stdin so embedded quotes can't break the bash wrapper.
    return subprocess.run(
        ["bash", "-c", f"set -a; . /data/heavyai/aws.env; {VENV} -"],
        input=code, capture_output=True, text=True)

# A plain 2-col parquet + colliding sidecar — import MUST skip the sidecar.
# Pre-fix binary: 'magic bytes not found in footer' (sidecar arrow-opened).
# Post-fix: import succeeds. FAILs until the C++ build lands — expected red.
sub = s3py(
    "import boto3, pyarrow as pa, pyarrow.parquet as pq, io;"
    "t=pa.table({'a':pa.array([1,2,3],type=pa.int32()),"
    " 'b':pa.array(['x','y','z'])});"
    "buf=io.BytesIO(); pq.write_table(t,buf);"
    "s3=boto3.client('s3');"
    "s3.put_object(Bucket='firescore-data',"
    " Key='system/livelink-mirror/exact_key_probe.parquet',"
    " Body=buf.getvalue());"
    "s3.put_object(Bucket='firescore-data',"
    " Key='system/livelink-mirror/exact_key_probe.parquet.schema.json',"
    " Body=b'{\"columns\":[]}');"
    "print('sidecars staged')")
staged = "sidecars staged" in sub.stdout
sqlraw("DROP TABLE IF EXISTS exact_key_probe;")
out1 = sqlraw("CREATE TABLE exact_key_probe (a INTEGER, b TEXT);")
out2 = sqlraw(
    "COPY exact_key_probe FROM "
    "'s3://firescore-data/system/livelink-mirror/exact_key_probe.parquet' "
    "WITH (source_type='parquet_file');")
check("exact-key listing skips sidecar",
      staged and "magic bytes" not in out2 and "SQL Error" not in out2,
      (out2.strip()[:120] or "ok") if staged else f"staging failed: {sub.stderr[:150]}")
sqlraw("DROP TABLE IF EXISTS exact_key_probe;")
s3py(
    "import boto3; s3=boto3.client('s3');"
    "[s3.delete_object(Bucket='firescore-data', Key=k) for k in ("
    "'system/livelink-mirror/exact_key_probe.parquet',"
    "'system/livelink-mirror/exact_key_probe.parquet.schema.json')]")

# --- summary -----------------------------------------------------------------
n = sum(1 for _, ok, _ in results if ok)
print(f"\n{n}/{len(results)} green")
sys.exit(0 if n == len(results) else 1)
