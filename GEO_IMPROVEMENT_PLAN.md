# heavydb geosql improvement plan — cuGeo transfers (rev 2, 2026-12-02)

Rev-2 changes from execution experience: Phase 1.1 found the lethal defect was
NOT a GEOS exception but a codegen type-confusion SEGV (IS NULL over computed
geometry); exception containment was already adequate in-branch. Availability
matrices must probe physical-column scan paths, not just literals.

## Phase 0 — reconnaissance oracles [COMPLETE 2026-12-02]
- 52-case corpus, 289 probes, sealed PostGIS oracle, comparator, divergence
  catalog in Tests/geo/boundary_oracle/. 242/289 match; findings: contains
  semantics incoherent across type combos; hole-boundary internal
  contradiction (contains=TRUE AND intersects=FALSE same pair, verified live);
  epsilon snapping in kernel arithmetic between 1e-8 and 1e-9; ST_Perimeter
  excludes hole rings; EMPTY unparseable (12 capability gaps, one cause).

## Phase 1 — availability containment [CORE COMPLETE 2026-12-02]
- 1.4 DONE (fixed 2026-12-03, layer2 26dcc0a4d1): UPDATE/DELETE with
  geo-literal predicates was SERVER-FATAL: CHECK(false) at ConstantIR.cpp:75.
  Root cause: update compilation sets hoist_literals=false (dict-string update
  interference), and geo/array constants had no non-hoisted codegen path.
  Fix: GeoConstant dispatch hoisted above the hoist_literals branch + new
  non-hoisted kARRAY codegen serializing element values into module-global
  byte arrays matching the hoisted {i8*,i32} representation. Validated 10/10
  on smoke host (UPDATE/DELETE x uncompressed/compressed x Intersects/DWithin,
  rows match SELECT semantics exactly; dict-string SET regression clean);
  scan codegen unchanged (pruning harness 29 probes 0 failures, same 266 hits).
- 1.1 DONE: codegenIsNull chunk-iterator type-confusion SEGV fixed
  (layer2 dbd0c55d4c, d15 suite 8/8). Constructor call sites already
  exception-contained; degenerate physical geometries scan clean.
