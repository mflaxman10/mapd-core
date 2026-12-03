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
