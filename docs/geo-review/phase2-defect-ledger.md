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
