# GeoParquet FDW port — build host state (handoff)

## Build host: heavydb-smoke (us-east-1)
ssh -i ~/.ssh/firescore_keypair.pem ubuntu@3.93.54.114
Repo ~/heavydb = PUBLIC heavyai/heavydb + uncommitted rf-knife-edge mods
(backup: ~/rf-knife-edge-backup-20261129.patch — do not clobber).
Build: cd ~/heavydb && ./dev-tools/dev.sh build heavydb \
  --deps-image=ghcr.io/heavyai/heavydb/core-build-ubuntu22.04-static-cuda12.9.2-x86_64:20261121
(needs = sign; dockerized). DO NOT pass --cpu: production recipe is
"gcc / renderer / cuda / static / Release" building incrementally into
~/heavydb/build-render (warm tree, ENABLE_CUDA=ON). --cpu builds into
~/heavydb/build AND FAILS — rf-knife-edge thrust/render code needs CUDA
headers (38 pre-existing __host__ errors, none in geoparquet files).
compile iterations 1-3 fixed: arrow kv-metadata include, geo_encoding_
member placement (protected in base class), Column(i)→Column(pcol_idx)
in stats exemption. Real build log: ~/heavydb/build-render/logs/heavydb.log

## What was ported (fuzz-patched from heavydb-internal commits 1e784072a..5e9dbe8bb)
- New files: WkbDecoder.{h,cpp}, GeoParquetMetadata.{h,cpp} in DataMgr/ForeignStorage/
- GeospatialEncoder.h: processWkbElement + finishGeoElement refactor (fuzz-applied)
- ParquetGeospatialEncoder.h: GeoEncoding enum, ctor threading, WKB branch in appendData,
  geo_encoding_ member NOW protected in base class (was misplaced into LatLon subclass — fixed)
- LazyParquetChunkLoader.cpp: 9/10 hunks fuzz-applied; stats exemption for opaque binary,
  detect-time geometry typing, scan-path encoding resolution at ~line 2028,
  geo_encoding_for_column helper at ~897, factory threading
- DataMgr/CMakeLists.txt: WkbDecoder.cpp + GeoParquetMetadata.cpp added

## Compile iteration state
build-geoparquet1.log errors fixed so far: (1) arrow/util/key_value_metadata.h include
added to GeoParquetMetadata.h; (2) geo_encoding_ member placement. Build 2 running —
check ~/build-geoparquet2.log for next errors. Expect more iterations.

## NOT yet done
- gap 4: bbox-covering pruning/pushdown (largest piece, unstarted)
- end-to-end scan test of landuse.parquet mirror on maraathi after deploy
- deploy pipeline: heavyai-install packaging → maraathi

## 2026-11-29 — END-TO-END VALIDATED on heavydb-smoke
- build7 (shim) linked: binary + tarball in build-render. gomp link fix
  appended to GDAL_LIBRARIES in CMakeLists.txt (static libgdal needs it).
- gdal313/pdal ABI mismatch root cause: user bumped GDAL 3.10.3→3.13.3
  in scripts/common-functions.sh but PDAL_VERSION stayed 2.4.2 — deps
  image internally inconsistent. Chosen fix: rebuild pdal 2.8.4 in
  container layer (~/build-pdal2.sh). State: builds to 96% then H3
  symbol collision (pdal vendored H3 vs mapd-deps H3, PDALH3 prefix
  mismatch). Shim (Geospatial/Gdal313CompatShim.cpp) bridges meanwhile.
- smoke instance: ~/start-smoke.sh (LD_LIBRARY_PATH=~/cuda-stubs —
  cuda compat lib + vulkan/EGL/GL extracted from deps image; CPU
  fallback works). heavysql admin/HyperInteractive.
- VALIDATED: foreign table landuse_ll over local copy of landuse
  mirror parquet — 1594/1594 geoms decode, ST_Area byte-exact vs
  independent python oracle (4380.1499 etc). German landuse, UTM32N.
