# Geo Review Phases 3-4 — Architectural Analysis & Prioritization

Status: draft v1, 2026-11-30. Builds on phase0-1 census and phase2 ledger
(including the probe-verified revisions). Each phase-3 item is a decision
document: question, evidence, options, cost, recommendation.

## Phase 3 — Architectural decision documents

### A1. The variable-length intermediate wall — fundamental or incidental?

**Question**: geo values can't flow through fused kernels because arrays
can't be intermediates. Fundamental or incidental?

**Evidence accumulated this cycle**:
- The decomposition behavior discovered in Layer 2: heavydb splits complex
  projections into stacked project nodes, and cross-node references are
  OPAQUE ColumnVars resolved against materialized source output. The
  execution model already has materialization points — project boundaries
  ARE materialization points. What geo lacks is a representation that can
  ride across them.
- Geo encoding parts (TINYINT[] coords + size arrays + bounds) are
  physically stored as separate columns and reassembled at scan time.
  The reassembly is scan-coupled: nothing else in the system knows how to
  produce that layout.
- The DGGS saga's entire shape (ctor outside union, ctor outside groupby,
  double-nesting idiom) is workaround mass for this single fact.

**Assessment**: incidental, not fundamental — but expensive. The system
already materializes intermediate results between RA nodes; the gap is
that geo values have no intermediate-container representation. Two honest
options:

1. **Materialization-points model** ("user-controlled temporaryization"):
   define an intermediate geo layout (row-per-row WKB blobs or the physical
   encoding-parts layout), teach project nodes to emit it, teach consumers
   to decode it. Cost: large — touches codegen, memory management, the
   type system. Benefit: the general fix; D1/D2/D3 all collapse.
2. **Constructor-family fusion registry** (the Layer-2 pattern, generalized):
   for each constructor family that matters (DGGS today, possibly
   ST_Buffer/ST_Intersection tomorrow), register fused consumer rewrites
   that skip materialization entirely. Cost per family: small (the Layer-2
   cycle proves it: ~1 day including validation infrastructure). Benefit:
   covers the actual workloads with a fraction of the machinery; but it's
   a whitelist, not a solution — novel compositions still hit the wall.

**Recommendation**: option 2 now, option 1 as a deliberate future decision.
The deciding fact: every actual production workload is constructor-family-
shaped (DGGS cells, raster grids). Nobody is doing ad-hoc geometric
composition at scale in this system — and if they were, the CPU GEOS
runtime path handles correctness (probe-verified in D12) just not speed.
The fusion registry is not a hack — it's the correct cost-shaped response
to a workload that is structurally constructor-centric. Revisit option 1
when a workload appears that fusion can't cover.

### A2. Constructor-fusion generality — is Layer 2 the right pattern?

**Evidence**: the Layer-2 implementation cycle (v1 failed silently because
decomposition hid the operand; v2 adds look-through). Lessons:
- The fusion point must understand decomposition — any generalized registry
  must centralize the look-through logic, not replicate it per family.
- The natural generalization: a static registry mapping
  (constructor-name, consumer-name) → fused-UDF-name, plus the type
  constraints. The H3/S2/A5 families already share structure
  (`<SYS>_CellToBoundary_POLYGON` × `ST_X{Min,Max}/Y{Min,Max}` →
  `<SYS>_Cell<Bounds-fn>`) — the implemented rewrite IS the registry,
  just hardcoded.
- Other constructor families that would benefit: ST_Buffer/Intersection/
  Union outputs feeding ST_Area/ST_Length — but probe-verified those
  already execute through GEOS runtime, so the value is performance-only.

**Recommendation**: keep the current hardcoded rewrite until a second
family proves the need; premature registry abstraction costs more than
it saves. Document the look-through requirement in the code (done in v2).

### A3. DGGS-as-spatial-index — honest assessment

**Question**: does heavydb need real spatial indexing, or is DGGS + bounds
fusion sufficient for actual workloads?

**Evidence**:
- The DGGS bounds pipeline now provides: viewport filtering at aggregate
  cardinalities in milliseconds (production-validated "310 of 69,987").
- What DGGS-as-index CAN'T do: point-in-polygon or intersection joins
  against arbitrary geometries — DGGS cell filtering is a proxy that
  over-selects at boundaries (the H3/A5 non-nesting measurement: up to
  26.6% bulge). Exact spatial predicates still need the geometry.
- Calcite not pushing res-filters into union branches (D5) means the
  dyn-view architecture scales linearly-wastefully with resolution count
  — a planner problem masquerading as an index problem.
- Real spatial indexing (rtree/gist-style) in heavydb: doesn't exist,
  would be a massive project (index-aware planning, GPU-resident index
  structures, join integration). Nothing in the current workload requires
  it: the workloads are viewport-clipped choropleths and aggregation
  queries, not spatial joins.

**Recommendation**: DGGS-as-index is sufficient for the viewport-filtering
workload class — WHICH IS the production workload. The honest gap is
spatial JOIN acceleration, and no current workload needs it. Invest in
D5 (filter pushdown) instead — it multiplies the value of the existing
DGGS architecture at a fraction of the cost. Revisit real indexing only
if spatial-join workloads appear.

### A4. Rendering coupling — how much geo is shaped by render needs?

**Evidence**: server-side vega rendering reads physical geo columns
directly through its own path (QueryRenderer), partially bypassing the
SQL execution machinery. The mesh2d render path consumes encoding parts
directly. Consequence: geo functionality shaped by what the renderer
needs — the packed-RGBA truecolor path, the poly-mark vertex arrays,
the hit-test popup columns all exist because rendering needed them,
not because SQL semantics did.

