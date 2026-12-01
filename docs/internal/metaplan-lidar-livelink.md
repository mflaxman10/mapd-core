# Metaplan: lidar/raster live-link — limitation backlog

Captured 2026-11-30 after the LAS/COPC live-link + raster-ensure work on
maraathi. Four classes of limitation surfaced: **heavydb correctness bugs**
(crash/incorrect behavior, worked around client-side), **operational
fragility** (restart/token/upload interactions), **capability gaps**
(what the transcode can't express), and **surface completeness**
(catalog/UI polish for the new asset types).

Current workarounds are marked; the plan phases them out where a real fix
exists.

> **Status 2026-12-01**: Phases 0–3 fully shipped and in production
> (heavydb `install-lerc-20261201`, webserver `feat/stac-catalog`,
> ensure_matrix 12/12 green). Phase 4 remaining: unverified 3DEP
> siblings (covered by gates), `geom` rename contract, optional
> checksum-tolerant importer. Ops: rerun mirror-gc after grace;
> session-restart retry still awaits a live-fire test.

## Worked-around state today

| Limitation | Workaround in place | Proper fix |
|---|---|---|
| `detect_column_types` SIGABRTs on WKB GeoParquet (`GeospatialEncoder` CHECK `chunks.size()==expected_size (1==2)` — preview path never expands geo physical sub-cols) | `lidar/ensure` returns `columns`; webserver builds `DescOverride`, never detects (link + sync/async import) | heavydb C++ fix, Phase 1 |
| Importer lists s3 objects by **prefix** — `file.parquet.schema.json` fetched as a second parquet ("magic bytes") | schema sidecars under sibling `lidar-schemas/` prefix | heavydb exact-key semantics, Phase 1 |
| boto3 ≥1.36 CRC32 uploads rejected ("Response checksums mismatch") | `_s3_client_for` sets `request_checksum_calculation="when_required"` | heavydb importer tolerates checksum metadata, or accept constraint — Phase 3 |
| firescore-api tokens die on restart (per-process signing key) | `sclAPIGet` retries once on 401 | **DONE**: persisted `api.tokenkey` (600) — Phase 0 |
| `run-api.sh --detach` doesn't kill the old listener — stale pid serves old code | manual kill-by-port | **DONE**: `--restart` — Phase 0 |
| heavydb GDAL lacks LERC (3DEP COGs are LERC_ZSTD) | `raster/ensure` transcodes to DEFLATE | **DONE**: lerc-capable libtiff deployed — Phase 3 (transcode hop kept as fallback for truly-unreadable codecs) |
| Raster detect returns `raster_lon`/`raster_lat` pair → no geo detection | webserver rewrites to `raster_point` POINT | **DONE**: `raster_point_type=POINT` in copy params → native `raster_point` (webserver `011108a`) |
| Direct `s3://` geoparquet import still SIGABRTs heavydb (no lidar gate → detect runs) | none — the crash is reachable | **DONE**: C++ fix shipped (`be07d9beb0`); 422 guard remains as defense-in-depth |
| Async import job's captured session dies on heavydb restart → "Session not valid" | none — job fails | **DONE**: re-mint on session-invalid + transport errors, 3min backoff (`1e16f4e`) |
| `system/livelink-mirror/` accumulates forever | none | **DONE**: `POST /api/v1/s3/mirror-gc` shipped + first real run 2026-12-01 (180MB) |

## Phase 0 — cheap hardening (all webserver/api-side, no heavydb)

1. **Geoparquet-detect crash guard.** — **SHIPPED** (commit `060a21c`):
   `util.ProbeGeoParquet` ranged-GETs the footer and walks
   thrift-compact `key_value_metadata` for `geo`; S3Preview/S3LiveLink/
   S3Import return 422 instead of crashing heavydb. Lidar descOverride
   path bypasses the guard. Known edge: probe fails open on stat/read
   errors → a geoparquet that can't be stat'd still reaches detect.
   Defense until Phase 1 makes it moot.
2. **firescore-api stable signing key** — **SHIPPED**: HMAC tokens
   signed by `/data/heavyai/firescore-api/api.tokenkey` (chmod 600,
   first-boot generated; `API_TOKEN_KEY` env override). Verified: token
   survives restart.
3. **`run-api.sh --restart`** — **SHIPPED**: kills the :6275 pid, polls
   port-free, escalates -9.
4. **Import-job session resilience** — **SHIPPED** (commits `060a21c`,
   `1e16f4e`): session creds cached in-process; the async worker
   catches "Session not valid or expired" **and transport errors**
   (`IsTransportErr` — TTransportException/net.Error + string forms),
   rides out the restart (3min budget, 5s cadence), re-mints, swaps
   the job session (`SetImportJobSession` keeps the poller on the
   live id), retries once. *Not live-exercised* — a real fire needs
   an import that outlives ~60s or a synthetic session kill.
5. **Lidar keyword tagging** — **SHIPPED**: double-stamped — table
   comment via `stampLidarComment` (→ `via:lidar`) + signature heuristic
   (POINT geom + z + classification → `pointcloud`,`lidar`).

**Also shipped (not in original plan)**: `_s3_client_for` treats
webserver `default` as the env chain — the two connection registries
(webserver `default` vs API `firescore`/`imptest`/…) had collided into
a 404 that silently dropped every gate call. `lidar/ensure` cached
responses now echo `bbox`.

## Phase 1 — heavydb correctness (C++, the real fixes)

1. **GeoParquet detect crash — SHIPPED 2026-12-01.** Rather than
   expanding physical sub-chunks in the preview path (the original
   sketch), `fix/geoparquet-detect-crash` (`be07d9beb0`, merged onto
   `production-lineage`) added `ParquetDetectGeoEncoder` — a
   detect-path encoder emitting one printable value per row (WKT
   passthrough; WKB hex since `sample_rows` leak to thrift `str_val`
   and raw WKB is invalid UTF-8). `create_parquet_geospatial_encoder`
   gained an `is_for_detect` branch. Validated live: `detect_column_types`
   on the 19-col test geoparquet returns `geometry_` POINT@4326 + dims,
   no crash (was SIGABRT `1==2`). Built on smoke host as
   `install-geofix-20261201` (pkg `heavyai-10.1.0dev-20261201-392be69143`),
   deployed to maraathi :6274. The webserver `descOverride` path stays
   (fewer round-trips); the 422 guard remains for belt-and-suspenders.
2. **Exact-key import listing — SHIPPED 2026-12-01 (same commit).**
   `S3Archive.cpp` now keeps only the exact key or `key/…` descendants
   for non-`/` URIs (skipped keys warn-logged). Validated: `COPY` on a
   parquet with a colliding `.schema.json` sidecar loads 3 recs
   (was "magic bytes not found in footer"). `ensure_matrix.py` case 6
   flipped red→green: **12/12**.
3. **Checksum-tolerant importer** — **SHIPPED** (`a3e178bb85` on
   `production-lineage`, deployed as `install-checksum-20261201`).
   aws-sdk-cpp 1.11.517 exposes `checksumConfig.requestChecksumCalculation`
   / `responseChecksumValidation` on `ClientConfiguration`; setting both
   to `WHEN_REQUIRED` in `get_s3_client_config` (S3Utils.cpp) stops the
   "Response checksums mismatch" rejection of boto3 ≥1.36 CRC32-stamped
   objects. Verified live: `ChecksumAlgorithm=CRC32` put + webserver
   import → 2,367,697 rows. The client-side `when_required` workaround
   stays as belt-and-suspenders.

## Phase 2 — capability gaps in the lidar gate

1. **COPC ranged/windowed transcode** — **SHIPPED**: `?bbox=` on
   `lidar/ensure` does `CopcReader.query` on the octree + a
   reprojected-lon/lat mask for exact 4326 semantics; clipped mirrors
   get `.b<sha1>` keys (4.57M→2.18M pts). **Remote-URL open also
   shipped**: the gate presigns the s3 key and `CopcReader.open(url)`
   reads ranged via laspy `HttpRangeStream` (0.18s open, octree query
   fetches only intersecting nodes); non-COPC falls back to download.
2. **Transcode progress** — **SHIPPED**: `GET /api/v1/lidar/ensure-async`
   returns a job id (semaphore-bounded 2 concurrent); `ensure-status`
   reports `{state, rows_done}` ticking per chunk; webserver
   `lidarEnsure` polls on a ctx detached from the request (30min cap)
   so a client disconnect can't orphan the transcode. Verified
   end-to-end (`lidar_async_test` FT, 4.87M pts).
3. **Dimension coverage** — **SHIPPED**: schema now enumerates
   `point_format.dimension_names` (old 13-name whitelist leads as the
   column-order prefix, rest in file order) with real per-dim dtypes —
   19 cols on the standard tile, recovering synthetic/key_point/
   withheld/overlap/scanner_channel/scan_direction_flag/
   edge_of_flight_line/scan_angle. Extra-byte VLR dims ride the union
   automatically.
4. **Mirror GC** — **SHIPPED** (`e43cae4`): `POST /api/v1/s3/mirror-gc`
   enumerates live FT `FILE_PATH`s (`information_schema.tables` +
   `SHOW CREATE TABLE`) as the reference set, lists mirror objects,
   deletes unreferenced ones past `grace_hours` (default 24);
   `?dry_run` defaults true. First real run 2026-12-01: 7 objects /
   180MB deleted, ~400MB more inside grace window — rerun periodically.

## Phase 3 — upstream / ecosystem

1. ~~**Rebuild heavydb's bundled GDAL with LERC**~~ — CONFIRMED needed
   2026-12-01 (a valid lerc_zstd COG fails `/vsis3/` open on the
   deployed build while its DEFLATE transcode opens fine). The deps
   image `heavydb-deps-pdal284-ubuntu22.04` ships `build-off` libgdal
   + a **stub** libtiff (0 `LercDecode` syms, `"%s compression
   support is not configured"` string). A `build-on` gdal tree with
   `GDAL_USE_LERC_INTERNAL=ON` exists in-image but was never finished.
   Recipe: (a) install a Lerc lib (vendored LercLib or liblerc),
   (b) rebuild `tiff-4.7.2` with `lerc=ON` — gdal links EXTERNAL
   mapd-deps libtiff (`GDAL_USE_TIFF_INTERNAL=OFF`), so gdal-side
   LERC alone does nothing for GTiff, (c) finish gdal `build-on`,
   (d) install into `/usr/local/mapd-deps`, (e) `docker commit` a
   `:lerc` deps tag, (f) heavydb rebuild via build-geo-literal.sh,
   (g) validate lerc FT on smoke :16274, then drop the transcode hop
   (re-apply the reverted OK_CODECS expansion in api.py).
   UPDATE 2026-12-01: recipe executed in full — built deps image
   `heavydb-deps-pdal284-ubuntu22.04:lerc` (libtiff-4.7.2 rebuilt
   `lerc=ON`+`libdeflate=ON`, libLERC.a/libdeflate.a objects merged
   into libtiff.a so static `-ltiff` link resolves; libgdal.a left
   stock — GDAL_USE_TIFF_INTERNAL=ON was tried first and REJECTED:
   internal tiff/geotiff symbols collided with mapd-deps libgeotiff.a
   at heavydb link). Validated live on smoke :26274 — lerc_zstd COG
   COPY imported 5,444,913 rows with correct range. Package:
   `heavyai-10.1.0dev-20261201-392be69143-lerc-ubuntu22.04-x86_64-
   render.tar.gz` on smoke ~/heavydb/build-render/ + s3
   `system/heavydb-builds/`. DEPLOYED to maraathi
   `/data/heavyai/install-lerc-20261201/` (run-heavydb.sh default
   repointed); lerc_zstd COG live-links straight through
   `raster/ensure` untranscoded (OK_CODECS LERC re-applied);
   ensure_matrix 12/12 green on the new binary.
2. ~~**Raster detect `raster_point` option**~~ — SHIPPED 2026-12-01,
   no C++ needed: `raster_point_type=POINT` + `raster_point_transform=
   WORLD` now set in `S3CopyParams` for RASTER_FILE (webserver
   `011108a`, deployed) → detect emits `raster_point POINT` natively
   (verified `raster_native_probe` FT: `raster_point GEOMETRY(POINT)`,
   7.5M rows). The webserver pair-rewrite stays as a fallback for
   builds that ignore the params.
3. ~~**API venv reproducibility**~~ — **SHIPPED**: deps pinned in
   `firescore-api/requirements.txt` (laspy[lazrs] ≥2.7 for remote
   CopcReader, pyproj, rasterio, pyarrow, boto3).
4. ~~**`check_catalog` / validator coverage**~~ — **SHIPPED**
   (`9fe3be3e`): absolute `assets.thumbnail` hrefs enforced (FAIL) +
   collection-level thumbs required on `rel=items` directory-index
   collections (WARN).

## Phase 4 — surface completeness

1. ~~**Lidar preview/render**~~ — **SHIPPED** (`060a21c`): viridis
   z-ramp point-scatter preview spec for lidar tables, verified
   end-to-end.
2. **3DEP sibling collections** — `3dep-lidar-classification`,
   `-intensity`, `-returns`, `-pointsourceid`, `-dsm`, `-dtm`,
   `-dtm-native`, `-seamless`, `-copc` all ride the same gates (raster
   tifs → raster/ensure; copc laz → lidar/ensure). Codec survey
   (2026-11-30, rasterio probe): elevation products are **lerc_zstd**;
   `classification` is **lzw**. Verified live 2026-12-01: `dsm`
   (7.5M pts — was transcoded, now passes through natively post-LERC
   build) and `classification` (LZW passthrough, 7.5M pts). Full
   sibling sweep DONE 2026-12-01 — all live-linked and scanning:
   `intensity` 7.5M, `returns` 1.35M, `pointsourceid` 211K, `dtm`
   7.5M, `dtm-native` 7.5M, `seamless` 13M (1-arcsec tile; the
   1/3-arcsec variant exceeds the 5-min fedmirror budget — known
   limit), `copc` 1.2M via the lidar gate.
3. **`geom` rename** — DONE: the parquet column is `geometry` but
   heavydb reserves the word; the gate declares it `geom` and the FT
   maps positionally so the rename is free. Contract documented at
   `lidarColumn` in handlers/s3.go: display surfaces must show `geom`,
   on-disk name only matters to parquet readers.

## Ordering rationale

Phase 0 first: the geoparquet-detect crash is a **remote crash vector**
(any user can SIGABRT the DB with a crafted URI) — worth closing even
with a client-side guard before the C++ lands. Phase 1 is the only
phase that removes the workaround scaffolding; it's also the slowest
(heavydb build cycle). Phases 2–4 are capability/completeness and can
sequence in any order after Phase 0.
