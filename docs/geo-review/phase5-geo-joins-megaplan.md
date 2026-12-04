# Phase 5 — Geo join de-positioning megaplan

2026-12-04. Follows phase3-4-architecture-and-priorities.md (A1–A5). The
question that motivated it: "are geospatial join queries still very position
dependent?" — answer: operand *argument order* is normalized upstream, but
joins remain structurally position-dependent at the physical level, with D2
(computed geometry cannot flow through intermediates) as the largest single
constraint. This document is the ordered plan to remove that dependence.

## Current state — layered position dependence

| Layer | Status | Where |
|---|---|---|
| SQL argument order | SOLVED (upstream) | `ST_Within`→`ST_Contains`+swap, `ST_Disjoint`→`NOT ST_Intersects`, `ST_Equals`→`ST_Distance≤0`, `ST_DWithin` pair-canonicalization — `RelAlgTranslatorGeo.cpp` |
| Predicate/type-pair whitelist | POSITIONAL | `QueryNotSupported` for MULTILINESTRING combos, mixed GEOMETRY/GEOGRAPHY, DWithin geodesic restricted to POINT×POINT |
| Compressed fast path | POSITIONAL | `ST_cContains`/`ST_cIntersects` need poly-GEOINT arg0 × non-literal point arg1; Intersects auto-swaps, Contains silently misses fast path when written `Contains(point,poly)` |
| Hash join build/probe | POSITIONAL | `BoundingBoxIntersectJoin` builds over INNER table; `RangeJoin` over LHS of range op; inner side is hash-memory-bounded |
| Intermediate geo | UNSUPPORTED (D2) | computed geo cannot be a join key, group key, union branch column, or subquery output consumed as geometry |
| Outer joins | UNSUPPORTED | geo predicates on LEFT joins get no hash acceleration |

## The D2 discovery that shapes the plan

`is_geometry()` targets in ResultSets **already materialize as adjacent
(ptr,size) slot-pairs matching the physical encoding-parts layout** —
`ResultSetReduction.cpp` iterates `physical_coord_cols` slot-pairs
(coords, ring_sizes, poly_rings; bounds is a CPU-only part). D14's ABI
work made constructor outputs fill those same slots via
`register_buffer_with_executor_rsm`.

So the "intermediate geo representation" is not a green-field design —
the slot convention exists end-to-end in projection output. What is
missing is *addressability*: nothing downstream can name an intermediate
geo column (there is no catalog ColumnKey for a ResultSet slot), and the
join host paths only know how to read physical `Chunk`s. D2-proper is a
plumbing problem, not a representation problem.

## Workstreams (ordered)

### P0 — D2-proper: addressable intermediate geo columns

Goal: a GEOMETRY-typed column produced by any relational node is
consumable as geometry by every downstream node (join probe/build,
project, union, filter).

Design (recommended): **slot-pair geo columns, synthesized descriptors**.
- Intermediate inputs expose a logical geo column as its physical-part
  slot-pairs, identical to a stored column's layout. Descriptor
  synthesis: for each geo-typed target of an inner query, mint a
  per-fragment column-descriptor view (coords slot, ring_sizes slot,
  poly_rings slot, bounds slot) that satisfies the same contracts
  `get_column_descriptor`/`translateGeoColumn` rely on for physical
  columns — without touching the catalog.
- `ColumnVar` expansion for intermediates: `translateGeoColumn` and
  `codegenGeoColumnVar` currently resolve `column_id + 1 + i` physical
  adjacency through the catalog; for intermediates the descriptor view
  must map logical col → its materialized slot range instead.
- Join host paths: `BoundingBoxIntersectJoinHashTable` and
  `RangeJoinHashTable` fetch inner-table coords/bounds via chunk fetch;
  extend to read the same parts from an input ResultSet (or materialize
  the inner input into chunk-shaped buffers first — the "chunks all the
  way down" simplification: treat intermediate inputs as ephemeral
  fragments).
- Bounds: stored tables keep bounds as a real column; intermediates must
  either materialize a bounds slot at project time (preferred — join
  needs it hot) or decode on demand.

Alternative considered — single-slot WKB blob: simpler ABI but every
consumer re-parses (join host code, geo scalar codegen), no bounds
without parse, and diverges from the existing slot-pair convention.
Rejected: it solves a smaller problem than D2 actually is.

Milestones:
- **M0** — plumbing survey + design freeze: enumerate every place a
  ColumnKey→physical-column resolution happens for geo
  (`get_column_descriptor`, join `InnerOuter` pair construction,
  `mark_logical_column_to_fetch`, `ColumnFetcher`), and define the
  synthesized-descriptor interface. Deliverable: doc + interface header.
