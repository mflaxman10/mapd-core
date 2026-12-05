# Phase 7 — GeoArrow base upgrade megaplan

2026-12-04. Follows phase5-geo-joins-megaplan.md (temp-geo intermediates now
landed) and phase6-wgs84-distance-plan.md (the cuGeo columnar bridge, whose
first two table functions — distance and ST_INTERSECTS — are live on
maraathi). The question that motivates it: "what does upgrading our base to
GeoArrow mean across the platform, and where can it make things 0-copy or
more efficient — particularly in the cuGeo bridge?"

## What GeoArrow is

Apache Arrow's geo extension spec (geoarrow.org): a geometry column is a
plain Arrow array — nested lists of `float64` coordinates plus a validity
bitmap — with extension metadata on the field
(`ARROW:extension:name = geoarrow.point | linestring | polygon |
multipoint | multilinestring | multipolygon | wkb | wkt | box`). Two
coordinate layouts: **separated** (`struct {x, y[, z, m]}` — one buffer per
ordinate) and **interleaved** (`fixed_size_list<float64>` of width 2-4 —
one flat xy xy xy buffer). Serialized to GeoParquet it is the standard
on-disk geo column; over the Arrow C Data / C Device interfaces it is the
standard in-memory geo column. DuckDB spatial, GDAL, cuSpatial/cuGeo,
pyarrow/geopandas and Arrow IPC all read it natively.

## Current state — every geometry representation in the platform

| Layer | Format today | Copy/parse cost |
|---|---|---|
| Physical storage | Logical col = N physical parts: coords (DOUBLE pairs or GEOINT-compressed), ring sizes, poly rings, bounds DOUBLE[4]. POINT=1, LINE/MULTIPOINT=2, MULTILINE/POLYGON=3, MULTIPOLYGON=4 | decode per row, GEOINT decompress |
| Temp intermediates | Flatbuffer blob per row (M1, `GeoFlatBufferArrayVar`) — plus the D2 slot-pair convention (intermediates materialize parts as adjacent ptr+size slots) | marshal on write, decode on read |
| TF surface | `Column<Geo*>` materializes `Geo::Polygon` etc. host objects per row | object construction per row |
| cuGeo bridge (today) | `column_to_wkb` (inline WKB writer) → `decode_wkb_host` → SDK geometry | WKB byte-write + full host parse |
| Result sets | thrift `GeoTargetValue` (decoded vectors) / WKT for scalar subqueries | decode + stringify |
| Imports | GeoParquet/zarr → GDAL → per-row WKB-ish decode → `create_string_view_encoder` | GDAL row loop + encode |
| Results to Arrow | `ArrowResultSetConverter` → Arrow IPC (already links arrow 11+, `arrow/gpu/cuda_api.h`) | geo probably degraded to WKT/WKB column |

## The core structural fact

heavydb's physical part columns are already **structurally** the GeoArrow
nested-list shape: a flat coordinate buffer + per-row sizes. The deltas
that keep it from being a reinterpretable GeoArrow view:

1. **sizes vs offsets** — heavydb stores per-part *counts*; GeoArrow list
   levels store *cumulative offsets*. A prefix-sum pass converts them —
   cheap integer op, but not free (not a literal reinterpret).
2. **coordinate layout** — heavydb coords are interleaved double pairs.
   GeoArrow accepts interleaved `fixed_size_list<float64>` width 2, so
   uncompressed DOUBLE coords could be wrapped directly. GEOINT-compressed
   coords cannot — they must decompress first.
3. **bounds** — the DOUBLE[4] bounds part is heavydb-specific; GeoArrow
   has no bounds part (it has `geoarrow.box` as a separate column). Ours
   stays a derived sidecar.
4. **validity** — heavydb NULL lives at the column level; GeoArrow wants
   the top-level array's validity bitmap — trivially mappable.

So "upgrade base to GeoArrow" is not a format invention — it is naming
what our parts already are, in the Arrow interop standard, plus the two
mechanical deltas above.

## Where 0-copy is actually achievable — honest accounting

