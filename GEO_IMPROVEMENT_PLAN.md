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
- 1.1 DONE: codegenIsNull chunk-iterator type-confusion SEGV fixed
  (layer2 dbd0c55d4c, d15 suite 8/8). Constructor call sites already
  exception-contained; degenerate physical geometries scan clean.
- 1.2 OPEN (design decision): row-status error semantics. Measured facts:
  GEOS_OR_H3 is query-fatal not row-level; null constructor inputs
  materialize as garbage empty-ish geometry instead of propagating.
  Implementing cuGeo-style per-row status is a design change requiring a
  decision on consistency with heavydb arithmetic error semantics.
- 1.3 RESIDUAL (low): toWkb-path ring-closure audit. tf_geo_union normalizes;
  ingest auto-closes.

## Phase 2 — filter-then-refine performance [KICKED OFF 2026-12-02]
- 2.1 per-fragment bbox metadata pruning: compute geo min/max bbox per
  fragment at ingestion for physical geo columns; optimizer prunes fragments
  for bbox-shaped predicates. Conservative — exact correctness preserved.
  Differential test mandatory: pruning forced off vs on, identical results.
- 2.2 fast-path differential harness institutionalized (DGGS layer-2 pattern
  generalized; shortcut admission by proof over facts, never tolerance).
- 2.3 viewport/predicate decomposition in translator (bbox prefilter conjunct
  + exact refinement as cascade; verify conjunct evaluation order in JIT).

## Phase 3 — composition repair
- 3.1 flatbuffer geo operands (extern "C" FlatBufferManager decoders).
- 3.2 NULL/EMPTY conformance matrix — INCLUDES the null-input-garbage
  divergence found in Phase 1 (null polygon -> buffer yields ~7.6e-15-area
  geometry instead of NULL) and hole-contradiction/contains-incoherence
  semantics decisions from the Phase 0 catalog.

## Phase 4 — exactness and indexing (strategic; scope depends on 0-2)
- 4.1 exact predicate escalation for boundary-uncertain rows.
- 4.2 spatial indexing beyond fragment pruning (evaluate need after 2.1).
- 4.3 GPU offload evaluation at the filter/refine seam.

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