- 1.2 RULED 2026-12-03 (two-layer resolution): adopt cuGeo's per-row
  status model at the KERNEL layer — a validity/status word per row is
  forced by GPU execution (kernels can't unwind per-row) and becomes the
  single error channel. But keep QUERY-FATAL surface semantics for
  genuine errors (invalid input, kernel failure): statuses aggregate to
  a query error, preserving today's observable behavior, heavydb
  arithmetic-error consistency, and PostGIS conformance diffs (a case
  PostGIS errors on has no NULL to compare). NULL in -> NULL out is NOT
  part of the error-model ruling — it is plain SQL correctness and fixes
  the null-input-garbage bug (folded into 3.2 as a plain bug). Design
  the status word so a lenient status->NULL mode is a cheap flag later;
  do NOT build leniency speculatively (flag-gated error semantics double
  the conformance test burden). Measured facts that motivated this:
  GEOS_OR_H3 is query-fatal not row-level; null constructor inputs
  materialize as garbage empty-ish geometry instead of propagating.
- 1.3 RESIDUAL (low): toWkb-path ring-closure audit. tf_geo_union normalizes;
  ingest auto-closes.

## Phase 2 — filter-then-refine performance [KICKED OFF 2026-12-02]
- 2.1 DONE (validated 2026-12-03): per-fragment bbox metadata pruning.
  layer2 commit a747fd0463; smoke host geo-literal-test commits
  439a1789a+bc3d54fd2 (binary heavyai-...-20261203-2aa57c5307-cpu).
  Positional array stats (versioned kGeoPositional metadata) on point-coords
  and _bounds physical columns; translator extracts bbox windows from
  Intersects/Within/Contains/DWithin over scan col vs geo literal (top-level
  AND conjuncts only); Executor::skipFragment skips disjoint fragments;
  GEOINT quantization padded symmetrically on both window and fragment sides;
  force-off flag --enable-geo-bbox-fragment-pruning=false.
  Differential validation: 29 probes x off/on byte-identical, 0 collection
  failures, 266 skip hits on vs 0 off, exactly 21 extractions (one per
  positive probe, zero for NOT/OR/disjoint controls). Harness:
  Tests/geo/test_geo_bbox_fragment_pruning.py. Operational semantics in
  AGENTS.md ("Geo bbox fragment pruning"). NOTE: positional stats exist only
  for chunks written by the new binary — pre-existing tables never prune
  until rewritten.
- 2.2 fast-path differential harness institutionalized (DGGS layer-2 pattern
  generalized; shortcut admission by proof over facts, never tolerance).
- 2.3 viewport/predicate decomposition — DONE 2026-12-03 (row-level bbox
  prefilter cascade; details below).

## Phase 2.3 — row-level bbox prefilter cascade (DONE 2026-12-03)

Ships the second half of filter-then-refine: 2.1 prunes whole fragments;
2.3 rejects rows inside surviving fragments before the exact predicate
kernel runs.

Mechanism (layer2 `2f3a9c1`+`d4c62ffa2e`, smoke `8a13769e1`, binary
`8a13769e10`):

- `extractGeoBBoxWindows` (the 2.1 extraction site — same literal-extent +
  DWithin-expansion math, same guards: top-level AND conjuncts, geo
  predicate vs ST_GeomFrom*/WKB/GeoJSON literal, matching SRIDs, GEOMETRY
  not GEOGRAPHY) gained an optional `prefilter_quals` output: for each
  extracted window it additionally emits 4 cheap scalar conjuncts.
- Per geometry class:
  - POINT column: `ST_X(pt) >= lit_xmin AND ST_X(pt) <= lit_xmax AND
    ST_Y(pt) >= lit_ymin AND ST_Y(pt) <= lit_ymax`. Necessary condition:
    intersects/contains/within/dwithin all imply the point lies inside the
    literal's (already padded + expanded) bbox. Point coords are a raw
    TINYINT byte blob physical column — scalar decode goes through the
    ST_X/ST_Y GeoOperators, which handle compressed/uncompressed
    uniformly.
  - Non-point (POLYGON/LINESTRING/...): bounds-overlap array_at quals on
    the DOUBLE[4] bounds physical column (`bounds[1]<=xmax`,
    `bounds[3]>=xmin`, `bounds[2]<=ymax`, `bounds[4]>=ymin`, 1-based).
- Injection sites: RelCompound conjunctive-form merge and RelFilter qual
  append — pure AND semantics in both.
- Cascade ordering: `should_defer_eval` (LogicalIR) extended to defer
  quals containing `GeoBinOper` subtrees or `ST_*` FunctionOpers — this
  covers bare predicates AND wrapped forms (DWithin's
  `ST_Distance(...) <= d`, Disjoint's `NOT`). GeoOperator accessors are
  deliberately NOT deferred — they are the prefilter. Effect: primary
  quals (cheap scalar conjuncts incl. injected ones) evaluate first; the
  heavy geo kernel runs only on survivors.
- Flag: `g_enable_geo_row_prefilter` / `--enable-geo-row-prefilter`
  (default on).

Validated on binary `8a13769e10`, s2pts_raw (100k unclustered points,
FRAGMENT_SIZE=4000): 7/7 queries byte-identical off vs on (digests +
full-row sets incl. ORDER BY id), injection VLOG fires on both geometry
classes, ~15-25% lower kernel execution_time_ms at steady state
(~13-16ms on vs ~18-21ms off) — modest at this scale because the window
queries return up to 7.6% of the table; gain scales with predicate
selectivity × kernel cost, and is additive to 2.1 fragment pruning on
clustered tables. Polygon bounds path verified live on poly_test.

Known limitation: prefilter injects only for column-vs-literal patterns
(same extraction guards as 2.1); column-vs-column predicates still pay
full kernel cost per row. Deferred quals also lose intra-AND ordering —
a multi-cond qual evaluated as one deferred tree pays its own conjunct
order; acceptable since prefilter quals precede it.

## Phase 3 — composition repair
- 3.1 flatbuffer geo operands (extern "C" FlatBufferManager decoders).
- 3.2 NULL/EMPTY conformance matrix — DONE (validated 2026-12-03).
  NULL-propagation: 38/38 + d15 12/12; fixes the null-input-garbage
  divergence from Phase 1. Boundary-semantics rulings: all 5 Phase-0
  findings ruled + implemented; corpus divergence 32 -> 9 (of 289),
  harness now 75/75. Deferred: epsilon-snapping family -> 4.1 (done),
  degenerate-ring intersects (done, ruled), EMPTY literal parse ->
  capability gaps (RESOLVED Phase 4.4 — plan-time folding).
  Details at end of doc + boundary_oracle/DIVERGENCE_CATALOG.md
  (Phase 3.2 rulings section).

## Phase 4 — exactness and indexing (strategic; scope depends on 0-2)
- 4.1 exact predicate escalation for boundary-uncertain rows. DONE
  2026-12-03 (build a161292949): expansion-arithmetic exact-sign helpers;
  corpus 9 -> 1 divergence (the 1 accepted as principled — PostGIS's own
  answer is incoherent there). Record at end of doc.
- 4.2 spatial indexing beyond fragment pruning. RESEARCH COMPLETE 2026-12-03
  (SFC/DGGS state-of-the-art survey). Production-validated consensus across
  BigQuery/Snowflake/ClickHouse/Delta/PostGIS-BRIN/GeoParquet: spatially
  correlated physical layout + compact per-block summaries + cheap integer/bbox
  prefilter + vectorized exact refinement. NOT persistent R-trees for scan-heavy
  analytics. Measured anchors: BigQuery clustered geo reads ~0.2% of unclustered
  bytes on selective viewport queries; Spatial Parquet 2 orders of magnitude
  read reduction; ClickHouse Hilbert ~2x over Morton on small 2D ranges,
  Iceberg Hilbert 31% fewer files scanned than Z-order; BRIN within 1.1-1.6x of
  GiST at 1/10000 the size when physically sorted. Key substrate verdict: S2 is
  the best indexing substrate (Hilbert-ordered, exact hierarchy, contiguous
  leaf ranges); H3 is a relational/aggregation key, NOT a clean global sort
  order (resolution in high bits, inexact nesting); A5 claims SFC-range
  properties but immature. Investment sequence for heavydb: (1) physical
  clustering by S2 leaf id or canonical Hilbert/Morton key at write/compaction
  — highest value multiplier since zone maps are only selective when fragments
  are spatially compact; (2) fragment metadata extended with SFC key min/max
  alongside bbox; (3) sparse intra-fragment granule stats only if profiling
  shows surviving fragments dominate; (4) hierarchical cell coverings/chips
  (Mosaic/SQL Server tessellation pattern: outside/maybe/inside three-way
  classification) for exact polygon and distance workloads. Anti-priorities:
  learned indexes (Flood/LISA/Tsunami conditional gains, research-only),
  persistent R-tree as core analytical index, raw H3 integer as sort key.
- 4.3 GPU offload evaluation at the filter/refine seam. DONE 2026-12-03:
  verdict = already wired (predicates bind GPU by default, fatbin +
  device-aware varlen fetch); measured up to 26x on winding refine.
  CPU-only remainder = the GEOS family (per-query-step fallback).
- 4.4 EMPTY literal parse support. DONE 2026-12-03 (validated on
  smoke): plan-time folding — the translator detects EMPTY literal
  operands and folds the predicate to its PostGIS-fixed constant, so no
  physical-column encoding for EMPTY was needed. Closes the 12
  null.empty_* capability gaps; record at end of doc.

## Deferred: PostGIS rounding bug-compatibility; run-to-run determinism
## guarantees; benchmark-shaped optimization of any kind.

## Phase 2.1 recon findings (2026-12-02, subagent recon of layer2 tree)

- FREE WIN ALREADY SHIPPED: `injectFlatBBoxPrefilter` (RelAlgTranslatorGeo.cpp:1866-1940)
  gives fragment pruning TODAY for tables with flat bbox_xmin/ymin/xmax/ymax
  mirror columns — injected range quals become simple_quals and fire the
  existing scalar zone-map skip in Executor::skipFragment (Execute.cpp:4750).
  Zero engine changes for mirror-normalized tables; ST_DWithin expansion
  already handled (line 2404).
- The `_bounds` physical column (per-row bbox DOUBLE[4]) already exists for
  every non-POINT geo type and is computed at ingestion (Catalog.cpp:2979-3118,
  Importer.cpp:1743-1832). Fragment bbox aggregation is nearly free. POINT
  coords are stride-2 fixed arrays — positional stats yield bbox directly.
- Metadata format is versioned with precedent: MetadataVersion{kBase,kRaster}
  (Encoder.h:137) — kGeoPositional bump is the template. FixedLengthArray-
  NoneEncoder::update_elem_stats is the single ingestion hook covering
  INSERT/CTAS/import. readChunkStats needs version threading (small refactor).
- Positional stats required: existing array stats flatten all positions into
  one min/max — useless for bbox. Compute positional stats generically for
  fixed fp arrays; INTERPRET as bbox only after catalog confirmation the
  column is a geo `_bounds` physical column.
- THE CRUX RISK: injected ST_XMin(col)<=const quals are FunctionOper lhs, not
  ColumnVar-vs-Constant, so normalize_simple_predicate (Analyzer.cpp:1585)
  won't classify them as simple_quals and skipFragment never sees them.
  Options: extend normalization (hot shared contract) or sidecar channel of
  bbox-window quals on the execution unit (smaller blast radius, recommended).
- Correctness direction: false-positive overlap is SAFE (row-level filter
  decides), false negatives corrupt results — every comparison direction
  double-checked; GEOINT compressed points compare in compressed space
  (monotonic transform, valid); missing stats must fail closed (not-skippable).
- Fallback architecture if crux blows up: system-maintained shadow bbox
  columns reusing 100% of scalar machinery, no ABI change.
- Row-level bbox short-circuit already exists: Contains/Intersects kernels
  receive per-row bounds (with_bounds=true, line 2052). Fragment-level
  skipping is the only missing layer.

## Phase 4.2 proof-of-value COMPLETE (2026-12-03, smoke host, 100k uniform random points)

End-to-end validation of the clustering thesis using only existing machinery:
export `ORDER BY S2_LonLatToCell(lon,lat,30)` -> geoparquet (WKB + geo metadata)
-> COPY back into a FRAGMENT_SIZE=4000 table. Measured against the unclustered
raw table with the Phase 2.1 pruning binary, identical row counts everywhere:

| query window | raw frags skipped | S2-clustered frags skipped |
|---|---|---|
| 2x2 deg      | 0/25 | 23/25 |
| 10x10 deg    | 0/25 | 19/25 |
| 30x30 deg    | 0/25 | 13/25 |

Raw tables get ZERO skips at every window size because every fragment spans
the whole domain — clustering is the multiplier exactly as predicted; scan
reduction up to ~12x at selective windows even with only 100k rows. Facts
established along the way:
- COPY (CSV and parquet) preserves file row order exactly into fragments —
  sorted-file COPY is a viable clustering path TODAY with zero engine changes.
- `INSERT INTO ... SELECT ... ORDER BY` does NOT preserve order at scale
  (parallel execution scrambles); small single-threaded data only appears
  ordered. Not a clustering path.
- GeoParquet/WKB round-trip through parquet COPY is exact (ST_X/ST_Y match
  source doubles bit-for-bit); `source_type='parquet_file'` required — plain
  COPY misdetects as CSV, and `geo_file` GDAL path cannot open parquet on the
  smoke build (missing libduckdb dep).
- The `S2_LonLatToCell` UDF is bit-exact with reference s2sphere — the apparent
  incoherence that triggered the investigation was entirely the ORDER BY bug
  below.

### ORDER BY hidden-key scrambling — FIXED 2026-12-03 (layer2 8c2f9a3b0f)

`SELECT a,b FROM t ORDER BY c` (key not in select list) returned essentially
random order at scale. Root cause was NOT in the sort itself: calcite pushes
hidden keys into the inner projection and strips them via an outer project,
which re-scans the sorted temp table. That scan columnarizes the sorted
ResultSet through `materializeAllColumnsThroughIteration`, whose parallel
path read rows in correct logical order but assigned output positions by
racy atomic fetch_add — thread scheduling destroyed the order once
`use_parallel_algorithms` engaged (entryCount >= ~20000, exact match with
bisected 18k/20k boundary). Visible keys never take this path (no strip
project); LIMIT queries were unaffected because top-N results are physically
compacted. Fix: deterministic output positions via per-interval non-empty
counts prefix-summed into base offsets before the parallel write phase —
the same bitmap/offset discipline the group-by direct-columnar path already
used. Upstream PR: https://github.com/heavyai/heavydb/pull/953
(bug confirmed present in upstream master, file byte-identical). Validated: 8/8 regression checks (Tests/test_orderby_hidden_key.py)
including cross-run determinism; original S2 export repro now 0 violations
at 100k rows without LIMIT.

PR-953 followup (2026-12-03, smoke binary 29c516a625): reviewer-pushback
optimization + proper test landed on the PR branch. The count phase now
records per-row emptiness in a per-interval bitmap and the write phase
consumes it (bit-scan order = logical row order) — row emptiness is
evaluated exactly once per row instead of twice, so the two-phase
structure costs no more row decodes than the original racy single pass.
Regression test added in upstream gtest conventions:
ColumnarResultsTest.ProjectedPermutationParallelConversion feeds a
20k-row permuted result set through projection-path parallel columnar
conversion and asserts logical order — fails deterministically on the
unfixed implementation. Syntax-validated in the real build environment
(smoke build has ENABLE_TESTS=OFF so the binary itself isn't linked
there). Optimized binary re-validated: 8/8 orderby regression checks +
full pruning differential VALIDATION-PASS (29 probes byte-identical,
266/0 skip hits, 21 extractions).

INSERT-SELECT ordering retested on the fixed binary (2026-12-03, 100k
rows, fragment_size 4000): STILL SCRAMBLED — 49.8% pairwise violations in
physical scan order, fragment spans 75k-93k of the key domain vs ~4k
ideal. The ORDER BY fix did NOT rescue it: insert-write parallelism is an
independent ordering hole (the writer assigns rows to fragments
concurrently regardless of scan order). Consequence: sorted-export +
ordered COPY (geoparquet) remains the ONLY working clustering path;
in-SQL reclustering requires either an insert-select write-ordering fix
or DDL-level clustered ingest (see investment sequence in 4.2).

### ITAS write-ordering race — FIXED 2026-12-03 (layer2 16d4c475c2, smoke 741617d13)

The insert-select scrambling was root-caused to a SECOND instance of the
same fetch_add race, this time in the CTAS/ITAS parallel value conversion
(ParserNode.cpp populateData): logical-order reads, thread-completion-order
write positions once rows_per_block > 20000. Fixed with the same
deterministic discipline: per-resultset compacted positions precomputed
(two-phase parallel count + prefix-sum + fill, SIZE_MAX for empty entries),
conversion writes at pos - block_base. Stop/resume exactness preserved
because positions are monotonic within each thread stride.

VALIDATED end-to-end on smoke (binary 741617d137, 100k points,
FRAGMENT_SIZE=4000): INSERT INTO t SELECT ...,S2_LonLatToCell(lon,lat,30)
FROM s2pts_raw ORDER BY <key> produces ZERO key-order violations in
physical scan order (was ~50%), and the clustered tables reproduce the
full pruning payoff in PURE SQL — no export/COPY pipeline needed:

| window | raw skips | clust_plain skips | clust_sorted(SORT_COLUMN) skips |
|---|---|---|---|
| 2x2 deg   | 0/25 | 23/25 | 23/25 |
| 2x2 deg b | 0/25 | 23/25 | 23/25 |
| 10x10     | 0/25 | 19/25 | 19/25 |
| 30x30     | 0/25 | 13/25 | 13/25 |

(row counts identical everywhere; regression: orderby suite 8/8.)

Key architectural facts established:
- SORT_COLUMN DDL + SortedOrderFragmenter mini-sort ALREADY EXIST upstream
  (fully catalog-plumbed): each insert batch is sorted by the sort column
  before append. For already-sorted input it is a no-op; its real value is
  incremental-insert zone-map quality. A plain table clusters equally well
  for the one-shot recluster path.
- outer_frag_count chunking does not apply to ORDER BY queries (multi-step
  plans return 0), so ITAS sorted reclustering executes as a single query.
- COPY-path ordering is only robust for single-chunk inputs; multi-chunk
  delimited import interleaves thread batches arbitrarily. The SQL-native
  ITAS path is strictly superior — COPY direct-clustering of unsorted input
  remains a documented limitation (would need import-time global sort).

This is a second upstreamable P0 instance of the columnarize race class
(bug exists in upstream master, same file lineage). Upstream PR filed:
https://github.com/heavyai/heavydb/pull/955 (region byte-identical in
upstream master, patch applied cleanly). CTAS-with-ORDER-BY separately
validated on the fixed binary: 0 key-order violations at 100k rows
(same code path, CTAS-ORDER-PRESERVED).

## Where we are — priority order (2026-12-03)

1. **Upstream PRs in review flight**: PR-953 (ORDER BY columnarize race,
   fix + bitmap optimization + gtest regression test) and PR-955 (CTAS/ITAS
   conversion race, same defect class second instance). Follow-on triage in
   progress: UPDATE/DELETE geo-literal crash — UPSTREAM PR FILED
   2026-12-03: https://github.com/heavyai/heavydb/pull/957 (upstream
   ConstantIR.cpp byte-identical to pre-fix; patch applied clean; gtest
   Itas.UpdateDeleteGeoLiteralPredicate added in upstream conventions).