There are three distinct win tiers; do not conflate them:

- **T1 — eliminate double-work today.** The WKB bridge writes bytes then
  parses them on the host. Building flat float64 buffers + offset arrays
  instead is a simpler marshal (no byte-level records, no host decode).
  Same round-trip count, less CPU, less code.
- **T2 — device-resident borrow (real zero-copy, available now).**
  `cugeo_geometry_cuda_geometry_import_arrow_device` requires
  `ARROW_DEVICE_CUDA` buffers in a mapped non-managed allocation on the
  context's device. With the stream-ordered call the SDK *borrows* our
  device buffers in place (sync_event ordering, no internal copy) —
  import is metadata-only. This is real zero-copy **if the source buffers
  already live on device in GeoArrow layout**.
- **T3 — end-to-end zero-copy (the full upgrade).** Only when the source
  column itself stores GeoArrow buffers: a temp intermediate carrying
  GeoArrow buffers, a physical column stored GeoArrow-native, or a
  GeoParquet import whose parquet pages ARE the Arrow buffers. Then the
  bridge (and every other columnar consumer) reads the same buffers with
  no marshal at all.

## Workstreams (ordered)

### G0 — bridge input swap: GeoArrow marshal + `import_arrow_device` — DONE (2026-12-04)

**Verified live on maraathi `install-cugeo-geoarrow4`.** Implementation:
`GeoArrowColumn` marshal in `.hpp` (flat f64 coords + int32 offsets per
nesting level + validity/empties bitmaps); Arrow ABI tree +
`import_geoarrow` in `.cpp` (blocking mode; SDK ships `arrow_c_device.h`,
no Arrow lib needed). `run_measure`/`run_region_pairs` are templated on
column type; `CUGEO_INPUT_FORMAT=wkb` selects the WKB path (force-off per
doctrine). Verified: intersects/contains/disjoint/distance exact vs oracle
across polygon×polygon, point×polygon (NULLs→NULL), linestring×multipolygon;
WKB A/B identical.

Contract gotchas found (now encoded in the bridge):
- null `release` on ArrowSchema/ArrowArray = "already released" — every
  node needs a no-op release callback.
- heavydb polygon rings are open; the SDK requires XY-closed rings —
  `geoarrow_close_ring` appends the first vertex.
- fixed_size_list children occupy slots even for null rows — depth-0
  POINT nulls/empties must still emit 2 dummy doubles.
- Point columns deduce as `Geo::Point2D` (not `Geo::Point`).

Original plan below.

Replace `column_to_wkb` + `decode_wkb_host` in
`CuGeoDistanceTableFunctions.{cpp,hpp}` with a GeoArrow marshal:

- From `Column<Geo*>` rows build the GeoArrow buffers directly:
  interleaved coords (`float64` xy pairs — heavydb `Geo::*::toCoords()`
  already returns flat doubles), list offsets per level from the row's
  ring/part counts (prefix sums), top-level validity bitmap — reuse the
  existing `column.isNull(row)` bitmap convention.
- Upload buffers once (`cuMemcpyHtoDAsync` per buffer — flat contiguous
  copies, unlike the per-record WKB writer).
- `cugeo_geometry_cuda_geometry_import_arrow_device` with
  `kind=CUGEO_GEOMETRY_CUDA_ANY`, blocking variant first (SDK copies into
  owned storage — simplest correct version; schema/array/ArrowDeviceArray
  borrowed until return).
- Keep `column_to_wkb`+`decode_wkb_host` for geoarrow.wkb-shaped needs or
  delete once parity is proven — the distance TF (`measure_distance_pairs`)
  and `run_region_pairs` (intersects) both switch.
- Gate: same differential matrix as today's intersects verification —
  exact boolean verdicts + distances vs native oracle, all 6 families,
  NULLs, EMPTYs.

Effort: ~1-2 sessions. No storage changes. This is T1 — kill the
double-work, prove the format round-trip.

### G1 — stream-ordered zero-borrow import — IMPLEMENTED, partially verified (2026-12-04)

