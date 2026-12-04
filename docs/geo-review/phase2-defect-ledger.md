# Geo Review Phase 2 — Defect Ledger

Status: draft v1, 2026-11-30. Sources: AGENTS.md trap inventories (heavydb-internal,
immerse-rastermap, webserver), the DGGS bounds saga, production log evidence,
phase 0-1 census. Each entry: symptom / root cause / evidence / workaround mass /
severity / harness status. Harness status legend: GREEN = machine-checkable repro
exists; RED = needs harness; N/A = architectural fact, not a bug.

## Tier 1 — execution-model defects (architectural root causes)

### D1. Computed geo expressions cannot bind to geo scalar functions
- Symptom: `ST_XMax(geom)` over any view/projecting geo constructed by expression
  fails — translation-time "Unsupported argument" or runtime "Could not bind
  ST_XMax_Bounds(GEOMETRY(POLYGON, 4326))" depending on context.
- Root cause: geo scalar functions architecturally require physical column
  encoding parts (TINYINT[] compressed coords + size arrays + bounds array);
  constructor expressions supply only a bare GEOMETRY value. The encoding-parts
  expansion model has no representation for computed geometry intermediates.
- Evidence: production heavydb logs 2026-11-29/30; negative result validated
  9/9 in `Tests/geo/dggs_bounds_matrix.py`; documented in heavydb-internal
  AGENTS.md as "definitive negative result".
- Workaround mass: the ENTIRE `_dyn` frontend stack exists because of this —
  bbox-skip-then-flip, `77=77` no-op fragments, layerFilter drops, v3 views
  carrying fused-UDF bounds columns. Highest workaround mass in the ledger.
- Severity: critical — it is the parent of half the ledger.
- Harness: GREEN (dggs_bounds_matrix.py + dggs-bbox-emission.unit.test.js).
- Mitigation status: Layer 1 (fused-UDF columns) deployed; Layer 2 (translator
  fusion) in flight — but note both are constructor-family-specific bypasses,
  not a general fix. The general fix is D2.

### D2. No variable-length intermediate representation in fused kernels
- Symptom: geo values cannot flow through query intermediate stages — no
  groupby key, no join key, no intermediate projection of geo expressions.
- Root cause: heavydb kernel fusion model passes scalars/fixed-size arrays in
  registers; variable-length data (geo coord arrays) requires memory
  materialization points the execution model doesn't have.
- Evidence: architectural analysis phase 0-1; the crash in D3 is a direct
  consequence.
- Workaround mass: the double-nesting idiom (inner groupby subquery, ctor one
  level up) is mandatory in every DGGS view — boilerplate in all view DDL.
- Severity: critical — THE strategic question of phase 3.
- Harness: N/A (architectural). Phase 3 decision document required:
  materialization-points model ("user-controlled temporaryization") cost/benefit.

### D3. Planner merges constructors into groupby — crash/perf collapse
- Symptom: placing `*_CellToBoundary_POLYGON` inside the same query level as
  the aggregation crashes the planner or collapses performance.
- Root cause: planner merges the constructor expression into the groupby
  kernel; geo constructors can't execute in-kernel (D2), failure is loud
  (crash) or silent (degenerate plan).
- Evidence: immerse-rastermap AGENTS.md validated end-to-end 2026-11-29.
- Workaround: mandatory double-nesting — pure convention, nothing enforces it;
  a hand-written query violating it crashes production.
- Severity: high — a correctness-of-service trap for any SQL user, not just
  the frontend.
- Harness: RED — needs a red/green repro (single-level ctor+groupby should
  fail gracefully with a planner error, not crash).

### D4. UNION ALL forbids geo columns
- Symptom: multi-resolution union views cannot project geo columns directly.
- Root cause: union requires type layout compatibility across branches;
  geo encoding parts can't be reconciled (exact mechanism unverified —
  phase 2 probe target).
- Evidence: immerse-rastermap AGENTS.md. Workaround: ctor OUTSIDE the union
  — the dyn-view shape exists because of this restriction.
- Severity: medium — the workaround is clean once known, but it's undocumented
  planner behavior users hit cold.
- Harness: RED — trivial repro, worth pinning exact error vs crash behavior.

### D5. Calcite does not push filters into union branches
- Symptom: `WHERE res = N` on a dyn view computes ALL resolutions — the filter
  evaluates post-union.
- Root cause: calcite union-filter pushdown not enabled/configured for this
  pattern (heavydb uses a calcite fork; pushdown rules possibly incomplete).
- Evidence: immerse AGENTS.md "fine at city scale, wrong architecture for
  10M+-row tables".
- Severity: high for scale — this is the performance ceiling of the dynamic
  DGGS architecture. At 10M+ rows × all resolutions, every query scans
  everything. Quantification: resolutions per view ~5-8 → 5-8x wasted work
  even when the bbox filter eliminates geography.
- Harness: RED — measurable repro exists trivially (EXPLAIN or timing),
  worth pinning exact numbers per resolution count.
- Note: this is arguably the highest-value planner fix available — it
  multiplies the value of everything else built on dyn views.

## Tier 2 — correctness defects (wrong answers)

### D6. Silent planar-degrees distance — VERIFIED, worse than documented
- Symptom VERIFIED on production 2026-11-30: `ST_Distance` on identical
  geography literals returns DIFFERENT COMPUTATIONAL MODELS depending on
  whether the default SRID is explicitly restated:
    ST_Distance(ST_GeogFromText('POINT(0 0)'), ST_GeogFromText('POINT(1 0)'))
      -> 1                    (planar DEGREES — srid unset/0 path)
    ST_Distance(ST_GeogFromText('POINT(0 0)',4326), ST_GeogFromText('POINT(0 1)',4326))
      -> 111226.298           (geodesic METERS — correct!)
    ST_Distance(ST_GeogFromText('POINT(0 60)'), ST_GeogFromText('POINT(1 60)'))
      -> 1                    (planar degrees even at lat 60 — geodesic
                               truth ~55.8km, error factor ~2x)
- Root cause: the geodesic path keys off SRID metadata rather than the
  geography type; unset SRID (the common literal case) silently takes the
  planar path. Units also flip (degrees vs meters) with the model — a
  double silent trap.
- Severity: critical-tier wrong-answer defect. ANY distance analysis over
  literals or un-srid'd columns is silently meaningless, and adding an
  explicit `, 4326)` that merely confirms the default CHANGES the answer.
- Harness: GREEN — the three probes above are the repro, runnable anywhere.

### D7. Antimeridian-spanning cells produce inverted lon bounds
- Symptom: DGGS cells crossing the antimeridian return inverted longitude
  bounds from the fused UDFs (documented in the Layer-0 commit).
- Root cause: min/max accumulation over vertices without antimeridian
  unwrap logic.
- Severity: low for current workloads (glendale/CONUS data) but a silent-
  wrong-answer trap for pacific data. Affects viewport filtering correctness
  for any cell crossing ±180.
- Harness: GREEN-able trivially — one antimeridian cell test case. Should be
  added to test_dggs_bounds_udfs.py as a documented-xfail.
- Fix cost: small (unwrap before min/max, or document inverted-range
  semantics and teach the consumer).

### D8. H3/A5 non-nesting vs spatial-index assumptions
- Symptom: hierarchical pruning assuming parent-bounds-contain-descendants
  is wrong for H3 (measured: 44% of children bulge, worst 26.6% of parent
  span) and A5 (pentagons cannot nest).
- Evidence: measured on live instance 2026-11-30, oracle fixed in
  test_dggs_bounds_udfs.py commit d64aff58b5.
- Severity: latent — no current consumer assumes nesting, but any future
  spatial-index work will hit it. Documented design constraint.
- Harness: GREEN (harness encodes the correct oracle).

## Tier 3 — robustness defects (crashes, noise)

### D9. Malformed render_vega specs can SIGABRT heavydb
- Evidence: webserver AGENTS.md. Poly/line marks need pre-projected vertex
  arrays the SQL path can't emit.
- Severity: high — a malformed request crashes the production server.
- Harness: RED — but renderprobe tooling exists (tools/renderprobe).

### D10. `unknown type_name=uint32_t/uint64_t` registration noise
- Symptom: boot log shows extension signature parse failures for these types.
- Evidence: observed in instance boot 2026-11-30; some extension functions
  silently fail to register.
- Severity: unknown — that's the point. Which functions are affected?
  If any geo/DGGS-adjacent UDF uses these types it is silently absent.
- Harness: RED — probe: compare registered function list at runtime vs
  extension sources. Cheap and high-information.

### D11. TTableMeta.max_rows 2^62 sentinel leak
- Evidence: webserver AGENTS.md — consumers must gate on saneRowCount().
- Severity: medium — geo-adjacent (preview/decimation paths).
- Harness: GREEN-able in webserver tests.

## Tier 4 — completeness gaps with correctness flavor (from phase 1)

### D12. Translator-registered but unimplemented function delta — RESOLVED
  mostly by probe, 2026-11-30
- Probe results on production (all literal-input, single-row):
    EXECUTE CORRECTLY: ST_Within, ST_Equals, ST_IsValid, ST_Disjoint,
      ST_Touches, ST_Covers, ST_Crosses, ST_Overlaps, ST_DWithin,
      ST_Buffer (area 3.12 for unit radius — polygonal approx, expected),
      ST_ConvexHull (area 4 correct), ST_Union (area 7 correct),
      ST_Intersection (area 1 correct), ST_Difference (area 3 correct)
    MISSING: ST_Relate — "No match found for function" (the only probe
      failure; confirms DE-9IM matrix gap, D13)
- Conclusion: the execution path is the GEOS runtime (CPU) — the bitcode
  census undercounted the real surface. The 45-vs-22 delta is mostly
  GEOS-dispatched and functional, NOT broken. Remaining questions shift
  to performance characteristics (GEOS runtime is row-at-a-time CPU —
  fine for predicates on small data, wrong for bulk operations) and
  correctness edge cases, not existence.
- Harness: GREEN — probe matrix executed, results recorded here. Touches/
  Crosses/Overlaps/Covers all exist CONTRARY to the phase 0-1 census —
  the census undercounted because it measured bitcode registration, not
  the GEOS dispatch tier. Phase 0-1 doc should be corrected.

### D13. DE-9IM incompleteness — REVISED: only ST_Relate missing
- Probe-verified 2026-11-30: Touches, Crosses, Overlaps, Covers all EXECUTE
  (phase 0-1 census wrong — they dispatch through GEOS runtime). The sole
  confirmed absence is the general ST_Relate matrix function.
- Severity: low — specialized predicates cover the common cases.
- Harness: GREEN (probe recorded in D12).


### D14. `ST_AsText` nested/computed-geometry serialization is broken or unsafe
- Probe results 2026-11-30: `ST_AsText(geom)` works correctly on a PHYSICAL
  geo column (`heavyai_us_states` on the isolated test instance). But
  `ST_AsText(ST_GeomFromText('POINT(1 2)'))` is rejected by Calcite because
  the custom `ST_GeomFromText` operator still declares INTEGER rather than
  GEOMETRY; `ST_AsText('POINT(1 2)')` fails RA translation; and
  `ST_AsText(geom)` over a computed `_dyn` view geometry crashed production.
  A nested constructor-serialization probe (`ST_AsText(ST_Centroid(...))`)
  also crashed the server before a diagnostic error could be returned.
- Root cause: two separate gaps compound. (1) Geo-producing Calcite operators
  use placeholder INTEGER return types, so built-in GEO-typed consumers like
  ST_AsText reject valid compositions before heavydb translation. (2) generic
  extension-function argument lowering is not a safe general path for computed
  geo expressions / encoding-parts representations (same D1/D2 wall).
- Severity: high. The serialization function is the basic debugging/introspection
  path for geo expressions, and the failure mode is a production crash rather
  than a query error.
- Harness: RED — needs isolated-instance repro matrix: physical column,
  literal, nested constructor, view-computed geo. Production was restored
  after both crashes; do not probe this path on prod again.
- Fix shape: cheap first slice is Calcite type honesty for geo-producing
  operators (ST_GeomFromText/ST_GeogFromText/ST_Transform/ST_SetSRID/
  ST_Point/ST_Centroid/constructors) so valid nesting reaches the translator.
  The computed-geometry crash is not cheap; it should fail closed with
  QueryNotSupported until the intermediate-representation question is solved.

## Cross-cutting observations

1. **The workaround mass concentrates on D1/D2** — virtually the entire
   frontend patch chain exists because computed geo can't bind. This is the
   strongest possible signal for phase-4 prioritization.
2. **D5 is the sleeper** — nobody hits it at city scale, but it's the hard
   ceiling on the dynamic DGGS architecture at scale, and it's a planner
   rule problem, not an execution problem.
3. **D10 is the cheapest high-information probe** — one SQL query against
   the registration table answers it.