- **M1** — project→project→scan-filter: `ST_XMax(geom)` /
  `ST_Intersects(geom, literal)` over a subquery emitting computed geo.
  Exercises slot addressability end-to-end without join machinery.
- **M2** — geo through UNION ALL (D4 falls out here): sibling-part slots
  give union branches a layout-compatible contract; assert
  `ST_Intersects` over a unioned geo column works.
- **M3** — join probe side: `t1 JOIN (SELECT ctor(...) AS geom FROM t2)
  ON ST_Intersects(t1.geom, sub.geom)` — probe-side computed geo.
- **M4** — join build side: computed geo as the inner-table column in
  `BoundingBoxIntersect`/`Range` hash paths, incl. synthesized bounds.
- **M5** — group-by geo key (lowest value; explicitly last; may stay
  unsupported if cost is disproportionate).

### P1 — join build/probe symmetry

- Let `BoundingBoxIntersect`/`Range` join build over *either* table and
  let the planner choose the smaller one as inner (today it is fixed
  inner-side-build; "single fragment inner" is the user-visible symptom).
- Depends on P0 for computed-geo build side; the scalar-column symmetry
  part can land first.
- Compressed fast path symmetry: emit a `ST_cContains` with swapped args
  when the point is arg0 (today only `ST_Intersects` swaps;
  `Contains(point,poly)` silently misses the fast path — a perf-correctness
  trap, not wrong-answer).

### P2 — predicate/type coverage gaps

- MULTILINESTRING operand combos (`QueryNotSupported` today).
- Mixed GEOMETRY/GEOGRAPHY operands: explicit cast or clear error
  (currently a throw — decide the semantics deliberately).