- Two scan-path fixes applied on host AND mirrored to internal repo:
  Column(i)→Column(pcol_idx) in stats exemption; encoding resolution
  must use parquet-side column name (DDL renames, e.g. geometry is a
  reserved word → geom, but geo metadata keys the parquet name).
- pkill footgun: use pattern "[b]in/heavydb" — bare pattern self-matches
  the invoking shell through ssh.

## 2026-11-29 update — gaps 1-3 VALIDATED end-to-end; gap 4 re-scoped by empirics

### Validated on heavydb-smoke (build8 binary, CUDA build-render tree)
foreign table landuse_ll over geopandas-written landuse mirror parquet:
COUNT(geom)/COUNT(*) = 1594/1594, zero rejections; ST_Area byte-exact vs
python/shapely oracle (4380.1499/53211.9897/5968.1218). Column-rename fix:
encoding resolution must use the PARQUET column name (geometry), not the
heavydb name (geom) — DDL renames reserved words.

### Gap 4 empirics (prune_big: 10 row groups x 1M rows, val correlated 0-9)
SELECT SUM(length(junk)) WHERE val = 42  -> execution_time_ms 30   (all pruned)
                            val = 5   -> 21   (one row group)
                            val >= 0  -> 9769 (full scan)
CONCLUSION: scalar fragment pruning ALREADY WORKS end-to-end for foreign
tables (footer stats -> chunk metadata -> Executor::skipFragment). Gap 4's
scalar half needs NOTHING.

### Spatial pruning: bigger than documented — a novel engine capability
- skipFragment (QueryEngine/Execute.cpp:4741) only handles simple
  column-vs-constant integer/time/fp quals; spatial function predicates
  never reach it.
- kBBOX_INTERSECT exists ONLY as a join-hash-table accelerator
  (ExpressionRewrite.cpp); nothing uses it for fragment pruning.
- Even NATIVE heavydb tables do not spatially fragment-prune. Implementing
  bbox-covering pruning for foreign tables would exceed native capability —
  real planner/engine work, not FDW glue.
- PRE-EXISTING BUG (orthogonal, reproduces on native tables):
  ST_Intersects(multipolygon_col, ST_GeomFromText(polygon)) returns 0 rows
  even when the polygon covers everything; native CTAS copy behaves
  identically. ST_Distance/ST_Contains-style point predicates work fine.
  Decode path is proven correct (ST_AsText round-trips) — this is a
  heavydb-native poly-poly predicate gap, NOT a foreign scan bug.

