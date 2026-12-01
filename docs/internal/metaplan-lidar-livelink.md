# Metaplan: lidar/raster live-link — limitation backlog

Captured 2026-11-30 after the LAS/COPC live-link + raster-ensure work on
maraathi. Four classes of limitation surfaced: **heavydb correctness bugs**
(crash/incorrect behavior, worked around client-side), **operational
fragility** (restart/token/upload interactions), **capability gaps**
(what the transcode can't express), and **surface completeness**
(catalog/UI polish for the new asset types).

Current workarounds are marked; the plan phases them out where a real fix
exists.

## Worked-around state today

| Limitation | Workaround in place | Proper fix |
|---|---|---|
| `detect_column_types` SIGABRTs on WKB GeoParquet (`GeospatialEncoder` CHECK `chunks.size()==expected_size (1==2)` — preview path never expands geo physical sub-cols) | `lidar/ensure` returns `columns`; webserver builds `DescOverride`, never detects (link + sync/async import) | heavydb C++ fix, Phase 1 |
| Importer lists s3 objects by **prefix** — `file.parquet.schema.json` fetched as a second parquet ("magic bytes") | schema sidecars under sibling `lidar-schemas/` prefix | heavydb exact-key semantics, Phase 1 |
| boto3 ≥1.36 CRC32 uploads rejected ("Response checksums mismatch") | `_s3_client_for` sets `request_checksum_calculation="when_required"` | heavydb importer tolerates checksum metadata, or accept constraint — Phase 3 |
| firescore-api tokens die on restart (per-process signing key) | `sclAPIGet` retries once on 401 | stable key from file/env — Phase 0 |
| `run-api.sh --detach` doesn't kill the old listener — stale pid serves old code | manual kill-by-port | `--restart` flag — Phase 0 |
| heavydb GDAL lacks LERC (3DEP COGs are LERC_ZSTD) | `raster/ensure` transcodes to DEFLATE | rebuild bundled GDAL with LERC — Phase 3 |
| Raster detect returns `raster_lon`/`raster_lat` pair → no geo detection | webserver rewrites to `raster_point` POINT | upstream detect option or accept rewrite — Phase 3 |
| Direct `s3://` geoparquet import still SIGABRTs heavydb (no lidar gate → detect runs) | none — the crash is reachable | Phase 0 (webserver footer probe guards it) or Phase 1 (proper fix makes it moot) |
| Async import job's captured session dies on heavydb restart → "Session not valid" | none — job fails | session re-mint or cleaner failure — Phase 0 |
| `system/livelink-mirror/` accumulates forever | none | GC policy — Phase 2 |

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
4. **Import-job session resilience** — **SHIPPED** (commit `060a21c`):
   session creds cached in-process; the async worker catches "Session
   not valid or expired", re-mints once, swaps the job session
   (`SetImportJobSession` keeps the poller on the live id). *Not
   live-exercised* — needs a mid-import restart on staging.
5. **Lidar keyword tagging** — **SHIPPED**: double-stamped — table
   comment via `stampLidarComment` (→ `via:lidar`) + signature heuristic
   (POINT geom + z + classification → `pointcloud`,`lidar`).

**Also shipped (not in original plan)**: `_s3_client_for` treats
webserver `default` as the env chain — the two connection registries
(webserver `default` vs API `firescore`/`imptest`/…) had collided into
a 404 that silently dropped every gate call. `lidar/ensure` cached
responses now echo `bbox`.

## Phase 1 — heavydb correctness (C++, the real fixes)

1. **GeoParquet detect crash — the headline fix.** In the detect/preview
   path (`LazyParquetChunkLoader.cpp` ~`PreviewContext` column loop),
   a geometry-typed `ColumnDescriptor` gets exactly one `Chunk` pushed
   into `chunks_for_import`, but `GeospatialEncoder` expects
   `get_physical_cols()+1`. Mirror the scan path (`:1838`): when
   `cd.columnType.is_geometry()`, append the physical sub-chunks
   (`column_id+i+1`) to the preview chunk list — or construct preview
   chunks for physical columns up front. Affected code:
   `DataMgr/ForeignStorage/LazyParquetChunkLoader.cpp` (preview build)
   vs the correct expansion at ~line 1838. Validation: `detect_column_types`
   over the test geoparquet returns `geom GEOMETRY(POINT,4326)` +
   dims, no crash; webserver `descOverride` then becomes optional
   (keep it — fewer round-trips, but the crash surface disappears).
   **This is the only change that removes the crash entirely** —
   every other guard just routes around it.
2. **Exact-key import listing.** `S3Archive::get_objkeys` prefix-lists
   the import path; a single-file `s3://bucket/key` should enumerate
   exactly `key` (or keys matching a real directory). Match on the
   full object key or trailing `/` boundary for single-file imports.
   Side effect: `*.schema.json`-style sidecars stop being importable
   by accident.
3. **Checksum-tolerant importer** (optional — Phase 3 material).
   heavydb's s3 fetch validates checksums; boto3 ≥1.36 stamps CRC32
   by default. Either accept checksum metadata or skip validation when
   `x-amz-checksum-*` is present but `when_required` — tracked as an
   upstream hardening item, the client-side `when_required` workaround
   is already cheap.

## Phase 2 — capability gaps in the lidar gate

1. **COPC ranged/windowed transcode** — **PARTIALLY SHIPPED**: `?bbox=`
   on `lidar/ensure` does `CopcReader.query` on the octree + a
   reprojected-lon/lat mask for exact 4326 semantics; clipped mirrors
   get `.b<sha1>` keys. Verified: 4.57M→2.18M pts. Still whole-file
   decode upstream of the query (the octree query only selects nodes
   to decode, the file is downloaded whole first) — a remote-URL open
   (`CopcReader` on an fsspec/http handle) would skip the download;
   that's the remaining piece for >500M-point inputs.
2. **Transcode progress** — `lidar/ensure` is a blocking HTTP call
   inside `sclAPIGet`'s 300s client timeout. Multi-GB inputs will
   time out. Move to the import-job pattern: kick the transcode, poll
   `/lidar/ensure/{job}` for a `{state, points_done, eta}` status,
   webserver surfaces progress on the import-job card.
3. **Dimension coverage** — **SHIPPED**: schema now enumerates
   `point_format.dimension_names` (old 13-name whitelist leads as the
   column-order prefix, rest in file order) with real per-dim dtypes —
   19 cols on the standard tile, recovering synthetic/key_point/
   withheld/overlap/scanner_channel/scan_direction_flag/
   edge_of_flight_line/scan_angle. Extra-byte VLR dims ride the union
   automatically.
4. **Mirror GC** — `system/livelink-mirror/` is append-only. A TTL
   policy (e.g. `lidar/` + `raster/` mirrors older than N days unused)
   + a "still referenced" check (a live FT `file_path` pointing at the
   key) before deletion.

## Phase 3 — upstream / ecosystem

1. **Rebuild heavydb's bundled GDAL with LERC** — removes the
   `raster/ensure` transcode hop for the entire 3DEP class of COGs
   (and any other LERC-compressed source). Needs the static-libgdal
   build to include `lerc`/`zstd` — a build-config change, not code.
2. **Raster detect `raster_point` option** — upstream a detect flag
   (or FDW default) producing `raster_point POINT` so the webserver
   rewrite is unnecessary; alternatively accept the rewrite as the
   convention.
3. **API venv reproducibility** — `laspy[lazrs]`/`pyproj` were pip
   installed live; pin them in `firescore-api/requirements.txt` (or
   wherever the venv is documented) so a rebuild doesn't silently
   lose the gate.
4. **`check_catalog` / validator coverage** — extend
   `firescore-portolan`'s validator to cover the new asset classes
   (lidar mirror objects, `lidar-schemas/` sidecars, raster mirrors).

## Phase 4 — surface completeness

1. **Lidar preview/render** — a point-cloud table's GPU preview is a
   `render_vega` point scatter colored by `z`/`classification` — same
   family as the raster_point previews, needs a `classification`-aware
   color ramp template (`previewSpecV` bump).
2. **3DEP sibling collections** — `3dep-lidar-classification`,
   `-intensity`, `-returns`, `-pointsourceid`, `-dsm`, `-dtm`,
   `-dtm-native`, `-seamless`, `-copc` all ride the same gates (raster
   tifs → raster/ensure; copc laz → lidar/ensure). Codec survey
   (2026-11-30, rasterio probe): elevation products (`dsm`, `hag`,
   likely `dtm`/`intensity`/`returns`) are **lerc_zstd** → transcode
   gate required; `classification` is **lzw** → libtiff-builtin, likely
   readable directly. Verify each on a probe item; document any that
   break (non-COG tifs, non-4326-native outputs).
3. **`geom` rename** — the parquet column is `geometry` but heavydb
   reserves the word; the FT maps positionally so the rename is free.
   If a downstream consumer ever reads names instead of positions this
   needs a documented `geometry → geom` contract (already noted in the
   gate response).

## Ordering rationale

Phase 0 first: the geoparquet-detect crash is a **remote crash vector**
(any user can SIGABRT the DB with a crafted URI) — worth closing even
with a client-side guard before the C++ lands. Phase 1 is the only
phase that removes the workaround scaffolding; it's also the slowest
(heavydb build cycle). Phases 2–4 are capability/completeness and can
sequence in any order after Phase 0.