2. **Phase 4.2 clustering — CORE UNLOCKED 2026-12-03.** ITAS write-ordering
   race fixed; SQL-native reclustering validated end-to-end with full
   pruning payoff. SORT_COLUMN machinery already existed upstream.
   Remaining: (d) fragment SFC min/max — ANALYSIS: zero work needed, scalar
   zone-maps on the key column are collected automatically and are tight
   when clustered (exploitation for geo windows is redundant with 2.1 bbox
   pruning; step-4 coverings/chips now implemented as plan-time S2
   coverings — record at end of doc). Open followups: upstream PR for the
   ITAS race instance;
   COPY direct-clustering of unsorted input (import-time global sort) —
   low priority given ITAS path.
3. **Phase 2.3 viewport predicate decomposition — DONE.** Row-level
   bbox prefilter cascade shipped and validated (details above).
4. **Phase 1.2 row-status error semantics — RULED 2026-12-03.**
   Per-row status at kernel layer (forced by GPU), query-fatal surface
   for real errors (status aggregation), NULL in -> NULL out as plain
   bug fix, lenient mode deferred behind a future flag. Unblocks 3.2's
   conformance-matrix framing.
5. **Phase 3 composition repair.** 3.1 flatbuffer geo operands —
   committed (2a0765fb7) + WIP in mflaxman-src tree. 3.2
   NULL-propagation DONE and validated (b36e86955, 38/38 conformance
   + 12/12 d15); boundary semantics DONE (9 -> corpus rulings).
6. **Phase 4.1 exact predicate escalation — DONE 2026-12-03** (build
   a161292949, corpus 9 -> 1 divergence; the 1 accepted as principled).
   **4.3 GPU offload — DONE 2026-12-03** (verdict: seam already wired,
   up to 26x on refine; GEOS family stays CPU by necessity).
7. **EMPTY literal parse support — DONE 2026-12-03**, validated.
   Plan-time folding in RelAlgTranslatorGeo.cpp
   (is_empty_geo_literal); the 12 null.empty_* capability gaps close
   without a physical-column encoding. Remaining open followups after
   this: upstream PR followups, GEOS-predicate native reimplementation
   (only if a GPU workload demands it). Step-4 coverings landed below.

Housekeeping: smoke disk 4.6GB free after deleting 6 superseded install
dirs; docker deps images ~30GB each are the hog (future cleanup, verify
dev.sh requirements first). Instance layout per BUILD_COORDINATION.md:
the shared hdbtest-data/16274 slot belongs to another session — MY test
instance is port 26274, data /tmp/p32-data, install
install-p32-b36e86955 (= b36e86955 + uncommitted 3.1 WIP files).
NOTE: heavydb-geo-literal-src + build-cpu-geo are the OTHER session's
slot; mflaxman work builds from heavydb-mflaxman-src (mflaxman-layer2)
into build-render via build-layer2-mflaxman.sh.

## Phase 2.1 empirical verdict (2026-12-03, measured on smoke host)

A parallel session implemented Phase 2.1/2.3/3.1/3.2/1.4 in-branch (through
"NullCheckCodegen" commits) before the qual-plumbing decision was even made —
it chose the sidecar-channel design. Measured verification results:

- CORRECTNESS: harness 29/29 green incl. compression-boundary trap, NOT/OR/
  disjoint negative controls, null rows. Zero collection failures.
- MECHANISM FIRES EXACTLY: empty-window probes skip 18/20 fragments per
  execution (6 execs x 18 = 108 log hits, exactly theory); hit window skips
  the same 18, count results correct.
- PAYOFF: NONE MEASURABLE at 1M in-memory uncompressed points. Full scan of
  1M rows = ~10ms; empty-window query with ALL fragments skipped = same
  10-12ms. Fixed query overhead (JIT/executor setup) dominates; scan cost is
  memory-bandwidth-cheap. Pruning pays only when scans are I/O-bound, rows
  are expensive (large polygons), or data vastly exceeds memory.
- The 10ms fixed-overhead floor for trivial queries is itself a finding —
  it bounds what ANY scan-level optimization can win at moderate scale.
