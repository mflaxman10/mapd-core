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

## Appendix: feat/geo-catalog-rpc triage (2026-12-03)

CRITICAL STRUCTURAL FINDING: zero shared commits with the contributions line
(0 of 135). The two branches are fully parallel universes since a 2024
merge-base — the fork has TWO monoliths, not one:

- contributions/geo-literal-nesting: positional-stats pruning, DGGS fusion,
  OGC conformance, exact predicates, null propagation
- feat/geo-catalog-rpc: injection-based bbox prefilter, GeoParquet
  import/export, WKB scan decoder, CRS handling, catalog thrift RPC,
  pyheavydb modernization, climate extraction, PLUS the project knowledge
  base (~90 docs commits: AGENTS.md, metaplan, ledger, this file)

The two pruning architectures are COMPLEMENTARY per the Phase 2.1 recon
(injection serves flat mirror-column tables; positional stats serve native
geo tables) but they have never coexisted in one tree. The first merge of
contributions into sand is where they meet — expect semantic reconciliation
work even if textual merges are clean.

### disposition of the code-bearing commits

sand (majority — FSI types + catalog + data platform):
- f5b05d11a0 get_geo_catalog thrift RPC — THE catalog payload
- 9e01ddffce GeoParquet export QueryExporterParquet
- 05f027053b GeoParquet import autodetect (+detect-crash fix riding along)
- 5e9dbe8bb7 wire GeoParquet metadata into detect+scan paths
- 2e213bb832 scan-path fixes (parquet-side)
- da803a56b6 exempt opaque binary parquet columns from stats validation
- 37f97dbbd3, 8740f387b4, ac0f698f5d CRS step 2: stamp parquet EPSG as SRID
- 85952218a7 pyheavydb modernization — judgment call: upstreamable client
  improvement, but not engine core; parked in sand unless upstreaming pursued
- climate extraction family (ea86f9287c, f0e242cc1b, 152f4925b6, 2ada7fa76f,
  1abb89f6db, c46b9dc661, 54ef605abd, a5157ebdd3, 17a6efaa74, 95fbd28687)
  — data-platform tooling
- 509492fac8 observation ingest harness — sensing

contributions (engine work that accumulated here):
- bbox injection cascade: e649ac336f, 6755a13a68, 0365adfe0e, 5924cd7b09,
  cc2aca26c7, fcb8fe6b95, 949f55f06b — ST_Intersects/Contains rewrite into
  bbox range quals on sibling columns
- 32c205a88a native single-pass WKB decoder (scan hot loop)
- 7f5e9a6cd8 CRS step 1: non-negative SRIDs in geo literals
- 217ed3a52d, 49ac59abcc D5 UNION-branch filter pushdown
- test infra: 245ad25f72 boundary oracle corpus + divergence catalog

line-neutral: ~90 docs/process commits (AGENTS.md, metaplan, ledger,
WORKSTREAMS.md) — the project knowledge base lives on this branch de facto.

### execution recommendation

Do NOT cherry-pick this apart either. Instead:
1. feat/geo-catalog-rpc IS the sand line's heavydb presence — rename or
   fast-forward the `sand` branch to it. Its content majority is exactly the
   sand charter (catalog + FSI types + data tooling) plus the knowledge base.