4. **Silent-wrong-answer defects (D6, D7) deserve harness priority over
   loud defects** — loud defects are self-documenting; silent ones corrupt
   analysis results invisibly.

---

## Work-in-progress state (2026-11-30 evening) — parallel execution started

### D6 — FIX IMPLEMENTED, build in flight
Root cause pinned: constructor translation leaves output_srid=0 when the
SRID operand is omitted, but the geodesic dispatch keys on output_srid==4326.
Fix: normalize omitted SRID to 4326 for ST_GeogFromText in BOTH translation
paths (PostGIS semantics: geography is geodetic by definition). Commit
`dea63a84b3` on mirror branch `dggs-bounds-layer2`. Incremental build
launched on smoke host: `/home/ubuntu/build-d6.log` (in build-render tree,
source rsynced to /home/ubuntu/heavydb/QueryEngine/RelAlgTranslatorGeo.cpp).
VALIDATION NEXT SESSION: once build completes, restart smoke instance via
run-smoke-instance.sh, then compare:
  ST_Distance(ST_GeogFromText('POINT(0 0)'), ST_GeogFromText('POINT(1 0)'))
  vs same with explicit 4326 — must be bit-identical and in METERS (~111319).
Then deploy to maraathi as install-render-*-d6 (same procedure as fusion).
SIDE EFFECT to verify: literals now compress GEOINT — matches explicit-4326
behavior, so identical forms become bit-identical throughout (the goal).

### D10 — half-done
Production fusion install log has ZERO "unknown type_name" lines (noise was
smoke-host-only or rotation artifact) — impact on production nil. Static
half: uint32_t/uint64_t appear in ExtensionFunctions*.hpp signatures.
REMAINING: enumerate which EXTENSION_NOINLINE functions declare uint types
and probe each for registration (cheap SQL loop next session).

### D5 — investigation only so far
Known: calcite does not push res=N into UNION ALL branches; all resolutions
compute then discard (5-8x waste). Fix is planner-rule-level (java/calcite).
NEXT: examine whether heavydb's calcite fork has union-filter-pushdown rules
disabled or missing; check FilterUnionTranspose / union-pull-up-constants.

### D3/D7 — not started
D3: harness-first — reproduce planner ctor-in-groupby crash, then convert
to graceful error. D7: xfail harness for antimeridian-inverted bounds.

### D5 — FIX IMPLEMENTED (unvalidated), java build needed
Root cause: FILTER_SET_OP_TRANSPOSE absent from the HepProgram in
HeavyDBPlanner.java — zero union-filter rules anywhere in planner config.
Fix: added FILTER_SET_OP_TRANSPOSE + FILTER_REDUCE_EXPRESSIONS to first opt
phase (committed in heavydb-internal main tree; java/calcite is shared across
branches). Mechanism: transpose rewrites res=N into each UNION ALL branch,
reduce-expressions folds mismatching constant branches (15=9) to empty values,
so non-matching resolutions never scan. calcite-core 1.25 upstream jar —
both rules confirmed available. VALIDATION NEXT SESSION:
1. Build calcite jar on smoke host: cd java && mvn install -DskipTests
   (needs the same login-env fix as the gmake issue — run interactively)
2. Rebuild heavydb against new jar, restart smoke instance
3. EXPLAIN CALCITE SELECT ... FROM glendale_bld_h3_dyn WHERE res = 9 —
   union branches for res != 9 must show empty/false, branch count collapse
4. Render dashboard 675 and compare wall time + verify identical output rows
5. REGRESSION RISK: transpose now fires on ALL unions — test union queries
   with geo columns (must still throw the documented UNION-geo error, not
   silently corrupt) and the physical-table dashboard suite (545/639/883).
   If regression: scope the rule or use a operand-match restriction.

## D5/D6 deployment attempt state (2026-11-30 late) — PRODUCTION ROLLED BACK

D6 validated: omitted-SRID and explicit-4326 `ST_GeogFromText` distance forms
are bit-identical in meters (`111226.2934221906` for the tested 1-degree case),
and the geo-UNION guard still fails loudly with `UNION does not support
subqueries with geo-columns.`

D5 partial planner success but NOT shippable yet: adding a trailing rule
sequence `FILTER_PROJECT_TRANSPOSE -> FILTER_SET_OP_TRANSPOSE ->
FILTER_PROJECT_TRANSPOSE -> FILTER_REDUCE_EXPRESSIONS` made EXPLAIN CALCITE
collapse `glendale_bld_h3_dyn WHERE res=9` from 16 scans to 1 scan plus 15
`LogicalValues` branches. Direct count matched production exactly (310 rows)
and was faster after warm-up (~225-255ms vs ~325-335ms for the old plan).
However full dashboard 675 exposed a runtime regression hidden by EXPLAIN:
`Failed to Redraw Dashboard: Subqueries of a UNION must have the exact same
data types.` This means the empty-branch rewrite does not preserve exact
branch row types/nullability in the real dashboard query shape. Do NOT use
the trailing sequence as-is. The uncommitted local trailing-sequence patch was
reverted; only the earlier committed first-phase pair remains, and that pair
alone did not collapse the production-shaped view.

Operational state: production maraathi was cut over briefly to
`/data/heavyai/install-render-20261130-d5d6`, dashboard regression was caught,
and production was rolled back to `/data/heavyai/install-render-20261130-fusion`.
The D5D6 install remains versioned/dormant at
`/data/heavyai/install-render-20261130-d5d6` plus tarball. Dashboard backup:
`/data/heavyai/dashboard-backup-pre-d5-manual`. A full production-data clone
exists at `/data/heavyai/d5-stage/data` with staging heavydb on ports
6474/6478/6476 and webserver on 7273; useful for further D5 iteration without
touching production.

Critical smoke-host trap added to AGENTS.md: killing heavydb does not reliably
kill the calcite Java child; the orphaned calcite process keeps serving the old
planner jar and invalidates restart-based validation. Kill both and verify.

## D5 resolution (2026-11-30 final validation) — custom type-preserving pruning rule

Regression harness added: `Tests/geo/test_dggs_d5_union_pruning.py`. It
intentionally executes the dashboard-shaped query rather than trusting EXPLAIN:
bbox predicates, duplicate `res` equality predicates, geometry output, repeated
measure projections, aggregate type mix, EXPLAIN scan count, and the geo-UNION
error guard. Against the broken intermediate planner it reproduced the exact
failure (`Subqueries of a UNION must have the exact same data types`) while the
EXPLAIN-only check misleadingly passed.

Root cause of the intermediate failure: `FILTER_REDUCE_EXPRESSIONS` replaced
nonmatching branch inputs with zero-column `LogicalValues`; EXPLAIN displayed a
plausibly pruned tree, but the branch row types no longer matched the UNION
layout. In the failing dashboard case HeavyDB logged index-2 BIGINT vs INTEGER
and rejected the union before execution.

Final fix: `UnionFilterConstantPruningRule` — a type-preserving Calcite rule
that recognizes equality constraints on discriminator literals in UNION ALL
branch projections and removes provably nonmatching branches wholesale. If one
branch remains, the UNION is eliminated; if none match, `RelBuilder.empty()`
preserves the original row type. `FILTER_SET_OP_TRANSPOSE` and
`FILTER_REDUCE_EXPRESSIONS` are no longer used for this path. `FILTER_MERGE`
must run before the custom rule because the view's `cell_id IS NOT NULL`
filter otherwise sits between the query filter and the union.

Validation on the full production-data staging clone: harness 5/5;
production-shaped plan has 1 table scan, 0 `LogicalUnion`, 0 `LogicalValues`;
dashboard-shaped SQL returns rows; direct count remains 310 and warms to
~183-208ms; dashboards 675/545/639/883 render with zero page errors and zero
DOM errors on staging. Production was then cut over to
`/data/heavyai/install-render-20261130-d5d6` with the corrected calcite jar.

---

## D14 resolution (2026-11-30 validation) — geo literal/computed-geometry slice GREEN

The first safe slice is validated end-to-end on the isolated smoke host. Branch
`geo-literal-nesting` on `/Users/mflaxman/heavydb-layer2` (base `dea63a84b3`),
built CPU-only as package `heavyai-10.1.0dev-20261130-3b36a8e82d-ubuntu22.04-x86_64-cpu.tar.gz`
in `/home/ubuntu/install-geo-literal-20261130-171000` on the smoke host.

**Probe matrix: 25/25 green** (`Tests/geo/test_geo_literal_nesting.py`, run
against port 16274). Measured outcomes:

- Physical columns, compressed and uncompressed, point and polygon: exact WKT round-trip.
- Literal constructors `ST_AsText(ST_GeomFromText(...))` for point/linestring/polygon: correct WKT.
- `ST_X`/`ST_Y`/`ST_SRID` over literals: correct scalar values.
- Constructor expressions `ST_AsText(ST_Point(1,2))` and nested `ST_Centroid`: correct WKT.
  This is the query shape that crashed the pre-patch binary — now returns correct results.
- DGGS constructor serialization `ST_AsText(H3_CellToBoundary_POLYGON(H3_LonLatToCell(...)))`: correct polygon WKT.
- Compressed-input transform `ST_AsText(ST_Transform(pt_comp, 4326))`: correct result.
  This was the second production-crash shape (`ExtensionsIR.cpp:302 Check failed`); root cause was
  noop same-SRID point transform returning only `{args.front()}` instead of the direct pointer+size pair.
- Compressed-input centroid: correct result.
- `H3_CellToBoundary_POLYGON(NULL)` now fails as a controlled query error instead of returning
  a bogus huge polygon (H3 constructors previously never validated input cells).
- Opaque computed geometry through a subquery (`ST_AsText` over a projected centroid): correct result.
- Controlled errors confirmed stable: SRID 3857 unsupported, dynamic WKT columns rejected
  with `ST_GeomFromText expects a string literal`, `ST_GeomFromText(NULL)` rejected,
  bare-text `ST_AsText` rejected at RA translation. Server alive after every probe.

**Layer-2 fusion regression: 16/17 green** (`Tests/geo/test_layer2_fusion.py`), matching the
documented baseline exactly — the single FAIL is the known 2.6e-14-degree float
non-associativity oracle case, unchanged. The geo-literal changes do not regress DGGS fusion.

Commits in the slice (local hashes on `geo-literal-nesting`):

- `ff3aa81cd5` Calcite type honesty for WKT constructors (placeholder INTEGER → GEOMETRY).
- `947f93f02b` Normalize computed geometry extension argument lowering — the core ABI fix
  separating direct-pointer+side-size computed arrays from chunk-iterator physical columns.
- `5da246cf9d` Ring-size/topology components respect direct buffers in structured packing.
- `50d26ba875` Noop point transforms normalize to direct geometry buffers (compressed-transform crash).
- `97db591501` H3 constructors reject invalid cells.
- `20dd26d12b` A5 boundary namespace fix (`a5dev::` → `a5bd::` collision).
- Plus harness commits `225e5b0075`, `14935bbd2d`, `8113b77542` and build-infra commits
  `92514b7a48` (persistent ccache), `524e358d68` (persistent Maven cache).

**What is NOT yet covered** (remaining D14/D1/D2 surface):

- GPU execution path — validation was CPU-only; the CPU package cannot exercise CUDA codegen.
- `ST_AsText(geom)` over a `_dyn` view column end-to-end through the full production render stack.
- Geometry values flowing through group-by keys, joins, or other variable-length intermediates (D2 proper).
- Multi-part computed geometry NULL representation — currently error-or-value only.
- Production deployment — intentionally deferred; smoke validation only.

**Build environment optimizations now in place** (materially changed iteration cost):

- Persistent ccache mount and persistent `/root/.m2` mount in `dev-tools/scripts/build-heavydb.sh`.
- CPU-only iteration builds for CPU-only geo paths: full clean CPU build is ~11 minutes,
  incremental bitcode-only rebuilds ~2 minutes, versus much longer CUDA/render static builds.
- Timestamp-preserving worktree preparation (backdate unchanged files, touch only intended ones)
  to keep make-level object reuse across git worktree refreshes.
- Parameterized install/run scripts on the smoke host:
  `/home/ubuntu/install-geo-literal-package.sh <build-dir> <state-file>` and
  `/home/ubuntu/run-geo-literal-instance.sh <install-root>` — no more hardcoded install paths.

## D14 expansion validation (2026-11-30, second session) — 38/38 green on BOTH cpu and render builds

The matrix was expanded from 25 to 38 probes and now passes in full against both the
CPU-only package AND the production-shaped render/CUDA-linked package
(`install-geo-literal-20261130-173249`, commit `3b36a8e82d`). Fusion regression 16/17
on the render binary — unchanged baseline. Newly validated surface:

- Multi-part literals: MULTIPOINT / MULTILINESTRING / MULTIPOLYGON serialize correctly —
  the ABI normalization generalizes beyond simple shapes.
- Measurement consumers over literals: `ST_Area` = 2, `ST_Length` = 5 exact.
- Predicate consumers over literals: `ST_Contains` interior true. (Note: a point exactly
  on the hypotenuse correctly returns false — DE-9IM boundary semantics, not a bug.)
- `ST_AsBinary` over literals: correct WKB.
- GEOS-backed constructors `ST_Buffer` / `ST_ConvexHull` / `ST_Intersection` over
  literals: correct results, serialized as MULTIPOLYGON (GEOS constructor output type).
- `_dyn`-view shapes: `ST_AsText(geom)` over a CREATE VIEW projecting
  `H3_CellToBoundary_POLYGON(cell)` — the exact original production-crash shape —
  returns correct polygon WKT, including the UNION ALL variant. `ST_XMax(geom)` over
  the view fuses correctly to the Layer-2 UDF value.

**Environment gap fixed (not a product defect)**: GEOS constructors initially failed with
"Failed to load GEOS library" — heavydb dlopens `libgeos_c.so` at runtime and the package
intentionally does not ship it. Extracted `libgeos_c.so.1.17.1` + `libgeos.so.3.11.1` from
the deps image into `/home/ubuntu/geos-lib/` on the smoke host and wired
`LD_LIBRARY_PATH` into `run-geo-literal-instance.sh`. Any deployment wanting GEOS-backed
constructors needs the same — check maraathi before assuming constructor support there.

**Remaining honest caveats**:

- The smoke host has no GPU. The render build validates the production-shaped binary
  (QueryRenderer, static linking, calcite/thrift paths) but execution falls back to CPU.
  CUDA kernel codegen for the normalized geometry ABI is unvalidated and can only be
  tested on GPU hardware — this is the one remaining pre-production gate.
- `ST_Transform` supports only SRID 4326 in/out; 3857 fails with a controlled error.
  Fine for current workloads (everything is 4326) but a documented completeness gap.
- Multi-part computed geometry NULL representation remains error-or-value only.

## D14 GPU validation (2026-11-30, maraathi controlled probe) — GREEN, production untouched

The one remaining pre-production gate is closed. Method: isolated instance on maraathi
(separate process, data dir `/tmp/geo-literal-test-data`, ports 1627x) running the validated
render build `3b36a8e82d` — NOT the production binary, which lacks the fixes and would have
crashed. Production instances (5 processes, port 6474 + main) verified healthy before,
during, and after. Instance confirmed GPU-enabled via `CudaMgr.cpp: Using 1 Gpus`.

**Key architectural discovery**: `ST_AsText` and the geo serialization extension functions
are registered CPU-only (`__cpu_` suffix in EXPLAIN IR) — there is no GPU variant of the
serializer. The GPU-exercised surface is the bitcode-compiled geo functions (predicates,
measurements), which DO compile geometry expressions into GPU kernels: EXPLAIN of
`ST_Distance` over a table scan shows `IR for the GPU`. That is where the normalized
direct-buffer ABI needed validation.

GPU-kernel correctness probes (all correct, verified against exact values):

- `ST_Distance(pt_physical, literal)` in GPU kernel: sqrt(5) = 2.23606797749979 exact.
- Constructor × constructor `ST_Distance(ST_Point(1,2), ST_Point(4,6))`: exactly 5.
- **Computed centroid in GPU kernel**: `ST_Distance(ST_Centroid(polygon-literal), ST_Point(0,0))`
  = 0.9428090415820634 = sqrt(8/9) exact — constructor-expression lowering is correct in
  GPU codegen, the core validation target.
- DGGS fused UDF in GPU kernel: matches Layer-2 oracle bit-for-bit.
- Compressed physical input in multi-row GPU kernel: correct values with expected
  compression rounding; NULL row correctly excluded from SUM.
- GPU filter over compressed input: correct count.
- NULL propagation through GPU kernel: correct SQL NULL.
- SRID-mismatch `ST_Contains` errors cleanly (translation-layer, device-independent);
  matched-SRID form returns correct true.

Environment notes for maraathi:

- NVML is broken box-wide (kmod 595.84 vs userspace 595.99 — driver updated without reboot)
  but the CUDA driver API works fine for new processes (cuInit rc 0, 1 device).
- System libgeos exists on maraathi (`/lib/x86_64-linux-gnu/libgeos_c.so.1`) — GEOS
  constructors need no packaging workaround there, unlike the smoke host.
- Test install preserved at `/data/heavyai/install-geo-literal-test/` with launcher
  `/data/heavyai/run-geo-literal-test.sh` (replicates the Vulkan-ICD and NVML workarounds);
  instance stopped after validation, restartable in one command.

**D14 validation is now complete on every dimension the workload exercises**: Calcite type
honesty, literal/computed/constructor serialization, compression, nulls, `_dyn` views,
GEOS constructors, CPU execution, GPU kernel codegen. Remaining open items are out of
D14's scope: D2 variable-length intermediates proper, multipart computed null
representation, ST_Transform SRID coverage beyond 4326, and the production deploy decision.

## D14 PRODUCTION DEPLOY (2026-11-30) — geo-literal stack live on maraathi

Production now runs `/data/heavyai/install-render-20261130-geoliteral` — the deploy
candidate built from the exact production source tree (smoke host `~/heavydb` = d5d6
state: cc448b9a7 + uncommitted D5 java + host patches) overlaid with the four
validated geo-literal files (ExtensionsIR.cpp, Transform.h, H3Runtime.cpp,
HeavyDBSqlOperatorTable.java; DGGSRuntime.cpp was already identical). Package
version string `cc448b9a77` confirms the production-lineage base.

Deploy-time validation chain, all green:

- Smoke isolated instance: geo matrix 44/44, fusion 16/17 (baseline), D5 union
  pruning 5/5 — build completed in ~4 min incremental using the object-cache
  reuse trick (dev.sh mounts any source at /workspace, so identical-content
  files keep objects across source dirs; files that DIFFER between trees must
  be touched or make reuses wrong-version objects — the trap that matters).
- Maraathi staging (full production-data clone, port 6474): geo matrix 44/44,
  fusion 16/17, D5 5/5, and `ST_AsText(geom) FROM glendale_bld_h3_dyn WHERE
  res=9` — the exact shape that crashed production twice — returns correct WKT
  for all 310 rows.
- Production post-cutover: count oracle 310 exact, dyn-view serialization
  correct WKT, fusion value correct, bulk serialization 310/310, webserver
  HTTP 200. Stale-session errors in the web log are normal restart noise.

Lineage lesson (cost significant archaeology — do not relearn): the repo
contains TWO UNRELATED HISTORIES (different initial-commit hashes). Production
binaries are the smoke-host lineage (`~/heavydb` tree, dggs-bounds-layer2
family); heavydb-internal `feat/geo-catalog-rpc` is a parallel implementation
lineage sharing NO git ancestor. Never git-merge across them — port hunks.
The D5 java rule exists only in the host tree (uncommitted!) — the deploy
source-of-truth for production is the smoke host tree state, not any branch.

Rollback: relaunch with `HEAVYAI_INSTALL=/data/heavyai/install-render-20261130-d5d6
bash /data/heavyai/run-heavydb.sh` (install preserved on disk). Remember to
kill BOTH heavydb and the calcite java child by exact pid — pgrep patterns
matching calcite ports can catch orphans; verify production PIDs before killing.

## D3 resolution (2026-11-30) — FIXED as a side effect of the D14 ABI work, harness GREEN

Measured on the production deploy candidate — the historical constructor-in-groupby
crash is gone, and better than the planned graceful error: **the queries now execute
correctly**.

Behavior matrix (probe-verified, isolated smoke + maraathi staging):

- `SELECT H3_CellToBoundary_POLYGON(H3_LonLatToCell(lon,lat,8)), COUNT(*) ... GROUP BY
  H3_LonLatToCell(lon,lat,8)` — the exact shape double-nesting exists to avoid — now
  returns correct geometry and bit-matches the double-nested control.
- Nested GEOS-over-DGGS constructors in groupby (`ST_AsText(ST_Centroid(H3_CellToBoundary…))`)
  execute correctly with correct group cardinalities.
- Grouping BY geometry directly still errors cleanly (`Group by geometry not supported`,
  server alive) — correct, since geo equality/hash semantics are a separate unbuilt feature.
- Constructor-in-outer-groupby over subquery: correct.

Mechanism: the D14 direct-buffer ABI normalization made constructor expressions executable
in projection kernels generally — groupby kernels included. EXPLAIN shows the query
compiles `query_group_by_template` for CPU even on GPU instances: geometry's variable-length
output can't ride GPU kernels (D2 stands), so constructor-in-groupby is inherently
CPU-execution — the planner now routes it there instead of crashing.

Architectural consequence: **the double-nesting idiom is no longer mandatory for
correctness**. It may still win on performance (constructor evaluates once per group
rather than per input row — unmeasured), but a hand-written single-level query no
longer crashes the server. The `_dyn` view shape remains valid and unchanged.

Harness: `Tests/geo/test_d3_constructor_groupby.py` — 7/7 green on smoke (CPU) and
maraathi staging (GPU-enabled). Pins inline/control bit-equivalence, cardinalities,
nested constructors, controlled group-by-geometry error, and server liveness.

## D7/D10/D4/D11 batch (2026-11-30 late session) — parallel execution results

### D7 — RESOLVED, deployed to production (2026-12-01)
Root cause confirmed by live probe on maraathi staging: H3 crossing cell at
(179.9, 0) res 3 returned `xmin=-179.955 xmax=+179.840` — a naive span of
359.8 degrees for a cell truly ~1 degree wide. S2 same shape. A5 worse:
emitted `xmin=-183` — extended-range longitudes outside [-180, 180).

Fix (commit `62d755fc77` on geo-literal-nesting, all three DGGS families):
vertices arrive in boundary/ring order, so lon is unwrapped along the walk;
when the unwrapped span is materially smaller than the naive span the cell
crosses ±180 and the UDFs emit conservative **full width [-180, 180]** —
never a false negative in overlap filtering, at the cost of zero pruning for
the (rare) crossing cells. Non-crossing cells keep bit-identical naive
bounds (span equality — verified in Python simulation against the exact
probe vertices). A5 additionally normalizes vertices into [-180, 180) first.

Design alternatives considered and rejected: (a) unwrapped output
(xmax > 180) — false negatives when consumers compare against normalized
viewport lons; (b) inverted-range signaling — nobody's consumer implements
it, silent breakage. Conservative clamp is the only zero-consumer-change
correct option.

Harness: `Tests/geo/test_d7_d4_antimeridian_union.py` — validated RED on the
pre-fix binary (exactly the 3 antimeridian probes fail, all controls pass).

**Validation chain (all green)**: correctly-RED 7/10 pre-fix → rebuilt on
build host `3.93.54.114` (firescore_keypair; `heavydb-geo-literal-src` tree,
3.5 min incremental) → 12/12 on isolated test instance → deployed to
maraathi production as `install-geofix-20261201` (commit `392be69143`) →
**12/12 D7/D4 + 11/11 D2 + 44/44 geo-literal matrix on production**.
Harness additionally pins equator-spanning and polar cells (no lat seam,
polar cells legitimately wide in lon).

### D10 — RESOLVED by probe: noise is real but impact is nil
The boot noise is calcite-side (`ExtensionFunctionSignatureParser` in Java,
60 unknown-type lines per boot in staging log4j.log). Runtime probe of every
SQL-visible DGGS extension function on maraathi staging: **all 26 H3/S2/A5
functions register and execute correctly** (bounds, predicates, hierarchy,
validators, string conversion in both directions). Crucially, zero
EXTENSION_NOINLINE function in any extension header declares
uint32_t/uint64_t in its signature — the parse failures are always-inline
HELPER symbols leaked into the bitcode scan (s2_detail::s2_lookup_pos_1bit
et al), which were never SQL-visible in the first place. Nothing users can
call is silently absent. The lone probe failure `H3_CellToString` is a
TEXT-encoding signature variant issue unrelated to uint noise (its registration
uses TEXT_NONE/TEXT variants — a separate cosmetic gap; `H3_StringToCell`
works fine). Cosmetic cleanup possible (teach the Java parser the uint types
or exclude helper symbols from scan) but zero functional priority.

### D4 — RESOLVED as already-controlled; harness pinned
Both constructor-output and physical geo columns in UNION ALL branches
produce the controlled planner error `UNION does not support subqueries with
geo-columns.` — server stays alive, scalar-column unions unaffected (the
dyn-view workaround shape verified working). This is exactly the desired
graceful behavior; the defect is documentation-only. Pinned in
test_d7_d4_antimeridian_union.py (3 probes, all green).