- FRANKENBUILD lesson: the deployed render binary had skip logic compiled in
  but NOT the force-off flag — mtime backdating (our own documented practice)
  produced inconsistent objects. Build hygiene rule: after any sync that
  touches CommandLineOptions or ABI-affecting files, verify a feature string
  in the binary or clean-build. `--v=1` is ambiguous; use `--verbose=1`.
  SRID-4326 ingest validates lon/lat ranges (x beyond ±180 silently rejects
  on COPY). pkill -f must use the bracket trick or it kills the launcher.

## Phase 3.2 NULL-propagation — validated semantics (2026-12-03, b36e86955)

Implements the 1.2 ruling at the CPU runtime layer. Four commits on
mflaxman-layer2 / geo-literal-test: 12ce339ef (toWkb null early-return),
b6f180638 (is_null_geo_input + null markers in all Geos_Wkb* entries),
ee915b70a (operand-derived ti nullability for scalar geo ops),
b36e86955 (NullCheckCodegen narrows probed lv to sentinel width).

Observed semantics, all measured on the b36e86955 binary:

- NULL geo input -> NULL out for EVERY Geos_Wkb* op: constructors
  (Buffer/ConvexHull/Centroid/Intersection), native scalar ops chained
  on constructors (Area/Perimeter/Distance/NPoints/X/Y), predicates
  (Intersects/Contains/Within emit NULL_BOOLEAN -> true 3VL NULL),
  accessors. Applies to both compressed (sentinel point) and
  uncompressed (nullptr buffer) storage, and to flatbuffer geo
  operands (nullptr path).
- `IS NULL` over a computed geo value now evaluates the runtime marker
  (ICmpEQ on the leading buffer lv) instead of constant-folding to
  false — ST_Buffer(NULL) IS NULL = true, matching PostGIS. The
  d15-buffer-isnull-filter expectation changed 0 -> 1 for exactly this
  reason: the old 0 encoded the garbage-materialization bug.
- Chained-op null check: GeoOperator ti nullability is derived from the
  heavydb operand ti (Calcite marks constructor outputs NOT NULL, so
  without the override scalar ops over computed geo skipped their
  nullcheck and read garbage -> ST_Area returned 0).
- NullCheckCodegen: the constructor's result_coords_size lv is i64 but
  the NULL_INT sentinel constant was i32 — icmp width mismatch was
  invalid IR and aborted the server (verifier). Fix narrows the probed
  lv to the sentinel's width; column operands (i32 size lv) unaffected.
- Serialization contract: nullptr coords datum -> setNull at
  write-back, so projected constructor NULLs serialize as SQL NULL.
- Errors still query-fatal per 1.2 (invalid input, kernel failure ->
  false return -> GEOS_OR_H3); only genuine NULL input maps to NULL.

Validation: test_null_empty_conformance.py 38/38 green (compressed +
uncompressed + null-point + EMPTY-intersection families);
test_d15_isnull_constructor.py 12/12 (one expectation updated to the
new semantics). Conformance posture: NULL/EMPTY surface now matches
PostGIS row-for-row on every probed case.

Build-slot lesson (BUILD_COORDINATION.md): heavydb-geo-literal-src +
build-cpu-geo are the other session's slot — building there inherits
their dirty foreign-lineage files (LazyParquetChunkLoader.cpp,
QueryExporter.h/.cpp heavyai copies that don't compile in this tree;
applied minimal compat fixes restoring formatTemporal + the
AggregatedResult include while preserving their kParquet work).
mflaxman builds belong in heavydb-mflaxman-src -> build-render.

## Phase 2.1 differential gate — PASSED on verified-consistent binary (2026-12-03)