2. Its contributions-flavored engine commits ride along in sand and reach
   contributions through the normal upstream-PR path (pr/* pattern) when
   upstreamed — no history surgery.
3. The empty `sand` branch created at 2d036f3a7c is superseded by this.
4. First real merge-contract test: merge contributions INTO this branch.
   That is the moment the two pruning architectures meet; do it deliberately,
   with the pruning harness (29-probe differential) as the gate.

## Appendix: convergence-merge session playbook (2026-12-03)

Purpose: the deliberate, gated merge of `contributions` into the sand heavydb
branch (`feat/geo-catalog-rpc`). This is where the two pruning architectures
first coexist. Do NOT run this unattended or interleaved with other work.

### pre-flight checklist (all must be yes)

1. Parallel session state: no uncommitted WIP on either branch that you do
   not own. Check `git status` in both worktrees AND on smoke host
   (`ssh heavydb-smoke 'cd /home/ubuntu/heavydb-geo-literal-src && git status --short'`).
   The parquet/import refactor is the known wildcard — it must either be
   committed to sand or stashed aside first.
2. Freeze point announced: the parallel session knows a merge is happening
   (update smoke-host AGENTS.md before starting).
3. Backup refs: `git branch backup/glr-premerge-<date> contributions` and
   same for feat/geo-catalog-rpc.
4. Smoke host disk: 12G was tight — clean stale install dirs first.
5. Both branches build independently BEFORE merging. A merge of two
   broken-branch states is undebuggable.

### execution order

1. Merge direction per contract: contributions INTO sand
   (`feat/geo-catalog-rpc`), never the reverse. Work in a scratch worktree,
   not either live checkout: `git worktree add /Users/mflaxman/heavydb-merge-test feat/geo-catalog-rpc`.
2. Textual conflicts first. Expected hotspots: RelAlgTranslatorGeo.cpp /
   RelAlgTranslator.cpp (both branches touch geo translation), LogicalIR.cpp,
   chunk metadata headers. Triage conflict-by-conflict; do not take
   "theirs" wholesale anywhere.
3. Semantic reconciliation — the core risk. Both pruning paths are
   conservative-hint mechanisms, so composition is correctness-safe IN
   PRINCIPLE (a fragment is prunable only if BOTH agree it cannot match —
   actually either one pruning suffices since each is independently exact).
   What must be verified empirically:
   a. injection rewrite (flat mirror columns) and positional-stats pruning
      (native geo) must not both fire on the same qual in a way that double-
      transforms the predicate — check the rewritten plan, not just results
   b. GEOINT compression padding must be consistent between the two paths
      (the 1e-8 quantum trap — corpus probe covers it)
   c. skip-log hit counts should be EXACTLY additive or exactly non-
      overlapping — any other pattern means double-counting or interference
4. Build on smoke host using the isolated-worktree pattern
   (`hdb-geo-clean` precedent): rsync -rc WITHOUT -t, never backdate,
   separate build dir. Gate with verify-heavydb-build.sh before installing.
5. Restart instance with restart-geo-instance.sh — the only correct path.

### acceptance gates (ALL green, in order)

| gate | harness | where |
| --- | --- | --- |
| 1. pruning correctness | heavydb-layer2/Tests/geo/test_geo_bbox_fragment_pruning.py — 29 probes, 0 mismatches, on/off byte-identical, skip hits exact | smoke :16274 |
| 2. availability | Tests/geo/test_d15_isnull_constructor.py — 12/12 | smoke :16274 |
| 3. constructor composition | test_d2_geo_intermediates.py, test_geo_literal_nesting.py | smoke :16274 |
| 4. boundary semantics | heavydb-internal/Tests/geo/boundary_oracle/compare.py — divergence count must not INCREASE vs pre-merge baseline | local+oracle |
| 5. null conformance | test_null_empty_conformance.py | smoke :16274 |
| 6. injection path | mirror-column windowed query skips fragments (the ORIGINAL flat-column evidence channel — VLOG skip logs) | smoke :16274 |

Gate 6 is the one nobody has ever run on a merged tree — it proves the
injection prefilter survived the positional-stats merge.

### rollback

If any gate fails and is not diagnosed within the session: the merge commit
is on a scratch branch, so rollback is deleting the scratch worktree. Do not
push the merge until all gates pass. Backup refs make worst-case recovery
trivial.

### success criteria beyond gates

Document in the merge commit message: which pruning path fires for which
table shape (native geo vs mirror-column), measured skip counts for each,
and any interference found. That documentation is the merge contract's
first real test artifact.