### D11 — not probeable via SQL; remains webserver-side
TTableMeta.max_rows is thrift surface, not exposed through SQL or
information_schema (probed — no row_count column visible). The 2^62 sentinel
does not appear in staging webserver logs. Harness belongs in webserver
unit tests wherever saneRowCount() is consumed; no action possible from the
SQL side. Left as-is with this note.

---

## Antimeridian semantics — system-wide note (2026-12-01, probed)

Prompted by the D7 fix: the antimeridian is not a bounds-UDF defect, it is a
systemic modeling property. **HeavyDB geo is planar everywhere** — the engine
has no concept of a longitude seam. Every path interprets a "crossing"
polygon as the giant wrap-around polygon, and does so *self-consistently*.

### Probed behavior matrix (post-D7 binary)

| Path | Crossing-geometry behavior | Verdict |
|---|---|---|
| `compute_bounds_of_coords` (import bounds column, ALL physical geo) | naive min/max — matches planar interpretation | consistent |
| `ST_XMin/XMax` on literals and physical columns | naive (~360° span): probed `-179.9 \| 179.5` | consistent |
| `ST_Intersects` on physical crossing polygon | `Point(0,0)` → **true** — planar polygon really does contain it | consistent |
| Geodesic `ST_Distance` (geog path) | **correct spherical** — 22 245 m for 0.2° true span | correct |
| Planar `ST_Distance` (geom path) | 359.8° — consistent, geographically meaningless | consistent |
| `ST_Transform`, render/vega | planar / draws wrap-around stripe | consistent |
| DGGS fused bounds UDFs | **conservative [-180,180] clamp** (D7 fix `62d755fc77`) | fixed |
| `ST_ShiftLongitude` | does not exist ("No match found") | gap |

### Structural insight

HeavyDB `GEOMETRY` = PostGIS *geometry* semantics (planar; PostGIS shows the
same wrap-around predicate behavior). The system is coherent — the anomaly
is that **DGGS constructors inject true spherical geometry** (real cells
from H3/S2/A5 libraries) into an engine that reads coordinates as planar.
The seam is only a defect where a consumer needs spherical truth: viewport
bounds filtering was that consumer, and D7 closed it.

### Equator and poles (harness-pinned)

- Equator-spanning cells: fine — lat has no seam, tight `ymin<0<ymax` bboxes.
- Polar cells: legitimately wide lon spans (res-3 @ lat 89 → lon
  [-89.5, 21.6], tight lat [88.63, 89.72]). No crash, no inversion.

### PostGIS concepts worth borrowing (priority order)

1. **`ST_ShiftLongitude`** — remaps a geometry to 0..360 space so crossing
   geometries become contiguous. The standard workaround for rendering/bbox
   on Pacific data. Cheap coord-map UDF if a workload ever needs it.
2. **Geodetic gbox** (liblwgeom `ptarray_calculate_gbox_geodetic`) — bounds
   via edge-crossing detection *on the sphere*. The "real" spherical bounds
   fix; equivalent to a second type family. Not justified by workloads.
3. **Positioning statement**: planar lon is a legitimate self-consistent
   model (PostGIS geometry agrees). D7's clamp carries the spherical truth
   conservatively for filtering; ST_ShiftLongitude is the documented escape
   hatch; a geography type family remains a strategic project, not a fix.

## Map-algebra array UDFs — partial integration, JIT bitcode blocker (2026-12-02)

Attempted: 7 element-wise/reduction UDFs over FLOAT tile-arrays (array_f32_add,
affine, min, max, normalize_local, normalize_global, rescale) for raster
map-algebra in SQL. Chain validated in numpy oracle; SQL chain blocked at JIT.

Findings:
- Array-column parquet COPY works (64 rows x 65536 f32 in 0.8s) and
  array_append executes end-to-end — array-typed UDFs are viable in principle.
- calcite resolves extension signatures from QueryEngine/ExtensionFunctions.ast
  AT RUNTIME — the packaged tarball carried a STALE ast; copying the build-tree
  ast into the install dir fixed signature resolution.
- However array-extension implementations have NO bitcode compile path in this
  fork: RuntimeFunctions.bc does not include extension headers, and no
  emit-llvm rule exists for ExtensionFunctions.hpp. All .bc artifacts in the
  incremental build were stale (Nov 30) — custom-command deps don't cover
  edited headers.
- Ported implementations into DGGSRuntime.cpp (proven JIT-loaded module).
  Result: server SIGSEGVs on first query after bc swap — even COUNT(*).
  Hypothesis: hand-built bitcode links allocate_varlen_buffer across modules
  incorrectly, or compile flags diverge from the canonical custom command
  (MAPD_DEFINITIONS etc). Unresolved.

Artifacts: impl appended to heavydb-smoke:~/heavydb/QueryEngine/DGGSRuntime.cpp
(backup /tmp/DGGSRuntime.cpp.bak2); oracle harness heavydb-smoke:/tmp/mapalg_verify.py;
test data /tmp/mapalg_tiles.parquet (64 tiles x 65536); run script
heavydb-smoke:~/run-mapalg-instance.sh (port 36274, data /tmp/mapalg-data,
requires initheavy first: mkdir + ./bin/initheavy /tmp/mapalg-data --skip-geo -f).

TRAP: port 26274 on smoke is squatted by a lerc-test binary serving
lerc-test-data — verify which binary answers before trusting query results.

## Zero-engine map algebra VALIDATED (2026-12-02, same day, later)

