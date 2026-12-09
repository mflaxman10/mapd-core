# AGENTS.md — heavydb-internal (heavyai fork + firescore geo work)

Operational knowledge for this fork. Read before touching raster/geo import
paths or deploying to heavydb-smoke / maraathi.

## Smoke host access — IP MOVES, do not assume the doc's IP

- AWS instance `heavydb-smoke` (`i-0e6b811f6dd4a5b0e`, c7i.4xlarge,
  us-east-1, acct 474668419463). **Public IP is reassigned on every
  stop/start — it is NOT an Elastic IP.** It was 54.81.154.196, then a
  2026-11-26 relaunch moved it to **3.93.54.114** and switched the
  authorized keypair to `~/.ssh/firescore_keypair.pem` (id_ed25519
  rejected). A "smoke host down" SSH timeout means **the IP moved** —
  `aws ec2 describe-instances --region us-east-1 --filters
  "Name=tag:Name,Values=heavydb-smoke"` for the current PublicIpAddress
  before anything else. `~/.ssh/config` maps the bare IP → ubuntu +
  firescore_keypair.pem.
- The `production-lineage` build tree is
  `~/heavydb-geo-literal-src` on branch `geo-literal-test` (NOT
  `~/heavydb` — that's the NVIDIA/H3 lineage tree). Build via
  `~/build-geo-literal.sh` (docker, deps image
  heavydb-deps-pdal284-ubuntu22.04) → `~/heavydb/build-render`;
  incremental ~4min for small C++ changes; `progress.json` +
  `build-geo-literal.log` report state.
- Porting a commit from this repo: `git format-patch` + scp + `git am`
  on the box — the trees' parquet/archive files were byte-identical to
  production-lineage base `5db92ab297` on 2026-12-01, so patches apply
  clean. (`be07d9beb0` landed as `392be6914` there.)

## Fork divergence — critical

- The heavydb-smoke host tree (`~/heavydb`) is the **NVIDIA/H3 lineage**;
  this repo is the **heavyai lineage**. They are NOT file-interchangeable.
  Never copy whole files between them — compare and port hunks. (2026-11-29
  incident: host `RelAlgTranslatorGeo.cpp` overwritten by the internal
  version, requiring reconstruction from git HEAD + patches.)

## Zarr raster import — validated conventions (2026-11-29)

End-to-end validation details live in `GEOZARR_RASTER_HANDOFF.md`. Core facts:

- Raster import converts rasters to **point tables**: one row per pixel.
  Rows = pixels — full Sentinel-2 tiles at 10m are untenable (120M rows);
  clip or use coarse resolution groups.
- **Point column naming is coupled to CRS presence**: dataset WITH crs
  demands `raster_lon`/`raster_lat` DOUBLE (AUTO reprojects to WGS84);
  WITHOUT crs demands `raster_x`/`raster_y` SMALLINT (pixel indices).
  `raster_point_transform='file'` yields geotransformed coords
  (e.g. UTM meters) even without CRS — useful intermediate shape.
- Band columns: uint16 arrays → INT (SMALLINT rejected). Strict names/types,
  but errors are informative — iterate.
- heavydb enumerates zarr subdatasets as bands; 1D coordinate arrays (x/y)
  are correctly excluded.
- **Never write a lone data array at the zarr root** — GDAL's zarr driver
  opens it directly as the main dataset and exposes NO subdatasets, so
  heavydb parses no band names and every raster_import_bands reference
  fails ("Specified import band name ... not found"). Band arrays must be
  nested in a subgroup (`bands/band1` → import as `_bands_band1`) or share
  the root with a sibling band. Single-array-at-root is the ONLY failing
  shape: v2/v3, zstd/blosc/none, any scale/chunking all import correctly
  otherwise (validated to 4.19M rows, 2026-12-02).
- COPY syntax: `COPY t FROM '/path/store.zarr' WITH (source_type='raster_file');`
  Paths must be under `--allowed-import-paths` — checked per chunk file.

### Georeferencing recipes (empirically derived — attributes alone are IGNORED)

- **zarr v2**: x/y 1D center-coordinate arrays in group + `_ARRAY_DIMENSIONS`
  `["y","x"]` on band arrays + `_CRS: {"wkt": ...}` per band.
- **zarr v3**: same but `dimension_names=[...]` native array metadata instead
  of `_ARRAY_DIMENSIONS` attrs.
- GDAL never reads `transform`/`geotransform`/`crs_wkt` plain attributes.

### Compression / codecs

- blosc-zstd decodes fine in the static libgdal (validated with EOPF chunks).
- **LZW is NOT a zarr codec** — kerchunk over LZW COGs fails
  (`imagecodecs_lzw not handled`). Deflate/zstd COGs work byte-exact.
  Any ingest pipeline feeding this ecosystem must write deflate or zstd.

### EOPF (ESA Sentinel zarr distribution)

- Public anonymous zarr v2 at data.eodc.eu; STAC stac.core.eopf.eodc.eu.
  Layout: `measurements/reflectance/r{10,20,60}m/<band>` + x/y coords,
  blosc-zstd, consolidated `.zmetadata`.
- CRS only as `horizontal_crs_code` in root metadata — NOT GDAL-visible.
  Inject `_CRS` into `.zattrs` when mirroring, or accept raster_x/y + SQL-side
  transform. Kerchunk refs can wrap remote chunks byte-exact with `_CRS`
  injected — zero-copy scene materialization.
- heavydb COPY rejects `/vsicurl/` paths at local-filesystem validation
  (patch applied on host 2026-11-29 in `Utils/DdlUtils.cpp` — port status
  tracked in handoff).

## Band mapping: ALWAYS use raster_import_bands explicitly

zarr array enumeration order is host-filesystem-dependent (readdir order,
neither alphabetical nor insertion order — differs across systems/copies).
Detected band names are underscore-prefixed (`/b02` -> `_b02`). COPY maps
bands to table columns POSITIONALLY in enumeration order, so default imports
silently permute band data. Mitigation (verified): always COPY with
`raster_import_bands='_b02,_b04,...'` in exact column order using the
underscore-prefixed names. Never rely on default enumeration.

## Operational traps

- **Never run large raster imports concurrently with builds** — 2026-11-29:
  3.3M-row network import + parallel link bricked heavydb-smoke for 30+ min
  (sshd starvation). Serialize heavy operations or cap build parallelism.
- Never write remote scripts via ssh heredoc — write locally, scp.
- Server restart: `~/start-smoke.sh` on the host; whitelist config lives there.

## Verification

```
python3 Tests/zarr_raster/make_fixtures.py /tmp/zarr_fixtures   # needs python zarr
Tests/zarr_raster/run_tests.sh <heavysql> /tmp/zarr_fixtures
```

Validates row counts, band values, v2/v3 georeferencing, and the
CRS/point-naming coupling end-to-end through COPY.

## Climate extraction — canonical tooling (Tests/climate/)

- **`extract_climate.py` is the ONE canonical extractor** — units-aware
  (CF attrs, never hardcoded conversions), registry-driven, emits
  DDL+COPY SQL matching its parquet schema exactly. `extract_era5_climatology.py`
  is the original single-purpose script, kept for reference only.
  There was once a divergent copy in `tools/` — do not resurrect it.
- Deployed copy on maraathi: `/data/heavyai/climate/extract_climate.py`
  with its own uv-managed python3.12 venv at `/data/heavyai/climate/venv`
  (system python3.10 is too old for icechunk). Deploys are plain scp.
- Registry covers: era5 (earthmover), hrrr/gfs/gefs/imerg analysis,
  ecmwf-aifs-single + dwd-icon-eu forecasts, cmip6 (virtual store,
  needs `--group` model/scenario). NOT covered: `-virtual` dynamical
  cubes (virtual chunk auth unwired), ENS cubes (need member-aware
  semantics), HRDPS (lambert but different projection than HRRR),
  icosahedral ICON (unstructured mesh — different machinery entirely).
- Forecast cubes (`time_structure: "forecast"` in the registry) support
  mean mode ONLY: latest init_time <= window start, valid-time lead
  window. timeseries/climatology are ill-defined for init x lead cubes.
- Performance contract, learned the hard way: `open_zarr(..., chunks=None)`
  — dask-over-icechunk is pathologically slow (15+min vs 17s for the
  identical operation); compute() the small spatial subset BEFORE
  groupby/resample; use the temporal group for ERA5 (`single/temporal`,
  ~20x faster than spatial).
- ERA5 native longitudes are 0..360 — the extractor normalizes bbox in
  and coords out; do not bypass this with raw xarray work.

## Geo comparison contract — adopted doctrine (2026-12-02)

Adopted from cuGeo's testing doctrine. Every geosql conformance test in
this repo compares by these rules, and every fast path is reviewed
against them:

- **Exact where the contract is exact**: copied input coordinates,
  integers, text, counts, NULL and EMPTY behavior, types — and
  **boolean predicate verdicts** (ST_Contains/Intersects/Within/...).
  A predicate answer is the exact answer for the input coordinates,
  not inherited floating-point rounding.
- **Stated tolerance for constructed coordinates** — intersections,
  buffers, unions, crossings: compare within a declared small
  tolerance, never bit-for-bit, and never shape a kernel or plan to
  reproduce a reference's rounding. A difference within tolerance is
  not a defect. (Precedent: the DGGS 16/17 validation — the sole diff
  was 2.6e-14 deg of float non-associativity, not a defect.)
- **One quantity, one engine**: a computed quantity must not depend on
  which plan or path evaluates it (the D6 geodesic planar/geographic
  bug was exactly this failure).
- **Oracle independence**: expected values come from stored reference
  outputs (PostGIS capture, sealed manifest) or an independent exact
  model — never from the code under test, never hand-edited. See
  `Tests/geo/boundary_oracle/`.
- **Reference divergence is data, not noise**: where heavydb's answer
  differs from the reference within exact semantics, record it as a
  cataloged divergence with its exact-truth answer — do not silently
  rebaseline, do not assume the reference is correct (references crash,
  read out of bounds, and return definition-violating results).
- **Shortcut by proof, verified by differential**: a fast path is
  admitted by a proof over prepared facts (boxes, fragment metadata),
  never by a tolerance; every fast path ships with a force-off mode
  and a differential test asserting identical results both ways.
- **Rows before aggregates**: join/predicate tests compare full result
  rows including duplicates and NULLs before any count — counts hide
  multiplicity bugs.
- **OGC over PostGIS on disagreement**: where the reference and the OGC
  spec disagree, follow OGC. Chiefly invalid input: an invalid fixture
  (collapsed ring, zero-area, self-touching) is outside the spec's
  semantics, so PostGIS's computed answers carry no authority — and can
  be self-contradictory (deg.point_ring: touches=TRUE while
  intersects=FALSE and disjoint=FALSE). Expected rows for invalid
  fixtures are tagged `invalid` and classified `invalid-input`, counted
  apart from scored rows; a refusal or a computed answer are both
  acceptable outcomes.

## DGGS computed-geo bounds — SOLVED, in production (2026-11-30)

The earlier negative result (bounds-guard `5cb5b843c` neutral-but-ineffective;
see git history) is superseded. The fix shipped in three layers:

- **Layer 0**: fused scalar bitcode UDFs `H3/S2/A5_CellXMin/XMax/YMin/YMax(cell)`
  — bounds straight from the cell id, no geometry materialization.
- **Layer 1**: v3 `_dyn` views project `xmin/xmax/ymin/ymax` plain-DOUBLE
  columns computed by those UDFs; frontend emits viewport bbox predicates
  against them (immerse-rastermap `7173f6d`). Production-proven on dashboard
  675: "310 of 69,987" viewport-filtered rendering.
- **Layer 2**: translator fusion in `QueryEngine/RelAlgTranslatorGeo.cpp` —
  `ST_XMax(H3_CellToBoundary_POLYGON(c))` (and XMin/YMin/YMax × H3/S2/A5)
  transparently rewrites to the fused UDF at RA translation. Key mechanism:
  `QueryPlanDagExtractor` decomposes constructor operands into lower project
  nodes, so fusion MUST look through simple projections — direct-operand
  matching never fires. 16/17 validated (sole diff 2.6e-14 deg, float
  non-associativity). Branch `dggs-bounds-layer2` on github mirror.

**Production state**: maraathi runs `/data/heavyai/install-render-20261130-geoliteral`
(geo-literal stack: Layer-2 fusion + D5 pruning + D6 geodesic + D14 literal/computed
geometry serialization, validated end-to-end 2026-11-30; see ledger D14 deploy section).
Older reference: `install-render-20261130-fusion` (Layer-2 binary, additive over `cc448b9a7`). Hand-written SQL over dyn views
now just works — `SELECT ST_XMax(H3_CellToBoundary_POLYGON(cell_id))` returns
bit-identical to `H3_CellXMax(cell_id)`. Relaunch with
`HEAVYAI_INSTALL=/data/heavyai/install-render-20261130-fusion bash /data/heavyai/run-heavydb.sh`.
Do NOT redeploy the older `install-render-20261130-bounds` or `curlfix` installs.

Physical-column paths unaffected throughout — verified at every layer.

## Extraction pipeline regression matrix

`Tests/climate/extraction_matrix.py` — 9-case end-to-end matrix through the
maraathi production endpoint (modes, multi-var, forecast cubes, error paths).
Validated 9/9 green 2026-11-30. Run on maraathi after any extractor/endpoint
change. Harness gotchas: heavydb single-column output has NO pipe
separators; heavysql splits input on newlines not semicolons.

## DGGS bounds UDFs (Layer 0 complete for H3+S2, validated 2026-11-30)

- `H3/S2/A5_CellXMin/XMax/YMin/YMax(cell)` — constructor-fused bounds as scalar
  bitcode UDFs, output bit-comparable to ST_XMin/... over the constructor polygon
  without materializing geometry. Validated 8/8 (H3+S2): containment x30 random
  global points, hierarchy child-in-parent, invalid-cell null. Harness:
  `Tests/geo/test_dggs_bounds_udfs.py` (scp to smoke host, run against test
  instance). Lineage: github `mflaxman10/heavydb-internal` branch
  `dggs-bounds-layer0` (tip cc448b9a7-ish; smoke host tree is the build source).
- H3 vertex port is verbatim v3.7.1 (faceIjkToVerts/PentToVerts, downAp3/downAp3r,
  adjacentFaceDir, edge-crossing intersections, pentagon overage chain) with
  bounds accumulation replacing GeoBoundary arrays. `_downAp3/_downAp3r/
  adjacentFaceDir/_v2dIntersect/_v2dEquals` were NEVER in the original port —
  geoToH3/h3ToGeo don't need them; check for commented-out dependencies before
  assuming the port is complete.

## Extension-function registration rules (learned the hard way)

- Helper functions must be plain `DEVICE ALWAYS_INLINE` detail functions
  (optionally namespace-wrapped like s2_detail). NEVER mark a helper
  EXTENSION_NOINLINE — the bitcode registration scan treats every
  EXTENSION_NOINLINE symbol as a SQL function, and a bad one can break
  registration of the good ones around it.
- The bitcode build is ONE concatenated translation unit: two headers defining
  the same symbol/namespace collide even if each is self-contained. A5Boundary
  Device.hpp duplicates a5dev::detail + a5dev constants from A5Device.hpp —
  resolved by renaming its entire outer namespace to a5bd. Self-contained port
  headers must carry unique outer namespaces by design.
- Boot-log noise `unknown type_name=uint32_t/uint64_t` during extension
  registration is pre-existing and benign for int64/double UDFs but indicates
  the signature parser's type vocabulary is narrow.

## cuGeo bridge GPU contention trap (2026-12-04)

- Multiple heavydb processes on one GPU starve the cuGeo SDK: each
  heavydb reserves a large default GPU buffer pool, leaving too little
  for `index_prepare`/distance-kernel allocations → ops fail with
  status `CUGEO_GEOMETRY_CUDA_CAPACITY` ("fragment CUDA submission
  failed" / "distance pair launch failed") that looks like a code bug.
  Fix: launch the cugeo test instance with
  `--gpu-buffer-mem-bytes 536870912` (512MB is plenty for TF tests) —
  frees ~all of its reservation for SDK use.
- When investigating "fix not working" on maraathi, enumerate GPU
  holders FIRST: `fuser -v /dev/nvidia*`. Parallel sessions launch
  install-cugeo-vN instances that grab the card.

## Smoke-host operational traps (each cost a cycle or more)

- **ssh process survival**: `nohup cmd &` inside an ssh one-liner still dies
  with the session — and `A && B &` backgrounds the WHOLE chain, so a trailing
  validation step can kill the launch before it detaches. Only reliable form:
  separate the launch into its own ssh call using
  `(setsid nohup cmd < /dev/null > log 2>&1 &)`.
- **heavysql**: `-q` is QUIET not query. Pipe SQL via stdin WITH trailing
  semicolon ("Missing semicolon" error otherwise). Quiet mode prints no
  headers — result values are line 0, pipe-separated; single-column output
  has no pipes. Multi-line statements ACCUMULATE across newlines until a semicolon — so DROP/CREATE pairs need explicit semicolons or they merge into one broken statement, and flattened single-line DDL over ~4096 chars truncates mid-token (heavysql line buffer). Apply DDL as multi-line input ending in a semicolon. (Corrects the earlier wrong note; disproved live during the v3 view deploy 2026-11-30.)
- Build cadence: incremental builds touching only ExtensionFunctions bitcode
  recompile the cuda_mapd_rt target first — failure shows within ~3min,
  success completes in ~5-7min. Progress at ~/build-bounds-fix-progress.json.
- Test-instance boot takes ~30-60s (extension registration scan) before
  thrift answers — connection-refused in the first 20s is normal, not a crash.

## DGGS nesting truth table (measured, not assumed — 2026-11-30)

- **S2 nests exactly** — strict child-in-parent containment holds (quadtree
  subdivision in parameter space).
- **H3 does NOT nest**: only the center child is fully contained; vertex
  children straddle parent edges. Measured res3→res4 over 25 random global
  samples: only 56% exactly contained, worst bulge 26.6% of parent span.
- **A5 does NOT nest** (pentagons cannot tile with smaller pentagons).
- Consequence 1 (testing): strict-containment oracles are wrong for H3/A5 —
  use center-containment + span-shrink.
- Consequence 2 (architecture): bbox bounds UDFs are unaffected — each cell's
  bbox contains ITS OWN geometry (containment x30 passes all systems), so
  per-cell bbox filtering is exact. But any pruning logic that assumes a
  parent's bounds contain its descendants is wrong for H3/A5 — e.g. a future
  hierarchical spatial index must pad parent bounds or accept approximate
  pruning with a correctness escape hatch.

## Smoke-host instance management — traps that cost a full debugging day (2026-11-30)

- **Co-tenancy port map (2026-12-01)**: the host runs parallel test instances
  (geo-literal on `/tmp/hdbtest-data`, splat-fdw on `splat-fdw-data`). Every
  heavydb binds FOUR listeners — thrift `--port`, `--http-port`,
  `--http-binary-port` (default 6276), and its spawned calcite child on
  `--calcite-port` (default 6279). Two instances on default flags collide on
  BOTH 6276 and 6279; the calcite collision kills the survivor's planner
  socket → `socket open() error: Connection refused` → SIGABRT (the "silent
  calcite death" of issue #4). `run-geo-literal-instance.sh` now uses
  16274/16276/16278/16279; splat-fdw uses defaults + 16474/16478. Residual:
  their deploy does `pgrep -x heavydb | xargs -r kill` host-wide — kills our
  instance regardless of ports; needs scoped kills on their side.
- **ssh strips the JSON quotes in `--allowed-import-paths=["/tmp"]`** when the
  command passes through ssh→bash→setsid layers — heavydb then dies instantly
  at startup with "Configuration value malformed". Every silent instance
  death in the Layer-2 saga traced to this. NEVER inline the flags in ssh
  commands — use `/home/ubuntu/run-smoke-instance.sh <install-dir>` on the
  smoke host (exists now, quotes preserved in the script body).
- **`pkill -f install-layer2vN` NEVER matches anything** — instances launch
  with relative `./bin/heavydb` cmdline, so the install path doesn't appear
  in /proc/pid/cmdline. The result: the ORIGINAL instance survives every
  "restart", and all probes silently hit the stale binary — the fusion was
  never broken, it was simply never the binary answering. Kill by explicit
  pid from `pgrep -f "heavydb --data"` or by port owner instead, and verify
  death before relaunching. **Recurring trap — bit again 2026-12-05**: a
  `pgrep -f "install-p32-boundary/bin/heavy[d]b"` kill silently matched
  zero (relative cmdline), the relaunch died on port bind, and the stale
  jar produced a false "rule doesn't fire" hunt. Canonical recipe:
  enumerate the port holder with `ss -tlnp 'sport = :26274'` AND any
  `pgrep -f "data /tmp/p32-data"` pids, kill the explicit list (heavydb
  pid AND its calcite java child), confirm the port is free, then
  relaunch and verify `/proc/<newpid>/exe` is the fresh binary.
- **Killing heavydb does NOT kill its calcite Java child reliably.** The
  orphaned `-jar .../calcite-1.41.0-SNAPSHOT-jar-with-dependencies.jar`
  process keeps port 6279 and the next heavydb silently reuses it, so planner
  jar changes can appear totally ineffective even with a brand-new heavydb
  binary. On every restart, kill the matching java child too (parent pid or
  jar path), verify both processes died, then relaunch. This cost a full D5
  validation cycle on 2026-11-30.
- heavydb verbose logging is `--verbose` (maps VLOG→DEBUG1), NOT glog-style
  `--v=1`. Even then, VLOG probes in the translator did not reach the log in
  practice — behavioral validation (query results) is the only reliable
  proof; treat log-based verification as best-effort.
- Foreground runs diagnose startup failures in seconds (`timeout 12 ./bin/
  heavydb ... | tail`) — heavydb reports config errors clearly on stdout,
  which background redirects swallow. First reflex when an instance won't
  come up.

## DGGS constructor fusion (Layer 2 validated 2026-11-30, 16/17 green)

- `ST_XMin/XMax/YMin/YMax` over `H3/S2/A5_CellToBoundary_POLYGON(x)` now
  rewrite to the constructor-fused UDFs at translation time
  (RelAlgTranslatorGeo.cpp, branch dggs-bounds-layer2). The rewrite is
  transparent — hand-written SQL over dyn views just works now.
- **QueryPlanDagExtractor decomposes constructor operands** — the operand
  reaches translation as a bare RexInput into a lower project node, never
  as a direct constructor call. The fusion's look-through resolves
  project→expression at the input index; any future constructor-family
  fusion MUST replicate this or it will silently never fire.
- Bit-exactness contract honestly stated: 'within float noise' — one oracle
  cell differed at 2.6e-14 degrees (vertex computation paths are not
  operation-order-identical). Irrelevant for viewport filtering since bbox
  predicates are inequalities.
- Harness: `Tests/geo/test_layer2_fusion.py` (scp to smoke host, run
  against the instance on 16274). Constructor names in calcite carry the
  `_POLYGON` suffix; the operators take exactly one integer operand.

## Geo literal/computed-geometry (D14) — VALIDATED GREEN, pre-production (2026-11-30)

The first safe slice is fully validated. Branch `geo-literal-nesting` on
`/Users/mflaxman/heavydb-layer2` (tip `97db591501`+harness commits), validated
package commit `3b36a8e82d`. Full measured outcomes in
`docs/geo-review/phase2-defect-ledger.md` (D14 resolution + expansion + GPU sections).

- Probe harness: `Tests/geo/test_geo_literal_nesting.py` — 38 probes covering
  physical compressed/uncompressed, literal constructors all shapes incl.
  multipart, GEOS constructors, measurements/predicates over computed geometry,
  compression independence, nulls, `_dyn`-view serialization (the original
  production-crash shape — now correct). Crash-aware: liveness check after
  every probe, `--include REGEX` filter, orders safe probes before dangerous ones.
- Validation matrix: 38/38 green on CPU-only build AND render build (smoke);
  GPU kernel codegen validated green on maraathi isolated instance.
- **ST_AsText is a CPU-only extension** (`__cpu_` suffix in EXPLAIN IR) — there
  is no GPU serializer. The GPU-exercised surface is bitcode geo predicates/
  measurements (ST_Distance etc.), which DO compile geometry expressions into
  GPU kernels. GPU validation means verifying those, not ST_AsText.
- Root causes fixed (all confirmed by measurement): direct constructor pointers
  misinterpreted as chunk iterators (array_buff/array_size on raw data),
  noop same-SRID transforms dropping the size half of the pointer+size pair,
  H3 constructors never validating input cells, Calcite placeholder INTEGER
  return types blocking valid nesting.

## Smoke-host build/test environment — optimized layout (2026-11-30)

- CPU-only iteration builds for CPU-only geo work: `~/build-geo-literal-cpu.sh`,
  build dir `~/heavydb/build-cpu-geo` — ~11 min clean, ~2 min incremental.
  Render builds: `~/build-geo-literal.sh`, build dir `~/heavydb/build-render` —
  incremental ~4 min when only bitcode/headers change.
- Persistent ccache + Maven mounts are in `dev-tools/scripts/build-heavydb.sh` —
  do not remove those flags; they are why rebuilds are fast.
- Timestamp discipline matters: a fresh git worktree defeats make object reuse
  because all mtimes change. Backdate unchanged files, touch only intended ones.
- Install/run tooling on smoke host: `install-geo-literal-package.sh <build-dir>
  <state-file>` extracts newest package; `run-geo-literal-instance.sh
  <install-root>` launches on 16274 with correct JSON quoting. Both parameterized,
  no hardcoded install paths.
- **GEOS is a runtime dlopen, not shipped in packages**: constructors like
  ST_Buffer/ST_Intersection fail with "Failed to load GEOS library" unless
  libgeos_c.so is findable. Smoke host: extracted to `/home/ubuntu/geos-lib/`
  (from deps image `/usr/local/mapd-deps/lib/`), wired into the run script's
  LD_LIBRARY_PATH. Maraathi: system libgeos exists, no workaround needed.

## :lerc deps image + LERC-capable libtiff (2026-12-01)

- `heavydb-deps-pdal284-ubuntu22.04:lerc` adds native LERC COG reads:
  `tiff-4.7.2` rebuilt with `lerc=ON`+`libdeflate=ON` (apt
  `liblerc-dev`/`libdeflate-dev` inside the container — it HAS net),
  then `libLERC.a`+`libdeflate.a` objects merged into `libtiff.a` so
  the static `-ltiff` link resolves Lerc/deflate syms. libgdal.a is
  the STOCK build-off copy — do NOT build gdal with
  `GDAL_USE_TIFF_INTERNAL=ON`: internal tiff+geotiff symbols collide
  with mapd-deps `libgeotiff.a`/`libtiff.a` at heavydb link
  (multiple-definition `_TIFF*`/`GTIF*`). GDal-side LERC alone can't
  decode GTiff LERC anyway — the codec lives in libtiff.
- Build with `IMAGE=heavydb-deps-pdal284-ubuntu22.04:lerc bash
  ~/build-geo-literal.sh` (IMAGE now env-overridable). Package landed
  as `heavyai-...-392be69143-lerc-ubuntu22.04-x86_64-render.tar.gz`,
  uploaded to s3 `system/heavydb-builds/` and deployed at maraathi
  `/data/heavyai/install-lerc-20261201/` (run-heavydb.sh default).
- Backup copies inside image: `/tmp/libgdal.a.nolerc`,
  `/tmp/libtiff.a.orig`, `/tmp/libtiff-lerc.a.keep` (lerc2 container
  layer — gone after rm; rebuild from build-lerc.sh history if lost).
- **Test-instance port discipline**: heavydb binds FOUR ports —
  `--port`, `--http-port`, `--http-binary-port` (6276), `--calcite-port`
  (6279). The other session's instances hold 6276/6279 defaults, so a
  test instance needs all four overridden (used :26274/26276/26278/
  26279). "another HeavyDB server instance is already using data
  directory" after a crash = stale `heavydb_pid.lck`/`lockfiles/` in
  the data dir — delete and relaunch. `--allowed-import-paths` must
  whitelist local COPY sources.
- **Parallel builds race the same `build-render` dir + shared log** —
  check `pgrep -af build-geo-literal` before launching; a foreign
  build's dev.sh rewrites `logs/heavydb.log` mid-link and produces
  phantom failures.
- **maraathi `firescore-api/api.py` was clobbered back to
  pre-hardening TWICE (2026-12-01 ~06:57 and ~07:31)** — a concurrent
  process/session rewrote it (uvicorn restarted on the reverted file
  both times; ensure endpoints went 404 while rasters still linked
  fail-open). `api.py` is UNTRACKED in the /data git repo — there is
  no committed fallback. Full snapshots exist as `api.py.bak-*`;
  `bak-pre-lerc` is the last complete state (restore + re-apply
  OK_CODECS-LERC if it recurs — leaf-dedup is already in the backup).
- **Import-recovery live-fired on production 2026-12-01**: `kill -9`
  on :6274 at t≈1.5s into a 140MB async import → transport error →
  `recoverImportSession` rode out the ~45s restart, re-minted,
  retried, table landed exact-row-count. Session-kill mechanics:
  `SHOW USER SESSIONS` display ids are NOT the raw TSessionId
  `thrift disconnect()` wants, and the webserver never exposes the
  raw sid — a real restart is the only practical live-fire.
- **`firescore-data` S3 versioning is ENABLED** — mirror-gc deletes
  are markers only; reclaim needs a noncurrent-version lifecycle
  rule or versionId-aware deletes.
- **Raster import requires EPSG:4326 sources** — `import_geo_table`
  rejects "overridden SRID invalid (must be 4326)" on UTM/compound
  CRS (e.g. USGS 3DEP NAD83+NAVD88 COGs). The FT/livelink path
  handles them fine (FDW transforms on scan).

## Maraathi GPU facts (2026-11-30)

- NVML is broken box-wide (kmod 595.84 vs userspace 595.99 — driver updated
  without reboot) but the CUDA driver API works fine for new processes
  (cuInit rc 0). nvidia-smi failing does NOT mean CUDA is down. Matching
  userspace libs live in `/data/nvidia-595.84/lib` — production run script
  already handles this.
- Isolated test instances are safe on maraathi: CUDA contexts are per-process,
  small probes don't threaten production. Validated pattern: separate data dir
  in /tmp, ports 1627x, replicate the Vulkan-ICD pinning + NVML workaround from
  run-heavydb.sh. Template: `/data/heavyai/run-geo-literal-test.sh` alongside
  install `/data/heavyai/install-geo-literal-test/` (currently stopped).
- GPU memory query without NVML: python ctypes cuInit/cuMemGetInfo_v2.

## D6 geodesic SRID fix — VALIDATED (2026-11-30)

Omitted SRID on ST_GeogFromText now normalizes to 4326: bare and explicit-4326
forms are bit-identical at 111226.2934221906 meters geodesic (was planar
degrees = 1 before the fix). Probe pair pinned in the geo literal harness era;
rerun when touching constructor translation.

## Production source of truth — CAPTURED in git (2026-11-30)

The production binary source (previously fragile uncommitted state on the smoke
host tree) is now committed as branch **`production-lineage`** on the mirror
(mflaxman10/heavydb-internal), commit `5db92ab297` on top of `cc448b9a7`.
Contents: smoke host `~/heavydb` exact state — D5 union-pruning planner rule,
Layer-2 fusion translator work, raster/vsicurl patches, DdlUtils fix, D14
geo-literal overlays — byte-verified 11/11 against the host, plus the three
validation harnesses under Tests/geo/.

Operational rules going forward:

- Any production deploy must be built from a COMMITTED state of
  `production-lineage` (or a descendant). No more uncommitted production truth.
- After any hunk-level patch session on the smoke host tree, replicate the
  change onto `production-lineage` and push before deploying.
- The smoke host tree itself remains on `feat/rf-knife-edge-diffraction` with
  the same content uncommitted — do not "clean" it; the tree state and the
  branch are now redundant copies of each other.
- The geo-literal-nesting branch (other lineage in the same object store) is
  the validation/harness development line; production-lineage is the deploy
  line. They share content but not ancestry — port hunks, never git-merge.

## GeoParquet detect + s3 listing fixes — COMMITTED, BUILD BLOCKED (2026-12-01)

Two heavydb correctness fixes committed on `fix/geoparquet-detect-crash`
(`be07d9beb0`, worktree at `~/heavydb-geofix`, branched off
`production-lineage` — merge/port hunks onto production-lineage before
deploying, per the rule above):

1. **`detect_column_types` SIGABRT on WKB GeoParquet** —
   `LazyParquetChunkLoader.cpp` preview path types geo columns from the
   footer kv-metadata but builds only the logical chunk; the scan geo
   encoder CHECK-fails `chunks.size() == physical_cols+1` (1 == 2).
   Fix: new `ParquetDetectGeoEncoder.h` — detect emits one string per
   row into the TypedParquetDetectBuffer (WKT passthrough, WKB hex so
   sample rows stay valid UTF-8; sample rows DO reach the thrift
   response). Client-side guard also shipped in the webserver
   (footer probe → 422), so the crash vector is closed either way —
   the C++ fix removes the guard's fail-open edge (probe stat/read
   failures) and makes `descOverride` optional rather than required.
2. **`S3Archive::init_for_read` prefix listing** — a single-file url
   `s3://b/key` swept up `key.schema.json` sidecars (arrow-opened as
   parquet → "magic bytes"). Fix: non-directory urls keep only the
   exact key or `key/…` descendants; skipped keys LOG(WARNING).

Regression: `Tests/livelink/ensure_matrix.py` (deployed
`/data/heavyai/tests-livelink/` on maraathi, run on-box) — 11/12 green
on current production; the exact-key case is red until this build
lands. Build flow: sync the branch to the smoke host `~/heavydb`
tree, `~/build-geo-literal.sh`, package via
`install-geo-literal-package.sh`, then the standard maraathi install.
Smoke host was unreachable 2026-11-30 (ssh timeout at 54.81.154.196) —
retry when it returns.

## Table-function + GEOS-linkage rules (tf_geo_union, 2026-12-01)

Mechanics for adding a SQL-visible system TF (worked example:
`QueryEngine/TableFunctions/SystemFunctions/GeoSetOpsTableFunctions.hpp`,
`tf_geo_union` — aggregate-style ST_Union over geo columns):

- **THE WHITELIST GATE (cost a full validation cycle 2026-12-01)**:
  registration is THREE steps, not two. `UDTF:` annotation +
  `TABLE_FUNCTION_HEADERS` gets the generated add() calls compiled —
  but `TableFunctionsFactory::add()` then **silently drops any
  compile-time TF whose stem name is absent from
  `whitelisted_table_functions[]`** in
  `QueryEngine/TableFunctions/TableFunctionsFactory.cpp` (~line 353).
  The list is alphabetical with a compile-time sorted+distinct
  `static_assert` — insert names in sorted position or the build fails.
  Symptom of a missing whitelist entry: generated `gen-cpp/add_*.cpp`
  contains the `add()` call, the binary carries the symbols, the
  calcite push reports no error — yet the function returns
  `No match found for function signature` alongside a whitelist member
  that resolves with `Cannot apply ... Supported form(s)`. `ct_` test
  TFs are never whitelisted — they only resolve when
  `g_enable_dev_table_functions` is set (dev/test instances).
- **TF output column names must not be SQL reserved words** — `ln`
  (natural log) broke `t(pt,ln,py)` aliases with `Encountered 'ln'`.
  Use distinctive names (`pts`/`lns`/`polys`).
- Registration = `UDTF:` annotation comment in a header appended to
  `TABLE_FUNCTION_HEADERS` in `QueryEngine/CMakeLists.txt` (system TFs
  gated by `ENABLE_SYSTEM_TFS`; `TestFunctions/` headers are test-only).
- Name/suffix conventions: `foo__cpu_` = concrete CPU impl
  (EXTENSION_NOINLINE); `foo__cpu_template` = CPU template
  (TEMPLATE_NOINLINE); `__generic_cpu_template` = both-ends generic.
  SQL-visible name is the stem (`tf_geo_union`).
- `T=[GeoPolygon, GeoMultiPolygon, ...]` template lists accept geo types;
  `Cursor<Column<T> x>` template cursors are valid. SQL call shape:
  `SELECT * FROM TABLE(tf_x(cursor(SELECT geom FROM t)))`.
- Generated `gen-cpp/TableFunctionsFactory_init_*.cpp` and `_add_*.cpp`
  TUs each #include the TF headers — EVERY function defined in a header
  gets one definition per TU. `EXTENSION_NOINLINE` = `extern "C"` →
  multiple-definition link failure. **Every header-defined TF must be a
  template** (`TEMPLATE_NOINLINE`, weak/COMDAT linkage dedupes) — even
  single-type signatures use `T=[GeoPoint]`. Concrete impls belong in a
  .cpp compiled into `query_engine_source_files` instead.
- `Column<GeoPoint>` elements are `Geo::Point2D` with `.x`/`.y` members —
  no `toCoords()` (only multi-component geo elements have it).
- Geo output sizing contract: `mgr.set_output_item_values_total_number(
  idx, total_points)` MUST be called BEFORE `mgr.set_output_row_size(n)` —
  it drives the output buffer allocation for variable-length columns.
- Input element access: `col[i]` yields the `Geo::` element
  (`Geo::Polygon` 2-level toCoords, `Geo::MultiPolygon` 3-level);
  output `col[i].fromCoords(coords)` returns `FlatBufferManager::Status`
  — check it (`!= Success` -> `mgr.ERROR_MESSAGE("..." + ::toString(status))`).
  Null rows: `col.isNull(i)` in, `col.setNull(i)` out.
- Generated `gen-cpp/TableFunctionsFactory_init_cpu_*.cpp` TUs are
  compiled+linked into the binary — native C++, NOT JIT bitcode. A TF
  that calls an unlinked library fails at heavydb/initheavy link time.

GEOS linkage model — do NOT `#include <geos_c.h>` and call directly:

- `libgeos_c` is NEVER linked into the binary and NOT bundled in
  packages — it's an optional runtime dep, system-installed on target.
- `GeosRuntime.cpp` compiles to `GeosRuntime.bc` (JIT); the executor
  resolves GEOS symbols after `getPermanentLibrary()` loads the DSO
  globally. `Geospatial/GeosValidation.cpp` dlopens it lazily (RTLD_LOCAL)
  with its own pfn table.
- Native TF/host code must follow the same contract: `dlsym(RTLD_DEFAULT,
  sym)` first (works once the JIT has loaded GEOS), else
  `dlopen(g_libgeos_so_filename->c_str(), RTLD_NOW|RTLD_GLOBAL)` — that
  extern lives in GeosValidation.cpp. Resolve all needed symbols once
  under `std::call_once`; return a controlled ERROR_MESSAGE when GEOS
  is unavailable. Canonical implementation: `geos_api()` in
  GeoSetOpsTableFunctions.hpp.
- C API naming trap: it's `GEOSGeom_getCoordSeq_r`, NOT
  `GEOSGeomGetCoordSeq_r` (the `Get` family is inconsistent).
- `GEOSUnaryUnion_r(ctx, collection)` does NOT consume its argument —
  destroy the collection after; the returned geometry is separately owned.

## TF exception + flatbuffer-output rules (crash-hunted 2026-12-01)

- **NO EXCEPTION MAY ESCAPE A TF BODY.** The generated
  `call_table_function` dispatch stub has no unwind tables — an
  exception crossing it terminates the process via `std::terminate`
  (SIGABRT, "Interrupt signal (6)", no FATAL log, gdb bt shows
  `__gcc_personality_v0` → abort mid-unwind). This includes C++
  exceptions thrown by foreign C APIs: `GEOSGeom_createLinearRing_r`
  CAN throw `geos::util::GEOSException` out of libgeos_c (ring
  unclosed / <4 points). Wrap every GEOS-call section in try/catch
  inside the TF; `launchCpuCode`'s catch(std::exception) only sees
  exceptions that survive the stub — nothing does.
- heavydb `toCoords()` rings may arrive UNCLOSED — GEOS `LinearRing`
  requires first==last; close explicitly before constructing.
- **TF geo output columns are flatbuffer** (`usesFlatBuffer()` on the
  type — set for all geo-capable TF outputs in RelAlgExecutor ~5467).
  The three codegen paths that consume geo operands
  (`codegenFunctionOper` ST_* fns, `codegenGeoOperator` GeoOperators,
  `codegenGeoArgs` GEOS ops) expect physical-column lvs
  (`physical_coord_cols` of them); a flatbuffer operand arrives as ONE
  lv and `array_buff` would reinterpret the flatbuffer header as a
  ChunkIter (wild pointer → SEGV). All three paths now throw a
  controlled codegen error on `ti.usesFlatBuffer()`. POINT is the trap
  case: it has 1 physical col, so a count-check alone can't
  distinguish flatbuffer from physical — must use `usesFlatBuffer()`.
- Consequence for usage: `SELECT u` over a TF returns WKT fine; all
  metric queries must go `CREATE TABLE m AS SELECT u FROM TABLE(tf)`
  or INSERT SELECT, then `ST_*(m.u)` — physical columns codegen the
  normal way. Implementing true flatbuffer-geo operands (extern "C"
  FlatBufferManager item decoders in the runtime + cast-args branch)
  is future work.
- CTAS/INSERT over flatbuffer output columns was untested territory —
  validate the write path before promising the materialization loop.
- **maraathi gdb**: `ptrace_scope` blocks `gdb -p` attach. Run heavydb
  UNDER gdb as a child, but ONLY with the launcher env
  (`VK_ICD_FILENAMES`/`VK_DRIVER_FILES` + `LD_LIBRARY_PATH`) — a bare
  gdb run lets the Vulkan loader scan system ICDs, pulls in
  libvulkan_lvp → libLLVM-15, and dies at startup on
  "CommandLine option registered more than once" — a completely
  different SIGABRT that cost a debug round.

## d5-stage is ON-DEMAND only (2026-12-02)

d5-stage (port 6474) stays DOWN between test sessions — it holds ~4.5GB of the
4090's 24GB, and that headroom is what lets cuGeo SF10-scale probes run beside
production. Start it only when needed:
`tmux new-session -d -s d5stage "bash /data/heavyai/d5-stage/run-d5-stage-d9union.sh > /tmp/d5stage.log 2>&1"`
Stop it when done: `kill $(pgrep -f d5-stage/data | head -1)`.
GPU tenant map + free memory: NVML via `LD_LIBRARY_PATH=/data/nvidia-595.84/lib`
python ctypes (host nvidia-smi is driver-mismatched and broken).

## IS NULL over computed geometry — SIGSEGV fixed (2026-12-02, layer2 dbd0c55d4c)

- `codegenIsNull` must never feed a computed-geometry llvm value to
  `array_is_null`: it reinterprets the value as a `ChunkIter*`, and constructor
  outputs lead with a malloc'd coords buffer, not a chunk iterator — coordinate
  bytes dereferenced as iterator fields, SIGSEGV even on one valid row.
  `SELECT ST_Buffer(poly, 1.0) IS NULL FROM t` killed the server, any input.
- Constructor outputs are never null in this engine (op failure = GEOS_OR_H3
  query error; null inputs materialize as empty-ish geometry, they do NOT
  propagate as null — a Phase-3 NULL-conformance divergence, not correct
  behavior). IS NULL over computed geometry now constant-folds to false.
- Regression: `Tests/geo/test_d15_isnull_constructor.py` in the layer2 tree —
  per-query server-liveness probes; physical-column null detection must stay
  green alongside. Verified 8/8 on smoke-host cpu build.
- Smoke-host bisect trap: `run-geo-literal-instance.sh` REQUIRES the
  install-root argument; bare invocation exits with usage — a bisect loop
  restarting into a dead instance reports false "crash" for every probe.
  Verify liveness before each probe. Use the CPU iteration build
  (`build-geo-literal-cpu.sh`, ~2 min incremental) for codegen-only changes;
  version string of local-edit builds carries the branch head commit, not the
  uncommitted edit.

## Smoke-host operational tooling — trap fixes deployed (2026-12-03)

- **`restart-geo-instance.sh` on the smoke host is THE way to restart the
  16274 test instance.** Bare invocation resolves the newest install dir
  (never dies on missing argument), kills the old server by exact cmdline
  match from inside a file-based script (pkill self-match is impossible —
  the pattern text is not in the script's own cmdline, unlike inline ssh
  one-liners), and gates on a real SQL liveness probe, exiting nonzero if
  the server never answers. Extra flags after `--`:
  `restart-geo-instance.sh -- --verbose` or a force-off flag. A probe loop
  can never again be poisoned by a silently-dead instance.
- `run-geo-literal-instance.sh` itself now also resolves the newest install
  when invoked bare, but prefer the restart wrapper.
- **`verify-heavydb-build.sh <install-dir>` is the frankenbuild gate**:
  strings-probes the binary for the feature strings its source claims
  (geo bbox pruning, both enable flags). The 20261203-093003 render build
  FAILED this gate — objects of mixed ages despite the version string
  claiming a single commit. Run it after every install; a failure means
  clean-build, do not trust measurements from the binary.
- **Sync/mtime discipline corrected**: NEVER backdate files to preserve
  object reuse — that is what produced the frankenbuild (changed files kept
  old mtimes, make skipped them). Correct semantics come free with
  `rsync -rc` (checksum, no -t): unchanged files are skipped keeping their
  mtimes, changed files get fresh mtimes and rebuild. When in doubt,
  `touch` the implicated sources — an unnecessary rebuild costs minutes,
  a frankenbuild costs a day of false measurements.
- **Verbosity is a bool, not a level**: there is no `--v=N`; `--v` is a
  boost prefix-match accident that errors ambiguously. Use bare `--verbose`
  (or `--verbose=1`) to enable the DEBUG/VLOG severities — required to see
  geo bbox pruning skip evidence.
- **COPY into SRID-4326 columns enforces lon/lat ranges**: out-of-range
  rows are silently rejected as "Invalid geometry" with only a count in
  the COPY result. Pre-validate CSVs (lon within ±180, lat within ±90 for
  4326 test data) — the reject count is the only feedback you get.

## Availability-probe rules (learned from the IS NULL SEGV hunt, 2026-12-02)

- Literal-only probes are insufficient: the Phase 0 matrix showed zero crashes
  on literals while `IS NULL` over constructor output on PHYSICAL columns
  killed the server. Every availability matrix must cover: physical-column
  scan paths, single-row AND multi-row scans, projection AND filter position,
  and composition with operators the values flow into (IS NULL, IS NOT NULL,
  nesting constructor-in-constructor).
- When a bespoke special case exists for one type (POINT constructor nullness
  had a sentinel check), assume sibling types share the defect until proven
  otherwise — the half-fix is a defect signpost, not a fix.
- Crash bisects require liveness verification before EVERY probe; a restart
  script that silently fails (missing required argument) turns every
  subsequent probe into a false positive. The probe harness pattern: run
  query, then SELECT 1 liveness check, then verdict.
- Type-confusion in extern "C" runtime helpers is the recurring availability
  killer class in geo codegen: array_is_null/point_coord_array_is_null
  reinterpret their argument as ChunkIter* — valid only for column-backed
  operands, never computed expressions. Any runtime helper taking chunk
  iterators must be audited for what expression kinds can reach it.

## Geo bbox fragment pruning (Phase 2.1) — operational semantics (2026-12-03)

Implementation lives in heavydb-layer2 (16 files) + smoke host branch
geo-literal-test commits 439a1789a/2aa57c530. Flag
`--enable-geo-bbox-fragment-pruning` (default ON); force-off for differential
testing. Harness: `Tests/geo/test_geo_bbox_fragment_pruning.py` (scp to smoke
host, runs against port 16274 instance).

Hard-won correctness facts — do not re-derive:

- **Positional stats only exist for chunks written by the new binary.** Encoder
  metadata is versioned (kGeoPositional); older chunks have no positional stats
  and fail closed (never pruned). Tables must be recreated after upgrading the
  binary for pruning to fire — harness setup drops/creates each run for this
  reason.
- **GEOINT compression quantization must be padded on BOTH sides of the
  comparison.** Compressed `_bounds` arrays are written from PRE-compression
  coordinates, so fragment bounds expand outward by one quantum
  (lon 180/2^31, lat 90/2^31) before comparison. Geo literals at SRID 4326 are
  ALWAYS compressed by translateGeoLiteral regardless of column encoding, so
  the extracted window extent also expands by one quantum. Compression is
  static-cast truncation toward zero — a coordinate can shift by up to one full
  quantum in EITHER direction depending on sign, so symmetric padding is
  required, not half. Safety factor 1+1e-6 covers float scaling rounding.
- **`setChunkStats` invalidates positional stats unconditionally.** Scalar
  min/max equality does NOT imply positional stats are still a superset
  (x/y positions share one flattened elementwise min/max; a within-bounds
  rearrangement can move a coordinate outside its positional bbox while scalar
  stats stay unchanged). Normal ingest never calls setChunkStats — confirmed by
  pruning firing in practice — so the unconditional invalidation is free
  insurance; foreign-table/import paths that rewrite stats fail closed.
- **Prune evidence requires `--verbose`.** The "Geo bbox pruning skipping
  fragment with table id: N, fragment id: M" line is VLOG(1). Extraction
  evidence is the VLOG(1) "Geo bbox pruning extracted window ... extent: [...]"
  line. A silent log means either no extraction (planner rejected the
  predicate shape) or no disjoint fragments — the two messages distinguish.
- **Differential validation is the admission contract** (per the geo
  comparison doctrine): same binary, `--enable-geo-bbox-fragment-pruning=false`
  vs default, byte-identical rows across all probes PLUS positive skip evidence
  in the on-run log. `--compare off.json on.json` in the harness.
- Validation result (2026-12-03, binary 2aa57c5307): 29 probes x off/on
  byte-identical, 266 skip hits on vs 0 off, exactly 21 window extractions —
  one per positive probe, zero for NOT/OR/disjoint controls. Validation
  driver: smoke:/home/ubuntu/validate-geo-bbox-pruning.sh.
- Engine truth at quantization boundaries: literals compressed to int32 lose
  up to ~4.8e-8 degrees per coordinate. ST_Intersects has NO tolerance (unlike
  ST_Equals' TOLERANCE_GEOINT32 1e-7), so near-boundary exact-truth results can
  differ from mathematical truth for BOTH compressed and uncompressed columns —
  this is pre-existing engine semantics, not a pruning defect, and is identical
  on/off by construction of the differential test.

## SQL-native spatial clustering (validated 2026-12-03, binary 741617d137+)

The working recluster path — pure SQL, no export pipeline:

```
CREATE TABLE clustered (id INTEGER, lon DOUBLE, lat DOUBLE,
  pt GEOMETRY(POINT,4326) ENCODING NONE, s2key BIGINT)
  WITH (FRAGMENT_SIZE=4000, SORT_COLUMN='s2key');
INSERT INTO clustered SELECT id, lon, lat, pt, S2_LonLatToCell(lon,lat,30)
  FROM raw_table ORDER BY S2_LonLatToCell(lon,lat,30);
```

- Requires the ITAS write-ordering fix (layer2 16d4c475c2) — before it,
  parallel conversion scrambled rows at >20k rows/block.
- ORDER BY hidden/expression keys also require the ColumnarResults fix
  (layer2 8c2f9a3b0f / upstream PR-953). Both fixes are in binary
  741617d137 and later.
- Physical scan order then has zero key-order violations and fragments
  are spatially compact: pruning payoff 23/25 fragments skipped on 2x2deg
  windows vs 0/25 unclustered (100k uniform points, fragment_size 4000).
- SORT_COLUMN is optional for one-shot reclustering (plain tables cluster
  identically); its mini-sort helps incremental-insert zone-map quality.
- COPY direct-clustering of unsorted input does NOT work: multi-chunk
  delimited import interleaves thread batches; mini-sort batch too small
  for global clustering. Use the ITAS path.
- Positional geo stats (2.1 pruning) only exist for chunks written by the
  new binary — reclustered tables written post-2.1 get them automatically.

## Row-level geo bbox prefilter (Phase 2.3) — operational semantics (2026-12-03)

- `--enable-geo-row-prefilter` (default on): translator injects 4 cheap
  scalar conjuncts per extracted geo window (same guards as 2.1 pruning):
  ST_X/ST_Y GeoOperator range quals for POINT cols, bounds-overlap
  array_at quals on the DOUBLE[4] bounds physical col for non-points.
- Geo expr classes that matter for quals: predicates lower to
  `Analyzer::GeoBinOper` (NOT FunctionOper); distance/comparison forms to
  ST_* FunctionOper; ST_X/ST_Y accessors to `GeoOperator` over
  `GeoColumnVar`. `should_defer_eval` (LogicalIR) now defers GeoBinOper +
  ST_* FunctionOper quals (incl. DWithin `distance<=d` and Disjoint
  `NOT(...)` wrappers) so injected quals run first.
- POINT coords physical col is a raw kTINYINT byte blob — array_at CANNOT
  decode it; use ST_X/ST_Y GeoOperators for per-row coord access.
- Non-point bounds col layout DOUBLE[4] = [xmin,ymin,xmax,ymax], 1-based
  array indexing.
- /tmp/validate_row_prefilter.py on smoke = off/on differential harness
  (digests + timing); instance restart: restart-geo-instance.sh <inner>
  --verbose [--enable-geo-row-prefilter=false].

## Smoke-host multi-session + disk traps (learned 2026-12-03, marshaling-fix session)

- **Cross-session instance contention is real**: another agent session keeps a
  fleet of heavydb instances alive on smoke via restart automation that broad-
  pkills `bin/heavydb` — it killed unrecognized instances within ~1min of start.
  Isolation recipe that survives it: dedicated port + a COPIED data dir
  (`rsync -a --exclude="lockfiles/*" /tmp/torchtf-data/ /tmp/torchtf-data2/`,
  works live for read-only benchmarking) + **rename the binary** (`cp bin/heavydb
  bin/tfserver`) — pkill patterns matching `heavydb` miss it. tfserver on :47274
  survived while every heavydb-named sibling got bounced.
- **Orphaned calcite serves STALE function signatures**: killing heavydb does
  not reliably kill its java child (port 4x279). An orphaned calcite from an OLD
  install then answers signature checks with the old module's function list —
  symptom: "Cannot apply UDTF 'gpu_tile_chain' ... Supported form(s):
  CURSOR[BIGINT,ARRAY,ARRAY]" (3-col) on a tree whose module declares the 5-col
  `(tile_id,tile_row,tile_col,tiles,tiles2)` signature. Check `ps` for the java
  child's `-jar <which-install>` path before believing a signature error.
- **install-torch-tf vs install-torch-clean are DIFFERENT module generations**:
  torch-tf = pre-signature-change (3-col cursor), torch-clean = 5-col. Both get
  launched on port 46274 by different scripts; a signature mismatch error can
  mean the WRONG INSTALL answered, not a code bug.
- **ENOSPC cascades look like crashes**: root fs hit 97%+ and (a) killed the
  deps-container make mid-compile, (b) SIGSEGV'd heavydb instances during
  queries (4GB BufferMgr slab allocs). `df -h /` FIRST on any unexplained
  smoke-host death. docker rmi frees little (deps images are layer-shared);
  `/tmp` data dirs and stale `install-*` dirs are the real consumers;
  unreferenced docker volumes (`docker volume ls` vs container mounts) freed
  5.6G.
- **heavysql rejects input files that START with `--` comments**
  ("SQL statements starting with comments are currently not allowed") —
  strip comment lines from .sql files before piping.
- **Working deps-container build recipe** (CPU host): `docker run --rm
  -v <src>:/workspace -v <builddir>:/workspace/build -v ~/.heavyai-dev/ccache:/ccache
  -e CCACHE_DIR=/ccache -e CCACHE_COMPRESS=1 heavydb-deps-pdal284-ubuntu22.04
  bash -c 'source /usr/local/mapd-deps/mapd-deps.sh && cd /workspace/build &&
  make -j12 heavydb TorchTableFunctions'`. Module .so lands at
  `build-render/QueryEngine/TableFunctions/SystemFunctions/Torch/` and must be
  hand-copied into the install dir's `os/Torch/` alongside bin/heavydb
  (install-torch-clean has the module at
  `QueryEngine/TableFunctions/SystemFunctions/os/Torch/libTorchTableFunctions.so`).
- **c7i.4xlarge has 30GB RAM, not 60** — a -j12 build + a TF query (4GB slab)
  + 5 heavydb instances will OOM; serialize or prune instances first.

## Smoke-host multi-session build coordination (2026-12-03)

Multiple agent sessions build on heavydb-smoke — shared-worktree checkouts mid-build caused frankenbuilds (stale Encoder.cpp.o → SIGSEGV on every INSERT, 2026-12-03). Protocol in `/home/ubuntu/BUILD_COORDINATION.md`:
- **mflaxman session**: source `git worktree` `/home/ubuntu/heavydb-mflaxman-src` (branch `mflaxman-layer2` = geo-literal-test + flatbuffer-operand patches); build via `/home/ubuntu/build-layer2-mflaxman.sh` → `build-render`; progress `build-layer2-mflaxman-progress.json`.
- Other session: `heavydb-geo-literal-src` + `build-cpu-geo` (`build-geo-literal-cpu.sh`, -j12).
- Lock protocol: `mkdir /home/ubuntu/heavydb/<outputdir>.lock` before building; never two `dev.sh build` runs into one output dir.
- ccache IS warm (`/home/ubuntu/.heavyai-dev/ccache`, 10G) — a fresh build dir rebuilds fast despite `CCACHE_EXE=NOTFOUND` in cmake (ccache drives the compiler wrapper, not cmake's flag).
- **Stale generated/intermediate artifacts survive source reverts** (2026-12-06, cost two build restarts): a shared `build-render` dir accumulates outputs from builds of OTHER states. `gen-cpp/Heavy.h` was generated from a newer heavy.thrift (geo-catalog-rpc variant) then the source reverted — generated file newer than source → make skips regen → `DBHandler.h ... marked override but does not override`. Same class in `ImportExport.dir/__/Archive/S3Archive.cpp.o`: object compiled from a pre-`g_allow_s3_imds_check` source, source mtime preserved OLDER than the .o → `undefined reference` at link. Recipe for weird "does not override" / undefined-ref failures after tree syncs: `touch` the .thrift/source file (or delete the specific generated/.o) and rebuild — the file content and mtime disagree, trust content.
- Local worktree `/Users/mflaxman/heavydb-layer2` branch `geo-literal-nesting`; port changes via `git diff > /tmp/x.patch && scp` + `git apply` on smoke (uncommitted-diff port — commits on the remote branch get co-committed by other sessions, keep them local or on mflaxman-layer2).

## Upstream PR test builds on smoke (2026-12-03)

- `~/heavydb` has 8 `pr/*` branches off `upstream/master`, each one commit =
  fix + gtest. All verified green (8/8) via a dedicated test worktree:
  `~/heavydb-pr-tests` (git worktree, cycle branches inside it) +
  `~/build-pr-tests` (ENABLE_TESTS=ON, CUDA/RENDERING off, Release).
- Build helper: `~/build-pr-test.sh <worktree> <build_dir> <make_target>`;
  runner: `~/run-pr-test.sh <build_dir> <worktree> <binary> [gtest_filter]`
  (deps container; test binaries land in `build/Tests/`, not `bin/`).
- **upstream/master does NOT compile against the pdal284 deps image** (GDAL
  3.x): needs an UNCOMMITTED overlay in the worktree — `CSLConstList`/`const
  char* const*` signatures in `Geospatial/GDAL.{cpp,h}`, `CHECK_EQ` wrapping
  in `GDALTableFunctions.hpp` (warn_unused_result), plus `jpeg`+`gomp` on
  `GDAL_LIBRARIES` (libtiff.a needs jpeg; initheavy is a test-only link that
  ENABLE_TESTS=OFF builds never exercise). Overlay survives branch hops
  (pr branches don't touch those files); never commit it into pr branches —
  upstream CI builds fine on its own deps image.
- First `make <TestTarget>` in a fresh dir is a full build (~45min at -j10);
  later branch hops rebuild only the delta (2-5min). ExecuteTest TU alone
  ~4min.
- Test-authoring findings: `FilePathWhitelist::initialize` CHECKs the
  whitelist is empty — the DBHandler env already initializes it; call
  `FilePathWhitelist::clear()` first. `COUNT(geo_expr)` degenerates to
  `COUNT(*)` and literal args constant-fold — feed invalid values through a
  column to reach geo codegen. `bool=false` from a geo RUNTIME function is
  `ErrorCode::GEOS_OR_H3` (a query error, NOT null) — ST_ functions can't
  return NULL upstream. `plan_result` JSON has spaces; normalize via
  `normalize_plan_result` before substring assertions.

## Upstream PR body standard (adopted 2026-12-04)

Every PR opened back to heavyai/heavydb gets a **self-contained review doc**
in the body — a reviewer must be able to understand and verify the change
without reading our internal ledger or asking for context:

- **Problem/summary** — what breaks and why, stated plainly.
- **Runnable before/after reproduction** — copy-paste SQL or commands a
  reviewer can run against an unpatched vs patched build. For SQL bugs:
  full DDL + INSERT + failing query, with `-- BEFORE:` / `-- AFTER:`
  comments showing the crash/wrong result vs the fix. For build fixes:
  the compile command plus the exact error text. For thrift/API changes:
  the call shape plus the response fields that change. Feature PRs count
  too — "before: function rejected at parse time" is the before.
- **Exact gtest command to reproduce locally** — every body names the
  binary + filter verbatim: `Tests/X --gtest_filter='Suite.Test'`.
  If the PR adds a regression test, its filter is the repro. If the
  defect class has no automated coverage (e.g. thrift-boundary leaks),
  say so explicitly and name the closest suite that stays green.
- **Root cause + fix mechanics** — the convention/assumption that broke,
  which sites changed, what semantics are preserved.
- **Scope notes** — what's deliberately out of scope and why; edge cases
  a reviewer should probe.

Docs live in the PR body — do not add docs files to the diff. Keep PRs
single-purpose (one defect/fix per PR, own branch off upstream/master).
Verified convention: PRs 958/967 (2026-12-04) follow this format; the
953–966 batch was retrofitted to it.

## Instance required-config doctrine + preflight gate (adopted 2026-12-04)

**GEOS and CUDA are required components, not options.** A server running
without libgeos is broken — `ST_Buffer`, `ST_Equals`, and every
GEOS-delegated op error or silently degrade. CPU-only mode is for
explicit, asked-for debugging on this host (which has no GPU anyway);
`--expect-gpu` exists for maraathi-class instances.

**Canonical launcher — the ONLY approved way to stand up an instance**:
`heavydb-layer2/Tests/geo/launch_instance.sh <pkg.tar.gz> <install_dir>
<data_dir> <port> <http_port> <calcite_port>`. It bakes in:
`LD_LIBRARY_PATH=/home/ubuntu/cuda-stubs:/home/ubuntu/geoslibs`,
`--enable-runtime-udfs`, `--libgeos-so-filename
/home/ubuntu/geoslibs/libgeos_c.so`, an explicit `--calcite-port`, atomic
install-dir swap via `.old.$$`, and a post-launch preflight. Ad-hoc nohup
launches have repeatedly produced half-configured servers; deviate only
for explicit debugging asks.

**Preflight gate** — `Tests/geo/preflight_instance.py --heavysql <hs>
--port <p> [--log <instance.log>] [--expect-gpu]`. Run BEFORE any
conformance/corpus work and after every install/relaunch. Checks:
- `alive` — SELECT 1 answers
- `geos` — ST_Equals round-trip (FAILs with remediation if libgeos absent)
- `jar-lineage` — resolves the JVM serving the instance's `--calcite-port`
  and asserts its `-m <port>` matches — catches the **orphaned-parser
  trap**: a JVM left by a dead instance can hold the default calcite port
  and serve your instance a foreign jar (observed 2026-12-04: queries
  parsed via a dead test instance's JVM)
- `jar-freshness` — serving jar md5 vs build-tree jar (stale jar → "No
  match found" for newly-registered functions; hit 2026-12-04 because a
  `set -e` + `pkill` chain aborted the install-dir swap mid-way)
- `binary-freshness` — install binary md5 vs the package located by
  `heavyai_git_hash.txt` (link build-ids make bare build-bin comparison
  meaningless; the build dir is shared across sessions so a bare
  `_CPack_Packages` glob picks up foreign packages)
- `gpu` — INFO unless `--expect-gpu` (then "Unable to instantiate
  CudaMgr" in the log FAILs)

**d15 note**: with GEOS loaded, `ST_Buffer(NULL)` → NULL geo →
`IS NULL` counts the NULL row (d15-buffer-isnull-filter expects `1`).
An earlier `12/12` with expected `0` was measured on a no-libgeos
instance — a config artifact, not a code change.

## Computed-geo result contract — fromWkb declared-type ABI (2026-12-04, layer2 bb46a63156)

- `fromWkb` (QueryEngine/WKB.cpp) takes a trailing `int32_t declared_type`
  (SQLTypes ordinal). All four geo-producing `Geos_*` externs carry it;
  `codegenGeoConstructorCall` appends the op's output type for `Geos_`-prefixed
  calls; `Geos_Wkb` (predicate entry) is unchanged. Internal-only ABI — JIT
  links through the wrappers, no external callers.
- **Non-poly declared types emit honest columns.** Legacy code forced every
  result into a 3-vertex MULTIPOLYGON stand-in (POINT results materialized as
  6-coord triangles → "coord size of 6, expected 2" factory errors on bare
  projections). Now: POINT->2-coord array, honest empty columns for non-poly
  empties, polygon family unchanged.
- **Neither SQL NULL nor POINT EMPTY is representable** in computed results:
  IS NULL over computed geo constant-folds false; `POINT EMPTY` dies in WKB
  import ("EMPTY not supported"). Contract for out-of-domain results
  (e.g. ST_GeometryN out-of-range): `return false` -> controlled
  `GEOS_OR_H3` query error — a PostGIS divergence (PostGIS returns NULL).
- **Null input under a POINT-declared op must emit the null-point sentinel**
  `{NULL_ARRAY_DOUBLE, NULL_DOUBLE}` (uncompressed constructed-geo encoding),
  not null buffers — consumers (ST_X, predicates) eagerly load fixed-size
  point coords and SIGSEGV on the null pointer (live crash, `ST_GeometryN`
  over a NULL column row).
- **GEOSGetGeometryN is UB for idx >= numGeometries** — bound-check with
  GetNumGeometries first; the crash only fires on the projection path.
- `ST_IsEmpty`/`ST_Area` accept computed args (emptiness observable);
  `ST_NumGeometries` accepts geo COLUMNS only (pre-existing restriction).
- `coerce_to_declared_type` (GeosRuntime.cpp): GEOS GEOMETRYCOLLECTION
  results (Polygonize always, MakeValid/UnaryUnion on mixed input) ->
  same-family member extraction into declared MULTI; LINESTRING->
  MULTILINESTRING rewrap for LineMerge-on-multi. Columnar WKB import
  cannot store GC — an uncoerced GC result is a server crash.
- `tf_geo_dump` gained `Column<int32_t> n` = PostGIS `path` analogue
  (1-based member ordinal, resets per input row — heavydb has no nested
  collections so path is always scalar). Phase-3.1 flatbuffer operands mean
  ST_*/GeoOperator compose over TF output — the old controlled-error probes
  were stale expectations, not a regression.

## GeoBinOper arg marshalling + accessor-crash traps (2026-12-04, layer2 37d2ea3b14)

- **`_Wkb`-ABI args need `expand_geo_col=true, use_geo_expressions=false`.**
  `use_geo_expressions=true` wraps geo columns in GeoColumnVar, which
  codegenGeoColumnVar emits as bare ptrs (no sizes) — every trailing arg
  slot shifts and the extern reads garbage (e.g. arg2_type <- a pointer ->
  toWkb fails -> GEOS_OR_H3). The established unary/binary-ctor convention
  (`expand=true, is_projection=true, use_geo_expressions=false`) expands
  columns to per-physical-column ColumnVars = (ptr,size) pairs. Accessor-
  ABI ops (ST_X etc., which translate args through the GeoOperator path)
  want the opposite — GeoColumnVar IS their operand shape. Literals and
  computed-ctor args work under either flag (literal decomposition and
  GeoExpr codegen both emit (ptr,size)).
- **geo x geo -> scalar extern template**: `Geos_Wkb_Wkb_Scalar` — same
  signature as `Geos_Wkb_Wkb_Predicate` except `double* result` written
  `NULL_DOUBLE` on null inputs (a real SQL NULL, unlike computed-geo).
  Codegen `codegenGeosScalarCall` clones the predicate status/fail block
  with a double alloca; dispatch via `is_binary_scalar` suffix list.
- **Accessor-of-computed-geo crashes FIXED** (layer2 `4817441674`, see the
  crash root-cause section below): accessors over computed LINESTRING
  results and `ST_AsText(<computed>)` null-filter both work now — the
  workaround bullets this used to carry are obsolete.

## Shared build-render cross-session traps (2026-12-04)

- Another session's build in the SAME output dir can regen `gen-cpp` from
  THEIR .thrift and leave objects newer than your inputs — make then skips
  your regen and your compile fails on their symbols (TGeoCatalogResult
  collision, both directions). Fix: `touch` your own .thrift files to force
  regen; if objects are mixed-lineage, wipe `.o` files and rebuild per
  BUILD_COORDINATION.md (ccache keeps it tolerable).
- **Verify lineage of any package built during a collision**: `nm`/`strings`
  the binary for the other lineage's symbols — a frankenbuild links fine and
  produces a working binary of the WRONG source.
- Their build's errors and yours interleave in the shared build log —
  identify the failing source path before assuming your code broke.

## cuGeo in-process bridge (2026-12-04, b36e86955d, VALIDATED on maraathi RTX 4090)

- `tf_cugeo_geog_distance`/`tf_cugeo_geog_dwithin` (geodesic, meters) plus
  planar topology predicates `tf_cugeo_st_intersects`/`st_contains`/
  `st_within`/`st_covers`/`st_coveredby`/`st_touches`/`st_disjoint` = table
  functions in
  `QueryEngine/TableFunctions/SystemFunctions/os/CuGeoDistanceTableFunctions.{hpp,cpp}`;
  single `CURSOR[GEOMETRY,GEOMETRY]` arg + `radius_m DOUBLE` for dwithin.
  Predicates share `cugeo_region_pairs_tf` over the SDK's
  `evaluate_region_pairs` operation enum (INTERSECTS=1 CONTAINS=2 WITHIN=3
  COVERS=4 COVERED_BY=5 DWITHIN=6 TOUCHES=7 RELATE=8); disjoint is NOT
  intersects with identical NULL masking; CROSSES/OVERLAPS/EQUALS need the
  RELATE matrix result kind (not plumbed). Predicates admit no GeoMultiPoint
  (SDK point/region entry points); distance/dwithin take all 6 families.
  Predicates are PLANAR — a point planar-on a segment returns true even at
  84m geodesic distance; that's correct, not a bug.
- Runtime `dlopen`s `libcugeo_geometry_cuda.so`
  (env `CUGEO_CUDA_LIBRARY`); CPU-only builds error out cleanly.
- **Build isolation**: `heavydb-cugeo-src` worktree @ b36e86955 (detached,
  cuGeo files only, no foreign geo-catalog churn) → `build-cugeo-render`
  output dir via `/home/ubuntu/build-cugeo-bridge.sh`. NEVER share
  `build-render` — it's the mflaxman session's dir (frankenbuild, see
  BUILD_COORDINATION.md); the `a161292949` package on maraathi lacks cuGeo
  TFs entirely, discard it.
- **maraathi deploy**: `/data/heavyai/run-cugeo-bridge.sh` with
  `HEAVYAI_INSTALL=<install>`; runs via `bin/ld-cugeo` (copied conda sysroot
  ld-linux 2.39) so `/proc/self/exe` stays inside the install for fatbin/jar
  resolution. Isolated ports 17274/17276/17278/17279, data
  `/tmp/cugeo-bridge-data`. Do NOT put the cuGeo sysroot lib64 in global
  LD_LIBRARY_PATH. Current validated install:
  `/data/heavyai/install-cugeo-v4/` (empty-handling + 7 predicate TFs).
- **Null-sentinel trap**: `Column<bool>::setNull` writes
  `serialized_null_value<bool>()` = 1 == `true`; SQL kBOOLEAN NULL is int8
  **-128** (`inline_int_null_value<int8_t>`). dwithin writes the byte
  directly through `reinterpret_cast<int8_t*>(col.getPtr())`. Same class of
  bug: allocate_output_buffers never inits output bytes — every row must be
  written.
- Validated: distance = pyproj geodesic to ~9e-3m incl. geodesic-bow case
  (point "on" a constant-lat segment is ~84m off the true geodesic — not a
  bug); dwithin boundary is inclusive `<=` (display-truncated radii test
  false, so bracket with extra digits); NULL rows -> NULL for both TFs.
- EMPTY handling: the bridge detects both stored empty encodings — zero-coord
  rows and the `fromWkb` sentinel `MULTIPOLYGON (((0 0,1.2345e-7 0,
  0 1.2345e-7)))` — and outputs NULL for them (PostGIS convention for the
  distance family). Computed empties passed as flatbuffer TF operands carry
  the exact sentinel → NULL. Caveat: once a sentinel is STORED in a
  COMPRESSED(32) column, the encoder quantizes 1.2345e-7 -> ~8.38e-8 and the
  engine itself can no longer recognize it (`ST_IsEmpty` returns false on
  the stored value) — bridge matches engine semantics there (treated as a
  real degenerate polygon, distance 0 / dwithin+intersects true), which is
  arguably correct since no engine path can distinguish it either.
- heavysql quirks on this instance: no `-e` flag; `INSERT ... VALUES` with
  mixed literal+function args fails ("Unexpected node") — use
  `INSERT ... SELECT`; `POINT EMPTY` WKT rejected; DECIMAL literal doesn't
  bind to DOUBLE radius — use `CAST(x AS DOUBLE)`.
- **cuGeo dev traps learned 2026-12-04 (v4 round)**:
  - `TableFunctionsFactory.cpp` TF whitelist uses `binary_search` → entries
    MUST be alphabetically sorted (`coveredby` < `covers`, 'e'<'s' at
    position 5). Unsorted entries silently fail to register.
  - The remote `heavydb-cugeo-src` worktree drifts: push BOTH
    `CuGeoDistanceTableFunctions.cpp` AND `.hpp` before every rebuild — a
    stale `.cpp` produced "undefined reference to evaluate_region_pairs" at
    link time after an .hpp-only push.
  - `ar`/link "No space left" during incremental builds can be TRANSIENT —
    the mflaxman session's concurrent package step fills the disk for a
    window. Check `df -h` and retry before touching the build.
  - heavysql/parser: `result` is a RESERVED WORD — the predicate TFs' output
    column must be quoted (`t."result"`). `CURSOR(SELECT expr, expr)` with
    no FROM works fine for inline literal geometries.
  - Differential test suite: `Tests/geo/cugeo_oracle/` (gen_probes.py →
    probes_all.sql, capture_cugeo.py on maraathi, compare.py). Expected
    answers in `answers_cugeo_expected.csv` = PostGIS 3.6 oracle (utility-
    postgres MCP) adjusted so `null.*` cases expect NULL (bridge's uniform
    EMPTY→NULL mask; PostGIS returns false). Regenerate oracle via MCP
    `SELECT id||'.'||op, ST_<Op>(...)` over a VALUES list of
    boundary_oracle/cases.jsonl WKTs. First full run (v4): 341/506 green —
    see cugeo_oracle/README.md for the two open findings (boundary-epsilon
    snapping class; hole.in_hole geodesic 0.35% off).
  - RELATE surface for crosses/overlaps/equals: megaplan at
    `os/CUGEO_RELATE_MEGAPLAN.md`. Key limit: `evaluate_selected_relate_device`
    admits only Point/Point and Point/{Polygon,MultiPolygon} pairs — equals
    is shippable for P/P now; crosses/overlaps need upstream SDK widening.
    Phase A shipped (v7): `st_equals` (P/P) + `st_relate` (matrix→Text).
    Upstream widening tracked as cugeo tracker issue #1 (tier 1 =
    Point/LineString, in progress on branch agent/1-widen-relate-admission);
    the boundary-epsilon snapping defect is cugeo tracker issue #2.
  - DE-9IM boolean masks (T=14, *=15, bits F=1,0=2,1=4,2=8): crosses is
    operand-ORDER-dependent — T*T****** for lower→higher dim left, T**T*****
    for higher→lower. Equals and overlaps masks are symmetric. Dispatch on
    the left family (`relate_crosses_mask<TL>()`); when the domain widens
    to lines it must read BOTH row families.
  - RELATE implementation traps: WKB/GeoArrow decode produces deferred
    storage — relate needs `cugeo_geometry_cuda_geometry_derive_device`
    with `DERIVE_INTERSECTS_OPERAND=5` first (status 5 "relation requires
    completed normalized storage" without it). `Column<TextEncodingNone>`
    TF outputs need `set_output_item_values_total_number(<out_idx>, total)`
    BEFORE `set_output_row_size`. st_relate's output column is `relate`.
  - maraathi port map moved: 17274 + shared `/tmp/cugeo-bridge-data` belong
    to other sessions; our instance runs on 17374 (+17376/17378/17379) with
    `DATA_DIR=/tmp/cugeo-bridge-data-v5`. Current install
    `install-cugeo-v11`. The run script reads `HEAVYAI_INSTALL` — a typo'd
    var silently falls back to the default install; verify by
    `readlink /proc/<pid>/exe`.
  - Phase B tier 1 landed (v10): cugeo agent/1 commit 31579b76 widened
    relate admission to Point/LineString. Deployed as a private lib copy
    at `/data/heavyai/cugeo-wt1-lib/libcugeo_geometry_cuda.so` via
    `/data/heavyai/run-cugeo-bridge-wt1.sh` (its `C=` var feeds both
    CUGEO_CUDA_LIBRARY and LIBPATH). Do NOT overwrite the shared
    `/data/cugeo-build/native/cugeo-geometry-cuda-sdk/lib/` — other
    sessions load it. Follow-up issues: #4 line/line, #5 line/poly
    (both in flight on agent/* worktrees); #2 closed — see below.
  - Issue #2 resolved as a SUITE artifact, not an SDK defect (2026-12-05):
    **geo literals NEVER carry exact coordinates** — ST_GeomFromText
    materializes through COMPRESSED(32) storage (POINT(2.5 5) ->
    2.49999993597157..., POINT(5 1e-9) -> y=0.0), so exact-on-edge and
    eps-adjacent inputs silently move before the kernel sees them. Every
    "boundary-epsilon" divergence was the oracle's binary64 expected vs
    the kernel's exact answer on quantized input. Any exact-comparison
    test must stage inputs via COPY CSV into `GEOMETRY(...) ENCODING
    NONE` columns (round-trips losslessly) and select rows by key —
    cugeo_oracle/gen_probes.py + setup_fixtures.sql implements this.
    Do NOT trust any geo-literal roundtrip for coordinate equality
    testing. deg.zero_width's residual is a GEOS 3.11-vs-3.14 reference
    rule change (documented in the suite README).
  - Phase B tier 2 landed (v11): cugeo agent/3 commit 4341e40d ports
    GEOS RelateNG RelateNode for areal x areal. Lib staged at
    `/data/heavyai/cugeo-wt3-lib/`; bridge commit 12904d0a37 adds
    TL/TR=[GeoPolygon, GeoMultiPolygon] relate stanzas +
    kCugeoRelateCrossesNever (A x A crosses is always FALSE — never-mask,
    not the order dispatch). Verified: 40-probe subset all PostGIS-exact;
    full recapture pending GPU contention (see below).
  - GPU co-tenancy pollutes captures: with splat-stream + production
    instances resident, free VRAM drops to ~3.8GiB and region-pairs
    build-scratch OOMs TRANSIENTLY mid-capture (status 2/3, "retained
    input/index ... exceed capacity", cuMemAlloc OOM) — identical probes
    pass interactively seconds later. A polluted capture reads as
    inflated capability-gaps (would-be numeric-close rows error out).
    Check free VRAM (cuMemGetInfo via driver API — nvidia-smi/NVML is
    broken) before trusting a capture score; relate calls are small and
    survive pressure that kills region-pairs.
  - heavysql traps: one statement per connection; `result` is a reserved
    word — quote as `t."result"`.
  - Shared-worktree build trap: `heavydb-cugeo-src` hosts other sessions'
    uncommitted diffs; a foreign file that doesn't compile (caught:
    ArrowResultSetConverter.cpp mid-edit) blocks YOUR build. Preserve
    their bytes (`cp -p` to /tmp + md5), `git checkout --` the file, build,
    restore afterward — the package carries binaries, not source.

## Smoke-host disk + contention traps (2026-12-04)

- **Disk fills silently to 100% and failures are cryptic**: cc1plus "Bus
  error signal" and CPack "Problem copying the package" were both a full
  `/dev/root`, not compiler/package bugs. Check `df -h /` before
  interpreting any odd build error. Biggest accumulator:
  `install-p32-boundary.old*` — the launcher rotates ~1GB install dirs on
  every relaunch and never prunes; clean them periodically
  (`rm -rf install-p32-boundary.old*`, they're my lineage's artifacts).
- The other session repeatedly builds into `build-render` despite the
  coordination doc assigning it to the mflaxman lineage (their allocation
  is `build-cpu-geo`); they don't honor the lockfile. If contention
  continues, a per-session output dir works fine — `dev.sh build ...
  --output-dir=/home/ubuntu/heavydb/build-render-az` built clean in ~15
  min on warm ccache. Preflight needs `--build-bin <dir>/bin` then.
- A `BinOper` takes `SQLTypes` (kDOUBLE) or `(SQLTypeInfo, has_agg, ...)`
  — passing a bare `SQLTypeInfo` without has_agg is a compile error.
- `ST_Azimuth` is an RA rewrite (CASE + Atan2/Floor ext-fns over ST_X/ST_Y
  GeoOperator exprs), not a GEOS arm — no runtime ABI needed for
  geo×geo→scalar when it decomposes into existing accessors.

## Computed-geo crash root causes (2026-12-04, layer2 4817441674, VALIDATED)

Two pre-existing shared crashes, both fixed at the source (199/199
conformance incl. crash-* probes, 12/12 d15, 34/34 tf suite):

- **i64/i32 accessor family**: `spatial_type::Codegen` accessors emit i32
  constants, but computed-geo operands (GeoUOper/GeoBinOper results) carry
  i64 size lvs -> `sdiv i64 %x, i32 8` -> "Both operands to a binary
  operator are not of the same type" -> module-verify `LOG(FATAL)` (an
  abort, NOT a SIGSEGV — signature is in heavydb.FATAL, not a crash log).
  Fix pattern: emit `llvm::ConstantInt` in `args.back()->getType()`
  (StartEndPoint), or `CreateZExtOrTrunc` the computed size to i32 at the
  boundary (PointN — NULL_INT is sign-extended INT32_MIN so the sentinel
  survives truncation). Several headers also had `CHECK_EQ(arg_lvs.size(),1)`
  / `CHECK(child_geo_oper)` FATALs on any non-column operand — now computed
  branches or controlled throws (NRings/NumGeometries/NPoints; note
  ST_NRings/ST_NumGeometries still reject non-columns at operand rewrite,
  so those branches are defensive dead code).
- **ST_AsText(computed-geo) null-filter SEGV was COMPILE-TIME**, not
  runtime — cost most of a session because no glog signature appears.
  Three compounding defects: (a) `codegenFunctionOperNullArg` skipped null
  checks on computed-geo operands (their lvs are LoadInst/alloca/PHI ->
  `continue`), so the UDF ran on `{nullptr,NULL_INT}` coords -> a coords
  `==nullptr` icmp is now emitted (set_null_geo_result guarantees it);
  (b) `endArgsNullcheck`'s null-buffer arm initialized is_null+size but
  left field 0 (data ptr) as alloca garbage -> now stores a real nullptr;
  (c) the actual SEGV: `codegen(FunctionOper)` for a text-encoding-none
  buffer result returns the buffer-struct POINTER (1 lv), and
  `unpack_none_encoded_string` (CompareIR) emitted `extractvalue` on it —
  invalid IR -> `llvm::Value::setName` SEGV inside `codegenCmp` during
  query compilation. Load through the pointer first.
- **`orig_arg_lvs` marshalling fact** (cost cycles to learn): for
  GeoUOper/GeoBinOper/GeoExpr args, `codegenFunctionOper` pushes ONLY the
  coords ptr into `orig_arg_lvs` — the (i32-truncated) size goes into the
  `const_arr_size[ptr]` side map, so geo args show `nlvs=1`. Null-ness of a
  computed-geo result lives in the coords ptr itself (null input ->
  coords=nullptr, EXCEPT POINT-declared results which get a malloc'd
  sentinel coord pair `{NULL_ARRAY_DOUBLE,NULL_DOUBLE}` because accessors
  load coords eagerly). `NullCheckCodegen` narrows probe lvs itself via
  CreateTruncOrBitCast — returning a raw i64 size as the null-lv is fine.

## GeoArrow WKB upstream split (2026-12-04, PRs open)

The Arrow-WKB geo stack was split for upstreaming; catalog work stays internal only:

- **Server PR heavyai/heavydb#973** — `pr/arrow-wkb-geo` on `mflaxman10/mapd-core`:
  `ArrowResultSetConverter` emits geo as `binary` + `geoarrow.wkb` metadata via a
  native `GeoWkbSerializer` over `GeoTargetValue` (ring re-closure on encode);
  `load_table_binary_arrow` accepts binary WKB geo columns + downcasts
  large_*/view Arrow types (pyarrow >=21 compat). Includes
  `ArrowIpcBasic.GeoWkb{,BinaryLoad}` gtests, 8/8 CPU-path green on smoke.
- **Client PR heavyai/pyheavydb#12** — `feat/arrow-geo-wkb` on `mflaxman10/pyheavydb`:
  `select_ipc_arrow`, `query`, `query_geo`, `load_table_arrow`,
  `load_geodataframe`, `create_geotable`, `_arrow.py`, `arrow`/`geo` extras.
- **Kept internal (sand estate)**: `feat/geo-catalog-rpc` — TGeoCatalog thrift,
  `get_geo_catalog` endpoint + wrapper, `render*` wrappers, the full
  internal-python modernization (arrow wire/batching) that upstream pyheavydb lacks.

### Porting facts that cost time

- **pyheavydb is a SEPARATE upstream repo** (`heavyai/pyheavydb`, `src/heavydb`
  layout, stubs via `make thrift`). Its public `Connection` is a bare DBAPI shim —
  no `select_ipc_arrow`/`load_table_arrow`; the Arrow transport had to be ported
  whole, not just the geo methods.
- **`~/heavydb` worktree `pr/*` flow**: branch off `upstream/master` in a fresh
  worktree, copy the 4 GDAL-overlay files from `~/heavydb-pr-tests`
  (CMakeLists.txt + GDAL.{cpp,h} + GDALTableFunctions.hpp — uncommitted, needed to
  compile vs the pdal284 deps image), build via `build-pr-test.sh <wt>
  ~/build-pr-tests <target>` (worktree-mounted at /workspace so the build dir
  caches across worktrees).
- **Smoke's `fork` remote is unauthenticated HTTPS** — push pr branches from the
  LOCAL repo instead: `git fetch smoke pr/x && git push mapd-fork pr/x`.
- **Running pr gtests**: `run-pr-test.sh` runs docker WITHOUT `--network host` —
  add `--network host --ipc host` or shm-transport tests fail "Failed to get IPC
  memory segment" and port defaults to 6274. Pass `--port <inst>` to the binary.
- **Data dirs are NOT cross-lineage**: an internal-binary catalog (metadata v2)
  crashes the upstream binary ("unsupported metadata version (2)") — initheavy a
  fresh dir for upstream test instances.
- **`ENCODING COMPRESSED(32)` (geo default) quantizes coords** to int32-in-bounds —
  byte-exact WKB assertions must use `ENCODING NONE`.

## GPU geo Arrow — verified + deploy notes (2026-12-04)

- `select_ipc_arrow` with geo on GPU-resident result sets works via the
  `GeoTargetValue` return type: `GeoQueryOutputFetchHandler` already stages
  device→host through `GpuDatumFetcher`/`CudaAllocator` before host decompose —
  no separate GPU decode path needed. `GeoTargetValuePtr` row entries (host-side
  varlen datums from the GPU fetcher or lazy fetch) convert via
  `GeoPtrToTargetValue` in ArrowResultSetConverter.cpp then encode identically.
- **GPU gtest on a shared card**: `SHARED_MEMORY` transport needs a client-side
  CUDA context — on a saturated card (multiple instances holding buffer pools)
  `cuDevicePrimaryCtxRetain` returns CUDA_ERROR_OUT_OF_MEMORY and EVERY
  `IpcGpu*` test fails identically (pre-existing, not a regression signal).
  `ExecutorDeviceType::GPU` + `WIRE` transport exercises the same GPU
  fetch path without any client CUDA context — used by `GeoWkbGpu`.
- Server `--gpu-buffer-mem-bytes` caps the pool reservation — needed on
  multi-tenant GPU hosts (default reserves ~90% of VRAM).
- Bare-binary deploy on a GPU host needs more than `bin/`: also
  `QueryEngine/{*.bc,ExtensionFunctions.ast,cuda_mapd_rt.fatbin,CudaTableFunctions.a}`
  and `Catalog/SystemDashboards/` — missing pieces fail loudly at boot
  ("GPU runtime library not found", "Dashboard file does not exist").
- Verified end-to-end on maraathi: CUDA build of pr/arrow-wkb-geo
  (~/build-pr-cuda on smoke, deps image has nvcc 12.9), instance on
  port 4674, GeoWkbGpu + GeoWkbAllTypes + GeoWkbBinaryLoadAllTypes all green.

## SQL correctness traps found via accessibility dashboards (2026-12-03/04, UNFIXED)

- **ORDER BY silently fails on bare `APPROX_PERCENTILE` aggregates** — even in
  subqueries and ordinal/expression ORDER BY variants, rows come back unsorted.
  Workaround: `CAST(APPROX_PERCENTILE(x,p) AS FLOAT)` — preserves semantics,
  restores ordering. Verified independently of any client. Full diagnosis:
  /tmp/rw-district-xfilter-evidence/ordering-diagnosis.txt (on mac).
  In the fork fix queue alongside the sql_execute_df string-literal SIGSEGV.
- MEDIAN/PERCENTILE_CONT are unsupported — use APPROX_PERCENTILE(x,0.5).
- Hidden NULL-group consumes one cap slot in grouped row charts: if exactly N
  groups must render and some rows have NULL keys, cap must be N+1 (or filter
  the NULL key explicitly).
- **`SUM(float)` materially under-accumulates at scale** — over 17M rows the CA
  population total came back visibly wrong; use `SUM(CAST(x AS DOUBLE))` for any
  large-N float aggregation (dasymetric totals exposed this, 2026-12-05).

## Accessibility-workflow operational facts (maraathi, 2026-12-04)

- Spatial join at scale works natively: `ST_Contains(d.geom, ST_Point(b.cx,b.cy))`
  in a grouped CTAS assigned 13.8M CA buildings to 58 counties in 26.5s on the
  render instance. Pattern + scripts: maraathi
  /data/heavyai/accessibility-dashboards/{rw-district-work,us-county-work}/.
  Use mapvenv python (/home/mike/mapvenv/bin/python), never system python
  (broken tzdata permissions).
- Physical tables, never views, for anything Immerse geoheat touches —
  geoheat silently fails against SQL views in this stack.
## Accessibility render backend on maraathi — restart doctrine (2026-12-05, learned from a full outage)

The dashboards' render heavydb (thrift 7574 / binary 7576 / http 7578 / calcite
7579, data `/data/heavyai/accessibility-render-data`) died silently and recovery
required archaeology. Canonical restart is now scripted:
**`/data/heavyai/run-accessibility-render.sh`** — use it, do not hand-assemble.
Failure chain and traps, in order:

- **Orphaned calcite JVM blocks restart.** When the heavydb parent dies, its
  calcite java child survives (parented to init) and holds the calcite port —
  restart fails with a misleading "orphaned Calcite server already running".
  Identify by `-DLOG_DIR=/data/heavyai/accessibility-render-data` in cmdline,
  kill by EXPLICIT PID only. Never touch pid-shared instances: the 6274 render
  instance is a separate live tenant with its own calcite.
- **The LLVM duplicate-registration crash is environmental, not binary.** Without
  the pinned nvidia vulkan env, system vulkan pulls a second LLVM into the
  process: instant death with `LLVM ERROR: inconsistency in registered
  CommandLine options`. Required env (same as every render instance on this
  host): `VK_DRIVER_FILES=/data/nvidia-595.84/nvidia_icd.json`,
  `VK_ICD_FILENAMES` same, `LD_LIBRARY_PATH=/data/nvidia-595.84/lib:<install>/ThirdParty/lib`.
  When a binary "crashes on startup" but the same binary runs fine elsewhere,
  diff `/proc/<working-pid>/environ` before suspecting the binary.
- **`--port 7574` alone does not bring up the HTTP/binary listeners.** The
  webserver proxies API/render traffic to 7578/7576 — thrift-only startup looks
  healthy (queries answer!) while dashboards silently fail. Must pass
  `--http-port 7578 --http-binary-port 7576 --calcite-port 7579` explicitly.
- **Post-restart verification is three-layered**: ports open AND thrift query
  answers exact row counts AND a dashboard loads in a browser. The 8578
  webserver reconnects automatically; if not, restart it with its actual
  cmdline (`-d /data/heavyai/accessibility-render-data`, NOT the stale
  run-accessibility-webserver.sh values which point at accessibility-data/8478).
- Curl on dashboard URLs returns 404 even when healthy (SPA fallback) — never
  use curl status as a health signal; use the port probe + thrift query.
- **Repeatable health probe**: `maraathi:/home/mike/mapvenv/bin/python
  /data/heavyai/check-accessibility-render.py` — layered checks (ports, process
  identity+vulkan env, orphan calcite scan, exact thrift row counts), exit 0/1.
  Run after any restart, before any "dashboards are broken" investigation, and
  as the regression gate after touching the render install. Note: nohup-
  daemonized heavydb is legitimately ppid 1 — orphan detection keys on java-ness
  plus absence of the live heavydb, not ppid.

## CUDA OOM is FATAL and trivially reachable on the co-tenanted 4090 (2026-12-05)

A scalar `SELECT A5_LonLatToCell(...)` probe — one row, trivial compute —
crashed the render backend (7574) with CUDA_ERROR_OUT_OF_MEMORY → abort.
The GPU is co-tenanted with training jobs; even small query-time allocations
can fail, and the server treats CUDA OOM as fatal (signal 6). Operational
consequences: (a) never probe UDFs/ad-hoc GPU queries against the production
render instance casually — measure headroom first (ctypes cuInit/cuMemGetInfo);
(b) DGGS dynamic groupby at scale is real GPU work — validate rw before ca;
(c) the positive forensic: the query reaching execution proves the DGGS UDFs
ARE registered in the production-render 862ff36dfe binary.

## Accessibility CPU backend (7474) — restart doctrine (2026-12-05)

The nanfix/GeoParquet CPU instance (thrift 7474 / http 7478 / calcite 7479,
data `/data/heavyai/accessibility-data`, install-nanfix build 862ff36dfe-cpu)
died silently — no fatal in its log, memory pressure the unproven suspect.
Canonical restart: **`/data/heavyai/run-accessibility-cpu.sh`**. Traps:
- `--allowed-export-paths` requires JSON-list syntax `["/data/heavyai"]` —
  a bare path fails startup with "malformed" before any listener comes up.
- CPU binary needs NO vulkan/nvidia env (that's render-only).
- Same orphaned-calcite restart trap as the render instance.
- Dasymetric service (7577) depends on this instance, not the render one.

## Dasymetric cache is NOT free space (2026-12-05, learned by breaking the service)

`/data/heavyai/dasymetric-v2/cache/` holds the WorldCover-masked GHS-POP grids
(`masked_pop_{region}.{npy,json}`) the live service reads per request. Deleting
it breaks all compute requests with FileNotFoundError. Regeneration path:
`prepare_inputs.py rw de ca` (~minutes for rw/de, tens of minutes for ca
worldcover). The re-downloadable bulk was the GEM calibration tiles, which are
only needed for recalibration — but the directory as a whole is load-bearing.

## Terrain flow routing — operational facts (spike-validated 2026-12-05)

- **whitebox CPU flow routing is fast enough — do not build GPU kernels.**
  Measured on maraathi (48 threads, 4M cells): conditioning+fill 0.24s, D8
  accumulation 0.25s, D-infinity 0.39s, streams vectorize 0.16s, watersheds
  0.28s — ~2.1s total. Compute belongs OUTSIDE heavydb (array-native), heavydb
  ingests results. Full report: maraathi /data/heavyai/terrain-spike/TERRAIN_SPIKE_REPORT.md.
- **GEM-15 v1 is superseded by v1.1** (vertical datum EGM96→EGM2008). Any new
  work must use v1.1; the dasymetric service inherits this. Never mix vertical
  datums within one hydrologic computation.
- **Hydrologic tiling must respect watershed closure** — arbitrary rectangular
  tiles produce wrong flow accumulation at edges. Watershed-aware tiling is a
  hard requirement for scale-out.
- heavydb raster ingest: flow-accumulation GeoTIFF → 3.97M cells in 0.4s,
  render_vega warm 83ms. Gotcha: imported band column is `band_1_1` not `band_1`.
  Whitebox nodata is -32768 and must be normalized before ingest.

## ML model file persistence (ml_model_save/ml_model_load, 2026-12-06)

Landed: `MLModelSerialization.{h,cpp}` + `ml_model_save`/`ml_model_load` UDTFs
+ MODEL_SAVE_LOAD_ROUND_TRIP gtest (66/66 green on smoke). Commit
`5563594fec` here; upstream mirror `mflaxman10/mapd-core` branch
`pr/ml-model-persistence` (`a030fbf40`).

Hard-won traps:

- **New compile-time TFs are silently dropped** unless the function name is
  in `whitelisted_table_functions[]` in
  `QueryEngine/TableFunctions/TableFunctionsFactory.cpp` (alphabetical,
  compile-time sorted+distinct check). `add()` returns early with no error —
  symptom is calcite "No match found for function signature" at query time,
  not a registration error. ML-gated functions also need `ml_table_functions`.
- **`AbstractMLModel`'s ctor base64-decodes its metadata arg** —
  `getModelMetadataStr()` returns the DECODED JSON; feeding it back to a ctor
  throws "attempt to decode a value not in base64 char set". Serialization
  must `shared::encode_base64()` the stored JSON before reconstruction
  (`Shared/base64.h`).
- **Classic DAAL deserialization**: `OutputDataArchive::setSharedPtrObj(ptr)`
  (factory reconstructs the concrete class via serTag in the stream) — the
  model classes are abstract, `new Model()` and most `Model::create()` don't
  exist (decision_forest regression has no create at all). DAAL naming is
  inverted: InputDataArchive serializes, OutputDataArchive deserializes.
- **oneAPI archives** (`binary_output_archive`/`binary_input_archive`) live in
  `oneapi/dal/detail/archives.hpp` — NOT pulled in by
  `detail/serialization.hpp` (which only declares the generic
  `output_archive`/`input_archive` wrappers).
- **`AbstractMLModel` is a virtual base of the tree models** — static_cast
  downcasts are illegal, use `dynamic_cast`.
- DAAL archives are NOT self-delimiting — length-prefix them when other
  fields trail in the blob.
- Port path map: internal `SystemFunctions/os/ML/` ⇄ upstream
  `SystemFunctions/ML/` (and `os/MLTableFunctions.*` ⇄ `SystemFunctions/MLTableFunctions.*`).

## Unified port/build flow for smoke (adopted 2026-12-06)

The internal and smoke-host (`~/heavydb`) repos are DISJOINT git DAGs (no
merge base — file-level near-identical, ~5.4k differing files). Unify at the
remote level, not the branch level:

- Source of truth: this repo, branch `feat/geo-catalog-rpc`, pushed to
  `mapd-fork` (github `mflaxman10/mapd-core`).
- Smoke build branch: `arrowfix` in the host repo — geo-literal-test base
  (`b36e86955`) + ported fixes; checked out in worktree
  `/home/ubuntu/heavydb-arrowfix-src`; ALSO pushed to `mapd-fork/arrowfix`
  so the mirror preserves both lineages.
- Port path (no more scp patching): commit+push here, then on the host:
  `cd /home/ubuntu/heavydb-arrowfix-src && git fetch fork feat/geo-catalog-rpc
  && git cherry-pick <sha>` — cherry-pick across disjoint DAGs = the same
  patch-application semantics as git am, minus file shuffling. Conflicts
  happen only where the lineages legitimately diverge (AGENTS.md is
  per-tree: resolve --ours + append the new section).
- Host cannot push to github (https, no creds) — capture host-side work by
  `git fetch smoke-host <branch>` here + `git push mapd-fork`. The
  `smoke-host` remote = `ssh://heavydb-smoke/home/ubuntu/heavydb`.
- Build: `/tmp/build_arrowfix.sh` (docker mounts worktree→/workspace,
  build-render object dir — CMakeCache is path-agnostic). ENABLE_TESTS
  lives in build-render/CMakeCache.txt — flip OFF when done.

## ArrowResultSetConverter NOT NULL crash + smoke instance traps (2026-12-06)

**The bug (fixed, internal `c4985e5173`):** `sql_execute_df` SIGSEGV'd ~0.5s
after "Finish query execution" on ANY query returning a NOT NULL
dict-encoded string, decimal, or text column — `is_valid` bitmap is only
populated for nullable cols, but several `appendTo*Builder` paths in
`ArrowResultSetConverter.cpp` dereferenced it unconditionally
(`(*is_valid)[i]` in dict remap loop + list-builder else-branches;
`CHECK_EQ(is_valid->size(), ...)` before the `nullable()` guard in
Decimal128/StringBuilder). Minimal repro that killed the server:
`SELECT 'a' AS s`. Upstream master already rewrote this file
(`ResultSetConversion.cpp`, class-based builders, all null-safe) — the
bug is lineage-only; no upstream PR needed. Verified on smoke via
dedicated worktree `/home/ubuntu/heavydb-arrowfix-src` @ b36e86955 +
patch → build-render binary survives int/string/decimal literals,
UNION ALL, dict strings, arrays, and the full 11-notebook heavyai
examples suite.

**Sibling data bug (same class, found by the new regression fixture):**
the non-nullable `TEXT[] DICT` list-builder branch also never called
`InsertMemoValues` — indices emitted into an empty Arrow dictionary
(client sees `ArrowIndexError: Index N out of bounds` at read). Fixed by
mirroring the nullable branch's `InsertMemoValues(*column_builder.string_array)`.

**Union dict-id namespaces (third bug class, fixed 2026-12-06):**
`SELECT dictcol UNION ALL SELECT 'lit'` SIGABRT'd the Arrow path in
`StringDictionary::getString` (`string_id < str_count_ (0 < 0)`). UNION
results live in `appended_storage_` per branch; raw row-buffer ids are in
the dict space of the *storage that produced the row* (post
`translateDictEncodedColumns` = branch-0's dict key), while the merged
`ResultSet::targets_` column type can advertise a different key
(`(0,0)` literal). `getUniqueStringsForDictEncodedTargetCol` resolved all
raw ids on `getColType`'s key → wrong proxy → CHECK abort. Row mode
survived because `getString`/`makeTargetValue` read `storage->targets_`
per row. **Rule: dict-encoded ids in a ResultSet are namespaced by the
producing storage's `targets_[col].sql_type` dict key — never resolve raw
ids through the merged/output column type.** The pluck now groups ids by
`findStorage(row).storage_ptr->targets_[col].getStringDictKey()` and
routes dict_id==0 to `getLiteralStringDictProxy` (like `getString`).
Residual risk: if storages ever coexist with *different* dict keys for
one column (translation skipped), the flat `int32→pos` string_remapping
collides — CHECK(.second) fails rather than silent corruption.

**Invariant for anyone touching this file:** `is_valid` is a
`shared_ptr<vector<bool>>` that is NULL whenever `!field->nullable()`
(`create_or_append_validity` returns early). Rules: (1) never deref
`is_valid` — including `is_valid->size()` in CHECKs — outside a
`field->nullable()` guard; (2) non-nullable dict-list branches still
need `InsertMemoValues` before `AppendIndices`; (3) literal projections
(`SELECT 'a'`, `SELECT 1.5`) produce NOT NULL columns — always include
them when testing Arrow conversion.

**Regression tests:** `Tests/ArrowIpcIntegrationTest.cpp` now has a
`test_data_notnull` fixture (all 8 crash-class column types) +
`IpcCpuNotNullColumns` / `IpcCpuLiteralProjections` /
`IpcCpuUnionDictColumns`. Every pre-existing
fixture column was nullable — that's why the bugs survived for years.
heavyai `tests/test_loaders.py::test_build_row_desc_string_dtype` covers
the pandas-3 `str` dtype fix (`4d4df55`).

**Smoke traps that burned a day:**
- `--enable-runtime-udfs` + missing libtorch → server SIGSEGVs ~90s
  post-boot (runtime-lib loader crash). Drop the flag; nb06-style UDF
  demos skip gracefully.
- heavydb binds FOUR ports: `--port`, `--http-port`, `--calcite-port`,
  AND `--http-binary-port` (default 6276 — collides with p32's). Any
  test instance launch needs all four explicit or it dies at bind.
- `install-fb4-20261203` render build is unstable (segfaults under
  light load even with cuda-stubs + --cpu-only) — don't use it for
  verification; use build-render or install-geo-literal packages.
- ssh `-L` tunnels launched via `&` inside exec go half-dead (process
  alive, listener dead). Use `ssh -fN -o ExitOnForwardFailure=yes
  -o ServerAliveInterval=15`.
- The geo-literal-src worktree is another session's dirty WIP
  (CuGeoDistanceTableFunctions.hpp referenced but missing → its build
  fails at TF-factory gen). For isolated builds: `git worktree add` a
  clean tree and reuse `/home/ubuntu/heavydb/build-render` (CMakeCache
  is `/workspace`-relative, so any mounted worktree shares objects).

## Temp-geo join/predicate crash classes — fixes + rules (2026-12-06, cugeo worktree)

Three crash classes fixed and regression-tested on the cugeo worktree
(`~/heavydb-cugeo-src`, detached HEAD chain `aba511bdb` → `3dee71690` →
`655b551ef` → `c9f93859e` → `7443e74fb`). Rules that generalize:

- **`tf_geo_collect` / `tf_geo_dump` are the GPU-free temp-geo repro path.**
  Both are pure coordinate repacks (no cuGeo, no GEOS), so a
  `TABLE(tf_geo_collect(CURSOR(SELECT poly FROM t)))` produces a real
  flatbuffer temp-geo column on ANY cpu-only instance. This exercises the
  flatbuffer intermediates, join-fetch, cursor seam, and count-op codegen
  with zero VRAM — the unlock when the co-tenanted 4090 is full. Output
  column names: `collected` (collect), `pts|lns|polys` (dump).
- **Lazy-fetch logical-vs-physical key asymmetry (issue class, watch for
  recurrences).** `PlanState::registerNonLazyFetchExpression` marks only
  LOGICAL column keys to-fetch when any target usesFlatBuffer. Any codegen
  path that expands a marked column into physical encoding parts (geo
  coords/sizes cols, varlen, arrays) must propagate the logical
  marked-to-fetch state to part keys — else parts codegen lazy, return the
  row-position lv, and a consumer that treats lv as a buffer pointer
  segfaults (iter=0x1 → `fast_fixlen_array_buff` → SIGSEGV). Fixed for
  physical-geo expansion in `codegenColVar` (3dee71690).
- **`condition_` is not always a `RexOperator*`.** After the left-deep
  inner-join fold, a bare `RexInput` (a boolean column used directly:
  `WHERE y.flag`) is a legal `condition_`. Never
  `CHECK(dynamic_cast<const RexOperator*>)` — resolve notnull via
  `getSourceNode()->getOutputMetainfo()[getIndex()]` for RexInput, else
  conservatively nullable. Fix: 655b551ef in `RelLeftDeepInnerJoin.cpp`.
- **Env-gated debug prints must NEVER read column-buffer contents.**
  Buffers can be `cudaMalloc` device pointers on the GPU path (managed vs
  device-only varies by column class — temp-geo flatbuffers were managed
  and readable; a bool TF output col was device-only and a host memcpy
  SEGV'd the server). Print pointer values and sizes only; buffer bytes
  only under an explicit `mem_level == CPU_LEVEL` check. This cost a full
  false-bug chase — the "GPU kernel SEGV" on bare-bool filters was
  entirely self-inflicted instrumentation. All G2CDBG sites stripped in
  c9f93859e.
- **`GROUP BY` over geometry is unsupported** ("Group by geometry not
  supported") — group by a scalar sibling column instead when testing
  mixed-projection aggregate paths.

## maraathi heavysql + build traps (2026-12-06)

- heavysql runs ON maraathi at `/data/heavyai/<install>/bin/heavysql`
  with `-q -u admin -p HyperInteractive --port <port>`. The positional
  arg is the DATABASE name — `heavysql localhost:17574` parses it as a
  db name and fails with "Database name localhost:17574 does not exist".
- nvcc `Error 1` with NO diagnostics at high make parallelism is a
  transient resource kill (seen at load≈13) — retry before suspecting
  source. Verified: identical tree built clean on retry.
- Killing instances: `pgrep -f <pattern>` inside a remote command
  matches the remote shell's own cmdline (the pattern is in the ssh
  command string) and kills the session — hit twice this session.
  Enumerate `/proc/<pid>/exe`, kill explicit PIDs, verify both
  directions (global rule 4).
- Port-collision zombie: launching a second instance on a held port
  leaves an ld-cugeo process alive that never serves. Check
  `ss -tlnp | grep <port>` for actual port ownership, not process
  existence; orphaned calcite java children also survive heavydb kills
  and hold the calcite port.

## Temp-geo regression harness (2026-12-06)

`Tests/geo/test_temp_geo_join_predicates.py` (committed 7443e74fb) —
heavysql battery asserting all three fix classes plus physical-column
oracles. 19/19 green on g2c1 GPU; fully CPU-instance capable.
Run: `python3 Tests/geo/test_temp_geo_join_predicates.py --heavysql
/path/to/bin/heavysql --port <p>`.

## Internal-lineage build on smoke — CANONICAL (2026-12-07 cutover)

`feat/geo-catalog-rpc` (this repo) now builds AND runs in the deps
container. The internal worktree is the canonical smoke build going
forward; `arrowfix`/`~/heavydb` (NVIDIA lineage) is the fallback.

- **Build**: src worktree `/home/ubuntu/heavydb-internal-src` (remote
  `fork` = github mflaxman10/mapd-core), objects
  `/home/ubuntu/heavydb/build-render` via `/tmp/build_internal.sh`
  (docker `heavydb-deps-pdal284-ubuntu22.04`, mounts src→/workspace,
  build→/workspace/build, `make heavydb -j8`). ~19 port commits to get
  linking: GDAL CSLConstList/CreateField, thrift TOutput::instance,
  boost::numeric_cast include, arrow decimal128, AWS-SDK log streaming,
  QueryPlanDagExtractor adaptors, globalOutput sites, libICU/xerces,
  FindGDALExtra jpeg/xml2/zstd/gomp, Arrow lz4/bz2, libarchive libmd,
  rdkafka lz4/CURL, and the `DataMgrThrustContext` pimpl refactor
  (`aa8e82001c` — nvcc expands `__CUDA_ARCH_LIST__` into thrust's
  versioned namespace, g++ leaves it literal → cross-TU mangled-name
  mismatch; fix = NVIDIA's opaque-context refactor).
- **Build traps**: `-j8` swallows real errors — rerun `make <target>
  -j1` for the true error. `QueryRenderer/Data` is gitignored (needs
  `git add -f`). Shared build dirs accumulate STALE generated files
  from other sessions' builds (TableFunctionsFactory_* with wrong
  include paths, gen-cpp from other thrifts) — delete and regen, or
  they fail with phantom missing headers. Root disk is ~1GB free —
  `docker run --tmpfs /tmp` keeps gcc temps in RAM.
- **Instance**: `heavydb --data /tmp/internal-data -p 8474 --http-port
  8478 --calcite-port 8475 "--allowed-import-paths=[\"/tmp\"]"` with
  `LD_LIBRARY_PATH=/home/ubuntu/cuda-stubs:/home/ubuntu/geoslibs`
  (cuda stub, libgeos_c). Flags are OLD-STYLE: `-p/--port` for thrift
  (no `--thrift-port`, no `--enable-thrift-server`); import-paths wants
  quoted JSON list syntax.
- **Stale-process trap**: after a relink, a still-running old binary
  shows `(deleted)` in readlink and `pgrep -f '*bin/heavydb'` misses
  it — kill by explicit PID. New instance refuses "data directory
  already in use" while the zombie holds /tmp/internal-data.
- **Post-edit rebuild trap**: `git checkout <sha> -- <file>` between
  build-launch and TU-compile can leave the OLD .o (make already
  passed it) — verify the .o mtime changed, `touch` the file, rebuild.
- **Do-not-touch fallback**: old arrowfix instance PID-group on
  :17474 (`/tmp/refdata`, calcite-1.41.0 jar). Internal uses
  calcite-1.0-SNAPSHOT.
- **Verified green on :8474** (binary 640343536, 2026-12-07):
  sanity gauntlet, dict `UNION ALL 'zz_notindict'` (bug-#7 repro),
  boundary_oracle byte-identical to canonical capture (242 match /
  3 numeric-close / 32 cataloged divergence / 12 capability-gap of
  289), cugeo_oracle 624 clean capability-gaps (libcugeo is
  CUDA-only, maraathi), zarr raster 17/17, geo literal nesting
  44/44. `ST_AsText(ST_GeomFromText(...))` + geodesic
  `ST_GeogFromText` distance verified (needed `7fd9271864` =
  ports of upstream PRs #960/#979, plus `2f445dcd60` ExtensionsIR
  i32 marshal fix for a LLVM FATAL the typing fix exposed).

## maraathi graph-opt build/runtime notes (2026-12-09)

- Configure internal CPU-only builds with `-DCMAKE_EXE_LINKER_FLAGS=-fuse-ld=mold`; the default GNU linker fails final links because PDAL references libunwind symbols. The deps image includes mold at `/usr/local/mapd-deps/bin/mold`.
- The runtime image lacks `libunwind.so.8`. The graph-opt runner copies host Ubuntu `libunwind*.so*` into `/data/heavyai/graph-opt-build/runtime-lib` and prepends that mounted directory to `LD_LIBRARY_PATH`.
- Isolated validation server: container `heavydb-graphopt-smoke`, host thrift `9474`, HTTP `9478`, data `/data/heavyai/graph-opt-build/smoke-data`. Do not disturb production heavydb or the separate internal smoke instance.
- Persistent graph artifact root inside the server data dir is `data/graph_artifacts/`; artifacts use versioned `HGRAPH01` files.
