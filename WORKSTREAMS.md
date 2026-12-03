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

## Appendix: geo-literal-nesting triage (2026-12-03, ~78 fork commits since 2026-11-15)

The branch is overwhelmingly contributions-domain. Sand content is a small
minority; firescore content is absent (firescore lives in other repos).
Commits are grouped by theme rather than listed individually; hashes are the
first commit of each theme where useful.

### to contributions — the large majority

- DGGS engine: GPU-resident S2/H3/A5 constructors (291af140fc), bitcode
  runtime (80fcb4f09f), constructor routing (c7f32820e5), bounds UDFs
  (45f4f3ec1b, 8fc6f9dc68, cc448b9a77), constructor fusion v1-v3
  (9fbf6b32f3..95d9540c4c), D6 geodesic fix (dea63a84b3), D7 antimeridian
  (62d755fc77), H3 invalid-cell guards (97db591501), A5 boundary namespace
  (20dd26d12b)
- Geo literals/nesting (D14): probe harness (225e5b0075), return-type
  declarations (ff3aa81cd5), extension-arg lowering (947f93f02b), noop
  transform normalization (50d26ba875), structured packing (5da246cf9d),
  GeoConstant folding (fc396912b6, e4d6436140), projection routing
  (719f40f620)
- OGC conformance: batch 2 scalar ops (2fcb1d9c0f), batch 3 affine
  (45876cb03d), batch 4 ST_Relate + MP/MLS predicates (ad27233718), batch 5
  constructor type fidelity (fa8c8018e0), MP gate revert (27e5f411fa)
- Table functions: tf_geo_union (0ef71ddce2) + lazy GEOS resolve + ring
  closure + exception containment (7385ef6ddf, ef909efc96), tf_geo_collect,
  tf_geo_dump/geometryn, tf_geo_makeline, ST_MakePoint/Envelope/GeomFromWKB/
  GeoJSON constructors
- Phase work: 1.4 UPDATE/DELETE fix (26dcc0a4d1), 2.1 bbox fragment pruning
  (a747fd0463), 2.3 row prefilter (fb35a7c1fb, d4c62ffa2e), 3.1 flatbuffer
  operands (52dd33b00f, 1550594ef3), 3.2 NULL propagation + conformance
  (c3a70c48f6..7e71d16e02), 3.2 boundary semantics DE-9IM + all-ring
  perimeter (df3f44f638), 4.1 exact predicates (3c4fe75395, aeb5f7b6a2)
- Bug fixes: IS NULL SEGV (dbd0c55d4c), OFFSET+LIMIT row loss (7e0464043d),
  ORDER BY scrambling x2 (8c2f9a3b0f, 95d6acbabe, c9951c4e8c), CTAS row
  order (16d4c475c2), D9 vega CHECK aborts (9b3ec3a513)
- All test harnesses: D2/D3/D7/D15, tf probes, null conformance matrix,
  geo literal nesting probes, fusion validation

### to sand — the minority

| commit | what | note |
| --- | --- | --- |
| 30269fbfe0 | GeoParquet/S3 raster I/O, bbox prefilter, RF propagation | MIXED — dominantly ForeignStorage/FSI files; prefilter here is import-level not executor-level. Keep whole in sand; file overlap makes surgery negative-value. RF propagation is sensing-domain engine support — judgment call, revisit if upstream expresses interest |
| f3485ad6dd | GDAL 3.13.3 bump + pinning | deps infra serving FSI import — judgment call: a GDAL bump is also a legitimate upstream contribution; keep in sand unless upstreaming is actually pursued |
| 512ee9f2e5 | libjpeg static deps | same as above |
| 524e358d68, 92514b7a48 | Maven/ccache build persistence | cross-cutting build infra -> sand per infra decision |
| 1012b6d52d | GEOS predicates + ST_AsGeoJSON + geo catalog API | MIXED — dominantly QueryEngine/predicate content: assign to contributions, but note the catalog-API slice is sand content riding along; when the catalog RPC lands properly this commit's API surface may need rehoming |

### hygiene flags found during triage

- 30269fbfe0 committed `GeospatialEncoder.h.orig` (448 lines of merge
  debris) — delete regardless of line assignment
- upstream commits interleave the fork work (the branch tracks master) —
  any split must rebase-filter on author/subject, not assume contiguous ranges

### execution recommendation

Do not split history commit-by-commit — the branch is 95% contributions
content and the sand minority is entangled at file level in shared commits.
Cheaper honest path: make geo-literal-nesting itself the seed of the
contributions line (renamed appropriately), cherry-pick the ~5 sand commits
into a sand branch, and delete the .orig debris. The one genuine rehoming
question is the geo catalog API surface in 1012b6d52d.

## Execution record (2026-12-03)

Done locally in the heavydb-layer2 worktree:

- `contributions` branch created at 2d036f3a7c — seed of the contributions line
- `sand` branch created at the same commit — engine-side sand work (FSI types,
  catalog, splats) lands here going forward
- geo-literal-nesting remains the working branch name until the parallel
  session's in-flight work lands; then it freezes and contributions/sand diverge
- Merge debris `GeospatialEncoder.h.orig` deleted (2d036f3a7c)
- No cherry-picking needed: sand content already in the shared history is
  inherited by the sand line through the merge contract (sand merges from
  contributions)

### Coordination contract for parallel sessions

- Engine work (bug fixes, geo core, DGGS, raster rendering, test infra):
  commit to `contributions`
- Data-platform work (parquet/import refactor, zarr, COG, FSI types, catalog
  RPC, splats, build infra): commit to `sand`
- The smoke-host parquet/import WIP (LazyParquetChunkLoader refactor,
  uncommitted as of 2026-12-03) is sand-domain — when it is completed it
  should land on `sand`, NOT on geo-literal-nesting/contributions
- Merging: sand and firescore merge FROM contributions continuously;
  nothing merges back except upstream-shaped fixes
- firescore line has no heavydb-fork presence; it lives in webserver +
  sandtech repos
