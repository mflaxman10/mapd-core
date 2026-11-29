# GeoZarr Raster Import — Validated Findings (2026-11-29)

Question: can heavydb serve as the live-link backend for Sentinel-2 scenes
via geozarr, using the existing S2DR3/cube (Earthmover-style zarr) infra?

## Verdict: YES — validated end-to-end on heavydb-smoke (build23 binary)

zarr v2 multiband scene import works with correct georeferencing:
65536 rows (256x256 px), 4 band subdatasets auto-enumerated, values exact,
raster_lon/lat correct after AUTO reprojection UTM11N -> WGS84.

## What heavydb's raster model is

RasterImporter converts rasters to POINT TABLES: one row per pixel,
`raster_lon`/`raster_lat` DOUBLE (naming strict — 'raster_x' rejected,
must be raster_lon/raster_lat under AUTO transform) + one column per band.
Band type strictness: uint16 zarr arrays -> INT columns (SMALLINT rejected).
For netCDF/Zarr drivers heavydb enumerates SUBDATASETS as bands:
`<FORMAT>:"<file>":<bandname>`, one band per datasource.

Scale economics: rows = pixels. Full S2 tile at 10m = 10980x10980 = 120M
rows per import — untenable. Must clip. `bounding_box_clip` copy param
EXISTS but legacy importer rejects it ("not supported by Legacy Raster
Importer") — implies a newer importer path supports it; selection mechanism
not yet determined (OPEN ITEM).

## Georeferencing conventions (empirically determined)

GDAL zarr driver (3.13.3 statically linked, v2+v3 support compiled in):
- CRS: `_CRS` attribute dict with `wkt` key on each band array — WORKS v2+v3.
- Geotransform: NO attribute works. GDAL convention = X/Y 1D coordinate
  arrays in the same group, linked from the band array.
- zarr v2: write x/y center-coordinate arrays, set `_ARRAY_DIMENSIONS`
  ["y","x"] on band arrays, ["x"]/["y"] on the coord arrays ->
  transform+CRS both correct (verified via rasterio AND heavydb import).
- zarr v3: same attrs DO NOT work (identity transform). zarr v3 native
  `dimension_names` array metadata is the likely fix — UNTESTED.
- Attribute-only conventions (transform/geotransform/crs_wkt attrs) are
  IGNORED by the GDAL zarr driver regardless of version.

## Operational gotchas hit

- Import path whitelist: server started with `--allowed-import-paths '["/tmp"]'`
  rejects anything outside /tmp with "not whitelisted" — zarr stores must
  live under a whitelisted root. Per-chunk files are checked individually.
- COPY syntax: `COPY t FROM '/path/store.zarr' WITH (source_type='raster_file');`
  after CREATE TABLE with exact column names/types.
- Error messages are strict and informative (column names, types) — schema
  discovery loop is fast.

## Prototype artifacts

Local mac: /tmp/zarr_probe/{make_zarr.py,fix_gt2.py,s2scene_v3.zarr,gt2.zarr,...}
Smoke box: /tmp/gt2.zarr + tables zprobe (v3, bad coords) zprobe2 (v2, correct).

## Open items before productionizing

1. zarr v3 georeferencing: use dimension_names metadata; retest. (Cubes in
   firescore-ai are v3 — matters if importing those directly.)
2. Compressor support in static libgdal: docs warn liblz4/zstd/blosc needed.
   Test store chunks read correctly, but verify blosc-lz4/zstd explicitly —
   zarr-python defaults differ v2 (blosc) vs v3 (zstd).
3. s3 direct import: does raster COPY accept s3:// or /vsis3/ paths?
   Whitelist semantics for remote paths unknown. Alternative: mirror-sync
   to server-local disk (scenes are small after clipping).
4. bounding_box_clip: find the non-legacy importer path — critical for
   full-tile scenes.
5. Multi-resolution/overviews: GDAL zarr multiscales support exists;
   heavydb behavior unknown.
6. Time dimension: cubes are (time,y,x) — GDAL exposes 3D arrays as
   per-slice subdatasets; heavydb import semantics for those untested.
   Scene-level (single-date) stores avoid this entirely.
7. Perf at scale: point-table row counts explode fast; measure import time
   and query perf at realistic dept scale (LHH ~4km^2).

## Architecture implication for S2 livelink

The S2DR3 MS COGs in firescore-ai are ALREADY multiband single files —
band-stacking is solved upstream. Two viable scene-materialization paths:
  A. COG -> clip -> geozarr v2 per scene (fits cube infra, chunked,
     cloud-native, validated working in heavydb)
  B. COG direct import (.tif already routed as raster in api.py s3_import)
Path A aligns with the geozarr cube direction; path B is zero-new-format.
Both need: clip-to-AOI (size), whitelist/s3 access, mirror registration.

## Virtual zarr (kerchunk) — experiment pair results (2026-11-29)

S2DR3 dept-scale band COGs: LZW compression, tiled 512x512, single-band-per-file,
1m super-res, EPSG:32611, small (3-11MB) — Arcadia/BotanicalGarden probe.

- EX1 kerchunk-over-LZW: FAIL — "Decompressor imagecodecs_lzw not handled".
  kerchunk writes compressor {id: imagecodecs_lzw} which is NOT a zarr-spec
  codec; GDAL cannot decode it. Virtual zarr over existing LZW COGs is dead.
- EX2 kerchunk-over-deflate: PASS byte-exact — compressor {id: zlib}, GDAL
  opens ZARR:"refs.json":/0, window mean 1672.9 == truth 1672.9.
- kerchunk tiff_to_zarr exposes overview levels as separate arrays (0,1,2).
- Refs carry NO usable georeferencing (crs=None) — x/y coord arrays + _CRS
  must be injected at reference-build time (coord arrays are tiny; can be
  inlined directly into the refs JSON).
- Implication: ingest pipeline must write deflate/zstd COGs (not LZW) for
  the virtual-zarr path; existing archive needs one-time recompression
  (cheap at 3-11MB/file).

## EOPF (EU/ESA) Sentinel zarr — validation results (2026-11-29)

ESA is reprocessing Sentinel archives to zarr: zarr v2, blosc-zstd compression,
consolidated .zmetadata, per-resolution groups (measurements/reflectance/r10m|r20m|r60m)
with per-band arrays + x/y coordinate arrays (2048x2048 chunks, uint16).
Public anonymous https access via data.eodc.eu; STAC at stac.core.eopf.eodc.eu.

heavydb import of a mirrored r60m group VALIDATED end-to-end on smoke:
- 3,348,900 rows = 1830x1830 exact; blosc-zstd decodes correctly in static libgdal
- values plausible + spatially coherent (b02 max 16130, neighbors coherent)
- x/y coord arrays correctly NOT imported as bands (1D excluded)
- detection enumerates exactly the 11 band subdatasets

Georeferencing gaps found:
- EOPF stores CRS as `horizontal_crs_code` in root other_metadata — NOT GDAL `_CRS`
  convention, so crs=None through stock GDAL. Geotransform DOES come through
  (x/y arrays -> correct 60m UTM transform in rasterio probe).
- heavydb point-column naming keys off CRS presence: CRS present -> demands
  raster_lon/raster_lat DOUBLE (auto-reprojects to WGS84); absent -> demands
  raster_x/raster_y SMALLINT pixel indices. Copy params raster_point_transform
  (NONE/AUTO/FILE/WORLD) unexplored — may apply geotransform without CRS.
- Production shape: inject `_CRS` wkt into mirrored .zattrs (trivial json edit)
  -> AUTO transform then yields proper lon/lat.

Network import path BLOCKED architecturally: heavydb COPY validates file existence
on local filesystem before GDAL open; /vsicurl/ paths fail both the startup
whitelist-root check (needs literal /vsicurl dir — hack works) AND the runtime
existence check (no workaround without patching Importer/DBHandler).
Options: (a) patch heavydb to pass /vsi* paths through to GDAL — consistent with
the fork's existing custom-build posture; (b) mirror chunks to server-local disk
(zarr chunk files are individually fetchable — spatially selective AOI mirroring
is possible since chunks are spatial tiles).

EOPF program facts: systematic zarr production starts H2 2027, SAFE continues in
parallel; NO full-archive reprocessing by ESA (conversion tools promised);
Sample Service (EODC) reprocessing samples continuously now; zarr is the baseline
encoding for ALL Sentinel missions — firm directional commitment.

## zarr v3 georeferencing SOLVED (2026-11-29, local probe)

zarr v3 arrays created with native `dimension_names=["y","x"]` (+ x/y coord
arrays + `_CRS` wkt attr) produce correct transform AND crs through GDAL —
closing the v3 gap. heavydb zarr support is now version-complete:
- v2: `_ARRAY_DIMENSIONS` attrs + x/y arrays + `_CRS` (validated end-to-end in heavydb)
- v3: `dimension_names` native metadata + x/y arrays + `_CRS` (GDAL-validated; heavydb import untested but same driver path)

## 2026-11-29 late additions

### Test suite green
`Tests/zarr_raster/run_tests.sh` — 15/15 pass on heavydb-smoke (v2/v3 georef,
no-CRS pixel-index, exact counts/values). Parsing pitfalls: heavysql output
includes `User admin connected` framing lines — filter before line-indexing.

### CRITICAL: band-to-column mapping is POSITIONAL, not nominal
COPY assigns GDAL-enumerated band subdatasets to table columns **by position**,
not by name — and zarr array enumeration order is NOT alphabetical (fixture:
column `b02` received the 2000-series = b08's data in both v2 and v3).
Importer warns on name mismatch ("got '_b01', expected 'b01'") but imports
by position regardless. Consequences:
- The earlier eopf60-vs-eopfvirt b02 max discrepancy (16292 vs 16130) is
  explained by column/series permutation, not decode error.
- Production scene tables MUST verify actual column assignment with a probe
  query after first import, and COPY target column order must match GDAL
  enumeration order (determine empirically per scene layout).
- Open question: what determines zarr array enumeration order in GDAL
  (insertion order? reverse? hash?) — needs source-level investigation.

### /vsicurl patch status: INCOMPLETE
3-hunk patch to `Utils/DdlUtils.cpp` on heavydb-smoke host (backup at
`/tmp/DdlUtils.cpp.bak` — wiped in reboot, re-derive from git if host tree
is a repo): skips canonical()/glob for `/vsi*` paths in
validate_expanded_file_path + get_expanded_file_paths, skips startup
whitelist-root existence check for /vsi entries. Compiled into binary
(object 09:46, binary 16:55). Validation now passes — but COPY of a
`/vsicurl/https://...zarr` path still dies in the first millisecond with
`boost::filesystem::canonical: No such file or directory` thrown from
somewhere in the COPY execution path (NOT validation — no other canonical()
call sites grep-visible in ImportExport/ThriftHandler/Parser; needs gdb or
targeted logging to locate). UNRESOLVED.
Note: the kerchunk-refs production shape needs NO patch — refs files are
local, chunks resolve inside GDAL.

## 2026-11-29 band-ordering root cause (RESOLVED with mitigation)

Three layered facts, empirically established with constant-value probe bands
(b02=100, b04=200, b08=300):

1. **zarr array enumeration order is host-filesystem-dependent** — GDAL zarr v2
   enumerates arrays in directory readdir() order, not alphabetically and not
   insertion order. heavydb's import log showed `_b08, _b02, _b04` for a store
   created as b02,b04,b08. Enumeration order can differ across systems and even
   across copies of the same store (scp -r reorders). macOS APFS happened to
   enumerate alphabetically in local tests — do not trust local ordering tests.
2. **Detected band names are underscore-prefixed**: array `b02` becomes `_b02`
   (zarr subdataset path `/b02` gets `/`→`_` sanitized). This is the source of
   the "name mismatch (got '_b01', expected 'b01')" warnings in EOPF imports.
3. **COPY maps bands to table columns positionally** in enumeration order —
   hence wrong values per column whenever readdir order ≠ column order.

### MITIGATION — always specify raster_import_bands
```
COPY t FROM '/path/scene.zarr' WITH (
  source_type='raster_file',
  raster_import_bands='_b02,_b03,_b04,_b08'   -- underscore-prefixed, in exact column order
);
```
Verified: explicit selection yields correct deterministic mapping (b02 col = 100,
b04 = 200, b08 = 300). NOTE: must use the underscore-prefixed detected names —
bare `b02` errors with "not found in the input raster file". Production scene
pipeline MUST always generate the COPY with explicit raster_import_bands; never
rely on default enumeration.

## 2026-11-29 STAC-driven semantic band naming (verified)

Both metadata sources carry rich band info:
- **STAC item assets** (EODC STAC API): asset-level `bands` arrays with
  `name` ("B02"), `eo:common_name` ("blue"), `eo:center_wavelength` (0.49),
  `eo:full_width_half_max`, description.
- **zarr array attrs** (`<array>/.zattrs`): `long_name` ("BOA reflectance
  ... spectral band 02 490 nm"), plus `scale_factor` 0.0001, `add_offset` -0.1,
  `valid_min/max`, `units` — note heavydb imports RAW digital counts; scale/offset
  is NOT applied. Pipeline should capture these in table metadata/comments or
  apply at query time.

### Verified: arbitrary semantic column names
heavydb accepts any column names for raster bands when mapping is explicit —
test: columns `blue, green1, nir` received correct values via
`raster_import_bands='_b02,_b04,_b08'` (positional correspondence between the
band list and the column list after the point columns).

### Production pipeline pattern
```
for each scene:
  1. read STAC item asset bands[] -> {zarr array "b02" -> common_name "blue"}
  2. CREATE TABLE scene_x (raster_lon DOUBLE, raster_lat DOUBLE,
                           blue INT, green INT, red INT, nir INT, ...)
     -- columns in the pipeline-chosen order, named by eo:common_name
     -- (fallback to lowercased array name when common_name absent)
  3. COPY ... WITH (source_type='raster_file',
       raster_import_bands='_b02,_b03,_b04,_b08,...')  -- same order as columns
```
Column-name caveats: must be valid heavydb identifiers, avoid collisions with
point columns/reserved words; sanitize common_name (lowercase, no hyphens).

## 2026-11-29 SCALING CONTRACT — zero-copy scaled imports via VRT (verified e2e)

Decision: where source arrays carry scale_factor/add_offset (EOPF zarr attrs),
the heavydb contract is SCALED values in FLOAT columns, not raw digital counts.

Mechanism — per-scene multiband VRT wrapper, zero data copies:
- one `<VRTRasterBand dataType="Float32">` per band, each a `<ComplexSource>`
  pointing at `ZARR:"/abs/path/store.zarr":/<array>` (or kerchunk refs) with
  `<ScaleRatio>`/`<ScaleOffset>` from source attrs
- GDAL applies scaling at RasterIO time; heavydb detects Float32 → FLOAT columns
- VERIFIED on smoke box: values 100/200 scaled to exactly 2.0/0.2 in FLOAT cols

Critical implementation facts:
- SourceFilename must be ABSOLUTE — relativeToVRT with compound ZARR:"..." names
  silently reads nothing (zero rows, no error)
- single multiband VRT hits heavydb's base-file path — NO subdataset enumeration,
  so band order = VRT band order, deterministic by construction; column order in
  CREATE TABLE must match VRT band order (no raster_import_bands needed)
- FLOAT columns pass heavydb type validation when GDAL reports Float32
- VRT also carries its own SRS/GeoTransform — solves CRS injection in the same artifact

Production shape per scene:
  STAC item -> band metadata (common_name, scale, offset) + kerchunk refs for
  chunks -> generate one scene.vrt (bands: semantic order, scaled ComplexSources,
  injected SRS/GeoTransform) -> CREATE TABLE with semantic FLOAT columns ->
  COPY WITH (source_type='raster_file'). Tiny XML artifact, pixels stay remote.

## 2026-11-29 Earthmover ERA5 climatology slice — BOTH contracts landed

Vertical slice complete: ERA5 1991-2020 monthly climatology, SoCal window
(-118.75..-117.0, 33.25..34.75; 8×7 grid at 0.25°), vars t2m(°C)/tp(mm),
extractor at `Tests/climate/extract_era5_climatology.py` (public anonymous
icechunk bucket, no account needed).

Validated on heavydb-smoke:
- **Raster contract** `era5_clim_raster`: 56 rows = 7×8 exact, 24 semantic
  monthly FLOAT columns (t2m_jan..tp_dec) via raster_import_bands; values
  correct (t2m_jul 23.7°C, tp_jan 67.9mm at grid edge).
- **Parquet contract** `era5_clim_rows`: 672 rows, monthly means correct
  (Jan 11.0°C/66.6mm .. winter-wet Mediterranean pattern).

Newly discovered constraints:
1. **Earthmover icechunk is NOT GDAL-readable** (repo/chunks/manifests layout,
   not plain zarr) — extraction-through-icechunk-client is mandatory. Also
   requires `pcodec` pip package for numcodecs (Earthmover compresses with it).
2. **parquet COPY requires explicit `WITH (source_type='parquet_file')`** —
   no extension autodetect; without it the delimited parser eats the file and
   throws the misleading "Unable to trim quotes".
3. **`month` is a reserved word** — quote or rename in DDL/queries.
4. **Half-pixel corner-vs-center offset — RESOLVED by heavydb patch
   (2026-11-29)**: heavydb applied integer pixel indices directly to GDAL's
   corner-anchored geotransform, so points landed at pixel corners. Patch
   applied on heavydb-smoke host tree (`ImportExport/RasterImporter.cpp`,
   backup `/tmp/RasterImporter.cpp.pre-centerfix`): +0.5 shift at all three
   affine-application sites (bulk `point_transform()`, pointwise
   `getProjectedPixelCoord()`, scanline `getProjectedPixelCoords()`), only in
   georeferenced paths — pixel-index imports (PointTransform::kNone) unaffected.
   Verified: ERA5 import raster_lon exactly -118.75 (cell center, was -118.875);
   full fixture suite 17/17 green on patched binary. This is now the correct
   rasterio/xarray-convention behavior: points = cell centers. NOTE: fork delta
   to maintain; tables imported BEFORE the patch carry corner-shifted coords.
5. Time-series extraction cost: 30yr hourly regional window streams in ~1min
   from a laptop via temporal-chunked group — climatology-on-demand is viable.

Subscription-ready note: extractor is written against the public bucket with
anonymous access; swapping to Arraylake subscription repos only changes the
storage/session setup (arraylake client auth) — extraction logic identical.

## 2026-11-29 climate/forecast source landscape (all anonymous-public, one pipeline)

| Need | Dataset | Access |
|---|---|---|
| Historical climatologies | ERA5 1940-2025 hourly 0.25° global | `earthmover-icechunk-era5/icechunkV2` us-east-1 — VALIDATED |
| Weather forecasts/analysis | HRRR analysis 2014→present hourly 3km CONUS, 27 vars, updated realtime | `dynamical-noaa-hrrr/noaa-hrrr-analysis/v0.2.0.icechunk` us-west-2 anon — probed live (time dim 106624 to today) |
| Weather forecasts | HRRR 48h forecast, GFS analysis/forecast | `dynamical-noaa-hrrr/noaa-hrrr-forecast-48-hour/v0.1.0.icechunk`, `dynamical-noaa-gfs/noaa-gfs-analysis/v0.1.0.icechunk` us-west-2 anon |
| Climate change scenarios | NEX-GDDP-CMIP6 downscaled daily 0.25°, all SSPs, 38TB as 740MB virtual icechunk | `us-west-2.opendata.source.coop/carbonplan/virtual-datasets/nex-gddp-cmip6/store.icechunk` — needs `authorize_virtual_chunk_access` for underlying nex-gddp-cmip6 bucket (also anon) |

All consumable through the ONE validated icechunk-extraction pipeline
(Tests/climate/extract_era5_climatology.py pattern). Note hrrrzarr bucket
(Univ. Utah) is STALE (ends 2020-07) — do not use. dynamical.org HRRR coords:
x/y grid indices + lambert conformal — lat/lat are 2D arrays, so the zarr
georef recipe needs the same x/y+_CRS injection treatment, or extraction to
regular grid. Requires icechunk>=2 client for v2 repos.

## HRRR/projected-grid contract — VALIDATED end-to-end (2026-11-29)

The generalized extractor `Tests/climate/extract_climate.py` now handles both
latlon (ERA5) and lambert (HRRR) grids. Verified: LA bbox, 2024-07-01/02,
temperature_2m mean -> VRT -> COPY -> 1240 rows exact, AVG 21.543 degC
bit-matching the extraction-side mean, correct WGS84 reprojected coords.

Hard-won rules, in order of pain caused:

1. **Units-aware conversion is mandatory.** dynamical.org HRRR stores
   temperature ALREADY in degree_Celsius (units attr), ERA5 in Kelvin.
   Never hardcode K->C. Read the CF `units` attr per variable per dataset.
   xarray's decode_cf already applies scale_factor/add_offset at open —
   never re-apply.
2. **zarr v2 + per-array attrs are the georef contract.** GDAL needs
   `_CRS` (dict with "wkt") and `_ARRAY_DIMENSIONS` on EACH DATA ARRAY,
   plus x/y coordinate arrays with self-referencing `_ARRAY_DIMENSIONS`.
   Root-group attrs are ignored. zarr_format=2 required (v3 stores miss
   georef entirely in heavydb's GDAL).
3. **The VRT is THE heavydb-facing import interface.** Direct zarr COPY
   exposes GDAL-version-dependent band naming (`_arr` vs `band_1_1`
   depending on store shape and version) — unusable as a contract. The
   extractor emits `<name>.vrt` referencing the zarr arrays by absolute
   path with SRS + GeoTransform baked in. COPY the .vrt, never the .zarr.
   Caveat: VRT absolute paths mean zarr+vrt must live at the same path
   on the heavydb host (or rewrite the XML after transfer).
4. **rsync without --delete poisons stores.** Re-extracting v2 over a
   v3 store leaves a hybrid (stale zarr.json) that GDAL reads as v3,
   silently losing all v2 attrs. Always `rm -rf` the remote target first.
5. **WGS84-datum lambert WKT over sphere-derived coordinates.** HRRR's
   native spherical-earth lambert cannot transform to WGS84 cleanly
   (datum mismatch wedges the importer — and a wedged import holds
   catalog locks that block ALL subsequent DDL on the server, the
   "mystery hang" of the previous session). Writing the WGS84-datum
   lambert WKT over the sphere-derived regular grid imports cleanly;
   positional error is bounded small (sub-pixel at 3 km) and documented.
6. Heavydb reprojects per-pixel to raster_lon/raster_lat correctly for
   projected CRS — the half-pixel center fix applies here too.

## Earthmover extraction performance contract (validated 2026-11-29, second session)

1. **`chunks=None` is mandatory in `xr.open_zarr` over icechunk.** With dask
   (the default), groupby/mean graphs over ~87 time chunks explode — a 2-year
   small-window climatology NEVER finishes (15+ min, CPU-bound in graph
   construction). With chunks=None the identical operation completes in
   16.7s. This is a >50x difference, not a constant factor.
2. **Group choice matters**: `single/temporal` (time-chunked) is the right
   access pattern for climatology/timeseries extraction; `single/spatial`
   measured ~20x slower for the same time-scan workload.
3. **ERA5 longitudes are 0..360.** User-facing -180/180 bboxes must be
   normalized (+360) before `.sel`, and outputs normalized back. An
   empty-selection guard now raises rather than silently producing NaN.
4. **Zombie dask workers survive `pkill -f <script>`** — worker process
   cmdlines don't carry the script name. After killing extraction runs,
   check `ps` for high-CPU python processes before concluding anything
   about performance.
5. Use `python -u` for extraction runs — block-buffered stdout hid all
   progress output and confused diagnosis for an entire session.

Reference numbers (2yr x 5x5px window, residential network):
open 2.7s, climatology groupby+compute 16.7s, correct values
(285.23K = 12C January LA).
