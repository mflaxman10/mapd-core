# HeavyDB geo/SQL work — prioritized proposal to HeavyAI/NVIDIA
*Fork: mflaxman-layer2 / geo-literal lineage. All bug fixes below verified present in upstream master (byte-identical regions) unless noted. Three already filed as PRs.*

## A. Bug fixes — P0 (server-fatal / silent corruption)

1. **Columnarize `fetch_add` write-position race — defect class, three instances.** Parallel columnar conversion reads rows in logical order but assigns output positions by racy `atomic fetch_add`; engages at ≥~20k rows.
   - a) ORDER BY hidden-key strip-project (`ColumnarResults` permutation path) — `SELECT a,b FROM t ORDER BY c` returned ~random order. **PR-953**, fix + gtest.
   - b) CTAS/ITAS `populateData` value conversion — `INSERT...SELECT ORDER BY` scrambled ~50% of rows; broke in-SQL spatial reclustering. **PR-955**.
   - c) COPY multi-chunk import interleaves thread batches — ordered-file COPY is not order-preserving at scale. *Filed as limitation, not yet patched.*
2. **UPDATE/DELETE with geo-literal predicate = server FATAL.** Update plans set `hoist_literals=false`; geo/array constants had no non-hoisted codegen path → `CHECK(false)` at ConstantIR.cpp:75. Fix: GeoConstant dispatch + non-hoisted `kARRAY` codegen. **PR-957** (upstream file byte-identical).
3. **SEGV: `IS NULL` over computed geometry.** `codegenIsNull` chunk-iterator type-confusion on constructor outputs (`dbd0c55d4c`). Plus `ST_AsText` null-buffer SEGV and accessor-of-computed-geo FATALs (`4817441674`).
4. **`NullCheckCodegen` invalid-IR abort.** Constructor's i64 size lv vs i32 NULL sentinel → icmp width mismatch killed the server.

## B. Bug fixes — P1 (wrong answers, no crash)

1. **NULL in → garbage out.** Null geo inputs materialized as empty-ish geometry instead of propagating NULL — `ST_Area(NULL_buf)` returned 0, `IS NULL` constant-folded false. Fixed across all `Geos_Wkb*` ops + serialization contract (38/38 PostGIS-parity probes).
2. **`MIN`/`MAX` leak null geo sentinels.** Null POLYGON coords store `{NULL_ARRAY_DOUBLE=4.45e-308, NULL_DOUBLE=2.225e-308}`; MIN skips only the latter → `MIN(ST_XMin(g))` returns 4.45e-308 on all-null groups. POINT nulls clean. *Repros in upstream; fix = broaden aggregate null-sentinel check.*
3. **Predicate semantics incoherent.** `ST_Contains=TRUE AND ST_Intersects=FALSE` on the same hole-boundary pair (verified live); poly→poly contains bailed on any holed polygon. Rewritten on a 3-way interior/boundary/hole PIP + proper crossing tests (corpus divergences 32→9).
4. **`ST_Perimeter` excluded hole rings** + latent `int8_t*` read of `poly_ring_sizes` (garbage on >127-vertex rings).
5. **Epsilon snapping corrupts near-boundary answers.** ~1e-9 relative snaps classified strictly-exterior points as on-boundary. Fixed via expansion-arithmetic exact-sign escalation (TwoProdFMA/TwoSum, DEVICE-safe) — divergences 9→1, the 1 a principled PostGIS incoherence.
6. **Zarr/raster import traps**: band→column mapping is positional on filesystem-order enumeration (silent permutation — mitigate via mandatory `raster_import_bands` or sort deterministically); lone root array exposes no subdatasets (unhelpful error); `COPY` rejects `/vsicurl/` at local-path validation; `geo_file` path can't open parquet (missing libduckdb dep).

## C. Feature enhancements — P1 (performance, validated)

1. **Geo bbox fragment pruning.** Versioned positional-array stats on point coords + `_bounds` columns; translator extracts bbox windows (incl. `ST_DWithin` expansion); `skipFragment` prunes disjoint fragments. Force-off flag. 0→23/25 fragment skips on clustered data.
2. **Spatial clustering end-to-end.** `INSERT...SELECT ORDER BY S2_LonLatToCell(lon,lat,30)` now works (fix A1b) → up to ~12× scan reduction; `SORT_COLUMN` DDL already exists upstream. Proposed: DDL-level `CLUSTER BY <geo sfc>` as first-class syntax.
3. **Row-level bbox prefilter cascade.** Inject 4 scalar conjuncts per geo predicate; `should_defer_eval` runs them before the geo kernel (~20% kernel-time cut at 100k rows, scales with selectivity).
4. **Plan-time S2 coverings** for polygon-literal × point predicates (three-way outside/maybe/inside classification).

## D. Feature enhancements — P2 (PostGIS-parity surface)

1. **`ST_Extent` + `ST_Collect` aggregates** (`1c41470850`): Calcite rules rewrite geo aggregates to fused `MIN/MAX` bounds + `Geos_4d` runtime envelope — grouped, bare, filtered forms all correct; plus `tf_geo_union/collect/extent/dump` TFs.
2. **NULL/EMPTY conformance**: `EMPTY` literal plan-time folding (12 capability gaps closed); DE-9IM-consistent boundary rulings.
3. **Function coverage**: `ST_Reverse`, `ST_LineLocatePoint` (first geo×geo→scalar ABI), `ST_Azimuth`, `ST_GeometryN`, `ST_CollectionExtract`, `ST_Multi`/`ST_Force2D`, WKT-constructor alias family.
4. **Flatbuffer geo operands** through all function paths; **cuGeo bridge** relate TFs with packed GeoArrow output option.
5. **`get_geo_catalog`** thrift endpoint (table+col+SRID discovery for clients).

## E. Explicit non-asks

PostGIS rounding bug-compatibility; persistent R-tree indexing (evidence favors clustered-layout + zone-maps: BigQuery ~0.2% bytes, BRIN 1.1–1.6× GiST at 1/10000 size); speculative lenient row-status mode (design hooks in place, flag-gated).

---

Sources: `GEO_IMPROVEMENT_PLAN.md` rev 2, `Tests/geo/boundary_oracle/DIVERGENCE_CATALOG.md`, layer2 commits through `e03cca9720`, PRs heavyai/heavydb#953/#955/#957.