- `ST_Relate` (only DE-9IM member still absent after #949).
- ST_Contains point-literal on arg1 already excluded from compressed path
  — verify literal-in-arg0 position is symmetric.

### P3 — geo predicates on outer joins

- `join_type` is plumbed into the hash builders but the bbox/range paths
  are inner-join-shaped. Requires null-preserving probe iteration +
  matched-bitmaps in the bbox hash table. Sizeable; schedule only if a
  workload needs it.

### P4 — spatial indexing evaluation

- Deferred by A3 (DGGS-as-index covers the viewport workload; exact
  spatial joins have no current customer). Revisit after P0/P1 land —
  D2 intermediates change the calculus (an index over materialized
  intermediates becomes conceivable).

## Ordering rationale

P0 first because it is the root constraint (five of the six positional
layers above flow through it or around it), it subsumes D4, and its
milestones are independently shippable correctness wins. P1's value
doubles once P0 exists (computed geo on the build side is exactly where
symmetry hurts most). P2 is incremental correctness breadth. P3/P4 are
workload-gated.

## Verification doctrine (per the geo comparison contract)

- Exact where the contract is exact: predicate verdicts, NULL/EMPTY,
  types, counts.
- Stated tolerance for constructed coords; never shape a kernel to match
  a reference's rounding.
- Every new path ships with a differential test asserting identical
  results vs the existing physical-column path — this is the cheapest
  strong oracle available (same query, computed vs stored input).
- Rows before aggregates; full result comparison including NULLs.

## Risks

- **Synthesized-descriptor churn**: `get_column_descriptor` is called in
  many contexts; a descriptor-view abstraction must not leak into the
  catalog. M0 exists to bound this.
- **Null geometry through intermediates**: computed geo is currently
  error-or-value only; intermediates need a null slot convention (empty
  slot-pair vs sentinel).
- **Memory ownership**: slot-pair buffers are RowSetMemoryOwner-owned;
  intermediate ResultSets feeding joins extend those lifetimes —
  lifetime bugs here are the classic crash mode.
- **GPU**: geo join machinery is CPU-side today; keep GPU codegen out of
  scope until CPU path is proven.

## M0 survey findings (2026-12-04) — the exact seams

Every ColumnKey→physical-column resolution point a geo intermediate must
satisfy, located and classified:

1. **`RelAlgTranslator::translateGeoColumn`** (RelAlgTranslatorGeo.cpp:28)
   — THE D2 gate. Scan source: catalog
   `getMetadataForColumnBySpi(SPIMAP_GEO_PHYSICAL_INPUT(idx,i+1))`.
   Temp-table source: `table_id = -source->getId()`, metainfo holds one
   entry per logical col, and two explicit throws fire:
   `with_bounds` → "Geospatial columns not yet supported in intermediate
   results"; `expand_geo_col` → "...in this temporary table context."

2. **`SPIMAP_GEO_PHYSICAL_INPUT(c,i)`** (Catalog/Catalog.h:85) —
   `SPIMAP_MAGIC1 + 8*(c+1) + i`: the logical→physical column-id
   convention. Intermediates have no catalog; a parallel SPI convention
   for temp-table metainfo (parts live at reserved index range) or
   synthesized ColumnDescriptors is required. SPI-reserved indexing is
   the less invasive option — no new descriptor machinery.

3. **`codegenColVar`** (ColumnIR.cpp:108–152) — `table_id > 0`: catalog
   descriptor + `get_physical_coord_cols()` expansion `column_id+i+1`.
   `table_id <= 0` (temp): falls through to grouped/pos/hash-pos paths
   with NO parts expansion — needs a geo-parts branch for temp ids
   reading consecutive metainfo slots.

4. **`codegenGeoColumnVar`** (GeoIR.cpp:58–90) — resolves `column_id+1+i`
   exclusively through `get_column_descriptor` → catalog CHECK; needs
   the same temp-id branch.

5. **Joins** — `RangeJoinHashTable` (~:92) hardcodes
   `coords_column_key.column_id + 1` + `get_metadata_for_column` —
   physical chunk fetch only. `BoundingBoxIntersectJoinHashTable`
   fetches inner columns via `hashtable_build_dag_map` — physical only.
   Both need a ResultSet-part fetch path (or inner input
   chunk-materialization).

6. **`get_column_descriptor`** (Execute.h:217) — catalog CHECK, hard
   fails on synthesized keys. Keep catalog-only; temp-table part
   resolution must bypass it, not extend it.

7. **The wire format already exists** — `ResultSetReduction.cpp:434,579`
   materializes `is_geometry()` targets as adjacent (ptr,size)
   slot-pairs matching physical parts (coords, ring_sizes, poly_rings;
   bounds CPU-only). D14 fills them via `register_buffer_with_executor_rsm`.
   Only addressability is missing, not representation.

**Design resolution from the survey**: emit a geo target's physical
parts as *consecutive logical output slots* of the projecting node
(metainfo gets one GEOMETRY entry + its parts at an SPI-reserved index
range, mirroring SPIMAP); downstream, `translateGeoColumn`'s temp-table
branch + `codegenColVar`/`codegenGeoColumnVar`'s temp-id paths expand
a logical geo ColumnVar into part ColumnVars keyed on the temp id +
reserved range. Joins then need only a ResultSet part-fetch — smaller
than feared because parts are already varlen slots.

**First code slice (M1)**: remove the two `translateGeoColumn` throws
for temp-table sources and implement SPI-convention part addressing,
validated by `ST_XMax(geom)` over `(SELECT H3_CellToBoundary_POLYGON(cell)
AS geom FROM t)` — project→project, no join machinery.

### M0 survey addendum — flatbuffer discovery (shrinks D2 substantially)

Deeper survey found the storage/fetch side of D2 is ALREADY built:

- **`ColumnarResults` columnarizes geo natively** via FlatBuffer layout:
  `writeBackCell` → `writeBackCellGeoNestedArray` /
  `writeBackCellGeoPoint` (ColumnarResults.cpp:885–960). `is_geometry`
  counts as varlen for conversion purposes.
- **`SQLTypeInfo::usesFlatBuffer`/`supportsFlatBuffer`** (sqltypes.h:1088)
  covers POINT/LINESTRING/POLYGON/MULTIPOINT/MULTILINESTRING/MULTIPOLYGON,
  arrays, TEXT NONE. Slots carry the flag (`checkSlotUsesFlatBufferFormat`).
- **Temp-table fetch already works**: `getOneColumnFragment` temp branch
  → `columnarize_result` → `transferColumnIfNeeded` — flatbuffer buffer
  returned direct on CPU, whole-blob alloc+copy on GPU
  (ColumnFetcher.cpp:115–145, 990–1020).
- **`codegenColVar` temp path**: `col_ti.usesFlatBuffer()` → returns
  `{col_byte_stream}` whole-buffer (ColumnIR.cpp:226) — same as array.
- **`FlatBufferManager`** (QueryEngine/Utils/FlatBuffer.h) is
  HOST+DEVICE: `getItem(index) → NestedArrayItem<NDIM>` = (ptr,size)
  parts — same shape geo codegen consumes.

So the ResultSet slot-pair finding was the *intermediate* form; the
canonical temp-table form is one logical column = one flatbuffer blob.
**Remaining D2 gap is codegen/translation only, not plumbing:**

1. `translateGeoColumn` temp-table branch → emit geo ColumnVar with
   `setUsesFlatBuffer(true)` + temp table_id instead of throwing.
2. `codegenGeoColumnVar` needs a `table_id < 0` branch: emit
   per-part `FlatBufferManager::getItem` loads (extern "C" wrappers may
   be needed — it is a C++ template) producing the same ptr list the
   physical path yields. `codegenGeoArgs` consumes the ptr list
   verbatim, so downstream is unchanged.
3. `PlanState::initColsForScan`/fetch bookkeeping must accept a
   flatbuffer geo col on a temp table (already does for arrays).
4. Bounds (xmin/xmax/ymin/ymax) are NOT in flatbuffer — `with_bounds`
   stays unsupported initially, or recompute from coords.

Open question for M1: does the per-part lv convention take column-base
ptrs or row-resolved ptrs — `codegenGeoArgs` inserts geo lvs verbatim
(no `array_buff`-style row indexing), so check whether geo ext funcs
take (ptrs + pos) or pre-indexed ptrs before emitting getItem calls.

Joins (M2) unchanged: hash tables fetch via getOneColumnFragment so a
flatbuffer geo join col arrives as ONE blob — bbox/range joins need a
per-row getItem fetch instead of `column_id+1` coords fetch.

### M0 final resolution — per-row mechanics confirmed

- Geo ext funcs take (ptr,size) pairs + bounds pair + compression/SRID
  consts, e.g. `ST_Contains_Polygon_Point(coords,coords_size,ring_sizes,
  num_rings,bounds,bounds_size,p,psize,ic1,isr1,ic2,isr2,osr)`.
- Per-row resolution happens in `codegenGeoArgs`' `is_array()` branch:
  `array_buff(col_buf,pos)` → row ptr, `array_size(col_buf,pos,log2sz)`
  → count. `expand_geo_col` makes the translator emit per-part array
  ColumnVars that ride this path; `codegenGeoArrayLoadAndNullcheck`
  (GeoIR.cpp:29) is the POINT-only equivalent with null-check.
- `GeoColumnVar` (non-expanded) is used for projection targets only —
  emits one base-ptr lv per physical col, verbatim into args.

**M1 shape (revised, concrete)**:
1. `translateGeoColumn` temp branch: emit `GeoColumnVar` with
   `setUsesFlatBuffer(true)` and the temp table_id; keep throwing on
   `with_bounds` (no bounds in flatbuffer — later: recompute).
2. For `expand_geo_col` on temp geo: emit ONE flatbuffer-typed
   ColumnVar per logical geo col (not per part) plus a marker the
   codegen uses to expand to N parts.
3. New runtime helpers (extern "C", RuntimeFunctions.cpp or a
   FlatBufferRuntime.cpp compiled to GPU bitcode):
   `flatbuffer_geo_part_ptr(col_buf, pos, part_idx)` → int8_t*,
   `flatbuffer_geo_part_size(col_buf, pos, part_idx)` → int64 —
   thin wrappers over `FlatBufferManager::getItem<NDIM>`.
4. `codegenGeoArgs`: flatbuffer-typed geo arg → emit helper calls per
   part producing the same (ptr,size) sequence physical columns
   produce. Everything downstream unchanged.

Validation query for M1 (no joins needed):
`SELECT ST_XMax(geom), ST_Area(geom) FROM (SELECT
H3_CellToBoundary_POLYGON(cell) AS geom FROM t) GROUP BY geom;` —
wait, simpler: `SELECT ST_Area(geom) FROM (SELECT
H3_CellToBoundary_POLYGON(cell) geom FROM t)` exercises
temp-geo → geo-function codegen end to end.

## M1 status (2026-12-03) — COMMITTED and green

Commit `d4a1c88e6` on `feat/geo-temp-intermediates` (worktree
`heavydb-smoke:~/heavydb-pr-tests`, 13 files, +536/−32). The throw is
gone: temp-table geo columns reach codegen and produce correct answers.

### What M1 actually took (deviations from the M0-derived design)

- **Two consumer conventions, not one.** The geo-operator verbatim
  path (`codegenLoads` non-ColumnVar operands) wants i32 sizes with
  coords size as a *byte count*; the function-arg path
  (`codegenGeoArgs`) wants i64 sizes with *element counts*. The two
  emission sites split accordingly: `codegenGeoColumnVar` (flatbuffer
  temp branch) emits i32 helpers + ZExt→i64 for the function path;
  `codegenColVar` (new geo branch) emits raw i32 pairs for the
  operator path. The old `array_size` convention (i32, byte counts
  for coords) is what the nullcheck sentinel compares against.
- **`Analyzer::GeoFlatBufferArrayVar` (new expr).** Extension-function
  binding (`match_arguments` in `ExtensionFunctionsBinding.cpp`) maps a
  geo arg TI to N sig slots — `kPOLYGON`→4, `kPOINT`→2 — and bounds is
  a *separate* `DOUBLE[]` analyzer arg appended when `with_bounds`.
  `translateGeoColumn` temp branch now mirrors the physical shape
  exactly: `expand_geo_col` → per-part `GeoFlatBufferArrayVar`s;
  otherwise `GeoColumnVar` + a `kBoundsPartIndex` FB var. The FB var's
  codegen returns (ptr, i32) which the existing `const_arr_size`
  mechanism forwards verbatim — no arg-expansion surgery needed beyond
  a temp-column check.
- **`codegenFunctionOper`/`codegenFunctionOperNullArg` patches.**
  Temp-geo `GeoColumnVar` args (non-expand path, e.g. `ST_Distance`)
  arrive as resolved (ptr,i64) pairs — pushed into `orig_arg_lvs` as
  `coord_cols` ptrs + `const_arr_size` registrations (trunc→i32).
  Typed-geo cast branches (`GeoPolygon`, `GeoMultiLineString`,
  `GeoMultiPolygon`) got `const_arr`-aware secondary-part lookups.
  Nullcheck emits the `flatbuffer_geo_coords_size == INT32_MIN`
  sentinel for temp geo args instead of `array_is_null`.
- **Part-rewrite ops guarded centrally**: `codegenGeoOperator` throws
  `QueryNotSupported` for ST_NPoints/ST_NRings/ST_NumGeometries/
  ST_Transform on temp operands (they do `column_id+N` catalog
  lookups that temp tables can't satisfy).

### Verified

`Select.GeoIntermediateResults` — direct-vs-intermediate equality for
ST_Area (POLYGON, MULTIPOLYGON), ST_Length (LINESTRING,
MULTILINESTRING), ST_X/ST_Y (POINT, GeoPoint format), ST_Distance
(POINT and MULTIPOINT vs literal), ST_Contains and ST_Intersects over
two intermediate columns, and the clean ST_NPoints rejection.
5/5 including adjacent geo regression tests
(GeoScalarIntermediateProjection, Joins_FilterPushDownWithGeoProjection,
Insert.GeoInsert*).

### Known M1 boundaries (documented, not bugs)

- `deep_copy` on `GeoFlatBufferArrayVar` overridden to preserve
  `part_idx_` (ColumnVar's default deep_copy would silently downgrade
  it). `operator==`/hash inherit ColumnVar semantics (part-less) —
  same caveat upstream accepts for `GeoColumnVar::with_bounds_`.
- The temp-table **projection** path (computed geometry emitted *into*
  a temp result as a target) is unaddressed — M1 covers *consumption*
  of a physical geo column that flowed through an intermediate. If a
  projection emits geo via `agg_id_varlen` rather than flatbuffer,
  that's the next seam to check before M2 joins.
- Geo literals over temp columns (`ST_GeomFromText` inside/against a
  subquery) still arrive as `TINYINT[N]` at bind time — separate
  representation gap, not exercised by the M1 test.
- Resolved since: `ST_GeomFromText` constructor results DO flow through
  intermediates correctly — geometry-typed targets flatbufferize, so the
  `agg_id_varlen` concern was unfounded.

## M2 status (2026-12-03) — joins over temp geo: empirically surveyed

Instrumented probes (`PROBE-BBOX` fprintf removed after survey) settled
how geo joins over temp columns actually behave:

- **Flow-through joins already work.** `JOIN ... ON scalar-key` with the
  temp geo col consumed downstream (`ST_Area(t1.g) > 0`) → correct,
  zero new code. Join output is itself a temp table → flatbuffer →
  M1 machinery.
- **Spatial join predicates are CORRECT via loop-join fallback.** The
  bbox-intersect rewrite (`ExpressionRewrite.cpp` —
  `convert_bbox_intersect_join`, NOT the Calcite
  `translateGeoBoundingBoxIntersectOper` path, which is dormant for
  this query shape) does produce a `kBBOX_INTERSECT` oper for
  `ST_Intersects(temp_poly, phys_pt)` when rte ordering permits —
  `HashJoin::getInstance` attempts the geo hash table — but the build
  throws `HashJoinFail` at the "inner columns with array type" gate
  (`HashJoin.cpp:924`, needs `is_fixlen_array && size==32` — a real
  DOUBLE[4] bounds array). **Physical columns in the identical shape
  fail the same gate** → executor catches `HashJoinFail` → loop join
  → residual predicate via M1 codegen → correct answers. Verified:
  vertex-touch `ST_Intersects` count=1, 2-row far-away discriminator
  count=1 (no degenerate all-pairs emission).
- **The earlier "buckets over nulls → count=0" worry was wrong** — the
  real path never reaches bucketing; it fails cleanly before.
- **rte ordering gate:** "poly must be rte 1" — poly on the left side
  of the join never even attempts the hash path (rewrite returns empty,
  plain loop join). Positional dependence confirmed at this level too.
- **Bbox-hash over temp geo: ENABLED via lazy bounds synthesis**
  (`9978dd59e`, 2026-12-04). Rather than materializing bounds at
  temp-result write time (cost on every intermediate) or per-row in the
  probe key, `BoundingBoxIntersectJoinHashTable::fetchColumnsForDevice`
  detects a bounds `GeoFlatBufferArrayVar` inner operand and, after the
  generic flatbuffer `JoinColumn` fetch, iterates each fetched JoinChunk
  once — `FlatBufferManager::getItem<3>` per row — decoding coord pairs
  (int32 GEOINT via `decompress_{longitude,latitude}_coord_geoint32`,
  else double; GeoPointFormat decoded via `get_values()+i*item_size`
  with `containsNullValue`) into a contiguous n×32B
  `{xmin,ymin,xmax,ymax}` buffer wrapped in a synthesized `JoinChunk`
  array (both allocated via `checked_malloc`, owned by `malloc_owner`).
  Cost is O(total coords), paid only when a spatial join actually
  builds; non-join temp writes pay nothing. Two supporting changes:
  the bounds `GeoFlatBufferArrayVar` now declares a fixlen `DOUBLE[4]`
  TI (`set_subtype(kDOUBLE)` + `set_size(32)` — matching the catalog's
  physical bounds encoding, `Catalog.cpp:3018`); and the
  `HashJoin.cpp` `is_bounds_array` gate resolves TI via
  `inner_col->get_type_info()` for `table_id<0` (temp cols have no
  catalog descriptor — the flatbuffer ColumnKey resolves to the parent
  geo column, which is why `real_ti` rejected it). Verified:
  `PROBE-BBOX BUILT` fires and `Select.GeoIntermediateResults` +
  full `Select.Geo*:Select.Joins_*` regression 38/38 green.
  **GPU support** (follow-up commit): at `GPU_LEVEL` the flatbuffer is
  fetched at `CPU_LEVEL` regardless of effective level, bounds are
  synthesized on host, then each bounds chunk buffer + the JoinChunk
  array are uploaded via `DeviceAllocator` (`upload_join_column_to_device`)
  — the device only ever sees real DOUBLE[4] bounds, same layout
  `fetchJoinColumn` produces for device-fetched columns. Compile-
  verified only — the smoke host (c7i) has no GPU to exercise it.
  Null/degenerate rows get {0,0,0,0} bounds — can only yield spurious
  *candidates* (residual predicate filters), never missed pairs.
- **Range joins (ST_DWithin) DO work through the hash path** — and the
  survey exposed a latent upstream crash: `RangeJoinHashTable::
  codegenKey` and `BoundingBoxIntersectJoinHashTable::codegenKey` both
  codegened the outer colvar then `CHECK_EQ(lvs.size()==1)` BEFORE the
  `table_id<0` guard. A temp colvar resolves to 2 lvs → SIGABRT, not a
  graceful throw. Fixed in `23f274f1a`: temp columns use the resolved
  ptr directly (no `array_buff`), and the `QueryNotSupported` is kept
  for the non-flatbuffer 1-lv case. Verified: `ST_DWithin(temp_pt,
  phys_pt, 5.0)` count=2 both rte orders, 40/40 Select+Insert geo/join
  tests green.
- Commits: `d4a1c88e6` (M1 core) + `75d5b3c27` (join test coverage) +
  `23f274f1a` (codegenKey temp-col fix + range/spatial join coverage) +
  `9978dd59e` (lazy bounds synthesis for temp-geo bbox hash builds) +
  `4560eb946` (GPU upload path for synthesized bounds).
- **Upstream PR: heavyai/heavydb#968** (`pr/geo-temp-intermediates` on
  `mflaxman10/mapd-core`, 8 commits on top of `5867ddd21`).

## UNION ALL over temp geo — DONE (`67a422a23`, 2026-12-04)

Two sequential gates, both now removed:

1. `executeUnion` threw outright on geometry output metainfo
   (`RelAlgExecutor.cpp`, "UNION does not support subqueries with
   geo-columns").
2. `target_exprs_for_union` builds each union branch's target
   `ColumnVar` from the input node's *logical* metainfo — the geo TI
   arrives with `usesFlatBuffer=0`, while the branch's temp ResultSet
   physically stores a FlatBuffer blob. `TargetExprCodegen` then
   expected the physical multi-part slot layout (lvs=1 vs fns=4) and
   threw the M1-style "not yet supported in intermediate results".
   Fix: geometry target TIs get `setUsesFlatBuffer(true)` there — one
   flag, and the flag then propagates through the union ResultSet's
   stored target_infos to the temp column TI seen by outer scans.

Verified: `SELECT py1 UNION ALL SELECT py1` under `ST_Area` (count=2)
and `ST_Intersects` over two unioned geo columns (count=2); full
`Select.Geo*:Select.Joins_*:Select.UnionAll*` regression 41/41 green
(the UNION ALL type-mismatch log line in `Select.UnionAll` is a
pre-existing expected-error case, unchanged).

## M3/M4 (computed geo through joins) + M5 (group-by) — surveyed
(`398de2456`, 2026-12-04)

- **M3/M4 just work** — constructor results (`ST_GeomFromText`) flowing
  through temp columns exercise the spatial-join probe side, the bbox
  build side via synthesized bounds, and the range-join probe; all
  return the same answers as passthrough columns. Constructor outputs
  flatbufferize identically to physical passthrough — no extra seam.
- **M5 is uniformly unsupported by design** — `GroupByAndAggregate`
  throws `Group by geometry not supported` on `is_geometry()` for
  physical and temp columns identically. Asserted as parity (both
  throw), not a temp-specific gap. Per plan M5 was explicitly lowest
  value and may stay unsupported — the guard makes that safe.
- **UPDATE of a geo column is uniformly unsupported upstream** —
  `RelUpdate` (RelAlgDag.h:2847) throws `UPDATE of a geo column is
  unsupported` at plan time on `is_geometry()` SET targets, physical
  and temp identically (`ee04377724` adds the assertion). Updating
  non-geo columns in geo-containing tables is unaffected — UpdelStorage
  already skips the physical geo-part chunks during sibling updates.
- 41/41 regression green; PR #968 at 8 commits.

## Feature: functional UPDATE of geometry columns — implementation plan (2026-12-04)

Goal: `UPDATE t SET geo_col = <geo expr>` produces correct physical
storage — all encoding parts (coords, sizes arrays) AND a recomputed
DOUBLE[4] bounds — so every downstream path (reads, bbox pruning, hash
joins) sees consistent columns.

### Survey verdict: the machinery already exists; only the gate blocks it

- **Plan-level gate (the throw):** `RelUpdate::
  applyUpdateModificationsToInputNode` → varlen_scan_visitor at
  `RelAlgDag.h:2847` throws on `is_geometry()` SET targets. Also check
  whether `column_desc->columnType.is_varlen()` returns true for
  geometry TIs — the update MUST take the varlen (delete+insert via
  insertData) path; if geometry isn't varlen here, force
  `varlen_update_required` for geo targets.
- **Converters — DONE upstream:** `TargetValueConvertersImpl.h` has all
  six: `GeoPointValueConverter` (logical+coords, GEOINT compression via
  `Geospatial::compress_coords`), `GeoMultiPointValueConverter`,
  `GeoLinestringValueConverter`, `GeoMultiLinestringValueConverter`,
  `GeoPolygonValueConverter` (+ring_sizes+bounds),
  `GeoMultiPolygonValueConverter` (+ring_sizes+poly_rings+bounds).
  Bounds are recomputed via `compute_bounds_of_coords` — NOT carried
  over, which is exactly the invariant we need. NULL rows handled.
  All six are registered in `TargetValueConverterFactory::create`.
- **Chunk navigation — DONE:** `UpdelStorage::updateColumns` skips the
  geo target's physical-part chunks (`indexOfChunk += 1..5` per type)
  so they don't get carry-forward chunk converters — the geo
  converter's InsertData covers them.
- **Row source:** `UpdateLogForFragment` already sets
  `GeoReturnType::GeoTargetValue`, so update rows arrive as
  `Geo{Point,LineString,Poly,MultiPoly}TargetValue` variants matching
  the converters' `checked_get`s.
- **Write path:** varlen updates are delete+insert — converted columns
  feed `InsertData` keyed by columnId (logical + each part column id
  resolved via `columnId + 1..N` catalog lookups in the converter
  ctors), then standard insert encoding writes all parts.

### Open questions / risk surface

- **SET-value expression forms:** `SET pt1 = 'POINT(7 7)'` (WKT literal
  — binds as what? cast/geo literal/ctor?), `SET pt1 = other_geo_col`
  (physical colvar → GeoTargetValue fine), `SET pt1 = temp_geo_col` /
  `SET pt1 = ST_GeomFromText(...)` — computed/temp geo arrives as
  flatbuffer; does `ResultSet::getRowAt` with `GeoTargetValue` decode
  flatbuffer items into the struct-of-vectors form? If not, that's the
  one real missing seam (flatbuffer → GeoTargetValue decode, or
  require an explicit `ST_GeomFromText(ST_AsText(...))`-style bridge).
- **`is_varlen()` for geometry TIs:** if false, the update takes the
  fixed-size in-place path which cannot carry geo; must be routed to
  the varlen path.
- **Multi-column SET mixing geo + non-geo targets**, multi-fragment
  tables, shard-key adjacency (geo can be a non-shard col; the existing
  shard-key guard still applies), and NULL assignment
  (`SET pt1 = NULL` — converter handles NULL GeoTargetValue already).
- **Bounds staleness check (the real correctness bar):** after UPDATE,
  run a query whose plan uses bounds (bbox-intersect hash join or
  ST_XMin/Max fragment pruning) and verify no stale-bounds mis-answer.

### Milestones — implementation status (2026-12-04, `bcf4492c7` on `feat/geo-update`)

- **U0 — DONE.** Removing the guard surfaced two real bugs underneath:
  1. `updateColumns` geo part-skip was off by one for POLYGON (`+4`) and
     MULTIPOLYGON (`+5`): correct part counts are 3 and 4 respectively
     (coords, ring_sizes, poly_rings?, bounds). The overshoot skipped
     the deleted-column chunk → null `deletedChunk` → SEGV in
     `UpdelRoll::addDirtyChunk`. Fixed counts + added `CHECK(deletedChunk)`.
  2. `executeUpdate` compiles with `hoist_literals=false` (dict-string
     interference), and folded geo literals arrive as array `Constant`s
     that `codegenConstant`'s raw switch cannot emit (`CHECK(false)` on
     kARRAY). Non-hoisted array constants now codegen through the
     `ArrayExpr` path (GEOINT flag stripped — elements are already
     compressed). Both literal forms behave as documented:
     `ST_GeomFromText(...)` works; a bare `'POINT(...)'` string literal
     casts to generic `kGEOMETRY` and still throws in
     `Constant::do_cast`/`StringToDatum` (upstream-bounded, not
     update-specific).
- **U1 — DONE** (`dae96a06d`, `Update.GeoColumns`): all six geo types
  verified with literal SET (LINESTRING, MULTIPOINT, MULTILINESTRING,
  POLYGON, MULTIPOLYGON in the new test + POINT in
  `GeoIntermediateResults`), checked by ST_XMax/ST_Area reads.
- **U2 — DONE:** ST_XMax reads the physical bounds part column directly —
  every type's post-update assertion doubles as a bounds-recomputation
  check (e.g. MULTIPOLYGON spanning (30,30)-(31,31) → ST_XMax=31).
- **U3 — DONE** (`11bb450f8`): column-source SET (`SET pt = pt2`),
  computed SET (`ST_SetSRID(pt2, 4326)`), AND temp/subquery sources
  (`SET pt = (SELECT pt2 ...)` and nested `(SELECT g FROM (SELECT pt2 AS
  g ...) s)`) all write correctly. The subquery path needed a real fix:
  `translateScalarSubquery` CHECK(false)d on geo-typed results — a
  **latent SIGABRT in plain SELECT too**, not update-specific. Geo
  subquery rows now rebuild into `GeoConstant` (GeoTargetValue vectors →
  GeoBase ctors 1:1; WKT ScalarTargetValue → createGeoType), and
  `codegenAggArg` treats GeoConstant as a ptr+size-pair geo expr. NULL
  geo subquery results throw clearly (typed-null geo literals are
  unbindable upstream). Boundary: Calcite rejects geo mixing in
  CASE/COALESCE — not update-path.
- **U4 — DONE:** multi-column SET (`SET pt=..., ls=...`) and unfiltered
  multi-fragment update verified (fixture uses `fragment_size=1` so each
  row is its own fragment). NULL geo assignment is **unbindable
  upstream** — NULL literals are untyped and `ST_GeomFromText` rejects
  typed nulls — asserted as a documented boundary, not an update gap.

### Commit strategy — executed

`feat/geo-update` branched off `feat/geo-temp-intermediates` tip
(`ee0437772`); coverage lives in `GeoIntermediateResults` (same
`geo_insert2` fixture). Single commit `bcf4492c7` lands the guard
removal, the two fixes, and the assertions. 41/41
`Select.Geo*:Joins_*:UnionAll*` + 31/31 `Update.*` green.
