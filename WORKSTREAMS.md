# Workstream consolidation — three lines (2026-12-03)

Everything in flight consolidates into three lines. A line is a domain of
ownership, realized as branches across three repos — not one branch in one
repo. The test for placement is the line's rule, not where the code happens
to sit today.

## The lines

### contributions — upstreamable engine work
Rule: anything a heavydb maintainer would accept as a standalone PR.
- ALL bug fixes, regardless of which feature surface they touch
- Core geographic feature enhancements: geo literals/nesting, constructor
  type fidelity, NULL propagation, flatbuffer operands, bbox fragment
  pruning, row prefilter, exact predicates
- DGGS (H3/S2) engine support: bounds fusion, constructor fusion, nesting
- Raster rendering: raster mesh, RenderQueryUtils, vega pipeline
  (assigned here per decision 2026-12-03 — it is heavy engine work)
- Test/correctness infrastructure: boundary oracle, divergence catalog,
  the harness suites (d15, bbox pruning, null conformance)
- Branch pattern: `pr/<name>` off upstream master, continuously rebased —
  the seven existing pr/* branches are the template

### sand — the data platform
Rule: how data gets in, gets catalogued, and gets served — plus everything
operational.
- The new catalog: heavydb `feat/geo-catalog-rpc`, webserver
  `feat/stac-catalog` (federation, harvest, CDSE, GEM-15)
- FSI data type support: zarr v2/v3, COG/RASTER_FILE FDW, GeoParquet,
  LAZ/COPC lidar, EOPF, LERC — INCLUDING the parallel session's uncommitted
  parquet/import refactor (LazyParquetChunkLoader, GDAL, CopyParams), which
  is FSI-domain and assigned here
- Splats: sidecar heavydb, splat table formats, glendale splat mirrors,
  lidar→splat pipeline
- S3 I/O: FileReaderS3, s3-io-perf
- Baltimore: DTM dashboards, dggs pyramid, Baltimore digital-twin work —
  a PROJECT within sand (assigned 2026-12-03)
- Cross-cutting infrastructure (assigned 2026-12-03): smoke-host fleet,
  maraathi operations, restart/verify tooling, build discipline,
  AGENTS.md doctrine, deploy scripts

### firescore — the application layer
Rule: what end users see and run.
- Vegetation-classification dashboards and workflows
- Immerse/Immerse-Go customization (webserver repo)
- firescore-api: dashboard gitops, cruft cleanup tooling
- Fuels and fire-behavior workflow layer

## The merge contract (the load-bearing rule)

contributions is the base. sand and firescore merge FROM contributions
continuously; nothing merges back except upstream-shaped fixes.
production-lineage tracks sand+firescore integration, never contributions
directly — contributions rebases onto upstream master and can force-push.
Without cadence and ownership the lines re-diverge within weeks, which is
how geo-literal-nesting became a monolith.

## Per-branch disposition (heavydb fork)

| branch | line | action |
| --- | --- | --- |
| pr/geodesic-srid-default, pr/h3-invalid-cell-guards, pr/parallel-varlen-columnarization, pr/raster-center-anchor, pr/transient-dict-group-keys, pr/union-filter-pruning, pr/unnest-target-guard | contributions | already correct — keep pattern |
| fix/geoparquet-detect-crash, fix/parquet-fdw-s3-region-resolution | contributions | bugfix rule dominates FSI surface |
| dggs-bounds-layer2 | contributions | fold into pr-shaped branches |
| geo-literal-nesting | SPLIT | one-time triage: engine correctness/features → contributions; anything catalog/FSI → sand |
| feat/geo-catalog-rpc | sand | catalog line |
| s3-io-perf | sand | data-platform I/O |
| rastermap-flat-subset | contributions | raster rendering decision |
| production-lineage | production | integration tracking, see contract |
| master | — | upstream mirror only |
| parallel-session parquet/import WIP | sand | FSI-domain, assigned |

## Repo mapping

- heavydb fork (mapd-core): contributions engine work + sand engine work (catalog RPC, FSI)
- webserver: sand = catalog/federation/ingest; firescore = immerse customization, dashboards, firescore-api
- sandtech/Utilities.Geospatial.App: split by module (below)
- hosts: maraathi = production (sand+firescore integration); smoke host = sand infrastructure

## Utilities.Geospatial.App module split (decision 2026-12-03)

Utility/cross-cutting stays with sand; fire-related goes to firescore.

| module | line | note |
| --- | --- | --- |
| fuels | firescore | shrub fuel & fire behavior |
| agent (copilot, model_router, a2a) | sand | app-neutral AI infrastructure |
| assets (311 field ops, captures, findings) | sand | utility field operations |
| catalog, cog, stac | sand | catalog serving layer |
| core | sand | shared app plumbing |
| hydrology, wastewater | sand | utility domain |
| sensing | sand | utility sensing |
| planning | sand | utility planning — revisit if fire-planning emerges |
| rf_render | sand | serving infrastructure (engine raster rendering itself is contributions) |

If fire-specific modules grow beyond fuels/, they live in firescore and the
split deepens — the boundary is module-granular, never file-internal.

## One-time operations required

1. Triage geo-literal-nesting's commit inventory into contributions vs sand;
   it is a monolith of all three domains today. Until this happens the
   consolidation is aspiration, not fact.
2. The parallel session's uncommitted parquet/import WIP needs to land in a
   sand-domain branch, not wherever it currently floats.
3. Dashboard inventory: vegetation → firescore; Baltimore/dggs → sand
   project; splat viewers → sand; bisect/test dashboards → disposable or
   sand devtools, decide once.
4. Point every repo's AGENTS.md at this document.