**Assessment**: this coupling is a FACT of the architecture, not a defect
— but it explains the two-tier census finding. Functions exist where the
renderer or the SQL layer needed them, not where OGC completeness wants
them. Any completeness investment should be workload-driven, not
standard-driven.

### A5. Storage representation vs the lakehouse world (2026-12-03)

**Question**: how far is heavydb's storage architecture from GeoParquet /
lakehouse interoperability, and what's worth doing about it?

**Evidence** (from the gpu_tile_chain marshaling investigation):
- The storage model is columnar and maps *conceptually* onto lakehouse
  terms: fragment ≈ row-group, chunk ≈ column-chunk, ChunkMetadata ≈
  statistics. The substrate is not alien — it's proprietary but
  isomorphic.
- But the varlen representation is **flatbuffer-shaped, not
  Arrow-shaped**. The profiling that motivated this review found ~85% of
  a 268M-cell TF query spent in per-element boost::variant conversion —
  that cost IS the representation gap, measured.
- Interchange is already partially Arrow-native: `load_table_binary_columnar`
  is Arrow IPC ingestion; `ArrowResultSetConverter` exports to Arrow;
  Parquet/GDAL import exists (`Importer.cpp`, `QueryExporterGDAL.cpp`).
- Reads are already zero-copy for real tables: `ColumnFetcher` returns
  chunk buffer pointers directly. The expensive part is only the
  flatbuffer↔Arrow semantic crossing at TF/cursor boundaries.
- Metadata lives in the catalog, not in file footers/manifests — no
  snapshot or statistics-file model exists.

**Assessment**: one representation mismatch away from first-class
interoperability, not a different model. Ranked by leverage/difficulty:

1. **GeoParquet import/export done properly** — geo file metadata,
   `covering.bbox` columns, WKB vs native encoding choice. Weeks, low
   risk. Cheapest path to lakehouse citizenship; pure interchange work,
   no storage surgery.
2. **Fragment-level spatial statistics** — extend ChunkMetadata with a
   spatial covering bbox per fragment = GeoParquet `covering` semantics
   inside the engine. The row-level geo bbox prefilter cascade work
   (geo-literal tree, 2026-12-03) is exactly this; pays off internally
   before any external consumer sees it.
3. **Arrow-native varlen columns** — migrate internal varlen storage
   from flatbuffer serialization to Arrow offsets+values layout. Months,
   deep: touches chunk encoding, import, every varlen read path. But it
   *deletes* the marshaling floor entirely rather than optimizing it, and
   opens Arrow C Data Interface as free UDF/TF interchange (DuckDB/
   Polars/Python zero-copy). This is the strategic fix this session's
   profile argues for; the parallel-conversion relaxation shipped first
   is the measured intermediate step.
4. **External read-only tables over object storage** — map parquet
   row-groups to fragments behind a fetch-on-demand BufferMgr cache.
   Architecturally tractable (the fragment model absorbs it); the hard
   parts are catalog semantics and cache consistency, not I/O. Do only
   if external-table demand appears.
5. **Iceberg/Delta write path — deprioritized.** Snapshot/manifest/commit
   semantics conflict with catalog+epoch. The right end-state is "fast
   proprietary store + first-class open-format read/write" (Trino/DuckDB
   positioning), not becoming an Iceberg engine — the memory-mapped slab
   design is the store's reason to exist.

**Recommendation**: sequence 1→2 now (interchange + internal stats), 3
when the marshaling measurements make the case quantitative (in progress:
parallel-conversion gate + tiles2 relaxation are the cheap steps, the
Arrow-native column is the step that removes the conversion rather than
parallelizing it), 4 on demand, 5 never.

## Phase 4 — Prioritization

Scoring: user-impact x workaround-cost x architectural-centrality / fix-cost.
Applied to the defect ledger:

| Rank | Item | Rationale |
|------|------|-----------|
| 1 | **Layer 2 completion** (in flight) | highest centrality (D1 bypass),
    nearly done, validates the fusion pattern everything else references |
| 2 | **D6 geodesic SRID-keying fix** | probe-verified silent wrong answers
    with a UNIT FLIP (degrees vs meters) depending on whether the default
    SRID is restated — worst kind of defect; fix cost moderate (type-keyed
    geodesic dispatch); workaround mass zero because nobody knows they're
    affected — which is exactly why it ranks high |
| 3 | **D5 calcite filter pushdown into union branches** | the hard ceiling
    on dyn-view scale; planner-rule-level fix; multiplies value of the
    entire DGGS investment; quantifiable (5-8x wasted work per query) |
| 4 | **D10 registration-noise probe** | cheapest item in the ledger,
    one afternoon, converts unknown unknowns into known state |
| 5 | **D3 graceful planner failure** | crash-to-error conversion;
    protects SQL users from the double-nesting trap; harness-first |
| 6 | **D7 antimeridian unwrap** | small fix, latent wrongness; add the
    xfail harness first (cheap), fix when pacific data matters |
| 7 | **Layer 3 GPU bitcode validation** | future-proofing only — the
    machinery is DEVICE-ready but no workload executes bounds in-kernel;
    defer until in-kernel fusion workloads exist |
| 8 | **D4/D9/D11** | document-and-harness tier: pin behavior with cheap
    repro harnesses, fix when harnesses go red in practice |

**Explicitly deprioritized**: OGC completeness for its own sake (ST_Relate
is the only confirmed absence and nothing needs it); real spatial indexing
(no workload); the variable-length intermediate general fix (A1 option 1 —
revisit trigger documented).

## Sequencing note

Items 1-3 form the critical path and are mutually reinforcing: Layer 2
makes hand-written SQL just work; D6 fixes silent wrongness in the same
query surface; D5 makes the whole thing fast at scale. Everything else is
opportunistic.