**Live on maraathi `install-cugeo-g1b`.** Stream-ordered import is the
default; `CUGEO_GEOARROW_BLOCKING=1` selects the G0 blocking path.

**SDK semantics discovered (the plan's assumption needed revising):**
stream-ordered import returns a *pending* geometry that `index_prepare`,
`measure_distance_pairs` and `evaluate_region_pairs` REFUSE ("a pending
geometry needs a stream-ordered consumer"). `geometry_get_info` alone does
not resolve it. The only accepted consumers are export, retain/release,
and `geometry_collection_extract_device`. The working chain:

```
import(stream, borrow) -> collection_extract(family=1|2|3, rows=NULL)
                        -> get_info -> ops
```

`collection_extract` accepts pending input and emits a resolved geometry;
family 1/2/3 with identity row order re-emits every row as stored — a
stream-ordered passthrough for our homogeneous columns. Buffers are
borrowed until the producer stream passes post-import work, so
`GeoArrowUpload` (coords/offsets/validity/failure words) is hoisted into
`run_*` scope and freed after its final `cuStreamSynchronize`. Failure
words per stage are downloaded and decoded via
`stream_failure_status`.

**Verification state: COMPLETE.** All ops verified through the stream
chain — intersects/contains/within/covers/coveredby/touches/disjoint +
distance + dwithin, exact vs oracle across all fixtures; WKB A/B byte-
identical; buffer-lifetime test green (16384-row columns + 65536-row
cross cursor, exact fractional counts).

**Operational trap found:** "CUDA submission/launch failed" /
"distance pair launch failed" (status CUGEO_GEOMETRY_CUDA_CAPACITY) was
NOT a code bug — on a shared GPU, heavydb's default buffer-pool
reservation starves the SDK's allocations. The test instance must launch
with `--gpu-buffer-mem-bytes 536870912` (512MB) when other heavydb
instances hold the card. Reproduced identically on the older geoarrow4
binary, proving environmental.

Original plan below.

Upgrade G0's import to the stream-ordered variant: keep our uploaded
device buffers alive through the call (`sync_event` after the HtoD,
producer-stream rule), let the SDK read them in place — no internal copy
of potentially-GB coordinate buffers. Our `DeviceBuffer`/`StreamGuard`
RAII already models the lifecycle; the buffers must outlive the enqueued
device work (the lease pattern the SDK uses for results).

- Add `sync_event` (cuEventCreate/Record) + device failure word.
- Failure semantics: stream-ordered import writes row failures to the
  device failure word; read it back after the evaluation call.
- Gate: identical results to G0 + a buffer-lifetime test (large input,
  verify no corruption when subsequent calls reuse the arena).

Effort: small, purely bridge-internal. T2 — real device zero-copy on the
input side, with the caveat that today the buffers are built fresh per
call anyway (the deeper win needs G2).

### G2 — direct-parts marshal + GeoArrow-carrying intermediates — PARTIAL (marshal half DONE 2026-12-04)

**Shipped (bridge side):** `column_to_geoarrow` no longer decodes rows
through `Geo::*::toCoords()` temp vectors. `geoarrow_row` walks the
flatbuffer views directly — leaf rows (`GeoNestedArray<Point2D>`:
LineString/MultiPoint elements, polygon rings) go through `getRawBuffer`
→ bulk `insert` of the raw f64 span for uncompressed columns or a
`Geo::decompress_*_coord` loop for GEOINT; nested levels iterate
`size()`/`getItem(i)` (child counts read straight from flatbuffer sizes —
no decode). `geometry_is_empty` likewise uses `size()` instead of
`toCoords()`; only the MultiPolygon EMPTY-sentinel check decodes, and only
the single candidate ring after `npolys/nrings` shape rejection. Every
intermediate `std::vector` between physical parts and the Arrow buffers
is gone — marshal is now flatbuffer-span → Arrow-buffer.

**Verified on GPU** (`install-cugeo-g2b`, 2026-12-04): poly×poly
intersects T/F/T/T exact, GEOINT-compressed points + all six families
through the decompress path, all seven predicates exact vs oracle,
mpoly×poly F/T/NULL exact.

**SDK discovery:** region-pairs evaluation rejects MultiLineString
entirely — WKB path gets status 5 ("MultiPoint/MultiLineString geometry
is not executable by this operation"); GeoArrow path reports the same
rejection as status 1 during structural scan. `GeoMultiLineString`
removed from all seven region-pairs TF signatures (16 valid TL×TR
combos each now) — cursors bind-reject cleanly like MultiPoint.
Distance/dwithin signatures keep it (measure path support unverified).

**G2-A bulk marshal (DONE, verified 2026-12-05):** `column_to_geoarrow`
now runs a counting pass over the flatbuffer (header-only `size()`/
`getRawBuffer` reads — no coord copies, no decompression) then reserves
every output buffer once (`coords`, all `level_offsets`) before the fill
pass — the per-row span appends no longer drive `std::vector` doubling on
multi-thousand-row columns. Verified `install-cugeo-g2a` on maraathi
:17574: intersects/contains/touches exact across pt/ls/poly/mpoly
families incl. NULLs, 16384-row self-intersect marshaled clean, point
distance exact. Polygon distance/dwithin remained GPU-capacity-blocked at
verify time (environmental — tenants: production 6274+7574, splat-fdw,
v10, kit python; not a marshal regression — distance consumes the same
marshal output the predicates verified).

**Executor survey (2026-12-05):** a geo intermediate is one flatbuffer
blob per column — `ColumnarResults` allocates + `FlatBufferManager`
serializes header + per-row items; `QueryMemoryDescriptor` slots flagged
`checkSlotUsesFlatBufferFormat`; `ColumnFetcher::getOneColumnFragment`
hands TF cursors the single buffer ptr; TF-side `Column<GeoX>` decodes
items per row. A literal GeoArrow "view" over that blob is structurally
impossible (per-row items = strided value spans, never contiguous), so
the remaining G2b options are: (B) marshal at the `ColumnFetcher`/cursor
seam into an Arrow-packed single-buffer blob + a `GeoArrowColumn` TF-side
view — marshal hoisted and shareable across chained TFs; or (C) a packed
Arrow-layout column representation through `ColumnarResults` + producers
(`fromCoords` outputs, fragmenter) — the true zero-copy T3 state.

**Option B shipped + GPU-verified (2026-12-05):** the seam marshals flatbuffer→GeoArrow
once per cursor column for `tf_cugeo_*` consumers and hands the TF a
single packed blob (`"CUGEOA01"` magic + header + coords/offsets/
validity/empties sections — layout documented in `CuGeoPackedColumn.h`
comment block; blob lives in `RowSetMemoryOwner`). TF-side
`column_to_geoarrow` detects the magic and **adopts the buffers zero-copy**
— `GeoArrowColumn` gained borrowed-view fields (`*_b` pointers) with
`*_data()`/`*_size()` accessors every consumer routes through.
`cursor_geo_is_null` is the packed-aware `isNull` shim (SQL NULL ⟺
validity=0 AND empties=0). Marshal dedup across repeated binds of one
column via a per-execution `col_buf → blob` map (covers self-pairs);
cross-TF sharing needs the fetcher-cache lifetime — deferred. Gates:
default-on, `CUGEO_PACKED_COLUMNS=0` force-off, auto-skipped under
`CUGEO_INPUT_FORMAT=wkb`. Verified on :17574 `install-cugeo-g2b`:
`CUGEO_PACKED_VERIFY=1` byte-exact pack/adopt round-trip on live
queries + full green matrix — distance p×p (GEOINT decompress), dwithin
incl. NULL rows (the `cursor_geo_is_null` shim), intersects across
poly×poly / l×mpoly / mpoly×poly exact vs oracle, `st_intersection`
geometry-out over packed inputs, and `cugeo_big` 16384-row self-join.
Debugging note: `CuGeoRuntime` is a process-static singleton — an SDK
init failure (GPU-full at first TF call) latches `ready()=false` and
every later call reports stale "CUDA status 2"; needs a process
restart, not a retry.

**Option C1 shipped + GPU-verified (2026-12-05):** packed `CUGEOA01` as an
opt-in TF *output* format (`CUGEO_PACKED_OUTPUT=1`). Wire contract v2 adds
`allocated_size` (80-byte header) so the post-launch column stride in
`launchCpuCode` can skip a packed column without `FlatBufferManager`
(`geoarrow_packed_alloc_size`). `GeoArrowColumn` + the pack/adopt codec +
env gates moved to the light `CuGeoPackedColumn.h` (no `heavydbTypes.h`
dep — that header defines a second global `TableFunctionManager` that
collides with the QueryEngine one) so `ResultSetIteration.cpp` can decode
packed without it. Overlay TFs (`cugeo_overlay_tf`) assemble a
`GeoArrowColumn` straight from the SDK result `polygons` (span appenders
`geoarrow_append_ring`/`geoarrow_row` in `CuGeoArrowColumn.h` — packed
rings are XY-closed, flatbuffer items open, so the decoder un-closes) and
`geoarrow_pack` into `geom.flatbuffer_` — no `fromCoords` round-trip.
Reader coverage: (a) chained cuGeo TF input — the exec-context seam sees
`geoarrow_is_packed(col_buf)` and passes the blob through un-marshaled
(zero marshal in both directions on the emit→consume chain); (b) display /
`ColumnarResults` materialization — `PackedGeoArrowToTargetValue` in
`ResultSetIteration.cpp` decodes packed rows into
GeoTargetValue/GeoTargetValuePtr shapes, dispatched at all 5 lazy-fetch
sites via `isFlatBuffer(ptr) || geoarrow_is_packed(ptr)`; (c)
`column_to_wkb` throws a clear error on packed input. Verified on
:17574 `install-cugeo-g2c1` (`CUGEO_PACKED_OUTPUT=1` +
`CUGEO_PACKED_VERIFY=1`): `SELECT geom` returns real multipolygons + NULL
through the packed decode; self-pair chains
`st_intersects(intersection(mpoly,mpoly))` = 2 and
`st_intersects(union(mpoly,mpoly))` = 2 — packed emit → packed consume
with zero marshals; `cugeo_big` 16384-row chain all-true at scale.
Known limits of the opt-in gate: scalar codegen reads (`ST_AsText(col)`)
return NULL on packed temps (flatbuffer-only path — un-closed-item
reader), and MULTIPOLYGON-in-temp-table is a pre-existing plan-level
restriction so JOIN-form chains are rejected at plan time, not in
iteration. Debugging notes: a mid-sync `ResultSetIteration.cpp`
(overwritten during the parallel session's detached-HEAD work on the same
smoke worktree) produced a stale binary whose lazy-fetch had no packed
dispatch — symptom was `CHECK(!is_end)` in `lazy_fetch_chunk`; rule of
thumb for this shared worktree: the parallel session commits on detached
HEAD at `b36e86955`-lineage, so **every file sync must be diffed against
smoke `git diff HEAD` for dropped committed hunks**, not just applied
wholesale (clobbered `fetchLazyColumnValue`/`getKeyInfo` tail and the
`tf_geo_*`/`tf_h3_*` whitelist registrations were restored this way).

- the cuGeo bridge **without any marshal** (buffers already columnar —
  the T3 state for temp columns),
- native predicates/joins (the parts are the same data),
- Arrow-flavored result export.

This is a representation choice for the flatbuffer path: flatbuffer blobs
(what we have) vs a GeoArrow-buffer column family. The flatbuffer path is
already shipped and works — the GeoArrow layout would be an additional
*view* materialized when a temp geo column feeds a columnar consumer
(bridge TF, Arrow export), not a replacement. Lazy materialization keeps
the pure-SQL cost at zero.

Effort: medium — one more materialization seam in the temp-column
machinery + the view builder. Unlocks real T3 on the hottest future path
(computed geo → cuGeo).

### G3 — geometry-returning bridge TFs via `EXPORT_GEOARROW` — DONE (2026-12-05)

Shipped `tf_cugeo_st_intersection / difference / union / symdifference`
(polygon × polygon → `Column<GeoMultiPolygon>` out + `dropped_parts` flag).

Chain: `decode_input` → `derive_operand` → `geometry_overlay_device`
(REGION storage; `contacts[i]` flags rows whose result also has lines or
points — the polygonal part is emitted, flag exposes the truncation) →
`export_arrow_device` (blocking, GEOARROW encoding, `geometry_type=6`
forces MultiPolygon layout with Polygon rows as one part, int32 offsets,
separated x/y children) → DtoH the Arrow tree (root list → poly list →
ring list → struct{x,y}) → unclose rings → `geom[i].fromCoords(nested)`.

Verified on GPU (`install-cugeo-g3c`): all four ops exact vs hand-computed
results incl. interior rings (difference producing a hole) and MultiPolygon
inputs; WKB A/B byte-identical. TF contract additions:
`set_output_item_values_total_number(1, total_leaf_points)` must precede
`set_output_row_size` for varlen geo outputs.

Documented divergences: (1) EMPTY results write real `MULTIPOLYGON EMPTY`
— native `ST_Intersection` emits the `1.2345e-7` sentinel multipolygon
instead; (2) lower-dimension results (e.g. corner-touch intersection →
POINT) emit the polygonal part + `dropped_parts=1` — `Column<GeoX>`
can't carry mixed families; (3) SDK shells are clockwise vs heavydb's
counterclockwise ring order — same geometry, different vertex order.
`ASSURANCE_VALID` can't be minted on output identity (bound to the
version that issued it) — use `ASSURANCE_MISSING`.

Effort was medium; the blocking export syncs internally, stream-ordered
export (WKB only, per SDK) isn't usable for GeoArrow anyway.

### G4 — GeoParquet/zarr import straight to GeoArrow

GeoParquet geo columns are WKB or native-GeoArrow parquet. Today the
import decodes per row through GDAL then re-encodes through the
fragmenter's string-view encoders. If a staging column (G2's shape) could
accept the parquet page's Arrow buffers (parquet geo IS arrow data),
import becomes buffer copies + offset/sizes conversion instead of a row
loop — matters at the multi-million-row raster/parcel scale this repo's
importer actually faces.

Effort: medium-large — importer plumbing + the G2 column contract.

### G5 — the actual base upgrade: physical storage as GeoArrow

The question's literal reading. Store geo physical columns as GeoArrow
buffers (interleaved or separated coords + list offsets + validity;
bounds as a derivable sidecar or `geoarrow.box` column).

Costs, honestly:

- every runtime geosql op reads **parts** today — full sweep of
  GeoIR/runtime decode sites;
- GEOINT compression is a real storage win — GeoArrow is plain float64;
  either drop it (storage grows) or keep GEOINT as a codec layer that
  decompresses into GeoArrow buffers at read time (still compatible with
  the bridge since the bridge re-marshals anyway);
- chunk metadata, fragmenter encoders, ALTER COLUMN paths, the parts
  adjacency convention `column_id + 1 + i` — the deepest seam in the
  codebase.

Payoff only compounds when G2+G4 exist and columnar consumers multiply —
as a standalone move it is high-cost/low-value. Frame it as *conditional*:
revisit after G2/G4, or when a second columnar consumer (renderer?
analytics export?) needs it.

### G6 — Arrow result-set export of geo — IMPLEMENTED

`ArrowResultSetConverter` previously exported geometry columns as
`arrow::binary()` carrying ISO WKB with field metadata
`ARROW:extension:name=geoarrow.wkb` — already a valid (serialized)
GeoArrow encoding. `HEAVYDB_ARROW_GEO=native` now upgrades each geo
column to the GeoArrow **nested layout** with per-family extension names:

| SQL type | Arrow type | extension name |
|---|---|---|
| POINT | `struct<x:f64,y:f64>` | `geoarrow.point` |
| MULTIPOINT, LINESTRING | `list<xy>` | `geoarrow.multipoint` / `geoarrow.linestring` |
| MULTILINESTRING, POLYGON | `list<list<xy>>` | `geoarrow.multilinestring` / `geoarrow.polygon` |
| MULTIPOLYGON | `list<list<list<xy>>>` | `geoarrow.multipolygon` |

Mechanism (`QueryEngine/ArrowResultSetConverter.cpp`):

- `geoarrow_nested_type`/`geoarrow_extension_name` map the SQL geo family
  to the canonical separated-coordinate child tree (children named
  `x`/`y` non-nullable; level names `vertices`/`rings`/`polygons`).
- `ColumnBuilder.geo_native` set in `initializeColumnBuilder`;
  `arrow::MakeBuilder` builds the composite builder from the field type.
- `fetch` stages `std::vector<GeoTargetValue>` (added to the `ValueArray`
  variant) instead of WKB strings — required because segments fetch on
  parallel worker threads; direct builder writes would race. Device-side
  `GeoTargetValuePtr` rows convert through the existing
  `GeoPtrToTargetValue` visitor (decompression included).
- `append()` walks the staged values in segment order via
  `GeoArrowAppender`: per-vertex `StructBuilder.Append + x/y` appends;
  sizes vectors drive list opens (offset conversion is implicit — Arrow
  builders emit offsets). NULL rows → `AppendNull` at the root builder;
  empty parts → empty lists.

Semantics preserved from the WKB path: NULL → Arrow null; EMPTY → empty
list(s); the `1.2345e-7` computed-empty sentinel passes through as
literal coords (same as WKB). Env default stays `geoarrow.wkb` — native
is opt-in per process.

## Milestones

| # | Deliverable | Gate |
|---|---|---|
| G0 | bridge input = GeoArrow marshal + blocking import | full intersects/distance differential matrix green vs WKB path |
| G1 | stream-ordered zero-borrow import | same matrix + buffer-lifetime stress |
| G2a | direct-parts marshal (flatbuffer → Arrow buffers, no temp vectors) | DONE — verified on GPU |
| G2b | GeoArrow view for temp intermediates | computed geo → `tf_cugeo_st_intersects` with no marshal |
| G3 | geometry-returning TFs via EXPORT_GEOARROW | DONE — intersection/difference/union/symdifference verified on GPU |
| G3 | geometry-returning TF via EXPORT_GEOARROW | a real geometry output consumed back as SQL geo |
| G4 | GeoParquet import → GeoArrow staging | import perf on a real multi-row file vs GDAL loop |
| G5 | (conditional) physical GeoArrow storage | revisit only after G2+G4 |
| G6 | Arrow result export emits GeoArrow fields | **VERIFIED** — `HEAVYDB_ARROW_GEO=native`; all 6 families emit canonical GeoArrow nested layout + per-family extension names; GEOINT decompression, NULL, and values confirmed through `sql_execute_df` → pyarrow (maraathi :17574) |

## Boundaries & risks

- **GEOINT compression** is incompatible with raw GeoArrow float64 —
  storage grows unless a codec layer is kept; this is the main reason G5
  is conditional, not default.
- **Bounds part** has no GeoArrow equivalent — keep as a sidecar column
  or recompute; don't let format purity delete a working fast path.
- **sizes → offsets** prefix-sum is the universal conversion cost when
  the source isn't already offset-based — cheap but never literally free;
  only T3 sources skip it.
- **SDK limits**: MultiPoint unsupported in index ops (region pairs);
  nested dictionaries/list-views/binary-views rejected; top-level nulls
  only. The marshal must emit canonical layouts — no exotic Arrow shapes.
- **CRS**: SDK does not interpret crs metadata — SRID stays a
  caller-binding concern (we bind 4326 today; keep the contract).
- **CPU-only builds** still need the WKB/host path (or the GeoArrow host
  marshal is fine too — it produces plain host buffers; the *device*
  import is the only CUDA-bound step).

