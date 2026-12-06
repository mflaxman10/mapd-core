# Upstream contribution triage — 59-commit sand line

Scope: `git merge-base upstream/master HEAD` = `5867ddd2`; the integration
line (`feat/temp-geo-join-fixes` on `~/heavydb-cugeo-src`) is **59 commits**
ahead; upstream/heavydb has moved **6 commits** ahead since the fork.

Model: one long-lived **sand** integration branch holds everything;
upstream contributions go out as **per-fix `pr/` branches** cherry-picked
onto `upstream/master` — upstream review does not accept mega-branches.
`feat/geo-catalog-rpc` (heavydb-internal lineage) is a separate ancestry
and out of scope.

Priorities follow the phase-5 convention: P0 = correctness bugs upstream
can hit today; P1 = generic fixes whose trigger needs sand machinery, or
upstream-shaped feature bundles; P2 = build/tooling/test-infra;
S = sand-only (machinery upstream lacks — stays on the sand branch).

## P0 — upstream correctness fixes (cherry-pick first)

Generic bugs in upstream-owned files; each independently PR-able.

| Commit | Fix | Files | Notes |
|---|---|---|---|
| `7e0464043` | OFFSET+LIMIT silent row loss | RelAlgExecutor, ExecuteTest | Silent wrong answer |
| `60267892b` | ORDER BY scrambling (keys outside select) | ColumnarResults | Wrong order |
| `741617d13` | CTAS/ITAS row-order scrambling | ParserNode | Wrong order |
| `29c516a62` | Bitmap-recorded count phase, order regression test | ColumnarResults, ColumnarResultsTest | Ordering + test |
| `4f65d92ca` | geography ⇒ SRID 4326 when omitted | RelAlgTranslatorGeo | Silent degree↔meter unit flip |
| `3c878df05` | Geometry return types for WKT ctors | HeavyDBSqlOperatorTable.java | Calcite typing |
| `655b551ef` | left-deep join: bare RexInput fold condition | RelLeftDeepInnerJoin | Server-fatal CHECK (bool TF output predicate) |
| `a0c83482d` | UPDATE/DELETE GeoConstant in non-hoist compile | ConstantIR + test | Server-fatal CHECK |
| `12ce339ef` | NULL geo in → NULL out, `toWkb` | WKB.cpp | Wrong answer (garbage geometry) |
| `b6f180638` | NULL propagation through Geos_Wkb ops + IS NULL SIGSEGV guard | GeosRuntime, LogicalIR, WKB | Crash + wrong answer |
| `ee915b70a` | Operand-derived nullability, scalar geo ops | RelAlgTranslatorGeo | Wrong answer |
| `24005fbd0` | S3 client tolerates CRC32-stamped objects | S3Utils | Import failure vs boto3≥1.36 |
| `392be6914` | GeoParquet detect crash + exact-key s3 listing | S3Archive, LazyParquetChunkLoader | Crash; `ParquetDetectGeoEncoder.h` is sand-new — split that file out |

Cherry-pick pattern:

```bash
git checkout -b pr/<name> upstream/master
git cherry-pick -x <commit>        # -x keeps provenance in the message
# resolve, build smoke, open PR from fork remote
```

## P1 — generic fixes with sand-only triggers + feature bundles

| Commit(s) | What | Disposition |
|---|---|---|
| `3dee71690` | lazy-fetch pos-as-chunk-iter (2-line propagation in `codegenColVar`) | Submit as hardening: upstream can't trigger (no flatbuffer targets) but the fix is correct defensive symmetry |
| `b36e86955` | NullCheckCodegen lv→sentinel width truncation | Hardening PR (trigger needs i64 computed-geo nullables) |
| `439a1789a` + `bc3d54fd2` + `5192df576` + `8a13769e1` | Geo bbox fragment pruning + row-level prefilter cascade | Feature PR — upstream files (Encoder/ChunkMetadata/Execute/CardinalityEstimator); valuable standalone |
| `1012b6d52` + `b9bab39b6` + `7aa0201e0` + `6c7643c77` + `2d3618135` + `a41b6d2dc` | GEOS predicates + OGC function batches | Feature bundle — GEOS exists upstream |
| `30269fbfe` | GeoParquet/S3 raster I/O + CudaMgr | Needs splitting — bundles unrelated concerns |
| `b60fb6f30`, `21656a251` | ccache/Maven persistence in containerized builds | Dev-tooling PR |

## P2 — dep/build updates (evaluate against upstream's own cadence)

| Commit | What |
|---|---|
| `512ee9f2e` | libjpeg in static GDAL link set |
| `f3485ad6d` | GDAL 3.13.3 bump + libgomp link |

## S — sand-only (do not upstream; machinery upstream lacks)

- **Flatbuffer/temp-geo intermediates**: `2a0765fb7`, `d90e1a6c4`,
  `aba511bdb`, `c9f93859e`, `7443e74fb` (test harness tests sand features)
- **DGGS (H3/S2/A5) constructors + bitcode + fusion**: `291af140f`,
  `166d866ff`, `80fcb4f09`, `c7f32820e`, `5cb5b843c`, `45f4f3ec1`,
  `8fc6f9dc6`, `cc448b9a7`, `591413ead`, `c70982eb0`, `94f7f5d39`,
  `69eb5ac08`, `548d3adc4`, `3b36a8e82`
- **H3/DGGS table functions**: `12ac7b93e`, `c0ea7dc81`, `263fb0cb8`
- **Computed-geo literal packing (D14)**: `18466fc17`, `172290fac`,
  `ae9dc0d10`
- **Geo feature test harnesses** (ship with features if upstreamed):
  `4ccfd895a`, `6d71c2a6b`, `d794a628c`, `a7b3b7158`
- **cuGeo bridge** (`QueryEngine/TableFunctions/SystemFunctions/os/cugeo/`,
  `CuGeo*` files) — vendored SDK headers + bridge TFs, entire workstream

## Suggested PR order

1. Crash-class P0s (best upstream reception): `a0c83482d`, `655b551ef`,
   `392be6914` (geo-parquet part), `b6f180638`.
2. Silent-wrong-answer P0s: `7e0464043`, `60267892b`, `741617d13`,
   `29c516a62`, `4f65d92ca`, `3c878df05`, `12ce339ef`, `ee915b70a`,
   `24005fbd0`.
3. Hardening P1s (`3dee71690`, `b36e86955`) — short PRs framed as
   defensive codegen consistency.
4. Feature bundles last (need design discussion anyway).

Caveat: cherry-picks onto `upstream/master` will conflict where the sand
line moved nearby code (esp. `ColumnarResults.cpp`, `RelAlgTranslatorGeo.cpp`,
`ConstantIR.cpp`, `WKB.cpp`). Port hunks, don't force-pick; verify each
against upstream's own geo tests.