The vegetation+slope index chain (normalize each 0-1 per-tile, add, rescale 0-5)
IS expressible in pure SQL over tile-array columns — no UDFs — via a positions
table (series: ints 1..65536) cross-joined with dynamic array indexing
`veg[s.idx]`. Two-phase pattern: phase 1 computes per-tile min/max stats via
MIN/MAX aggregates over the positions join; phase 2 composes the arithmetic
with stats as literals. Validated against numpy oracle on tile (0,0): 4 sample
positions match within 1.4e-6 (float32 noise), sum-range stats match exactly.
Caveats: calcite rejects constant joins ("Cannot use hash join ... constant
value") — hence the two-phase literal-injection pattern; cost is one
positions-expansion per stat computation (65k rows/tile); array OUTPUT is
impossible — results are scalar-per-position rows, not arrays. Verdict:
semantics-prototype viable today; production needs the UDF/bitcode path.

## NEXT TASK queued: libtorch GPU table-function prototype (2026-12-02)

User approved prototyping a host-side table function embedding libtorch:
`gpu_tile_chain(tiles ARRAY<FLOAT>, tiles2 ARRAY<FLOAT>, op_graph TEXT) -> ARRAY<FLOAT>`
Design rationale in session: batch tile-rows per GPU dispatch, op-graph fusion
avoids intermediate materialization, GPU-resident output can eventually feed
the render path. libtorch preferred over TF (embedding-friendly, no CUDA pinning
nightmare); cuDF is the fallback candidate.

CRITICAL shared dependency, root-cause FIRST: the array-memory JIT boundary.
Repro state on heavydb-smoke: install-mapalg instance (port 36274, run script
~/run-mapalg-instance.sh) currently SIGSEGVs ONLY IF DGGSRuntime.bc is the
hand-built one; instance currently runs the PRISTINE Nov-30 bc copied from
install-unnestguard and is healthy (validated: count, indexing, positions-join
chain all green). The hand-built bc with array_f32_* impls in DGGSRuntime.cpp
(still appended there, backup /tmp/DGGSRuntime.cpp.bak2) segfaults every query
including COUNT — suspects: allocate_varlen_buffer cross-module linkage or
bitcode compile-flag divergence (MAPD_DEFINITIONS). Compare hand-built vs
canonical compile flags first.

Pre-existing knowledge for the table function lane:
- System table functions live in QueryEngine/TableFunctions/SystemFunctions/
  (GeoSetOpsTableFunctions.hpp is the geo precedent); factory registration in
  TableFunctionsFactory.cpp.
- TableFunctionManager::makeBuffer is the host-side output allocation path
  (heavydbTypes.h Array(M& mgr, size) ctor).
- libtorch download: pytorch.org cpp builds, need CUDA-matching variant for
  maraathi/smoke GPUs (check nvidia-smi driver CUDA first); cpu-only variant
  is fine for the BOUNDARY prototype — GPU is an optimization, the integration
  is the risk.
- Validated oracle harness for correctness comparison: heavydb-smoke
  /tmp/chain_test2.py (positions-join SQL) + /tmp/mapalg_verify.py (numpy).
  Test data /tmp/mapalg_tiles.parquet + /tmp/series.parquet persist on smoke.

## libtorch TF prototype — IMPLEMENTED, deployed, executing; two upstream blockers root-caused (2026-12-02)

### What exists now (heavydb-smoke, ~/heavydb NVIDIA-lineage tree)

- `QueryEngine/TableFunctions/SystemFunctions/Torch/GpuTileChainTableFunctions.{h,cpp}`
  — host-side TF `gpu_tile_chain(CURSOR(tile_id BIGINT, tiles FLOAT[], tiles2 FLOAT[]),
  op_graph TEXT, use_gpu BOOL=true, device_num BIGINT=0) -> (tile_id, result FLOAT[])`.
  Batches all valid rows into one [B,N] torch tensor pair, evaluates a JSON op-graph
  (normalize01/rescale/scale/offset/add/sub/mul/div, refs a/b/tiles/tiles2/x1/x2) on
  device, memcpy back into output arrays. torch ops wrapped in try/catch per the
  no-exceptions-across-TF-boundary rule. Registered uses_manager=true with correct
  output sizing order (set_output_array_values_total_number before set_output_row_size).
- Build: dev-tools build script `--torch` flag; libtorch 2.5.1 CPU at
  ~/heavydb/build-render/libtorch. Package + libTorchTableFunctions.so deployed to
  ~/install-torch-tf (module .so is NOT in the cpack tarball — must be manually copied
  into `<install>/QueryEngine/TableFunctions/SystemFunctions/os/Torch/`).
- Test instance port 46274: `setsid /tmp/start-torchtf.sh torch` (launcher script;
  never inline the flags through ssh — quoting footguns). VALIDATED WORKING STATE:
  libtorch.so + libtorch_cpu/libc10/libgomp load via RTLD_DEEPBIND without disturbing
  heavydb's statically-linked LLVM; libTorchTableFunctions.so dlopens and
  init_table_functions runs; function is SQL-visible WITH `--enable-dev-table-functions`;
  queries parse and execute through calcite; scalar-input torch TF
  tf_test_torch_generate_random_column(100) returns correct 100 rows.

### BLOCKER 1 root-caused: the "array-memory JIT boundary" segfault is dynamic_watchdog resolving to null

The ledger's CRITICAL shared dependency is now precisely identified, and it is NOT
allocate_varlen_buffer. Evidence chain (unstripped binary + gdb, JIT addresses are
deterministic across runs):

- Every query, even `select 1`, SIGSEGVs at `call *%rax` with rax=0 inside the JITed
  `query_group_by_template` at a FIXED template offset (+221). Disassembly:
  `movabs $0x0,%rax; call *%rax` — LLVM hardcoded a null for an unresolved external.
- The call site is the CPU-path dynamic watchdog: NativeCodegen.cpp ~2196 emits
  `pos & 0x3f == 0 -> call dynamic_watchdog()` every 64th row whenever
  `eo.with_dynamic_watchdog || eo.allow_runtime_query_interrupt`. The `and $0x3f` +
  `test $1,%al` byte pattern matches exactly.
- `dynamic_watchdog` IS exported in the host binary's .dynsym (nm verified) yet the
  JIT resolves it to 0. Swapping in the pristine install-mapalg bc files
  (RuntimeFunctions/H3/Geos/DGGS/ast/heavydbTypes.h) does NOT fix it — the breakage
  is host-binary-level, not bitcode. install-mapalg's older binary is healthy with
  the same codegen logic, so this is a regression in current-build symbol resolution
  (MCJIT/RuntimeDyld host lookup) — suspects: LLVM/toolchain drift in the deps image,
  link-flag divergence, or worktree host-side changes. The hand-built-DGGSRuntime.bc
  correlation in the earlier repro was likely coincidental/misattributed.
- Interrupt flags default TRUE (`g_enable_runtime_query_interrupt`,
  `g_enable_non_kernel_time_query_interrupt`), so every query emits the call.
- **WORKAROUND (validated)**: launch with `--enable-runtime-query-interrupt=false
  --enable-non-kernel-time-query-interrupt=false --enable-dynamic-watchdog=false`
  — no watchdog call emitted, queries run green. Watchdog/interrupt capability is
  lost until the symbol-resolution regression is fixed.
- Note: allocate_varlen_buffer + register_buffer_with_executor_rsm are also
  host-resolved symbols on the array-output path — same resolution mechanism — so
  varlen/array output through JIT is suspect under the same regression even with the
  workaround. Not yet isolated.

### BLOCKER 2 RESOLVED (2026-12-02 late): cursor inputs were never broken — computed expressions in cursor deliver 0 rows, bare columns work

The "runtime-library cursor lane broken upstream" theory was WRONG. Actual mechanics,
confirmed by white-box read of TableFunctionCompilationContext/ExecutionContext and
live testing:

- Host marshaling of cursor inputs only handles inputs that are bare
  `Analyzer::ColumnVar`s. A cursor input written as a computed expression (e.g.
  `CAST(veg AS FLOAT[])`) falls into the literal/expression path and marshals as a
  ZERO-row input — no error, the TF just sees size-0 columns (diagnostic patch proved:
  even the scalar bigint column read size 0 when other inputs were expressions).
- `tf_compute_dwell_times` (compile-time cursor TF) executes correctly, and
  `gpu_tile_chain` over a materialized table with bare columns
  `CURSOR(SELECT tile_id, veg, slope FROM mapalg2)` returns COUNT=64 — i.e. the FULL
  pipeline executed: cursor scan, array column marshaling into the dlopened module,
  batched [B,N] torch tensor construction, JSON op-graph evaluation on libtorch,
  output allocation. **The prototype's core integration risk is retired.**
- Practical rule: materialize any casts first (CTAS), then use bare columns in the
  cursor. This is a host-side limitation worth documenting/fixing upstream, not a
  torch problem.

### BLOCKER 1 refined (2026-12-02 late): broad JIT host-symbol regression — plain array reads crash too, deps image exonerated

- The regression is NOT specific to dynamic_watchdog. On the broken build
  (cc448b9a7 + dirty tree), `SELECT veg[1] FROM mapalg2 LIMIT 2` — a plain array
  read with no TF involved — SIGSEGVs the server with the same signature (null
  call inside the JITed scan kernel). Even `CARDINALITY` of a TF output array
  crashes. Any kernel path needing host-resolved helpers dies.
- Same queries pass on the 2026-12-01 install-lerc-test binary (392be69143) with
  DEFAULT flags (watchdog enabled) — that build is healthy.
- **Deps image exonerated**: both healthy and broken installs report identical deps
  version (SUFFIX 20261121). The regression is in tree differences, not toolchain.
- Committed diff 392be69143→HEAD is tiny and geo/import-only (12 files, nothing in
  codegen execution machinery); dirty tree files are the remaining suspects — though
  none obviously explains a global host-symbol resolution failure, so a clean
  rebuild experiment is the decisive test.
- IMPORTANT negative: `--torch-lib-path` and the entire RuntimeLibManager/libtorch
  glue are ABSENT from the 392be69143 healthy build — the torch runtime-TF loading
  machinery exists only in the newer lineage. Transplanting libTorchTableFunctions.so
  into the healthy install cannot work (verified: module never loads, no registration).
- REBUILD RESULT (2026-12-02 late): clean HEAD + torch prototype is HEALTHY.
  `select 1` with watchdog/interrupt at defaults, plain array reads, and the full
  gpu_tile_chain pipeline all pass. **The JIT host-symbol regression is caused by
  the stashed geo-WIP dirty files, not the committed tree, not the deps image.**
  The culprit is one (or more) of the 13 stashed files — bisected further below.

### JIT REGRESSION ROOT-CAUSED (2026-12-02 late): dirty DGGSRuntime.bc, polluted with host C++ runtime artifacts

Bisect method: copied the dirty-build bc files into the VALIDATED clean install
piecewise — no rebuilds needed. Results:

- dirty DGGSRuntime.bc + dirty H3Runtime.bc in the clean install: `select 1` crashes.
- dirty DGGSRuntime.bc ALONE (clean H3): `select 1` crashes. Sufficient to reproduce.
- clean bc restored: instance healthy again. The host-side dirty files
  (ExtensionsIR/RelAlgExecutor/TargetExprBuilder/etc.) are thereby EXONERATED —
  the regression is entirely in the bitcode lane.

Symbol-level comparison (llvm-nm in deps container):

- CLEAN DGGSRuntime.bc (27.8KB, 29 syms): pure compute — A5/S2 boundary UDFs +
  a5bd math internals. Zero host-runtime references.
- DIRTY DGGSRuntime.bc (40.4KB, 53 syms): adds (a) array_f32_* mapalg UDFs
  (intentional — implemented in DGGSRuntime.cpp "because DGGSRuntime.bc is a proven
  JIT-loaded bitcode module"), and (b) host C++ runtime pollution:
  WEAK definitions of StringDictionary::canary_buffer + guard var, ios_base::Init /
  __ioinit / __cxa_atexit / __cxa_guard_* static-init machinery, plus UNDEFINED refs
  to allocate_varlen_buffer, heavyai::get_page_size, abort, and the
  string_dictionary::CanaryBuffer destructor.
- Upstream RuntimeFunctions.bc (676 syms, includes array-returning UDFs) has ZERO
  such pollution and does not reference allocate_varlen_buffer at all — upstream
  array extension functions allocate through the caller-provided buffer protocol,
  not host services.

Mechanism: with the polluted bc linked into every query module, host externs
resolve to null (movabs $0; call *%rax — verified at the dynamic_watchdog check)
and/or the module-local weak canary and static-init artifacts corrupt the varlen
allocation contract. Exact LLVM-internal causation not pinned further — not needed
for the fix.

FIX DIRECTION for the geo WIP: do NOT implement the array UDFs inside
DGGSRuntime.cpp with host-style allocation. Either (a) implement them in the
canonical extension-function runtime lane the way upstream array UDFs work
(heavydbTypes.h Array<T> contract, caller-provided buffers, no host service
references — the pattern visible in RuntimeFunctions.bc), or (b) if they must ride
DGGSRuntime.bc, keep the compilation unit free of host header chains that pull
StringDictionary/iostream/cxa statics — no allocate_varlen_buffer, no get_page_size,
no abort references in device bitcode. Test method for any candidate fix:
llvm-nm the produced bc — zero canary/ios/cxa symbols is the acceptance gate,
then the `select 1` + array-read smoke test.

### FOCAL/SURFACE EXTENSION — VALIDATED (2026-12-02 late), Tomlin terminology adopted

Terminology now follows Dana Tomlin, "Geographic Information Systems and
Cartographic Modeling" (1990): a LAYER is the logical raster; tiles are an
invisible storage detail. Op classes: local (per-cell), focal (neighborhood
window), global (whole-layer statistics), surface (slope/aspect). The op-graph
JSON is documented as a serialized cartographic model.

Signature change (breaking, deliberate): cursor is now
(tile_id, tile_row, tile_col, tiles, tiles2) — all BIGINT ids/coords materialized.
Tiles must be square (perfect-square array length).

Implemented + validated on smoke (install-torch-clean, port 46274, 8x8 tiles of
256x256 from mapalg_tiles.parquet, oracle = continuous-mosaic numpy):

- focal_mean radius 1: 64/64 tiles, worst rel err 6.3e-07 (float32 epsilon).
  CRUCIALLY this proves cross-tile correctness: edge cells of interior tiles
  read neighbor-tile values through the reassembled mosaic, not zero/halo-stripped
  approximations. Raster-edge windows shrink (cells outside the layer excluded),
  matching gdaldem boundary semantics; nodata holes/missing tiles are masked out
  via masked convolution (conv(data*mask)/conv(mask)).
- slope (Horn's method, cellsize param, degrees default): 64/64 tiles PASS at
  5e-4 degrees abs, with 8188 NaN positions at raster-boundary windows agreeing
  exactly (full-window-validity rule: any nodata/missing neighbor -> nodata).
- focal_sum/min/max/std implemented by the same masked-conv machinery
  (max/min via +-inf fill + max_pool2d); not yet oracle-validated individually.
- SEMANTIC CORRECTION (Tomlin global ops): normalize01/rescale are now
  LAYER-WIDE (extrema across the whole batch-as-layer), not per-tile. Per-tile
  normalization was a tiling artifact, not map algebra. Validated: worst rel
  err 5.4e-07 vs layer-wide oracle. The earlier per-tile oracle result is
  superseded — SQL/UDF chains cannot express layer-wide stats in one pass,
  which is precisely the value of the TF lane.
- Tomlin-aligned op names added: local_sum/difference/product/ratio,
  local_scale/local_offset (short add/sub/mul/div/scale/offset remain as aliases).
- Architecture note: focal ops convert tile-space [B,N] <-> mosaic inside the
  executor per op (reassemble -> conv2d -> re-tile). Correct but reassembles per
  focal op; chained focal chains should hoist the conversion — future optimization.
  Missing tiles become NaN holes in the mosaic (sparse rasters work naturally).
- Deferred: aspect (kernels in place, compass-convention decision needed),
  zonal operations (need a zone layer input), focal_median (per-window quantile
  does not vectorize cleanly), nodata-sentinelled input cells (in-array nulls
  currently assumed absent; NaN-pattern sentinels would flow through the masks
  correctly but untested).

### REAL-DEM VALIDATION PASS (2026-12-02 late): terrain-plausible numerics confirmed

Validation moved off synthetic veg/slope arrays onto real terrain: /tmp/n2_dem_uc.tif
(uint16 DEM, elevations 100-2158m) — high-variance 2048x2048 crop at (4096,6144),
re-tiled 8x8x256x256 into /tmp/dem_tiles.parquet, loaded as dem/dem3 on port 46274.
cellsize=30m for slope.

- focal_mean radius 1 on real DEM: 64/64 tiles PASS, worst rel err 4.4e-07.
- slope (Horn) on real DEM: 64/64 tiles PASS — worst ABS err 0.00024 degrees,
  worst rel err 1.9e-4 on slopes >1 degree. Terrain-plausible output stats:
  mean slope 18.90 deg (TF and oracle agree exactly), max 51.1 deg — consistent
  with the crop's mountainous elevation variance.
- Tolerance lesson: relative error is meaningless for near-zero slopes on flat
  terrain (rel err hit 1e5 on cells where both outputs were ~1e-6 degrees);
  slope validation must use absolute-degrees tolerance or magnitude-gated relative.
- rasterio pip-installed userland on smoke for DEM reading (no osgeo in deps image);
  gdalinfo absent from deps container PATH.

### VALIDATION PASS (2026-12-02 late): gpu_tile_chain numerically correct end-to-end

- Deployment: ~/install-torch-clean on smoke, port 46274, launcher
  /tmp/start-clean-tf.sh (torch loaded, dev TFs on, interrupt/watchdog at DEFAULTS).
  Data: mapalg + mapalg2 (64 rows) in /tmp/torchtf-data.
- Oracle: numpy normalize01(veg)+normalize01(slope) rescale 0-5 per tile vs TF output
  for all 64 tiles: **64/64 checked, worst abs err 1.7e-06 (float32 noise), PASS.**
- Op-graph: [{"id":"na","op":"normalize01","input":"a"},{"id":"nb","op":"normalize01",
  "input":"b"},{"id":"s","op":"add","inputs":["na","nb"]},{"id":"out","op":"rescale",
  "input":"s","min":0,"max":5}]
- Pipeline proven: cursor scan -> array marshaling into dlopened module -> batched
  [B,N] torch tensors -> JSON op-graph evaluation -> varlen array output -> SQL
  extraction of full arrays. All with stock watchdog flags.
- Build/deploy notes: clean HEAD required a one-line a5dev->a5bd namespace sed in
  DGGSRuntime.cpp (HEAD commit is inconsistent mid-rename; the dirty WIP had the fix).
  The dev.sh build script's --torch cmake configure fails fresh find_package(Torch)
  in-container for not-yet-understood reasons although paths resolve; workaround that
  worked: warm the cache by running cmake manually in the same docker mounts, then
  run make directly in-container. build-render artifacts are clean-tree-built; the
  working tree has since been restored to the user's full WIP (stash popped, backup
  at /tmp/wip-backup-20261202.patch).
- Next steps queued: file-level bisect of the JIT regression in the WIP; focal-stats/
  slope mosaic-conv extension design (documented in session); maraathi CUDA libtorch
  build; benchmark vs positions-join SQL and array-UDF chain.

### Ledger process notes

- pkill self-match footgun: any `pkill -f <pattern>` inside an ssh one-liner whose
  own cmdline contains the pattern kills the invoking shell (exit 255, silent
  partial execution). Assemble the pattern ("torchtf""-data") or use pidfiles.
  Cost several cycles this session.
- gdb works on smoke after `sudo apt-get install gdb`; use the UNSTRIPPED binary
  ~/heavydb/build-render/bin/heavydb copied into the install as bin/heavydb.debug.
  JIT symbols register via the gdb JIT interface (query_group_by_template resolves);
  `disassemble` needs explicit address ranges, `$pc` doesn't follow `frame N`.
- COPY parquet needs `WITH (source_type='parquet_file')` or it parses as CSV
  Multi-statement input can confuse heavysql parsing — run DDL/COPY as single
  statements. In this build `--http-binary-port` also needs a unique value per
  instance (default 6276 collides).
  ("Unable to trim quotes").
- TF output column named `result` IS a calcite reserved word — must double-quote
  in SQL (`"result"[1]`). Consider renaming the output column in the next rev.
- Instance state: port 46274 running install-torch-tf WITH torch loaded + interrupt
  workaround flags; mapalg table loaded (64 rows); validation harness
  /tmp/test_gpu_tile_chain.py + /tmp/tfq*.sql on smoke.

## 2026-12-03 — Maraathi CUDA deployment: GPU execution working for elementwise ops; conv/cudnn path crashes (isolated)

### Deployment pipeline (solved)
- Direct maraathi→smoke rsync pull works at **85MB/s** (vs ~400KB/s through mac relay — 200×): maraathi has firescore_keypair at ~/.ssh/firescore_keypair.pem, pulls from ubuntu@3.93.54.114. Never pipe through the mac.
- Install + data dir (/tmp/torchtf-data) copied; data dir transfers fine with server offline (rsync of sparse files expands 355M→4.7G, harmless).
- libtorch 2.5.1+cu121 downloaded directly on maraathi to ~/torch-cuda/libtorch. CUDA TF module rebuilt on smoke against cu121 torch (needs extra docker mount + purging stale CPU-torch cmake cache entries); -DHAVE_CUDA_TORCH confirmed in module flags.
- CUDA compute verified standalone on maraathi (nvcc kernel test + libtorch C++ test, device0 RTX 4090 cc 8.9) despite nvidia-smi NVML mismatch.

### Traps hit (each cost time)
1. **Port collision**: pre-existing lerc heavydb on maraathi owns 6274 — queries silently hit the WRONG server (explained "dem3 not found" + "gpu_tile_chain not supported" red herrings). Torch instance now on **7274** (launcher /tmp/restart-maraathi-tf.sh, data /home/mike/torchtf-data, ~/install-torch-clean).
2. **LLVM startup crash — NOT torch/nvrtc**: `use-dbg-addr registered more than once` abort is system libLLVM-15 pulled in by the **mesa/vulkan rendering stack** clashing with heavydb's embedded LLVM. nvrtc was a red herring (it does carry the only use-dbg-addr among torch libs, but nothing DT_NEEDEDs it). Fix: **`--rendering=0`**. The nvrtc deepbind shim was unnecessary and is removed.
3. libtorch cpp linking needs `-Wl,--no-as-needed ... -ltorch_cuda` or the linker drops CUDA kernel registration ("aten::empty not available for CUDA" error).
4. gdb attach blocked by yama ptrace_scope (no passwordless sudo).

### Current status: partial GPU validation
- **use_gpu=true WORKS for elementwise ops**: `local_scale` count=64 over dem3, server survives — full CUDA round trip inside heavydb proven.
- **conv-based ops (focal_mean, slope) crash the server with use_gpu=true**: `free(): invalid pointer` heap corruption during execution. CPU path (use_gpu=false) fully works on maraathi (count=64).
- **torch-side exonerated**: standalone harness replicating heavydb's exact pattern (dlopen libtorch RTLD_DEEPBIND+GLOBAL, dlopen torch-dependent module, CUDA compute in worker pthread, conv2d on 2048² mosaic, matmul for cublas) — ALL PASS. The interference is intrinsic to the heavydb process.
- heavydb links libcuda.so.1 (driver API) directly even in --cpu-only mode; duplicate-context interaction is the leading untested theory. Second theory: cudnn workspace allocation colliding with GPU memory pressure from production processes.
- Next steps: (a) get crash backtrace via core dump (ulimit -c in launcher, core_pattern=core) — gdb-as-launcher orchestration kept failing over ssh; (b) test cudnn-disabled path (torch.backends.cudnn.enabled=false equivalent in module, or conv via unfold+matmul); (c) test with production GPU procs paused if user permits.

### RESOLVED 2026-12-03: conv-GPU crash root-caused and fixed; full GPU validation PASS

**Root cause** (core-dump backtrace, thread 2): crash inside `cudnnCreate` → cudnn lazily dlopens `libcudnn_graph.so.9` → its static initializer (`GPVar` env parsing) dies in `free(): invalid pointer`. Mechanism: heavydb exports **205,991 dynamic symbols** including its statically-linked libstdc++ operator new/delete (`_Znam`, `_ZdaPv`). Every dlopened library binds those interposing symbols; cudnn 9's initializer mixes them with its own libstdc++ expectations → heap corruption on first cudnn use. Explains everything: elementwise ops (no cudnn) worked, conv ops crashed, standalone harness (no interposing exports) was clean.

**Fix**: disable cudnn in the module — `at::globalContext().setUserEnabledCuDNN(false)` when use_gpu (GpuTileChainTableFunctions.cpp, in tree on smoke). torch falls back to native CUDA conv (im2col+gemm). Adequate for small fixed stencils; revisit only if large-kernel perf matters. Upstream-correct fix would be visibility-hidden libstdc++ in heavydb linking — out of scope.

**Validation**: GPU-vs-CPU slope over dem3 (real DEM, 64 tiles): **64/64 tiles pass, worst abs diff 0.000234°, zero NaN-position mismatches** — same magnitude as CPU-vs-oracle float noise. Since CPU path is oracle-validated (worst 0.00024° vs numpy), GPU execution is transitively oracle-correct.

**Operational notes**: tmux is the reliable launcher (`tmux new-session -d -s hdb "/tmp/restart-maraathi-tf.sh"`) — setsid+nohup over ssh silently drops ~half the time. heavysql array output is pipe-delimited with header row. gdb postmortem works: ulimit -c unlimited in launcher, core lands in cwd (5.8GB — delete core.1120190 when done).

## 2026-12-03 — Three-lane raster-algebra benchmark (maraathi, dem3: 64 tiles x 65536 cells = 4.19M cells, 48-core CPU + RTX 4090)

### Methodology notes
- COUNT(*) over SQL subqueries lets heavydb skip expression evaluation — all SQL lanes measured with SUM forcing per-row evaluation.
- SQL lanes use positions-join (dem3 x series cartesian scan, per-element array indexing).
- Array-UDF lane NOT benchmarked: WIP bitcode pollution unfixed (udf lane crashes). Deferred.

### Results (min of 3 runs)

| lane | time | semantics |
|---|---|---|
| sql-elem-compute | 0.24s | correct math, but per-position ROWS not tiles, stats precomputed |
| sql-stats-prepass | +0.21s | layer-wide stats SQL needs for correctness (true cost 0.45s) |
| **tf-gpu-elem** | 0.50s | correct, layer-wide stats included, per-tile arrays out |
| tf-cpu-elem | 0.50s | same |
| sql-focal-intile-only | 0.33s | **WRONG at tile edges** (no cross-tile reads), rows not tiles |
| **tf-gpu-focal** | 0.49s | correct cross-tile focal |
| tf-cpu-focal | 0.59s | same |
| tf-gpu-elem-extract-all | 2.48s | full text extraction of 64x65536 output arrays (~250MB text) |

### Chain-depth scaling (the decisive architectural result)

| chain | gpu | cpu |
|---|---|---|
| 1-stage focal | 0.49s | 0.59s |
| 2-stage (focal then slope-of-smoothed) | 0.50s | 0.81s |
| 4-stage (2 focal + slope + normalize01) | 0.52s | 0.96s |

GPU TF cost is flat in chain depth (fixed marshaling overhead dominates at this scale). CPU TF scales mildly. **SQL positions-join CANNOT EXPRESS multi-stage focal at all**: stage-2 focal needs stage-1 output as an indexable array, which pure-SQL position scans cannot materialize. This is an expressivity gap, not a performance gap.

### Honest conclusions
1. heavydb's JIT positions-join scan is genuinely fast for in-tile work (48 cores, cache-friendly stride-1 access) — the naive "SQL too slow for raster" claim is dead for single-pass elementwise/in-tile-focal.
2. TF wins decisively on: (a) cross-tile correctness (SQL focal is wrong at interior tile edges; correct version needs guard-cell retile preprocessing or 8-way self-joins — strictly more expensive and monstrous SQL); (b) chain composability (multi-stage focal inexpressible in SQL); (c) output shape (per-tile arrays vs per-position rows — reassembling arrays from positions has no practical SQL path).
3. GPU vs CPU inside TF nearly identical at 4.2M cells — workload too small to amortize; GPU advantage visible in chain depth flatness already and expected to grow with raster size.
4. TF cost centers: extraction (2.48s for full text pull) dominates compute (0.5s) — in-database consumers avoid it; worth a binary/arrow output path investigation.

## 268M-cell scale validation (16384² real DEM, LA basin, 2m, 4096 tiles) — 2026-12-03

- Shifted-sum focal/slope rewrite VALIDATED at scale: GPU focal ops survive 268M cells, server RSS flat ~1GB (previously: 22GB core/RSS exhaustion via im2col). Equivalence vs conv2d reference: 64/64 tiles exact.
- Benchmark: elementwise cpu 20.61/gpu 21.14s; focal cpu 25.57/gpu 21.00s; firemodel 3-op chain cpu 46.86/gpu ~21.3s. GPU flat in chain depth (21.1->21.3s for 1->3 ops); CPU linear (+26s). GPU 2.2x faster on chain.
- CPU/GPU numerics agree exactly at scale (elementwise sum 9260874, focal 4630880 both lanes).
- Bottleneck now marshaling: ~20s floor = cursor scan + thrift transfer of 4096x65536-float arrays. Compute is the minority cost on GPU. Optimization targets: batched binary transfer, device residency, in-DB output consumption.
- GPU firemodel lane hit NVML driver-API error at teardown/reduction — torch NVML calls fail on maraathi's known 595.84/595.99 NVML mismatch. Compute correct; needs torch nvml-avoidance patch or driver fix (user decision, requires reboot).
- Data pipeline solved: parquet -> thrift binary columnar load (load_table_binary_columnar), 4096 tiles/1GB arrays in 27.8s. heavydb arrow import does NOT support array columns (Importer.cpp:979 kARRAY throws); COPY is text-only. /tmp on maraathi was wiped mid-session — parquet staged at ~/la_tiles_full.parquet, loader /tmp/load_col.py, venv /tmp/tfvenv (system pandas broken, do not use).
- Op-graph grammar: nodes require string id + input/inputs references; inputs 'tiles'/'tiles2'. Output cols tile_id/result only (result is reserved - quote it).
- GPU firemodel chain rerun clean: completes end-to-end at 268M cells, result nan (correct edge-NaN propagation, matches CPU). Two timed runs incl. client startup: 30.9s/29.5s vs CPU 46.9s query-time. NVML error was one-time lazy-init flake, not deterministic — no patch needed.

## Marshaling floor decomposition — measured 2026-12-03

KEY FINDING: the ~20s floor is ENTIRELY TF-boundary marshaling, not storage scan:
- raw scan of full veg array column (268M floats, 1GB): 0.17s — heavydb storage scan is 6000x faster than the TF path
- TF cost is strictly linear in data volume: 1024 tiles = 5.4s vs 4096 tiles = ~21s (exactly 4x)
- effective marshaling throughput ~100MB/s — memcpy class of cost running at 1/50th of memory bandwidth: per-row Array allocation + copy overhead in the cursor-to-TF path (and again on output egress)
- tiles2 duplication: benchmark queries alias veg as slope, potentially marshaling the same 1GB twice; firemodel graphs never reference tiles2 — eliminating duplicate transfer is a zero-code-change win if heavydb copies aliased columns

Fix directions (heavydb internals, requires rebuild cycles):
1. Profile the cursor-to-Column<Array<float>> materialization in the execution engine: bulk-transfer contiguous varlen array storage instead of per-row allocation+copy
2. Same for output egress: output_result.getItem + memcpy per row
3. Architectural: device residency — keep tile tensors on GPU across queries (TF module is a persistent shared lib), invalidate by table version. Eliminates input transfer entirely for repeated analytics on same layer
4. In-DB consumption: when TF output feeds another TF or aggregation directly, skip text/array round-trip materialization

## Cheap correctness/efficiency checks — results 2026-12-03

1. ALIAS DOUBLE-MARSHAL: cursor(veg,veg) costs same as cursor(veg,slope-distinct) — 5.18s vs 5.42s/1024 tiles. No dedup, no penalty: cost is per-column marshaling regardless. KEY DECOMPOSITION: same query with length-1 dummy slope arrays fails validation (input arrays inconsistent element counts, GpuTileChainTableFunctions.cpp:424) but timing before failure = 2.06s vs 5.42s — marshaling the second full array column costs ~3.4s/1024tiles. WIN AVAILABLE: chains not referencing tiles2 pay 2x input marshaling for nothing; fix = relax tiles2 shape validation when graph never references tiles2 (small TF module change).
2. NaN SENTINELS DO NOT SURVIVE INGESTION: NaN-injected arrays loaded via thrift binary columnar come back as real values (veg[25700]=2012 not nan on probe_nan tile 36). NaN never enters the system through this load path — sentinel-propagation semantics inside focal ops are untestable until ingestion preserves NaN. Consequence: if source rasters use NaN nodata, the import path silently corrupts them into arbitrary values — nodata must be handled BEFORE heavydb ingestion (pre-mask to a real-valued sentinel or use heavydb array-nulls). Needs investigation of where NaN is stripped (thrift encode vs heavydb import sanitize).

## Array-UDF bitcode pollution fix — PARTIAL, major progress (2026-12-03)

DONE: array_f32_* UDFs moved out of DGGSRuntime.cpp into new QueryEngine/ArrayRuntime.cpp (minimal includes). CMake updated: DGGSRuntime.bc now built by compiling both TUs separately + llvm-link (find_program llvm_link_cmd added). DGGSRuntime.cpp array section deleted (backup /tmp/DGGSRuntime.cpp.bak on smoke). Root causes identified: (1) heavydbTypes.h include chain -> InlineNullValues.h -> Logger.h -> sstream drags iostream static-init machinery; (2) InlineNullValues.h:67 has a live assert(false) in the NO_BOOST branch of inline_fp_null_value primary template, instantiating __assert_fail host machinery whenever Array accessors instantiate. -DNDEBUG removes assert refs but canary/ioinit weak defs persist — emission is instantiation-dependent in ways not fully isolated (individual probes compile clean; full file doesn't).

STATE: combined bc (DGGS clean + ArrayRuntime NDEBUG-compiled, llvm-linked) DEPLOYED on smoke validated instance port 46274. GATE RESULTS: select 1 = GREEN (previously crashed server at startup/query). Array UDF call (array_f32_max) = server crash, execution-time.

REMAINING ROOT CAUSE (identified, unimplemented): NativeCodegen.cpp AutoTrackBuffersInRuntimeIR only auto-registers allocated varlen buffers when the module carries `manage_memory_buffer` metadata flag == 1. Nothing in the tree sets this flag. Without registration the Array allocation contract breaks at execution. FIX DIRECTIONS: (a) inject module flag post-compile — llvm.module.flags metadata, needs opt/cpp bitcode post-processing step in CMake; (b) examine how upstream test extension UDF bitcode carries the flag (check ExtensionsTesting or test harness bc build); (c) alternatively implement array UDFs to write into caller-provided output buffers if the engine protocol supports it. ALSO note: the host binary exports allocate_varlen_buffer and register_buffer_with_executor_rsm, so resolution is not the issue — the tracking metadata is.

Instance currently running the improved bc: basic queries fine, array UDFs crash — strictly better than prior state (everything crashed). Restore file if needed: /tmp/DGGSRuntime.bc.clean-backup on smoke.

## RESUME STATE — array-UDF bitcode fix mid-flight (2026-12-03 end of session)

EXACT POSITION: array_f32 UDF crash at execution time being root-caused. All infrastructure in place for fast iteration (~5 min/cycle).

### Files changed (on smoke, in /home/ubuntu/heavydb tree)
- NEW QueryEngine/ArrayRuntime.cpp — 7 array_f32 UDFs, minimal includes. ORDER MATTERS NOT for pollution; pollution arises from instantiation patterns (see below).
- DGGSRuntime.cpp — array section deleted (lines 227-375), backup at /tmp/DGGSRuntime.cpp.bak on smoke.
- QueryEngine/CMakeLists.txt — DGGSRuntime.bc now built by compiling DGGSRuntime.cpp + ArrayRuntime.cpp separately then llvm-link (find_program llvm_link_cmd added). UNTESTED as a full build — manual compile used for iteration instead.
- edit script /tmp/edit_cmake.py on both hosts.

### Manual iteration cycle (proven, use this)
- docker container `arrbc` on smoke: heavydb-deps image, /src = heavydb tree, llvm at /usr/local/mapd-deps/bin/
- compile: clang++ -DNO_BOOST -DNDEBUG -std=c++17 -O3 -c -emit-llvm -I /src -Qy -o arr.bc /src/QueryEngine/ArrayRuntime.cpp
- inject manage_memory_buffer flag: llvm-dis → add `!N = !{i32 1, !"manage_memory_buffer", i32 1}` to module flags (use max metadata id+1, see /tmp/inject3.sh) → llvm-as. VERIFIED flag survives llvm-link.
- link: llvm-link DGGSRuntime.bc.only arr_flagged.bc -o final; deploy: cp to /home/ubuntu/install-torch-clean/QueryEngine/DGGSRuntime.bc; restart: bash /tmp/restart-torchtf.sh; launcher detail in /tmp/start-torchtf.sh (port 46274, torch flags).
- backup of clean original bc: /tmp/DGGSRuntime.bc.clean-backup on smoke.

### Test results so far
- select 1: GREEN with new bc (was server-crash before fix)
- array_f32_max(veg) query: CRASHES server (execution-time). With AND without the manage_memory_buffer flag — flag didn't fix it. Log line "Found manage_memory_buffer metadata" NEVER appears (count 0 in INFO log) — either flag lost in query-module link or machinery not invoked.
- gdb evidence collection IN FLIGHT: /tmp/gdbtest.sh on smoke orchestrates gdb-batch server + delayed query; output /tmp/gdbcrash.log — LAST ACTION WAS READING THIS, it was empty/incomplete when session ended. CHECK IT FIRST.

### Key architecture facts learned (don't re-derive)
- allocate_varlen_buffer is designed JIT machinery: NativeCodegen.cpp:2413-2448 auto-tracks allocations IF module has manage_memory_buffer=1 flag, injecting register_buffer_with_executor_rsm calls.
- upstream udf_sample.cpp array functions only READ arrays — upstream has NO array-returning scalar UDF in bitcode as reference.
- GeosRuntime.bc has ZERO manage_memory refs — geos uses malloc/free directly inside bitcode (line 36: free(p)). malloc/free resolve to host at JIT time. THE GEOS PATTERN IS THE PROVEN-WORKING VARLEN PATTERN IN THIS CODEBASE.
- STRONG CANDIDATE FIX if flag path dead-ends: bypass allocate_varlen_buffer — allocate output arrays with malloc directly in the UDFs (or patch Array constructor semantics), following GeosRuntime. Risk: memory ownership/leak contract needs the engine to copy out results — verify how engine treats returned Array memory.
- pollution facts: InlineNullValues.h:67 live assert(false) in NO_BOOST branch instantiates __assert_fail host machinery; heavydbTypes.h chain pulls Logger.h/sstream. -DNDEBUG kills assert refs but canary/ioinit weak defs persist. Individual function probes compile CLEAN (t4/t7/t8/t10/t11 tests in container /tmp/) — pollution is emergent, mechanism not fully isolated. NOTE: pollution may be a red herring for the execution crash — crash happens even in basic execution path.

### Instance state
- smoke port 46274: install-torch-clean, data /tmp/torchtf-data (dem3 tables), currently possibly down or under gdb. Restart: bash /tmp/restart-torchtf.sh.
- maraathi port 7274: tmux session hdb, launcher /tmp/restart-maraathi-tf.sh, data /home/mike/torchtf-data — torch TF scale work COMPLETE and validated (see prior entries). dem4096t 4096 tiles loaded. NOTE: /tmp on maraathi got wiped once — harness copies: scale_bench.py, load_col.py, cheap_checks.py, nan_check.py all in /tmp (may be gone); parquet at ~/la_tiles_full.parquet; venv /tmp/tfvenv.

## Array-UDF bitcode fix — session 2 status (2026-12-03 late): pollution SOLVED, dispatch crash remains

COMPLETED:
- Zero-pollution bitcode achieved: `llvm-extract -func=<each array_f32_*>` on the compiled ArrayRuntime.bc yields a surgical-clean module — 8 symbols, 0 canary/ios/cxa, single undef `allocate_varlen_buffer` (the designed JIT service). THIS IS THE TEMPLATE for the bc pipeline.
- `manage_memory_buffer` module flag: injected via llvm-dis→edit→llvm-as (add `!N = !{i32 1, !"manage_memory_buffer", i32 1}` + extend !llvm.module.flags list; use max-metadata-id+1 to avoid collisions). Flag SURVIVES llvm-link. Whether it does anything useful is unverified — flag-present bc crashed identically to flag-absent.
- ExtensionFunctions.ast was STALE in the install — regenerated manually (clang ast-dump + parse_ast.py in deps container, no full build needed): 7 array_f32 registrations now present. Deployed at install-torch-clean/QueryEngine/ExtensionFunctions.ast.
- Registration vs implementation alignment verified: ast declares `array_f32_min 'float (const Array<float>&)'` — implementation reverted to const-ref params (by-value was tested and was WRONG vs registration).
- Include-order/isolation forensics: pollution is NOT from includes alone — t1-t11 probes (heavydbTypes.h, cmath/cstdint/cassert, single functions) all compile clean; the full file doesn't. InlineNullValues.h:67 has live assert in NO_BOOST branch — real but not the sole cause. llvm-extract sidesteps needing the definitive answer.

CURRENT FAILURE MODE: `select 1` GREEN; `select array_f32_min(veg)` → SIGSEGV ~1s into query (HeavyDB.cpp:304 "Interrupt signal (11)"). Scalar-returning min crashes identically to array-returning — NOT the buffer-allocation contract (min never allocates). gdb backtrace (from earlier polluted run): null call `0x0` inside query_group_by_template/multifrag kernel — JIT'd code calling an unresolved function pointer. Same signature class as original watchdog crash.

UNTESTED HYPOTHESES (in order):
1. UDF symbol resolution: EE lookup for `array_f32_min` in linked query module returns 0 despite bc exporting `T array_f32_min` — possibly optimization/visibility pruning in heavydb's optimize_ir stage (live_funcs analysis may not count extension-UDF externs as roots before calls emitted). Check: how rt_dggs_module functions get into the codegen'd query module's live set; compare against a KNOWN-WORKING extension UDF on this instance (is ANY registered extension UDF callable? e.g. an existing registered scalar — find one in ast and test; if all extension UDFs crash, it's systemic not our code).
2. The dggs bc module may not link into every query module — check Executor::extension_module_sources usage: which module kinds get linked per query, vs which contain the called UDF.
3. EXTENSION_NOINLINE linkage semantics: whether extern "C" linkage matches how codegen emits the call (name + calling convention).

TEST RECIPE (fast iteration ~5min/cycle): compile in arrbc container -> llvm-extract funcs -> llvm-link with /tmp/DGGSRuntime.bc.only -> docker cp out -> cp to install-torch-clean/QueryEngine/DGGSRuntime.bc -> bash /tmp/restart-torchtf.sh -> sleep 60 -> heavysql port 46274. Gates: select 1, then select array_f32_min(veg) from dem3 where tile_id=0 (expected ~1908 from probe data).
Running state: install-torch-clean has v4 bc (clean extracted + const-ref signatures + manage_memory flag via arr_v2c extraction — flag LOST in extraction? verify: llvm-dis | grep manage_memory). GDB launcher: /tmp/run-gdb.sh on smoke (tmux session gdbc).

## Marshaling floor fix — measured results (2026-12-03, smoke host session 3)

**Diagnosis confirmed + refined**: the ~15-16s floor (4096 tiles x 65536
floats, la4096) is INPUT-CURSOR columnarization, not output egress and not
memcpy. perf showed ~85% of query CPU in per-element boost::variant work
(variant::emplace_back 25.6%, destroy_content 20.3%, vector copy 18.4%)
inside `ResultSet::getRowAtNoTranslations` ->
`ColumnarResults::writeBackCell`. Mechanism: `CURSOR(SELECT ...)` inner
projection outputs ROW-wise, so `isDirectColumnarConversionPossible()`
returns false (row-output desc must be GroupBy*), forcing
`materializeAllColumnsThroughIteration` — 5 columns x 268M cells through
per-cell variants, single-threaded (row count 4096 < the 20000-row
`auto_parallel_row_count_threshold`, so parallel conversion never engaged
despite 268M elements of work). TF OUTPUT was already zero-copy: verbose
log shows `direct columnarization? True` on the TF-desc resultsets,
`False` only on the cursor input. Identical timing for 8-row vs 4096-row
projection confirms egress is irrelevant.

**Fix 1 — parallel-conversion gate (ColumnarResults.cpp)**: parallelize
when `entryCount >= 1024 && any target usesFlatBuffer()` — varlen
columnarization cost scales with element volume, not row count.
`parallel conversion? True` verified in VLOG on the direct=False
resultset.

**Fix 2 — tiles2 relaxation (GpuTileChainTableFunctions.cpp)**:
`op_graph_uses_tiles2()` parses the graph; when unreferenced, skips
null-check, length validation, host memcpy into tiles2_cpu, and device
transfer. Unparseable graphs conservatively count as using it. Lands the
ledger's direction-1 idea but the payoff is much smaller than estimated
(~0.35-1s of 15.2s, not 2x — the duplicated cursor-column marshal lives
upstream in the cursor fetch, which still materializes all 5 columns
regardless of graph references; the in-TF copy was the only removable
part at this layer).

**Measured** (isolated instance, tfserver on :47274, own data dir copy,
install-torch-clean with patched binary; baseline = same instance
unpatched, warm medians):
- single-input chain (normalize01->local_scale->rescale), 8-row proj:
  15.2s -> 6.9s (~2.2x)
- same, full 4096-row projection: 15.2s -> 6.85s (~2.2x)
- two-input chain (tiles2 referenced): 15.6s -> 7.85s (~2.0x)
- outputs byte-identical to baseline on sampled rows.

**Caveat — row-order scrambling**: parallel conversion assigns columnar
write slots by worker completion order (`row_idx.fetch_add`), so cursor
input rows arrive at the TF in a run-varying permutation. Spec-legal
without ORDER BY and safe for gpu_tile_chain (tile_row/tile_col-keyed
layout, positional output mapping), but observable (unordered result
order differs between runs) and it is the same bug class as the
CTAS/ITAS row-order scrambling fixed in the geo-literal tree
(741617d13). If any downstream TF assumes scan order, this gate exposes
it — audit before broadening further.

**Second witness to the array-UDF JIT dispatch crash** (session-2 entry
below): `SELECT COUNT(*) FROM TABLE(gpu_tile_chain(...))` SIGSEGVs
intermittently at `multifrag_query_hoisted_literals ->
query_group_by_template -> call 0x0` — same signature as the
array_f32_min crash. Occurred on a fresh instance's first query
(pid 661282, 2026-12-03 06:23, bt in /tmp/gdbcrash.log on smoke); the
identical query ran clean (16s) on a prior instance. Intermittent
first-compile JIT link failure — supports the unresolved-extern
hypothesis and suggests the hole is wider than extension-UDF dispatch.

**focal_oracle.py harness bug** (not a regression): its compare() uses
ABSOLUTE tol=1e-4 but mapalg veg values are ~4000-scale, so float32-eps
differences (~4e-7 relative, matching the validated 6.3e-7) flag all 64
tiles bad. slope path green (values are degrees-scale). Fix: relative
tolerance or tol scaled to data magnitude.

**Remaining marshaling upside**: parallel gate converts the 85% variant
cost from serial to shared-across-threads but doesn't remove it. The
structural fixes, in order: (a) Arrow-native varlen columns (see
phase3-4 A5 — eliminates the conversion entirely), (b) a bulk-copy
fast path for contiguous varlen source columns inside
materializeAllColumnsThroughIteration (source arrays are contiguous in
serialized_varlen_buffer_; per-column memcpy + offset fixup instead of
per-element variants).

## Array-UDF fix — RESOLVED (2026-12-03 ~07:35)

**The bitcode pollution fix is PROVEN working end-to-end** on a healthy binary
(install-mapalg, Dec-2 build, port 36274 on smoke):

| query | result | verdict |
|---|---|---|
| `a[1]` array read | 1.5 | OK |
| `array_f32_min(a)` | 1.5 | **bc UDF executes, correct** |
| `array_f32_max(a)` | 3.5 | OK |
| `array_f32_add(a,a)` | {3,5,7} | **alloc path correct** |
| `array_f32_normalize_local(a)` | {0,0.5,1} | **correct normalize** |
| `A5_LonLatToCell(...)` | 1836209157397544960 | host UDF fine |

**Root causes resolved**: (1) bitcode pollution → llvm-extract -func= surgical
pipeline in `arrbc` container (recipe in /tmp/extract.sh + /src/.arrwork/);
(2) stale ExtensionFunctions.ast → regenerated, deployed to both installs;
(3) manage_memory_buffer module flag → injected via llvm-dis/edit/llvm-as.

**The install-torch-clean crashes were a SEPARATE pre-existing regression** in
the 06:49 build of dirty-tree ~/heavydb (user's popped geo WIP + my edits):
plain `veg[1]` array reads crash on that binary with the PRISTINE bc —
not caused by, and not cured by, the bitcode work. Action: rebuild ~/heavydb
from a clean commit OR bisect which dirty file breaks array paths.
install-torch-tf (Dec-2 binary) is healthy but won't boot headless-CUDA;
install-mapalg is the healthy test host (launched: cuda-stubs LD path,
initheavy, port 36274, data /tmp/mapalg-test-data).

**Residual defect — scalar-arg UDFs return {}**: `array_f32_rescale(a,0,1)`
and `array_f32_affine(a,2,1)` (Array+float+float signatures) return null
arrays; array-only signatures (min/max/add/normalize_local) all correct.
Hypothesis: multi-arg marshaling misaligns the Array header so
in_arr.isNull() reads true → output marked null. Next: echo-UDF probe
returning the scalar arg to isolate marshaling vs codegen; possibly pass
scalars as DOUBLE (SQL literals are doubles) or drop `const`.

**Residual defect — indexing UDF results crashes**: `select
array_f32_add(a,a)[0], [1], [2]` → broken pipe (server segfault). Scalar
projection of UDF-produced arrays is broken; workaround: consume array
outputs whole or wrap in another UDF.

## Array-UDF residual defects — BOTH FIXED (2026-12-03 ~08:40)

**Defect 1 (scalar-arg UDFs return {}) — FIXED:** root cause was impl signatures
taking `Array<float>` by value while ast declares `const Array<float>&` — the
caller packs per the declared signature; by-value ABI corrupts multi-arg calls
(single-arg coincidentally worked). Fixed by aligning impl to const-ref —
committed in 678ab90b1. Verified: rescale→{0,0.5,1}, affine→{4,6,8},
normalize_global(a,1.5,3.5)→{0,0.5,1}. All 7 UDFs green on mapalg.

**Defect 2 (indexing UDF-produced arrays segfaults) — FIXED, and it was an
UPSTREAM bug:** `array_append(a,9)[2]` crashed identically on upstream's own
UDFs. Root cause: `codegenArrayAt` (ArrayIR.cpp) always emits
`array_at_*_checked(chunk_iter, row_pos, ...)` — the deferred ChunkIter
fetch convention — but a UDF result is a materialized `{elem*,i64,i8}` struct
(sret alloca), so the call dereferenced garbage.

Fix (QueryEngine/ArrayIR.cpp): when the array LV is a pointer-to-struct, read
{ptr,size,is_null} directly and emit a bounds+null guarded indexed load
(1-based semantics preserved: idx<1 or idx>size or is_null → null_val;
load kept dereferenceable via select to a dummy ptr — no branch needed).

Same root cause found in TWO more sites (nested UDF array args crashed
inside the callee — `array_buff/array_size/array_is_null` can't consume the
struct pointer either): fixed in QueryEngine/ExtensionsIR.cpp
(codegenFunctionOperCastArgs array branch + codegenFunctionOperNullArg
buffer branch — extract fields directly from the struct).

Verified end-to-end on fresh binary (upstream pr/parallel-varlen-columnarization
+ patches, smoke port 18274):
- array_append(ARRAY[1,2,3],9)[2] = 2   (was: server crash)
- array_append(...)[0],[5] = NULL,NULL (bounds semantics preserved)
- array_append(array_append(ARRAY[1,2,3],9),8) = {1,2,3,9,8} (nested UDF args)
- array_append(array_append(ARRAY[1,2,3],9),8)[5] = 8 (nested + index)

NOTE: CARDINALITY of a UDF array still throws "Unsupported type" — upstream's
deliberate guard, left in place (clean error, not a crash).

**NEW UNRELATED FINDING for the PR branch:** `pr/parallel-varlen-columnarization`
stack-smashes on plain array INSERT — `insert into t values (ARRAY[1,2,3])`
→ `InsertOrderFragmenter::createNewFragment` → __stack_chk_fail (gdb bt on
port-18274 log /tmp/udfidx-gdb.log). Varlen insert path on that branch is
broken — flag for the PR author before it lands.

Build-unblock fixes also in tree (dirty): GDAL 3.x CSLConstList constness
(Geospatial/GDAL.cpp+.h unpackMetadata/getMetadataString — ported from
geo-literal-src which already had it), GDALTableFunctions.hpp CreateField
warn_unused_result → CHECK_EQ(...,OGRERR_NONE) (same port),
Execute.cpp [[maybe_unused]] on anonymous-namespace helper whose call site
is compiled out on this branch.

## Upstream PR submitted (2026-12-04)

https://github.com/heavyai/heavydb/pull/958 — `fix/udf-array-result-indexing`
on fork mflaxman10/mapd-core, based on current upstream/master (1978cc2).

Contents: ArrayIR.cpp (+40), ExtensionsIR.cpp (+98/-22), Tests/ArrayTest.cpp
(+64: new `ArrayExtOpsEnv.UdfResultIndexing` test). Clean diff — geo WIP,
varlen-columnarization bits, GDAL/Execute.cpp build unblocks all excluded.

Built in worktree `/home/ubuntu/heavydb-prfix` on smoke (off upstream/master
5867ddd21); patch transferred via format-patch → shallow local fetch → push
(host has no GitHub push creds). Commit: 0a59e1f5d on host / 3514565 local.

Still on `~/heavydb` worktree as uncommitted diffs (PR source): ArrayIR.cpp,
ExtensionsIR.cpp. NOT in PR but dirty there: Execute.cpp `[[maybe_unused]]`,
GDAL const fixes (needed for GDAL 3.x builds — candidates for a separate PR),
user files S3Archive.cpp, LazyParquetChunkLoader.cpp, CopyParams.h, ParserNode.cpp.

## GDAL const-compat PR submitted (2026-12-04)

https://github.com/heavyai/heavydb/pull/967 — `fix/gdal-3x-const-metadata`
on fork mflaxman10/mapd-core, based on upstream/master (1978cc2).

Contents: Geospatial/GDAL.h + GDAL.cpp — `unpackMetadata`/`getMetadataString`
params `char**` → `CSLConstList` (compiles under both GDAL 2.x `char**` and
3.x `const char* const*` — literal const type would break 2.x; added
`#include <cpl_string.h>` to GDAL.h since it forward-declares GDAL types).
GDALTableFunctions.hpp — 3 `CreateField` calls wrapped in
`CHECK_EQ(..., OGRERR_NONE)` for `CPL_WARN_UNUSED_RESULT`.

Sourced from geo-literal-src (where the literal `const char* const*` fix
already lives) — upgraded to `CSLConstList` for upstream dual-version compat.
Worktree `/home/ubuntu/heavydb-prgdal` on smoke; commit f812bc994.

Note: the dirty working-tree GDAL fixes on `~/heavydb` were discarded when the
user switched `pr/parallel-varlen-columnarization` → geo branch (file is
identical on the geo branch, so nothing lost).

## PR review docs + repro added (2026-12-04)

Both PR bodies rewritten as self-contained review docs:
- PR 958: problem, heavysql before/after repro (crashes upstream's own
  array_append), gtest command, per-site root-cause table, fix mechanics,
  review notes (struct layout, LV-type detection, CARDINALITY out of scope)
- PR 967: compile-failure repro against GDAL 3.13 deps image with exact
  error text, CSLConstList dual-version rationale, remaining char** sites
  audited (GEOS typedef + TF options — unrelated)

## PR body standard retrofit (2026-12-04)

Audited all 21 open mflaxman10 PRs on heavyai/heavydb against the
"self-contained review docs + runnable before/after repro + exact gtest
command" standard (now codified in AGENTS.md — "Upstream PR body
standard"). 16 already met it; 5 were deficient and got reproduction
sections + gtest filters appended:

- #943 — detect_column_types S3 cred echo: thrift-call repro + honest
  "no automated coverage" note
- #947 — missing runtime builtin SIGSEGV: full DDL+INSERT+query repro
  (before: crash; after: clean error), GeospatialTest green-suite check
- #948 — ST_AsGeoJSON/GeometryType/Dimension/CoordDim: DDL+INSERT+expected
  outputs, `Tests/GeospatialTest --gtest_filter='*GeoJSONAndIntrospection*'`
- #949 — DE-9IM predicates: literal-WKT repro lines with expected bools,
  `Tests/GeospatialTest --gtest_filter='GeoSpatial.Math'`
- #950 — dashboard_state validation: thrift-call repro,
  `Tests/DashboardAndCustomExpressionTest --gtest_filter='DashboardBasicTest.RejectsInvalidDashboardState'`