### pdal / deps image — the real story
- heavydb DOES use pdal: point cloud table functions
  (QueryEngine/TableFunctions/SystemFunctions/PointCloudTableFunctions.cpp
  + Shared/Loaders/PdalLoader.cpp), gated on ENABLE_POINT_CLOUD_TFS /
  find_package(PDAL). Link enters via PDAL_LIBRARIES (pdal_base pdal_util
  target names from pdal 2.4.2's own cmake config) appended to
  MAPD_LIBRARIES at CMakeLists.txt:972.
- Deps image inconsistency: gdal 3.13.3 (user upgrade) vs pdal 2.4.2 objects
  referencing removed no-arg OGRGeometry::IsValid -> shim bridges the link,
  but ABI purity argues for real upgrade.
- pdal 2.8.4 DOES compile clean against gdal 3.13 (libpdalcpp.a, single
  merged archive — vendor libs are object-merged). Fixes needed: CSLConstList
  constness (Raster.cpp:698), neuter unconditional add_subdirectory(faux),
  cmake -DPDAL_LIB_TYPE=STATIC (libraries.cmake).
- make install broken upstream: install(EXPORT) references vendor targets
  not in export set. Manual install done inside container pdalrun:
  libpdalcpp.a + headers into /usr/local/mapd-deps, old split libs
  (base/util/arbiter/kazhdan/lazperf/libpdalcpp.so) REMOVED, hand-written
  PDALConfig.cmake (PDAL_LIBRARIES=/usr/local/mapd-deps/lib/libpdalcpp.a).
- New deps image committed on host: heavydb-deps-pdal284 (29GB).
  Rebuild: build9 = dev.sh build heavydb --deps-image=heavydb-deps-pdal284
  --output-dir=~/heavydb/build-render, log ~/build-geoparquet9.log.
  Risk: PdalLoader.cpp API drift 2.4->2.8; missing transitive static deps
  (zstd/lzma etc.) at final link. Shim REMOVED 2026-11-29: Geospatial/Gdal313CompatShim.cpp deleted from host tree + CMakeLists add_library ref removed; never existed in internal repo. Caveat: removal happened mid-build18 — if the shim object had not yet compiled, build18 may fail on the missing file; simply rebuild, the removal is correct.

## build11 FINAL: pdal 2.8.4 upgrade COMPLETE and validated
- lazperf/lepcc/h3/json_schema/kazhdan/arbiter vendor libs are SEPARATE
  archives in 2.8.4 (not object-merged) — all copied to mapd-deps/lib and
  listed in PDALConfig.cmake PDAL_LIBRARIES after libpdalcpp.a.
- pdal io/filters headers live in top-level io//filters/ source dirs, must be
  copied into include/pdal/; vendor headers into include/pdal/vendor/ + arbiter
  at include root.
- heavydb binary linked clean against pdal 2.8.4 (zero undefined refs),
  tarball generated: build/heavyai-10.1.0dev-20261129-512ee9f2e5-...render.tar.gz
- Smoke boot gotchas: flag is --cpu-only (not --cpu), --allowed-import-paths
  needs JSON list syntax '["/tmp"]' — write boot script via scp not ssh
  heredoc (quoting). libcuda.so.1 stub at ~/cuda-stubs on host
  (LD_LIBRARY_PATH). Working launcher: /tmp/boot-smoke.sh on host.
- Validated: COUNT(geom)=1594 on landuse_ll with the new binary.
- TODO cleanup: Geospatial/Gdal313CompatShim.cpp is now dead code (nothing
  references no-arg OGRGeometry::IsValid with pdal 2.8.4) — drop + relink
  when convenient. prune test tables (prune_test, prune_big) and
  landuse_native CTAS copy persist in ~/heavydata-smoke.

## ST_Intersects "bug" — RESOLVED: never existed
The suspected poly-poly intersects bug was a test artifact: data is UTM-32
(y ~5.76e6) but test envelopes spanned only y 0-2e6 — nothing was contained.
ST_Distance "wrong" value 3766496 was exactly correct (5766496-2000000).
Validated working on foreign tables: cover-everything envelope at correct
coords -> 1594/1594; selective small envelope -> 10 rows correct selectivity.
REAL footguns discovered instead: (1) geo literals compress to GEOINT32 when
SRID 4326 — projected-CRS predicates should use ST_GeomFromText(wkt, 0) or
ST_SetSRID literals; (2) INSERT VALUES with geo literal unsupported in this
build (OTHER_FUNCTION) — use COPY. Spatial filtering on remote geoparquet
is empirically validated end-to-end as of build11.

## Gap 4 spatial: Path B validated; user decision = B now + A incrementally
- Fork: (A) engine-native struct-leaf flattening + planner rewrite vs
  (B) mirror normalization writing FLAT bbox_xmin/xmax/ymin/ymax float columns.
  User chose both: B now, A incrementally. Feasibility seam for A confirmed:
  schema.getParquetColumnIndex(col_id) already abstracts column->leaf mapping,
  metadata scan iterates leaves directly (LazyParquetChunkLoader.cpp:1705).
- VALIDATED: flat double bbox columns in parquet DO fragment-prune end-to-end
  on the shipped build11 binary. prune_bbox2 (10 row groups x 1M rows, ~1200
  chars junk/row, row-group-correlated bbox zones): impossible-value probe
  (bbox_xmin <= -100.1) -> 8-29ms even cold-first-run; full scans take minutes
  (12GB decoded). Scalar skipFragment machinery is type-agnostic for fp columns
  with stats — no exemptions or engine work needed.
- CAVEAT correction to earlier 450x claim: the original prune_big val=42-vs->=0
  measurement was partly confounded (JIT compile + cold metadata scan inflated
  the 9769ms full-scan figure). Warm full scans of small files are fast; use
  scan-cost-dominated files + impossible-value probes, and note heavydb result
  cache means identical repeated queries measure nothing (vary constants).
- NEXT: extend firescore-api mirror pipeline (parquet/ensure) to append flat
  bbox columns computed per batch via shapely.bounds when the file has a geo
  column — then spatial pruning works with explicit SQL quals today; webserver
  can inject bbox quals for spatial filters until Path A planner rewrite lands.
  Endpoint lives in the firescore-api service on maraathi port 6275 (source
  location unconfirmed — NOT in firescore_backend/app; process predates patch,
  needs rediscovery next session).

## Path B SHIPPED (2026-11-29): firescore-api mirror writes flat bbox columns
- Endpoint source: /data/heavyai/firescore-api/api.py on maraathi (port 6275,
  runs as mike, restart: kill pid + bash run-api.sh --detach; backup at
  api.py.bak-pre-bbox). venv python has shapely 2.1.2.
- Gate extended: geoparquet files (geo kv metadata primary_column) lacking
  flat bbox_xmin/ymin/xmax/ymax now mirror even when stats-compatible.
  Mirror prefix bumped to system/livelink-mirror/v2/ (v1 mirrors lack bbox).
  GOTCHA fixed: FileMetaData.schema is parquet-level with no .metadata —
  must use pq.read_schema().metadata for kv keys.
- VALIDATED end-to-end on real lemgo landuse: v2 mirror (1594 rows) ->
  foreign table landuse_v2 on smoke host -> bbox prefilter window query 11
  rows; bbox+ST_Intersects 10 rows == exact-only count. Textbook two-phase
  spatial filtering works: fragment pruning + bbox row prefilter + exact
  geometry. Mirror rewrite cost ~0.5s for this file (0.17s bbox decode).
- Remaining: webserver can inject bbox quals for spatial filters (until
  Path A planner rewrite); bbox columns are in native CRS units (no
  reprojection — consistent with the CRS-ignorance caveat).


## Automatic spatial-prefilter injection (in-flight, build16)

Two-part mechanism, both halves REQUIRED:

1. **Translator injection** (`QueryEngine/RelAlgTranslatorGeo.cpp`,
   end of `translateBinaryGeoFunction`): positive
   `ST_Intersects/ST_Contains/ST_Approx_Overlaps` with one scan-level geo
   column operand and one `ST_GeomFromText`/`ST_GeogFromText` literal
   operand get ANDed with four bbox range quals
   (`bbox_xmin<=xmax_w AND bbox_xmax>=xmin_w AND bbox_ymin<=ymax_w AND
   bbox_ymax>=ymin_w`) when the scanned table carries flat
   `bbox_xmin/ymin/xmax/ymax` double columns. WKT extent extracted by
   pairwise number scan (`wkt_extent` helper). Never applied to negated
   forms (ST_Disjoint). Best-effort: any failure leaves query unmodified.
   Overlap is a necessary condition for intersection in EITHER argument
   order, so correctness is structural.

2. **Scan input augmentation** (`QueryEngine/RelAlgExecutor.cpp`,
   `collect_used_input_desc`): when a logical geometry column of a scan
   is in the used-input set AND the table has the four flat bbox columns,
   InputColDescriptors for the bbox columns are added at the same nest
   level. WITHOUT THIS the injected quals crash the server with
   `Expected to find (db_id, table_id, column_id)` in PlanState.cpp —
   input collection is Rex-level and runs off the original calcite tree,
   so translator-injected columns are otherwise never scanned or
   registered in `global_to_local_col_ids_`. This was crash-proven on
   build14: pure translator injection is architecturally insufficient.
   Cost: bbox columns scan whenever geom scans even without spatial
   filters (small doubles, acceptable; refine later if it matters).

Interaction with simple-qual pruning: the four injected comparisons
decompose into simple quals in `qual_to_conjunctive_form`, so fragment
zone-map pruning fires through the existing scalar machinery (validated
empirically for flat bbox columns: impossible-value probes 8-29ms vs
minutes for full scans on scan-cost-dominated tables).

Validation status: compile-level only (zero errors in build16 at time of
writing). Live validation pending: (a) correctness — selective-window
ST_Intersects on landuse_v2 must return same count as exact-only
baseline; (b) pruning — impossible-window ST_Intersects on prune_bbox2
must return in ms not minutes; (c) negative controls — ST_Disjoint
unchanged, tables without bbox columns unaffected.


## INJECTION VALIDATION FAILED — unresolved (build16, 2026-11-29)

Crash persists identically after executor augmentation:
`Expected to find (db_id: 1, table_id: 15, column_id: 10)` in
PlanState.cpp during executeRelAlgSeq, core-dumping the server on the
first ST_Intersects against landuse_v2. The augmentation in
collect_used_input_desc did NOT cure resolution. Debug hypotheses for
next session, ranked: (1) input_col_descs feed the scan fetch list but
`global_to_local_col_ids_` registration may happen through a different
structure keyed off used_inputs-derived descriptors — trace who calls
PlanState col-id registration (addColumnToFetch/getColId paths) and
whether augmented descs reach it; (2) rte/nest-level mismatch — injected
ColumnVar uses input_to_nest_level_[scan] but execution-time nest level
for a simple scan-filter query may differ; compare with how the geo
coords ColumnVar (which resolves fine) gets its rte; (3) the augmentation
condition never fires — verify with a debug print whether geom appears in
used_inputs as the logical geo column id at all (physical expansion may
mean only logical-id-by-position is present, and
getColumnIdBySpi translation may yield an id whose is_geometry check
fails). NOTE: build16 binary crashes server on spatial queries vs
bbox-carrying tables — either revert translator injection for a stable
binary (executor augmentation is harmless alone) or keep only for
debugging. ST_DWithin expanded-window injection is implemented in source
(host + local, committed) but UNBUILT — needs rebuild after the base
mechanism is fixed; same crash class will apply to it.


## CRS coherence — analysis complete, implementation BLOCKED ON DESIGN DECISION (2026-11-29)

The seam is located: `LazyParquetChunkLoader.cpp` ~line 2524, detect path
constructs geo column types as bare `SQLTypeInfo(geo_type, false)` — no
SRID/dimension/compression args. `GeoParquetMetadata` already parses and
retains the serialized PROJJSON crs per column (`col.crs`); EPSG code is
extractable from PROJJSON `id.code` (standard member, geopandas writes it).

THE CATCH-22 that blocks naive stamping: heavydb geo literals only
support SRID 0/4326/900913 — `RelAlgTranslatorGeo.cpp` ~line 505 throws
QueryNotSupported for anything else. So stamping a UTM column with its
true EPSG:25832 makes it UNQUERYABLE: a matching literal cannot even be
written, and an SRID-0 literal vs a 25832 column either triggers
transform insertion (unsupported SRID — runtime failure) or silent
mismatched-comparison depending on the transform-insertion rule for
srid-0 operands (needs checking before any implementation).

Correct implementation order for next session:
1. FIRST relax the literal SRID restriction — accept any EPSG code in
   ST_GeomFromText/ST_GeogFromText, treating unsupported transforms as
   pass-through ONLY when both operands carry the SAME srid (correct
   for same-CRS data, which is the geoparquet workflow); throw loudly
   on genuine mismatches instead of silently comparing wrong units.
2. THEN stamp detect-path columns with the true EPSG code extracted
   from PROJJSON id.code; fall back to SRID 0 when crs absent
   (geoparquet spec default is 4326 per spec, but data in the wild
   often omits crs for projected data — treat absent as 0/unknown,
   NOT 4326, to avoid false confidence).
3. Decide compression interaction: GEOINT32 quantization is designed
   for lon/lat ranges — projected columns may need kENCODING_NONE or
   validated comp_param. Check what the current bare constructor
   yields and whether areas were byte-exact BECAUSE of or DESPITE it.

USER-FACING RULE until then (document for livelink users): write spatial
literal windows with explicit SRID 0 — `ST_GeomFromText(wkt, 0)` — for
projected-CRS data. Bare ST_GeomFromText defaults to 4326, and 4326
literals get compressed onto the lon/lat-oriented GEOINT32 grid, which
mangles projected coordinates. The data-scanned columns currently carry
whatever the bare constructor defaults to; same-units comparisons work
only when literals are SRID 0. Validated correct in the lemgo landuse
workflow (10-row selective window, exact-match counts).


## CRS step 1 IMPLEMENTED (unbuilt) — 2026-11-29
Literal SRID restriction relaxed in RelAlgTranslatorGeo.cpp (host + local,
committed): any non-negative SRID now accepted in ST_GeomFromText/
ST_GeogFromText; negative still throws. Same-SRID comparisons are
pass-through by construction since literals carry identical input/output
SRIDs. Mixed SRIDs flow to transform machinery as before (4326/900913
native, others loud failure). UNVALIDATED — no build yet. NOTE: patched
mid-build18 (same TU); build18 output is ambiguous wrt this change —
needs a clean rebuild regardless once the injection fix lands. Validation
plan: ST_GeomFromText(wkt, 25832) should parse without error; same-SRID
literal-vs-literal comparison should work; confirm compression behavior
for non-4326 literals (expected kENCODING_NONE — verify GEOINT32 is not
applied, else projected literals still get mangled — CHECK
translateGeoLiteral compression selection before trusting).


## CRS step 2 IMPLEMENTED (unbuilt) — 2026-11-29
Detect path stamps parquet-declared CRS as column SRID: epsg extracted
from PROJJSON id.code via new epsg_from_projjson_crs() helper in
GeoParquetMetadata (returns 0 when crs/id absent — 0 means unknown,
never false-4326). LazyParquetChunkLoader detect seam now builds
SQLTypeInfo(geo_type, epsg, epsg, false) with kENCODING_NONE retained —
GEOINT32 never touches projected coords. Host + local, committed.
UNVALIDATED — depends on step 1 build for end-to-end use (a 25832
column literal comparison needs relaxed literal SRIDs). Build queue now:
injection fix + DWithin + SRID relax + CRS stamping + shim removal —
one rebuild validates all. Compile risks flagged: header decl insertion
anchor is heuristic; include guard may duplicate in some trees.


## 2026-11-29 — build20/21: ST_DWithin POINT injection VALIDATED; host-file incident notes

### Root cause of "DWithin never injects": wkt_extent rejected POINT literals
`wkt_extent` required `nums.size() >= 4` (two x-y pairs), but POINT WKT has exactly
one pair — so every `ST_DWithin(geom, ST_GeomFromText('POINT(...)'), d)` silently
skipped injection regardless of distance literal type. Decimal-literal folding was
a red herring: int/decimal/double/cast distances all fold to kDOUBLE Constants fine.
Fix: accept `nums.size() >= 2` (degenerate extent is exact for a point, correct
under expansion). Committed fcb8fe6b9.

### build20 validation matrix (heavydb-smoke, all PASS)
- ST_DWithin POINT impossible window on prune_geo_dwithin_bbox (1.5M rows):
  11-13ms for distance literals `10`, `10.0`, `10e0`, `CAST(10.0 AS DOUBLE)`
  (vs 615-621ms uninjected full scan on build19 — ~50x).
- Correctness: landuse_v2 (bbox) == landuse_ll (nobbox) == 163 rows for both
  decimal and integer distances; reversed argument order identical;
  zero-distance edge consistent (1 == 1).
- ST_Intersects regression: still pruned (10ms), unchanged.

### CRS step-2 compile/link fixes committed (were never compile-tested)
- 8740f387b: unwrap `geo_col->crs` optional before epsg extraction (value_or("")).
- ac0f698f5: epsg_from_projjson_crs definition was outside foreign_storage
  namespace — dead global, undefined namespaced symbol at link.

### HOST-FILE INCIDENT + RECONSTRUCTION (read before touching host tree)
RelAlgTranslatorGeo.cpp on the host was accidentally overwritten wholesale with
the heavydb-internal version. Recovery: the file was rebuilt as
`git HEAD + rf-knife-edge-backup-20261129.patch hunks (git apply --include) +
injection diff (local commits ea985197a..cc2aca26c) + surgical port of the
helper-refactor/fold fixes + SRID leniency hunk`. KEY LEARNINGS:
- Host base is the NVIDIA-fork lineage (H3 support: translateGeoH3Function +
  dispatch in RelAlgTranslator.cpp:2064, strict SRID upstream, extra geo ops
  ST_IsSimple/ST_IsRing/ST_Touches/ST_Crosses/ST_Overlaps/ST_Covers/ST_CoveredBy,
  high-precision POINT literal formatting). heavydb-internal is heavyai lineage
  and LACKS all of these. THE TREES ARE NOT FILE-INTERCHANGEABLE — port hunks,
  never copy whole files.
- Post-backup knife-edge mods to the geo file were: injection helper refactor,
  SRID leniency (CRS step 1), wkt_extent fixes. All re-applied and verified.
- /tmp/clobbered_geo.cpp on host = the accidental internal-lineage copy (reference).

### Validation status of CRS steps — build23 VALIDATED 2026-11-29
- CRS step 1 VALIDATED: ST_GeomFromText(wkt, 25832) parses and executes;
  negative SRIDs still throw correctly. Mixed-SRID comparison (25832 literal
  vs catalog-SRID-0 column) correctly fails loud with "ST_Intersects cannot
  accept different SRIDs" — the intended catch-22 behavior. Existing tables
  keep their creation-time catalog SRIDs; the leniency only unlocks literals.
- CRS step 2 (detect-path EPSG stamping): compiles into build20+ but end-to-end
  validation is BLOCKED on schema-inference access: columnless CREATE FOREIGN
  TABLE is rejected by the parser ("(" expected) — schema inference appears
  unreachable via raw heavysql DDL in this version; the detect path is exercised
  through the import/Immerse UI flow instead. Needs a UI-driven or parser-level
  validation path; deferred.
- build21 pdal compile errors were FLAKY (environmental — dev.sh itself warns
  the nvidia container runtime can inject /usr/bin/ccache and break compiles);
  same objects compiled fine in build20/22. build22 link failure was CORRUPT
  generated shader objects (killed mid-write by earlier failed builds —
  "unknown operator 'U' in complex symbol"); fix: move
  QueryEngine/QueryRenderer ShaderTemplates.dir aside + delete stale
  libQueryEngineShaderTemplates.a/libQueryRendererShaderTemplates.a, rebuild.

### Remaining
- gap 4: bbox-covering pruning/pushdown (largest piece, unstarted).
- maraathi deploy: disk UNBLOCKED 2026-11-29 — pruned install-render-20261128-jpeg,
  -s3gpu, install-render-20261129 (unreferenced; live = install-render-20261128-geocat
  for heavydb+calcite, heavyai-install-latest for webserver — do NOT delete those).
  292G free after prune (du had massively under-reported, permission-limited).
  Deploy mechanism: run-heavydb.sh reads HEAVYAI_INSTALL env or its hardcoded
  default; tarball extracts to a versioned dir, flip the default, restart.
- 2GB foreign-chunk-size limit: keep non-geo junk columns small in test parquet.
- disk-cache footgun: heavydata-smoke disk_cache grows 512MB slabs during
  big-scan tests — watch /home/ubuntu/heavydata-smoke size.


## 2026-11-29 — DEPLOYED TO PRODUCTION (maraathi) + end-to-end validated
- Deploy: build23 tarball (heavyai-10.1.0dev-20261129-512ee9f2e5-render.tar.gz,
  489MB) relayed smoke→local→maraathi, extracted to
  /data/heavyai/install-render-20261129, run-heavydb.sh default flipped
  (backup run-heavydb.sh.bak-pre-20261129). Restart: pkill old pid +
  `cd /data/heavyai && nohup bash run-heavydb.sh >>heavydb.out 2>&1 </dev/null & disown`.
  NOTE: the first nohup start did not survive ssh hangup despite nohup —
  always verify with pgrep from a FRESH ssh session afterward.
- Production validation: foreign table landuse_v2_prodcheck over
  /tmp/landuse_v2.parquet (bbox-carrying, copied from smoke host) —
  ST_DWithin(geom, POINT(492300 5766200), 1000.0) = 163 rows, exact match
  with smoke validation. firescore-api on 6275 up; heavydb pid 531767.
- Production DDL notes: parquet server is `default_local_parquet` (not
  local_parquet); foreign tables need DROP FOREIGN TABLE (not DROP TABLE);
  column count in DDL must exactly match parquet logical columns.
- IMPORTANT production caveat: the v1 mirror tables (livelink_test_landuse2
  etc.) type geometry as TEXT — injection needs the v2 mirror tables with
  typed GEOMETRY columns + flat bbox columns. livelink users should write
  spatial literals as ST_GeomFromText(wkt, 0) until column SRIDs carry
  real EPSG codes (see CRS coherence user-facing rule above).


## 2026-11-29 — v2 ADOPTION STARTED: first production v2 foreign table live
- Inventory: exactly ONE v2 mirror exists in prod s3 — lemgo landuse
  (system/livelink-mirror/v2/private/tenant/lemgo/lemgo-parcels/v2026-11-06.r1/
  files/landuse.parquet, 1594 rows, 1 rowgroup, WKB encoding, PROJJSON crs,
  flat bbox DOUBLE cols). All existing prod foreign tables (livelink_test_landuse,
  livelink_mirror_test, livelink_test_landuse2) still point at v1 TEXT-geometry
  mirrors — they can never inject (see mechanism notes: bare-RexInput requirement
  + per-row WKT parse cost dominates).
- CREATED livelink_mirror_landuse_v2 on prod (server livelink_test_landuse2_server,
  s3 firescore-data us-west-1): geom GEOMETRY(MULTIPOLYGON) ENCODING NONE + bbox cols.
  VALIDATED: count 1594, non-null geoms 1594, ST_DWithin(pt,1000.0)=163,
  reversed=163, selective-window ST_Intersects=15, impossible window=0 in 6ms
  (vs ~120ms scan path — injection fires in prod: even single-rowgroup files
  prune when the window falls outside the rowgroup bbox-stat extent).
- v1 tables left in place untouched; consumers migrate by pointing at the v2
  table name. firescore-api is generic — no api-side change needed.
- MIRROR WRITER analysis (api.py ~3143): iter_batches(batch_size=50000) +
  write_table per batch → files >50k rows get multiple rowgroups automatically.
  CAVEAT: pruning effectiveness requires spatial clustering of rows — mirror
  writes preserve source-file row order, so benefit depends on source ordering.
  No sort is applied; if pruning matters for a dataset, sort by bbox/hilbert
  at mirror time (future work, ties into gap 4).
- pyarrow S3 footnote: S3FileSystem paths need bucket prefix
  ("firescore-data/system/...") else 301s with misleading bucket parse.