Clean cpu build from isolated worktree (committed HEAD b36e86955, away from
the parallel session's uncommitted parquet WIP which does not compile):
- 29 probes, ZERO mismatches pruning-on vs pruning-off (byte-identical rows)
- evidence exactly as designed: off_hits=0, on_hits=266
- timing-advisory confirms the small-scale verdict: on slightly slower than
  off on tiny tables (window-extraction cost exceeds scan savings)

## Verification-tooling lessons (same day, cost a wrong accusation)

- pipefail + grep -q is a false-negative trap: grep -q exits on first match,
  strings dies SIGPIPE 141, pipeline reports failure even when the string is
  present — verdict depends on WHERE the string sits in the binary. Use
  grep -c (reads all input) or snapshot output first.
- verify-the-verifier BOTH ways: the gate must fail on a known-bad binary
  AND pass on a known-good one before its verdicts mean anything. The
  render build's genuine inconsistency was corroborated independently
  (unrecognised-option behavior), not by the buggy gate.
- never run the gate against a partially-extracted install (tarball was
  still unpacking — first false verdict).
- the parallel session works uncommitted in heavydb-geo-literal-src; build
  only from an isolated git worktree of a committed state (hdb-geo-clean),
  never the dirty tree.

## Phase 3.2 boundary semantics — ruled + implemented (2026-12-03, b36e86955+boundary-WIP)

Phase-0 catalog findings all ruled in
`Tests/geo/boundary_oracle/DIVERGENCE_CATALOG.md` (Phase 3.2 rulings
section). Implementation in `QueryEngine/ExtensionFunctionsGeo.hpp`
(layer2 tree -> smoke heavydb-mflaxman-src, uncommitted on top of
b36e86955):

- `point_in_polygon_winding_number`: unconditional on-segment early-out
  in BOTH edge modes with EXACT `cross == 0` (the only case it uniquely
  covers is edges horizontal at py, where on-boundary makes cross
  identically zero). First draft reused the `0.003*|e|^2` relative
  epsilon and snapped strictly-interior eps points to the boundary —
  corpus recapture caught it (4 keys flipped match->divergence); exact
  test restored them AND flipped `eps_out.intersects/disjoint` to match.
- `point_in_polygon_impl` extracted: bounds + exterior + per-hole
  dual-mode winding gives the 3-way interior/boundary/hole distinction.
  Hole edge: contains F, intersects T, disjoint F, within F (PostGIS
  parity; was the self-contradictory T/F/T).
- `ST_Contains_Polygon_Polygon` rewritten on
  `polygon_covers_linestring` + `line_properly_crosses_line` (each
  segment endpoint AND midpoint in closure + interior hit + poly2 holes
  covered); holed poly1 supported (old `num_rings>1 -> false` bail
  removed). `pp.identical`/`reversed_ring` now TRUE.
- `ST_Contains_Polygon_LineString` requires an interior crossing —
  boundary-hugging lines are covers, not contains.
- `ST_Perimeter_*` sums all rings (`unary.hole_area` 40 -> 48);
  fixed latent `int8_t*` read of `poly_ring_sizes` (>127-vertex rings
  read garbage).
- `Contains_Polygon_Point_Impl` delegates to `point_in_polygon_impl`;
  multipolygon within/disjoint/intersects inherit via the same path.

Validation (install-p32-boundary, isolated instance :26274):
- conformance harness 75/75 (38 NULL/EMPTY + 37 new boundary/hole/eps)
- d15 regression 12/12
- corpus recapture vs sealed PostGIS oracle: **32 -> 9 divergences**
  (289 probes, 265 match / 3 numeric-close / 9 divergence / 12
  capability-gap, 0 server-down). All 9 remaining are deferred families:
  7 epsilon snapping (Finding 3 -> 4.1 exact predicates), 1 degenerate
  ring (Finding 5), 12 EMPTY-literal gaps unchanged.

## Phase 4.1 exact predicate escalation — DONE (2026-12-03, build a161292949)

Mechanism: error-free transformations (TwoProdFMA + TwoSum expansion
arithmetic, plain double, DEVICE-safe — no long double, nvcc collapses it).
Helpers `exact_sign_ad_minus_cd` / `point_on_segment_exact` recover the
exact sign of `a*d - c*b` inside the epsilon band; tolerances stay as
fast-path filters but no longer snap band hits to zero. Every prior bug
site carries a comment explaining the failure mechanism.

Sites escalated (all in ExtensionFunctionsGeo.hpp):
- Winding crossing branches: `tol_zero(is_left, 0.003*|e|^2)` snap ->
  exact sign on band hit. Fixes tri.hyp_eps_in/out + near_vertex_in.
- `polygon_contains_point` xray: on-edge + vertex-touch checks now exact
  (`tol_zero(distance_point_line)` was a ~1e-9-absolute snap eating
  strictly-exterior points -> eps_out.distance reported 0 vs oracle 1e-9).
- `orientation()`: required because the xray yray redundancy check is a
  VETO (`!yray_intersects -> return false`); its colinear-snap
  unregistered the real crossing for near_vertex_in.distance.
- `distance_point_point_squared`: d2 < 1e-18 no longer snaps to 0 —
  tri.hyp_eps_out.distance now reports the true 4.47e-10.
- Degenerate rings: all-degenerate ring classifies empty (all predicates
  FALSE); repeated vertex on a real ring resolves by edge behavior.

Validation (install-p32-boundary, :26274):
- conformance harness 81/81 (added eps/tri/degenerate probes)
- d15 regression 12/12
- corpus recapture vs sealed PostGIS oracle: **9 -> 1 divergence**
  (289 probes: 272 match / 4 numeric-close / 1 divergence / 12
  capability-gap). The 1 = deg.point_ring.disjoint TRUE vs oracle FALSE —
  ACCEPTED as principled: PostGIS's FALSE/FALSE pair violates
  disjoint == NOT intersects; matching it would mean plumbing degeneracy
  through the negated path purely to reproduce an invalid-geometry quirk.
  Details: boundary_oracle/DIVERGENCE_CATALOG.md Phase 4.1 section,
  capture in boundary_oracle/hdb_capture_p41/.

## Phase 4.3 GPU offload evaluation — VERDICT: already wired, no engine work needed (2026-12-03)

Hypothesis going in: geo predicates are CPU-only and would need a
filter/refine seam implementation to reach GPU. **Measured reality: the
seam already exists and fires.** On maraathi (production GPU instance,
RTX 4090, CUDA 13.02 driver):

- `codegenFunctionOper` binds extension functions for GPU first
  (`bind_function(is_gpu=true)`), throwing QueryMustRunOnCpu only if no
  GPU-capable signature exists (ExtensionsIR.cpp:230-246). All
  ST_Contains/ST_Intersects/ST_DWithin/ST_Distance predicates are
  `EXTENSION_NOINLINE` (no `_cpu_` suffix) -> GPU-bindable by default.
- `ExtensionFunctionsGeo.hpp` compiles into `cuda_mapd_rt.fatbin` via
  nvcc (QueryEngine/CMakeLists.txt:491 DEPENDS list; DEVICE functions,
  including the Phase 4.1 exact-sign helpers — plain fma + double ops,
  device-safe).
- Varlen geo physical columns linearize to device buffers
  (`linearizeVarLenArrayColFrags` honors `memory_level=GPU_LEVEL`,
  ColumnFetcher.cpp:497+) — multi-fragment tables work.
- Log evidence: `compiled_GPU_code` cache grew across every predicate
  benchmark; zero Redirecting warnings except ST_AsText (CPU-only, as
  expected for a text-returning function).

Measured (885,610 POINT rows, best-of-3 warm, identical data both sides;
GPU = prod :6274, CPU = scratch --cpu-only :9674, same install):

| query (literal predicate) | GPU | CPU | speedup |
|---|---|---|---|
| ST_Contains vs 4-vertex bbox | 7 ms | 19 ms | ~2.7x |
| ST_Contains vs 200-vertex star | 11 ms | 292 ms | **~26x** |
| ST_DWithin point, r=0.05 deg | 5-7 ms | 15-16 ms | ~2.7x |
| ST_Distance < 0.05 | 4-6 ms | 14-15 ms | ~3x |
| ST_Intersects multipoly-col vs literal | GPU (works) | — | — |
| ST_Intersects geom vs geom (self-join) | GPU (works) | — | — |

The 200-vertex case is the tell: winding-number refine is
embarrassingly parallel and FLOPs-bound — 26x is what GPU offload was
supposed to buy. First-call JIT adds ~100ms one-time per query shape.

### What still forces CPU (dispatch granularity = whole query step)

`QueryMustRunOnCpu` retries the ENTIRE query step on CPU
(RelAlgExecutor.cpp:1396, confirmed live: one `ST_IsValid` in a WHERE
clause dragged the whole filter). CPU-only surface:

- GEOS-backed ops (GeoBinOper/GeoUOper/GeoH3Oper, GeoIR.cpp:208/299/461):
  Equals/Touches/Crosses/Overlaps/Covers/CoveredBy/Relate +
  Buffer/Intersection/Union/Difference/SymDifference/Translate/Scale/
  Affine/ConcaveHull/ConvexHull/Boundary/PointOnSurface/Envelope/
  ExteriorRing + IsEmpty/IsValid/IsSimple/IsRing.
- Buffer-returning ext funcs (is_buffer ret → CPU, ExtensionsIR.cpp:251),
  usesManager() funcs (:382), ST_AsText/ST_AsBinary serialization family.

### Caveats / findings

- **Cross-device determinism is not guaranteed**: star-polygon count
  differed by 1 row between devices (814984 GPU vs 814985 CPU on
  byte-close-but-not-proven-identical data — the CPU copy went through a
  ~15-digit CSV round-trip, so last-ulp coordinate differences are the
  more likely cause than codegen). Still: nvcc FP contraction differs
  from host LLVM, so epsilon-band classification near boundaries should
  not be assumed bit-identical across devices. Phase 4.1 exact
  escalation narrows this window but the fast-path filters remain
  epsilon-based.
- **GPU memory is contended**: a second GPU instance on maraathi fails
  to create a CUDA context (out of memory → CPU-only fallback) while
  prod instances hold the card. BufferMgr negotiates slab size down
  under pressure (observed 4GB→256MB progression).
- Smoke host has no GPU at all — all smoke instances run CPU-only
  (cuda-stubs only satisfy linkage).

### Recommendation

No new seam work. The remaining CPU-only surface is the GEOS family —
GEOS is a host library and cannot be offloaded; the only path is the
existing pattern of reimplementing predicates natively (as
Contains/Intersects/Distance already are). If Equals/Touches-class
predicates matter for GPU workloads, that is a per-op native rewrite
project, not a plumbing project — defer unless a concrete workload
demands it.

## Phase 4.4 — EMPTY literal plan-time folding — IMPLEMENTED 2026-12-03

Closes the last Phase-0 capability gap: the 12 `null.empty_*` corpus
probes (`POINT EMPTY` / `POLYGON EMPTY` operands to contains/within/
intersects/disjoint/equals/distance) previously failed at
`GeoTypesFactory::getGeoColumns` ("'EMPTY' not supported" throws at
Geospatial/Types.cpp ~598/645/704/774/855/948).

### Design: fold at translation, not a runtime encoding

The dead sentinel code under each getColumns throw showed the original
intent was an on-disk empty representation (NULL bounds + empty coord
arrays). Chosen instead: **plan-time folding** — PostGIS/OGC fix an
EMPTY operand's result regardless of the other argument, so the
translator detects the literal and folds the expression to a constant
before arg translation/codegen. This avoids threading an empty marker
through every predicate's physical-column path, and keeps EMPTY outside
folded contexts on the existing controlled parse error — no
unrepresentable value ever reaches codegen.

Implementation (`QueryEngine/RelAlgTranslatorGeo.cpp`, layer2
geo-literal-nesting, synced to smoke heavydb-mflaxman-src):

- `is_empty_geo_literal(rex)` — recognizes bare `'… EMPTY'` literals
  plus `ST_GeomFromText`/`ST_GeogFromText`/`ST_GeomFromWKB`/
  `ST_GeomFromEWKB` wrappers (unwrapping `ST_SetSRID`/`ST_Transform`);
  case-insensitive "EMPTY"-suffix fast reject, then real confirmation
  via `GeoTypesFactory::createGeoType(...)->isEmpty()` (OGR parses EMPTY
  fine — only getColumns rejects it).
- `translateBinaryGeoFunction` — contains/intersects/within/equals/
  approx_overlaps → FALSE; disjoint → TRUE; distance/maxdistance →
  NULL constant. The Within→Contains, Disjoint→!Intersects and
  Equals→Distance≤0 rewrites below the fold preserve those outcomes.
- `translateTernaryGeoFunction` — DWithin/DFullyWithin → FALSE (folded
  here, not in the binary path — the caller wraps the distance in a
  numeric comparison and a folded bool would type-mismatch it).
- `translateUnaryGeoPredicate` — ST_IsEmpty → TRUE.
- `translateBinaryGeoPredicate` — GEOS ops (touches/crosses/overlaps/
  covers/coveredby/equals-fallback) → FALSE. ST_Relate excluded: its
  DE-9IM against EMPTY is pattern-dependent, so it keeps the
  controlled error.

### Deferred (unchanged controlled parse error)

Bare `SELECT ST_GeomFromText('POINT EMPTY')` projection; EMPTY inside
constructors (ST_Buffer/ST_Intersection args) and accessors (ST_X,
ST_Area — PostGIS yields NULL/0 there); ST_IsValid/ST_IsSimple/ST_IsRing
on EMPTY; ST_Relate on EMPTY. Runtime EMPTY (intersection of disjoint
polygons) is unaffected — still the WKB.cpp GEOMETRYCOLLECTION-EMPTY
sentinel.

### Validation

22 probes added to `test_null_empty_conformance.py` (all 12 corpus keys
+ IsEmpty/DWithin/DFullyWithin/GEOS-fold + bare-literal-still-errors
guard). Expected corpus posture: 288 match-or-close + the single
ruled-principled `deg.point_ring.disjoint` divergence (capability-gap
12 → 0). Build + validation in flight on smoke at write time.

## Phase 4.2 step-4 — plan-time S2 coverings — IMPLEMENTED 2026-12-04

First slice of the hierarchical-covering investment (Mosaic / SQL Server
tessellation pattern, three-way inside/maybe/outside classification),
scoped to the highest-value seam: polygon LITERAL x point predicates
under ST_Contains / ST_Intersects (and, through the existing rewrites,
ST_Within and ST_Disjoint).

### Design

- `QueryEngine/S2Covering.{h,cpp}` — host-side covering builder. Rasterizes
  the literal at one S2 level (finest whose estimated count fits a 512-cell
  budget) by grid-enumerating cells over the polygon bbox, then classifies:
  a cell is `inside` only when NO polygon vertex lies in its rect and no
  edge bbox overlaps it (zero boundary contact -> whole cell shares corner
  parity, so the verdict is airtight); `maybe` on any boundary contact;
  absent = disjoint. Cell ids come from the SAME s2_detail source the
  kernels run — the .cpp wraps `#include "ExtensionFunctionsS2.hpp"` in an
  anonymous namespace (internal linkage; the public EXTENSION_* symbols and
  s2_detail:: functions otherwise collide with ExtensionsIR.cpp's host
  copies — two link errors hunted this way).
- `ST_CVR_Contains_Polygon_Point` / `ST_CVR_Intersects_Polygon_Point` in
  ExtensionFunctionsGeo.hpp: get_point() decompresses+transforms the row
  point to output srid, S2_LonLatToCell maps it to its level-L cell, two
  binary searches over the sorted BIGINT[] inside/maybe arg constants give
  TRUE / refine / FALSE. ExtensionFunctions.hpp include order swapped (S2
  before Geo) so the kernels see s2_detail.
- RelAlgTranslatorGeo.cpp `translateBinaryGeoFunction`: after the
  Within/Disjoint rewrites and arg translation, detect POLYGON literal
  (extract_geo_literal_wkt: bare literal, GeomFromText/GeogFromText,
  ST_SetSRID unwrap — ST_Transform excluded) at 4326 with input==output
  srid x POINT arg; normalize literal to arg0 (Intersects swap mirrors the
  compressed-coords swap); getGeoColumns re-parse -> s2_covering_build;
  dispatch ST_CVR_* and append inside/maybe/level as trailing args.
- Exactness argument: verdicts are per-cell and conservative (margin-padded
  rects, vertex-inclusive tests), so a host/device last-ulp trig difference
  on a cell seam can only swap between two correctly-classified adjacent
  cells — never a wrong verdict.

### Deliberate scope (normal path otherwise)

POLYGON literal only (MultiPolygon poly_rings deferred), POINT arg only,
GEOMETRY subtype at 4326 with input_srid == output_srid, degenerate/
antimeridian literals bail to the normal path. Covering composes under the
EMPTY fold (EMPTY never reaches it), bbox prefilter, disjoint negation and
the compressed-coords gate (c-variants skipped when covering applies).

### Validation (smoke, install-p32-boundary @ a161292949+)

Harness 112/112 (11 new cvr-* probes: interior/hole/vertex/edge/far
cells, arg1->arg0 normalize, Within swap, column x literal with
compressed points + NULL row). d15 12/12. Corpus 284 match / 4
numeric-close / 1 divergence of 289 — unchanged, as required for a
semantics-preserving path. Literal-array gotcha learned: no BIGINT
subtype in literal constants — cell ids are packed as TINYINT bytes and
reinterpreted kernel-side (same convention as compressed coords).

## Appendix — PostGIS coverage gap, frequency-ranked (2026-12-04)

Method: PostGIS reference catalog (337 ST_* names) vs heavydb surface
(69 translator functions + 11 RowFunctionManager UDFs ~= 80). Frequency =
GitHub code-search file matches for `<fn>(` across public repos — file
count not query count, but a fair relative proxy; it also covers engines
sharing the OGC namespace (MySQL/DuckDB/Sedona — the spellings users
expect, which matters for adoption). dagger = count inflated by
non-spatial namespace collisions.

| Rank | Function | Files | What it is | GEOS | cuSpatial | Note |
|---|---|---|---|---|---|---|
| 1 | ST_Dump | 73,728 | unnest collection->rows | via GetGeometryN | no | DONE — tf_geo_dump SRF shipped + member-ordinal col (item 5) |
| 2 | ST_Multi | 53,696 | wrap -> MULTI* | trivial | no | cheap coercion |
| 3 | ST_Reverse | 117,504+ | reverse vertex order | GEOSReverse | no | DONE — unary _double arm (item 7) |
| 4 | ST_Extent | 27,040 | aggregate bbox | n/a (agg) | no | DONE — Calcite rule -> 4xMIN/MAX + Geos_4d envelope (item 9) |
| 5 | ST_Collect | 24,992 | aggregate/pairwise collect | createCollection | no | DONE — binary pairwise form via Geos_Wkb_Wkb (item 9) |
| 6 | ST_PointFromText | 20,256 | WKT ctor (MySQL name) | n/a | no | alias to GeomFromText |
| 7 | ST_LineFromText | 19,072 | WKT ctor (MySQL name) | n/a | no | alias to GeomFromText |
| 8 | ST_Force2D | 16,400 | drop Z/M | trivial | no | cheap coercion |
| 9 | ST_MakeValid | 7,408 | repair invalid | GEOSMakeValid (>=3.10) | no | GEOS-backed, real gap |
| 10 | ST_Azimuth | 7,344 | bearing between points | no | partial | trig util, not GEOS |
| 11 | ST_GeometryN | 6,016 | nth collection member | GetGeometryN | no | accessor |
| 12 | ST_Snap | 5,816 | snap to grid/geom | GEOSSnap | no | GEOS-backed |
| 13 | ST_CollectionExtract | 4,792 | pull type from collection | GetGeometryN | no | accessor (needs collections) |
| 14 | ST_DistanceSphere | 3,556 | haversine distance | no | partial | geodetic — alias-able to geodesic path |
| 15 | ST_MakePolygon | 3,464 | build poly from rings | createPolygon | no | ctor |
| 16 | ST_GeoHash | 3,296 | geohash encode | no | no | encoding |
| 17 | ST_LineMerge | 2,960 | join contiguous lines | GEOSLineMerge | no | GEOS-backed |
| 18 | ST_Polygonize | 2,852 | build polys from linework | GEOSPolygonize | no | GEOS-backed |
| 19 | ST_TileEnvelope | 2,708 | MVT tile bbox | no | no | tiling util |
| 20 | ST_AsMVT | 2,652 | vector-tile encode | no | no | protobuf tiles |
| 21 | ST_LineInterpolatePoint | 2,608 | point at fraction | GEOSInterpolate | no | GEOS-backed |
| 22 | ST_LineLocatePoint | 2,424 | fraction of nearest pt | GEOSProject | no | DONE — new _Scalar ABI (item 7) |
| 23 | ST_Subdivide | 1,810 | split by max vertices | no (lwgeom) | no | PostGIS-internal impl |
| 24 | ST_UnaryUnion | 1,778 | self-dissolve | GEOSUnaryUnion | no | GEOS-backed |
| 25 | ST_ClusterDBSCAN | 1,300 | clustering window fn | no | no | PostGIS-specific window fn |
| 26 | ST_HausdorffDistance | 1,150 | hausdorff dist | GEOSHausdorffDistance | yes | only fn where cuSpatial beats us |
| 27 | ST_Split | 3.1M++ | cut by blade | partial (lwgeom) | no | count useless — syntax-tree collision; real ~low-k |
| 28 | ST_Node | 544k++ | node linework | GEOSNode | no | count useless — same collision |
| 29 | ST_OrderingEquals | 17,856+ | exact-order equality | equalsExact | no | marginal fn, inflated count |
| 30 | ST_IsValidReason / ST_ContainsProperly etc | 1-2k | misc | yes / via-relate | no | the long tail |

### What the shape of the gap says

- The top is surface plumbing, not geometry math: set-returning
  TF machinery (ST_Dump — SHIPPED as tf_geo_dump, item 5), trivial
  coercions (ST_Multi, ST_Force2D, ST_CollectionExtract — all DONE),
  aggregates (ST_Extent, ST_Collect — both DONE, item 9), and name
  aliases (PointFromText/LineFromText
  et al. — MySQL spellings; alias to GeomFromText for ~40k files of
  convention coverage).
- The GEOS-backed cluster is the real capability gap: ST_MakeValid
  (7.4k), ST_Snap, ST_Polygonize, ST_LineMerge,
  ST_LineInterpolatePoint/LocatePoint, ST_UnaryUnion, ST_Split — all
  reachable through the existing GeosRuntime CPU delegation seam.
- cuSpatial coverage of the gap is ~zero (hausdorff only, 1.1k tail);
  GPU porting of the gap does not pay.

### Top-3 easiest work items (pulled 2026-12-04 for parallel impl)

1. **WKT alias family — DONE, validated (2026-12-04).** Registered 14
   spellings via one parametrized `WKTGeoConstructorFunction` calcite
   class: ST_GeometryFromText, ST_GeographyFromText, ST_PointFromText,
   ST_LineFromText, ST_LineStringFromText, ST_PolygonFromText,
   ST_MPointFromText, ST_MLineFromText, ST_MultiLineStringFromText,
   ST_MPolyFromText, ST_MultiPolygonFromText, ST_GeomCollFromText,
   ST_GeometryCollectionFromText, ST_WKTToSQL. C++ side: three shared
   name predicates `is_wkt_{geom,geog,geo}_ctor` in RelAlgTranslator.h
   consumed at all ~10 dispatch sites (ctor arg path, srid/subtype
   checks, geo-projection gate, col×literal detectors, translateFunction
   projection router, hit-test throw list) — aliases compose with the
   CVR covering dispatch and the geodesic geography path for free.
   **Validated: 128/128 harness** (16 new wkt-* probes — ST_Equals
   parity per type alias, geog DWithin far/near proving geodesic,
   GC ctors document the controlled getGeoColumns parse error,
   col×literal through the covering), **12/12 d15**. Known surface
   gaps the probes document (pre-existing, not alias bugs):
   line×point/multi-type intersects combos, geography predicates other
   than distance, non-empty GEOMETRYCOLLECTION literals.
   Deployed alongside: **required-config doctrine + preflight gate**
   (`Tests/geo/preflight_instance.py` — alive/geos/jar-lineage/
   jar-freshness/binary-freshness/gpu checks; `launch_instance.sh`
   canonical launcher; AGENTS.md rules section). Loose-type note:
   aliases parse any WKT type (PostGIS errors on type mismatch) —
   permissive by design for now.
2. **GEOS unary-constructor delegation batch — DONE, validated
   (2026-12-04).** Shipped 5 of 7 planned: ST_MakeValid,
   ST_UnaryUnion, ST_LineMerge, ST_Polygonize ride `Geos_Wkb_double`'s
   dummy-scalar path like ConvexHull; ST_LineInterpolatePoint rides
   `Geos_Wkb_double` with the real fraction arg (GEOS normalized
   interpolation == PostGIS fraction semantics). New GeoOp enum values
   32-37 + arms in `Geos_Wkb_double`'s if-chain, `codegenGeoUOper`'s
   ctor block, `codegenGeoBinOper`'s `_double` list, the
   `op_bypasses_postprocess` switch (critical — `postprocess()` buffers
   non-polygon results into polygon approximations; LineMerge output
   must bypass), unary/binary ctor translator dispatch, gdal-transform
   allow-list, and two parametrized calcite classes
   (GeoUnary/GeoBinaryConstructorFunction). **Deferred:**
   ST_Snap — PostGIS signature is 3-arg (input, reference, tolerance),
   needs a new `Geos_Wkb_Wkb_double` runtime entry (geo×geo→geo with
   trailing scalar has no existing ABI). ~~ST_LineLocatePoint~~ — DONE
   (item 7; the geo×geo→scalar ABI it needed is Geos_Wkb_Wkb_Scalar).
   Deviation noted: our ST_Polygonize is scalar (one geometry's
   linework); PostGIS's is a set-returning aggregate.
3. **ST_Multi + ST_Force2D coercions — DONE, validated (2026-12-04).**
   ST_Force2D is a pure arg passthrough arm in translateGeoFunctionArg
   (storage is 2D-only). ST_Multi: literal-fold via `wrap_wkt_to_multi`
   string-level WKT rewrap before getGeoColumns — POINT→MULTIPOINT
   (flat member form), LINE/POLY→multi with body paren-wrap, already-
   multi and EMPTY passthrough, GEOMETRYCOLLECTION/unsupported →
   controlled QueryNotSupported; geography subtype args rejected
   (subtype would silently shift semantics); non-literal args →
   "not yet supported" (physical layouts differ: POINT 1 phys col vs
   MULTIPOINT 2 — column multi-ification needs real materialization).
   Both names routed via the projection router + excluded from
   use_geo_projections (literal-producing). ~70k files combined.

**Items 2+3 validation**: harness 143/143 (13 new geos-*/f2d-*/multi-*
probes — bowtie MakeValid area, UnaryUnion self-parity, LineMerge length,
Polygonize ring->poly area, snap-unregistered controlled error,
LineInterpolatePoint Equals/ST_X, NULL-literal controlled error, Force2D
literal+column parity, Multi single->multi/idempotent/column-controlled);
d15 12/12. Runtime addition beyond the template:
`coerce_to_declared_type` normalizes GEOS results the columnar WKB
import can't store — GEOMETRYCOLLECTION->MULTIPOLYGON member extraction
(Polygonize always returns GC; MakeValid/UnaryUnion can on mixed input)
and LINESTRING->MULTILINESTRING rewrap (LineMerge on a multi input that
fully merges). Note: GEOS ST_Polygonize is scalar here (one geometry's
linework) vs PostGIS's set-returning aggregate.

4. **ST_GeometryN + ST_CollectionExtract accessors — DONE, validated
   (2026-12-04).** kGEOMETRYN/kCOLLECTIONEXTRACT ride `Geos_Wkb_double`
   (arg2 = 1-based member index / type code; CollectionExtract's 1-arg
   form packs a dummy 0 = default polygon extract). GeometryN declared
   type = member family of input (MULTIPOINT->POINT etc.); singles
   return themselves at n=1 (GEOS doesn't index non-collections).
   Three runtime-contract discoveries, all fixed: (a) GEOSGetGeometryN
   has UB on out-of-range indices — bound-checked with
   GetNumGeometries; out-of-range surfaces as a controlled GEOS_OR_H3
   query error (PostGIS NULL is unrepresentable AND POINT EMPTY fails
   WKB import — "coord size" rejection). (b) `fromWkb` learned a
   trailing `declared_type` ABI arg (all geo-producing Geos_* entries +
   codegen append, gated on "Geos_" prefix): POINT-declared results now
   emit honest 2-coord arrays instead of the legacy tiny-triangle
   MULTIPOLYGON stand-in — bare `SELECT ST_GeometryN(...)` /
   `ST_LineInterpolatePoint(...)` projections work (previously a
   controlled "coord size" factory error); empty results emit honest
   empty columns for non-poly declared types. (c) NULL input under a
   POINT-declared op now emits the native null-point sentinel coord
   pair `{NULL_ARRAY_DOUBLE, NULL_DOUBLE}` rather than null buffers —
   consumers (ST_X, predicates) load fixed-size point coords eagerly
   and were dereferencing the null pointer (live SIGSEGV on a NULL
   column row). Extract: matching-multi passthrough, single wrap,
   no-match -> honest empty MULTI (materializes fine; ST_IsEmpty is
   the observable — ST_NumGeometries only accepts geo columns).
   Validation: harness 160/160 (17 new geon-*/colex-* probes incl.
   column path, projection forms, error contracts), d15 12/12.

5. **ST_Dump — DONE, validated (2026-12-04).** The SRF machinery was
   already shipped with the set-ops work: `tf_geo_dump` /
   `tf_geo_geometryn` (GeoSetOpsTableFunctions.hpp, whitelisted in
   TableFunctionsFactory) decompose collection members to output rows
   — no architectural gap after all. What was missing vs PostGIS was
   the `path` member index: added `Column<int32_t> n` to tf_geo_dump —
   1-based per-geometry member ordinal (resets per input row; plain
   `Column<T>` writes via `operator[]`, `setItem` is Column<Array>
   only). tf_geo_geometryn keeps its 3 outputs. PostGIS `path` is an
   int[] because PostGIS dumps nested collections recursively; heavydb
   has no nested collections (GEOMETRYCOLLECTION unrepresentable), so a
   scalar ordinal is the exact analogue. Also fixed two stale
   controlled-error probes — Phase 3.1 flatbuffer operands mean
   ST_*/GeoOperator over TF output now EVALUATES (returned geometry /
   real predicate verdicts) instead of raising the flatbuffer
   codegen error. Validation: TF suite 34/34 (3 new dump-ordinal
   probes), harness 160/160, d15 12/12.

6. **ST_Azimuth — DONE, validated (2026-12-04).** Not a GEOS delegation:
   PostGIS implements it natively (atan2 math on point coords). Rewritten
   at RA translation over the proven ST_X/ST_Y operand path — no new
   runtime entry, no new ABI:
   `az = Atan2(x_b - x_a, y_b - y_a)`;
   `res = CASE WHEN x_a = x_b AND y_a = y_b THEN NULL
         ELSE az - Floor(az/(2*pi)) * (2*pi) END` — normalizes to
   [0, 2*pi) clockwise from +Y exactly like PostGIS (west prints 4.71,
   not -pi/2). Contracts matched: POINT-only inputs (controlled
   "only valid for point inputs" error), NULL on coincident, NULL on
   EMPTY literal (added to the existing empty-fold), NULL propagates
   through NULL rows/columns, mixed SRID and mixed subtype errors match
   the shared binary-geo checks. GEOGRAPHY inputs rejected with a
   controlled "not yet supported" — the spheroid azimuth is a different
   algorithm, not this planar formula. Composes: computed-POINT
   operands (ST_LineInterpolatePoint etc.) and point columns work since
   ST_X/ST_Y accept all operand classes. Validation: harness 174/174
   (14 new az-* probes: cardinal directions, PostGIS doc example
   42.2737deg, coincident/NULL/EMPTY, column path, error contracts),
   d15 12/12, TF suite 34/34.

7. **ST_Reverse + ST_LineLocatePoint — DONE, validated (2026-12-04).**
   ST_Reverse: GEOSReverse_r in the unary `_double` arm (dummy arg2,
   `op_bypasses_postprocess`); result keeps the input's declared type
   (vertex order is the only change). ST_LineLocatePoint:
   GEOSProjectNormalized_r — the PostGIS fraction [0,1] semantics
   exactly — behind the FIRST geo×geo→scalar extern,
   `Geos_Wkb_Wkb_Scalar`: same arg marshalling as the predicate entry
   but writes `double*` (`NULL_DOUBLE` for null inputs — a real SQL
   NULL, unlike computed-geo null results). Codegen:
   `codegenGeosScalarCall` clones the predicate status/fail-block.
   Translator arm is dedicated (like ST_Azimuth's): LINESTRING×POINT
   enforced (PostGIS contract), mixed-SRID/subtype/geography →
   controlled errors, EMPTY-literal operand → NULL fold.
   **Arg-shape gotcha found the hard way**: `_Wkb`-ABI GeoBinOper args
   must translate with `expand_geo_col=true, use_geo_expressions=false`
   — `use_geo_expressions=true` emits a GeoColumnVar (ptrs-only), which
   shifts every trailing arg slot (arg2_type received a heap pointer →
   false → GEOS_OR_H3). Accessor-ABI ops (ST_X etc.) want the opposite
   form — GeoColumnVar IS their shape. Two pre-existing crashes
   surfaced during probing — accessor-of-computed-LINESTRING segfaults
   (ST_StartPoint over ctor result; ST_LineMerge identical), and
   ST_AsText over a null LINESTRING result crashing in filter position.
   **Both fixed at the source — see item 8.**
   Validation: 191/191 conformance (rev-* WKT-discrimination + llp-*
   probes incl. locate(interpolate(f))==f round-trip), 12/12 d15,
   34/34 TF.

8. **Computed-geometry crash fixes — DONE, validated (2026-12-04, layer2
   `4817441674`).** Both pre-existing shared crashes root-caused and
   fixed: (a) the accessor family mixed i64 computed-result size lvs
   with i32 constants → LLVM module-verify `LOG(FATAL)` (`sdiv i64 %x,
   i32 8`) — StartEndPoint emits typed constants, PointN truncates the
   size at the boundary, and NRings/NumGeometries/NPoints gained
   computed-operand branches in place of CHECK FATALs; (b)
   `ST_AsText(<computed>)` over a null row was a COMPILE-TIME SEGV —
   `codegen(FunctionOper)` returns a pointer to the {ptr,size,is_null}
   buffer struct and `unpack_none_encoded_string` emitted extractvalue
   on the pointer → invalid IR → `llvm::Value::setName` SEGV in
   codegenCmp — plus a missing null-arg probe on GeoUOper/GeoBinOper
   operands and an uninitialized field-0 data ptr in the null-buffer
   arm (both fixed in ExtensionsIR). Full details in AGENTS.md
   "Computed-geo crash root causes". Validation: 199/199 conformance
   (8 new crash-* regression probes), 12/12 d15, 34/34 TF.

9. **ST_Extent + ST_Collect aggregates — DONE, validated (2026-12-05,
   layer2 `1c41470850`).**
   **ST_Extent** is a real aggregate via Calcite-layer rewrite, not a
   runtime aggregate: two HepPlanner rules in
   `com.mapd.calcite.parser` registered in `firstOptPhaseProgram`
   (`STExtentRule` + `STExtentBareRule` + `CoreRules.PROJECT_MERGE`)
   rewrite `ST_Extent(g)` to `ST_MakeEnvelope(MIN(ST_XMin(g)),
   MIN(ST_YMin(g)), MAX(ST_XMax(g)), MAX(ST_YMax(g)))`. Two critical
   shape requirements, each crash-found: (a) accessor calls must merge
   INTO the aggregate's input project so geo operands bind `$0` to the
   scan — a projected POLYGON ColumnVar hits `codegenFixedLengthColVar`'s
   `CHECK(false)` (ColumnIR.cpp:108 only expands geo when
   `column_key.table_id > 0`); (b) the fused rule substitutes
   MakeEnvelope inside the PARENT project's exprs via a RexShuttle —
   sql2rel emits `ST_AsText(MakeEnvelope)` as one project, and
   `input_can_be_coalesced` (RelAlgDag.cpp:2055) only folds
   project-over-project when the parent's first rex is a bare input, so
   a stacked rewrite leaves a temp-bound geo ColumnVar. Runtime: new
   `Geos_4d` extern (hand-built polygon WKB, no GEOS call) behind a
   `kMAKEENVELOPE` GeoBinOper arm — `needs_geos` stays true so
   GeosRuntime.bc links; `ST_MakeEnvelope` now accepts non-literal
   bounds and infers nullable GEOMETRY. `Geos_4d`'s null guard accepts
   BOTH sentinels (`NULL_DOUBLE` + `NULL_ARRAY_DOUBLE`) so all-null
   groups -> NULL. All forms validated: bare, `ST_AsText(...)`,
   grouped, grouped+COUNT(*), `GROUP BY ()`, filtered, all-null.
   **ST_Collect**: binary `ST_Collect(a,b)` (PostGIS pairwise form) via
   `kCOLLECT` + `GEOSGeom_createCollection` arm in `Geos_Wkb_Wkb`;
   same-family args -> flat MULTI*, mixed family/SRID -> controlled
   errors (no GEOMETRYCOLLECTION type); `op_bypasses_postprocess` so
   MULTIPOINT/MLINE output isn't polygon-buffered — `Geos_Wkb_Wkb`
   calls `postprocess` unconditionally, the bypass is inlined at the
   call site (declaring the helper at global scope collides with the
   anonymous-namespace original). **TF coverage**: new `tf_geo_extent`
   (all 6 geo column types -> GeoPolygon bbox envelope) and
   `tf_geo_collect` generalized to typed pt/ln/py multi outputs via the
   tf_geo_dump multi-column trick. TF gotcha: stored polygon rings are
   OPEN (reader closes on render) — emit the 4-vertex open ring, a
   pre-closed 5-vertex ring renders a duplicated closing point.
   Known divergence (documented, pre-existing accessor wrinkle NOT
   introduced here): a stored NULL POLYGON's coords are
   `{NULL_ARRAY_DOUBLE, NULL_DOUBLE}` — `MIN(ST_XMin())` leaks
   `4.45e-308` (x-sentinel != NULL_DOUBLE) while `ST_YMin` skips
   correctly; POINT nulls store clean sentinels and skip correctly.
   Fix belongs in the accessor, not the rewrite. Validation: 217/217
   conformance (collect2-* + extent-* probes), TF suite green,
   hand-written-equivalent plan parity verified via EXPLAIN CALCITE.
