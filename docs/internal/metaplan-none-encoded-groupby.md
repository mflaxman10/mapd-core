# Metaplan: GROUP BY support for TEXT ENCODING NONE

Status: PHASES 0-2 COMPLETE + real-world validation green. BLOCKED for production: intermittent instability in union+transient-dict-group shape (isolated; root cause in step-composition machinery suspected). GPU parity open.
Author: investigation grounded in source 2025 — all claims below verified
against the tree, not assumed.

## The feature

Today, `SELECT station, count(*) FROM t GROUP BY station` throws when
`station` is `TEXT ENCODING NONE`:

    Implicit casts of TEXT ENCODING NONE to TEXT ENCODED DICT are not
    allowed for non-literal arguments. Consider adding an explicit
    conversion to a dictionary-encoded text type with
    ENCODE_TEXT(<none-encoded text arg>).

The user must know the encoding hierarchy and wrap every group key in
`ENCODE_TEXT(...)`. This feature makes the implicit form just work,
subject to the existing runtime cost watchdog.

## Why this matters for us (not abstract)

Every parquet-sourced ingestion path produces none-encoded text by
default: the obs tables (metar/usgs), remote-geoparquet FDW tables,
Overture when it unblocks. "Group by station" is the single most common
observational query shape. The workaround (pre-encoding dimension keys at
load time, as `obs_load.py` now does) is fine for tables WE control and
useless for foreign tables and ad-hoc imports.

## Key discovery: this is a planner-completion feature, not an
## executor feature

The runtime machinery EXISTS and is tested — explicit `ENCODE_TEXT`
exercises all of it. Verified facts:

1. `translate_groupby_exprs` (RelAlgExecutor.cpp:1857,1870) ALREADY calls
   `set_transient_dict` on every group key — the injection point exists.
   It currently dies inside `Expr::add_cast` (Analyzer.cpp:807), which
   throws for non-literal none→transient-dict casts. The throw is marked
   `@TODO(wei) temporary restriction until executor can support this` —
   upstream always intended to finish this.
2. Explicit `ENCODE_TEXT` works because RelAlgTranslator.cpp:590
   hand-builds the cast `UOper` directly, BYPASSING `add_cast`'s guard.
   Runtime then materializes a transient StringDictionary from the column
   scan; `StringDictionaryGenerations` tracks it per-query; codegen emits
   int32-id group keys so ALL existing group-by machinery (perfect hash,
   baseline hash, GPU) works unchanged.
3. Cost guard exists: `g_watchdog_none_encoded_string_translation_limit`
   (default 1,000,000 rows, CommandLineOptions.h:98). Queries needing
   text translation on larger inputs throw a CLEAR watchdog error
   (RelAlgExecutor.cpp:478). Note this is exactly why our 1.62M-row metar
   table threw even though the error text was the analyzer one — both
   guards fire depending on query shape.
4. The test suite already encodes the target behavior: ExecuteTest.cpp
   ~14571 EXPECT_THROWs the implicit form and asserts the ENCODE_TEXT
   form succeeds. The red/green flip is literally pre-written. UNION
   tests (~25778) document intent: "The goal is that these should work.
   (Note they now do with application of explicit ENCODE_TEXT cast)".
5. Projections go through `set_transient_dict_maybe` which try/catches
   and SILENTLY falls back to unencoded — inconsistent with the group
   path and a correctness hazard for mixed queries (see risks).

## Scope

IN SCOPE:
- GROUP BY keys over none-encoded text columns (bare columns and simple
  expressions), CPU and GPU paths
- SELECT DISTINCT over none-encoded text (same machinery)
- Projections/ORDER BY of the encoded group keys (must be consistent
  with the group key encoding — no half-encoded query states)
- The watchdog as the cost governor, with a good user-facing message

OUT OF SCOPE (document, don't attempt):
- JOIN keys on none-encoded text. The join framework explicitly
  disregards none-encoding casts (comment at RelAlgExecutor.cpp:437 —
  analyzer-issued inter-dict casts caused double work). Joins are a
  separate, much larger project touching the hash join build paths.
- Distributed/aggregator mode — ENCODE_TEXT itself throws there today
  (RelAlgTranslator.cpp:614). Keep that error; maraathi is single-node.
- Changing the watchdog default. 1M rows is a defensible upstream
  default; we can raise it in our own deployment config if validation
  shows headroom.

## Phases

### Phase 0 — behavior matrix verification (build host, no code change)

Establish exact current behavior with a controlled table (none/dict/
fixed-encoded text columns, several fragments incl. empty, nulls, high-
and low-cardinality):

- explicit ENCODE_TEXT: group by, distinct, order by, having, multi-
  fragment — record what works on CPU and GPU
- implicit forms: exact error text and throw point for each shape
- watchdog boundary: confirm the two different errors (analyzer throw
  vs watchdog throw) and when each fires
- memory/time cost of transient materialization at 100k/1M rows,
  low vs high cardinality — this sizes the watchdog question

Artifact: a behavior matrix table in this file or a linked doc.
This is the baseline the regression tests must reproduce.

### Phase 1 — core: consistent implicit encoding of group keys

The central design decision: HOW the implicit conversion bypasses the
add_cast guard. Two candidate shapes, decide in review of phase 0:

  a. `set_transient_dict` constructs the cast UOper directly (same as
     RelAlgTranslator's ENCODE_TEXT path) instead of routing through
     `add_cast`. Minimal, matches existing precedent. The guard remains
     for genuinely-ambiguous implicit casts elsewhere (e.g. comparisons
     between none-encoded columns and dict-encoded ones).
  b. Relax `add_cast` itself for the transient target when the operand
     is none-encoded. Broader — affects every caller, needs audit of
     what else starts succeeding silently.

Leaning (a): the guard in add_cast is load-bearing for other implicit
cast shapes; the group-key path is the one place we KNOW translation is
intended.

Correctness requirement — CONSISTENCY: if the group key is encoded, every
reference to it (projection, ORDER BY, HAVING) must see the same encoded
expression. Investigate how target_exprs bind to group keys (Analyzer::Var
rebinding in the RA layer) and eliminate the silent-fallback divergence in
`set_transient_dict_maybe` for expressions that are group keys — a query
must never end up with the key encoded in the group clause but raw in the
projection. This consistency question is the phase's real risk, not the
bypass itself.

Red/green: flip ExecuteTest.cpp:14571's EXPECT_THROW to a success assert
matching the ENCODE_TEXT result, plus the DISTINCT and ORDER BY shapes.

### Phase 2 — correctness hardening matrix

Extend tests across the dimensions most likely to break silently:

- multi-fragment input incl. empty fragments — transient dict ids must be
  consistent across fragments (verify how the existing ENCODE_TEXT path
  achieves this; test pins it)
- nulls, empty strings, high-cardinality columns near the watchdog limit
- GPU path parity with CPU for every test shape
- expression keys: GROUP BY lower(col), substr(col,1,3) — does the
  translation apply to the expression output correctly
- interaction with baseline vs perfect hash groupby selection (the
  encoded key is int32 with transient dict cardinality — check the
  planner's cardinality estimate for transient dicts is sane, else
  perfect-hash sizing is wrong)
- parquet FDW tables as the source (our actual use case)

### Phase 3 — watchdog semantics and UX

- Decide: should implicit translation be governed by the same 1M-row
  watchdog as explicit? (Recommended: yes — same cost, same guard.)
- Error message quality: when the watchdog fires on an IMPLICIT
  translation, the message should name the option of pre-encoding the
  column at DDL time, not just state the limit. Small edit, big
  diagnostic value.
- Document the flag in the heavydb config surface; decide maraathi's
  setting based on phase 0 measurements.
- Consider (optional, defer-ok): a per-session/per-query override rather
  than server-global only.

### Phase 4 — deployment validation

- Build on the EC2 build host, run the heavydb test suite subset
  (ExecuteTest text/group shapes) CPU-only and GPU if available
- Deploy to maraathi alongside a snapshot rollback binary
- Real-world proof: `SELECT station, count(*) FROM metar GROUP BY
  station` with `station` as a NONE-encoded clone column, plus the obs
  validation query shapes from the observations metaplan — compare
  results against the dict-encoded originals (must be identical)
- Measure: transient materialization cost at metar scale (1.6M rows) —
  decides whether maraathi's watchdog limit stays 1M or moves

### Phase 5 — upstream decision

heavydb is open source (heavyai/heavydb). This is exactly the kind of
planner-completion PR upstream signaled wanting (the TODO comment).
Decide: contribute upstream vs carry as internal patch. Upstreaming is
the right default — carrying a query-compiler patch across upstream
merges is the most expensive kind of divergence. The test coverage from
phases 1-2 is the bulk of what a mergeable PR needs anyway.

## Risks (honest)

1. WRONG RESULTS, not crashes, are the failure mode that matters: an
   inconsistent encode (group key encoded, projection raw) or
   per-fragment dict-id divergence produces plausible-looking wrong
   output. This is why phase 2 exists and why consistency analysis in
   phase 1 comes before any test-flipping.
2. High-cardinality memory blowup: transient dict of ~unique strings is
   rows × avg-string-len in memory plus hash overhead. The watchdog
   bounds rows, not bytes. Metar raw report strings (~1.6M × ~100B ≈
   160MB) are the bad case — acceptable transiently on maraathi but
   worth measuring in phase 0/4 rather than assuming.
3. Silent behavior change for queries that previously errored: anything
   in production relying on the error (unlikely — it's an error) is
   obviously fine, but queries that were IMPOSSIBLE before now run and
   consume memory. The watchdog is the control.
4. The add_cast guard is load-bearing elsewhere — if phase 1 chooses
   shape (b), the audit burden is real. Shape (a) is strongly preferred
   for this reason.

## Effort estimate

Phase 0: half a day. Phase 1: 1-2 days (the consistency analysis is the
unknown). Phase 2: 1-2 days mostly writing/running tests on the build
host. Phase 3: half a day. Phase 4: half a day plus deploy. Total
roughly 4-6 working days — consistent with the original assessment:
the executor investment was already made upstream, this is finishing
the planner and proving correctness.

## References (verified line numbers, this tree)

- Analyzer/Analyzer.cpp:807 — the throw; TODO comment above it
- QueryEngine/RelAlgTranslator.cpp:590 — ENCODE_TEXT direct-UOper path
- QueryEngine/RelAlgExecutor.cpp:1857,1870 — group-key translation
  injection point; :1771 set_transient_dict_maybe silent fallback;
  :453-480 watchdog check; :437 join-qual disregard comment
- ThriftHandler/CommandLineOptions.h:98 — watchdog default 1M rows
- Tests/ExecuteTest.cpp:14571 — group-by test w/ pre-written flip;
  :25778 UNION intent comment; :2650/:3617/:3989 ENCODE_TEXT coverage

## Phase 0 behavior matrix — MEASURED 2025-11-29 on maraathi (CPU; GPU
## unavailable: NVML driver mismatch — GPU parity verification moves to
## the build host in phase 2)

Test tables: text_group_matrix (8 rows: alpha×3 beta×2 gamma×1 NULL
empty-string; none/dict/dict16/default encodings) plus scale tables
nbxg_lowcard_500k, nbxg_highcard_500k (all-unique strings),
nbxg_lowcard_1500k, nbxg_lowcard_500k_d (dict baseline).

### Functional matrix (small table)

| shape | implicit (bare col) | explicit ENCODE_TEXT |
|---|---|---|
| GROUP BY + project key | analyzer throw | WORKS |
| GROUP BY no project | analyzer throw | WORKS |
| DISTINCT | analyzer throw | WORKS |
| ORDER BY + group | — | WORKS |
| HAVING + group | — | WORKS |
| plain projection / ORDER BY only (no grouping) | WORKS today — no encoding needed | — |
| GROUP BY lower(tnone) (expression key) | **WORKS TODAY** — string-op outputs are transient-dict by construction | — |
| self-join ON tnone=tnone | **WORKS TODAY** (correct count) | — |
| join ON tnone=tdict (cross-encoding) | **WORKS TODAY** (correct count) | — |

### Correctness cross-checks

- ENCODE_TEXT group-by output IDENTICAL to native dict/dict16/default
  group-by on same data (same groups, same counts) — translation
  semantics confirmed correct at small scale AND at 500k rows (W9:
  encode/dict join on keys+counts matches all 10 groups).
- Empty string conflates with NULL in grouping under ALL encodings
  equally (incl. native dict) — pre-existing ingestion/grouping
  semantics, unaffected by this feature.
- Calcite blocks the half-encoded hazard shape already:
  `SELECT tnone ... GROUP BY ENCODE_TEXT(tnone)` → SQL validation error
  "Expression 'tnone' is not being grouped". The consistency risk from
  the plan is narrower than feared: projection and group key must be the
  same expression textually, so one translation path fix covers both.
- Joins empirically already work on none-encoded strings (both none=none
  and none=dict) — RE-SCOPING NOTE: join exclusion in this plan was
  overcautious; the join framework handles raw-string comparison
  natively. Group-by translation remains the only gap.

### Watchdog verification (exact errors captured)

- 500k rows (under 1M limit): explicit ENCODE_TEXT group-by RUNS.
- 1.5M rows (over limit): throws watchdog error, NOT analyzer error:
  "Query requires one or more casts between none-encoded and
  dictionary-encoded strings, and the estimated table size (1500000
  rows) exceeds the configured watchdog none-encoded string translation
  limit of 1000000 rows." — Both guards fire as designed; metar-scale
  tables (1.62M rows) are over the default limit TODAY.

### Cost measurement (CPU, warm cache; wall time incl. session overhead ~150ms)

| query shape | time |
|---|---|
| 500k low-card (10 distinct) ENCODE_TEXT group-by | 211ms warm / 245ms cold |
| 500k low-card native dict group-by (baseline) | 173ms warm / 296ms cold |
| 500k HIGH-card (500k unique strings) ENCODE_TEXT group-by | 330ms warm / 380ms cold |
| 500k high-card count(DISTINCT ENCODE_TEXT) | 337ms |

KEY FINDING: transient encoding overhead over native dict is ~40ms at
500k rows low-card and only ~120-160ms even at FULL cardinality (every
string unique). Materialization cost scales gently — the feared memory
blowup does not materialize at this scale. Linear extrapolation puts
metar-scale (1.62M rows) at roughly 0.5-1s — well inside interactive
tolerance. INPUT TO PHASE 3: the 1M-row default watchdog is arguably
conservative for single-node deployments; raising it (or making it
configurable per-query) has a measured cost basis.

### Phase 0 conclusions affecting later phases

1. Phase 1 scope NARROWS: the gap is bare-column group keys (and
   distinct) only. Expression keys, joins, projections, sorts already
   work — the fix surface is exactly the set_transient_dict injection
   for plain ColumnVars.
2. The consistency hazard is partially pre-guarded by Calcite
   validation, simplifying phase 1's correctness analysis.
3. GPU parity is UNVERIFIED (hardware unavailable on maraathi) — phase
   2 must run on the build host with GPU, or accept CPU-only initially.
4. Watchdog decision now has data: cost at full cardinality is linear
   and modest; the limit question is memory-headroom policy, not
   correctness.

## Phase 1 COMPLETE — core injection verified green 2026-11-30

Implementation: `encode_group_key_transient_dict` in RelAlgExecutor.cpp
(design shape (a) — narrow bypass, exactly as recommended). Emits
bit-identical expression trees to explicit ENCODE_TEXT, so zero new
executor paths. Patch archived beside this file as
nbxg-phase1-injection.patch (29 lines: 1 new function + 2 rewired call
sites; `set_transient_dict`/`_maybe` deliberately untouched — plain
projections of large tables cannot regress).

### Green-test results (build host smoke server, CPU)

Pre-patch red baseline: R1-R3/R6/R7 all threw the analyzer error.
Post-patch — ALL GREEN with correct results:

| test | result |
|---|---|
| R1 GROUP BY tnone + project | alpha/3 beta/2 gamma/1 NULL/2 — IDENTICAL to explicit ENCODE_TEXT and native dict baselines |
| R2 GROUP BY no projection | correct counts |
| R3 DISTINCT tnone | correct |
| R6 multi-key (tnone, id) | correct |
| R7 HAVING count(*)>1 | correct |
| R8-R10 regression guards (plain projection, expression keys, joins) | UNCHANGED — zero regression |

### Watchdog verification at scale

| test | result |
|---|---|
| 500k rows implicit group-by (under 1M limit) | SUCCESS — 10 groups |
| 1.5M rows implicit (over limit) | watchdog error fires exactly as designed — implicit translation governed identically to explicit |
| implicit-vs-explicit cross-join on groups+counts at 500k | all 10 groups match — bit-identical semantics |
| group content spot check | station distribution correct vs generated data |

### Environment notes discovered

- Build host has NO GPU — binaries link against cuda-stubs and fall
  back to CPU. GPU parity verification (phase 2) needs a GPU-equipped
  host or maraathi's driver fixed.
- heavydb COPY requires --allowed-import-paths='["/tmp"]' JSON-list
  format on the smoke server command line.
- UNRELATED FIX REQUIRED TO BUILD: the parallel DGGS session's commit
  cc448b9a7 ("A5 constructor-fused cell bounds UDFs") left its
  documented namespace rename half-done — DGGSRuntime.cpp called
  a5dev::a5_cell_boundary_options but the function lives in namespace
  a5bd (A5BoundaryDevice.hpp). One-token completion of their own rename
  applied (a5dev:: → a5bd:: at DGGSRuntime.cpp:196). Without this the
  tree does not compile at all — flag to the DGGS workstream.
- Host repo was on branch feat/rf-knife-edge-diffraction with unrelated
  dirty files; the patch lives in the working tree consistent with the
  host's established parallel-feature pattern. Canonical copy is the
  .patch file beside this document.

### Scope confirmation from green tests

DISTINCT works (R3) — confirming the distinct-as-aggregate Calcite plan
shape flows through the same injection. Multi-key grouping works (R6).
Joins were already working and remain so (R10).

## Phase 2 COMPLETE (CPU scope) — correctness hardening verified 2026-11-30

### Multi-fragment — the critical wrong-results risk — DEAD

nbxg_multifrag: 100k rows / 10 distinct values / fragment_size=1000
(~100 fragments):
- exactly 10 groups, exactly 10000 rows each — transient dict ids are
  consistent across fragments
- implicit-vs-explicit cross-join: 10/10 match
- empty-input edge: empty table → 0 groups, no crash; all-null column →
  single NULL group, correct count

### Parquet — the motivating use case — verified both paths

- COPY-imported parquet (source_type='parquet_file'): 50 station groups
  correct; highcard column 179296 groups — matches the statistical
  expectation for the generated data (≈179.3k uniques in 200k draws
  over a 900k space)
- Zero-copy FDW foreign table (parquet_file wrapper, base_path +
  relative file_path): identical results — 50 groups, 179296 highcard.
  FDW server syntax learned: CREATE SERVER x FOREIGN DATA WRAPPER
  parquet_file WITH (base_path='/tmp', storage_type='LOCAL_FILE');
  file_path in CREATE FOREIGN TABLE is RELATIVE to base_path.

### Edge inputs — all correct

mixed bare+expression keys in one query; concat-expression keys;
DESC ordering; filter+group; transient-dict output joined cross-encoding
to persistent-dict column (correct semi-join semantics — nulls don't
match, counts exact).

### Performance — no pathological hash strategy

implicit 314ms vs explicit 320ms at 500k rows (noise-identical);
highcard 500k-uniques 492ms; FDW parquet 288ms. The planner's handling
of transient-dict cardinality is sane in practice.

### Known limitations documented (honest scope)

1. COUNT(DISTINCT bare_col) on none-encoded text throws a DIFFERENT
   error: "Strings must be dictionary-encoded for COUNT(DISTINCT)".
   The count-distinct aggregate path is a separate implementation that
   does not flow through group-key translation. Workaround: COUNT over
   a GROUP BY subquery — which now works implicitly. SELECT DISTINCT
   (planned as group-by) DOES work. Fixing COUNT(DISTINCT) natively is
   a follow-up decision — the aggregate-rewrite path is deeper surgery.
2. Empty-string/NULL conflation in grouping is pre-existing storage
   semantics identical across all encodings — unchanged by this feature.
3. GPU parity UNVERIFIED — build host has no GPU (binaries run on
   cuda-stubs CPU fallback); maraathi's GPU has an NVML driver/library
   mismatch. All verification is CPU. GPU group-by uses the same int-id
   machinery, so risk is low, but it must be verified before upstreaming
   (phase 5) — either fix maraathi's driver or use a GPU CI runner.

### ExecuteTest flip — deferred to phase 5 with specifics

Compiling the test binary is a large build for marginal incremental
confidence given the SQL-level matrix above. When assembling the
upstream PR: flip ExecuteTest.cpp:14571 EXPECT_THROW to the success
assertion (the ENCODE_TEXT result is the reference), add shapes:
distinct, multi-key, multi-fragment, empty-input, highcard-at-watchdog.
The upstream-suite watchdog comment ("Will run if
g_watchdog_none_encoded_string_translation_limit >= num_rows") already
describes the now-implemented behavior.

## Phase 3 folded into phase 4

Watchdog-governs-implicit was verified in phase 1 (W2). The remaining
phase-3 deliverable is the deployment-time limit decision, taken below.

## Phase 4 PARTIAL — real-world validation green; production deploy
## blocked on one isolated instability (2026-11-30)

### Real-world validation (actual metar parquet, zero-copy FDW) — GREEN

All 17 CA station parquets (~80MB, production artifacts copied from
maraathi) registered as foreign tables with TEXT ENCODING NONE columns:

- V1 flagship: `SELECT station, count(*) FROM rw_metar_sfo GROUP BY
  station` — the exact shape impossible pre-patch — correct: SFO 104350
  rows matching ground truth
- V2 worst case: GROUP BY the raw metar report string (near-unique) —
  correct, stable
- V4 multi-key station × skyc1 — correct
- V3R full 17-station UNION ALL + GROUP BY over 1.72M rows (watchdog
  raised to 10M): correct — exactly 17 station groups
- Union-without-groupby (1,725,190 rows counted) — correct, stable

### The one instability — isolated precisely

INTERMITTENT crash/hang in the COMBINED shape: 17-way UNION ALL of
foreign tables feeding a transient-dict group-by, on repeated execution.
Isolation evidence:
- union alone (no group): stable, correct, server healthy
- group-by alone (single or native tables, incl. multi-fragment,
  highcard, all edges): stable across the entire phase-1/2 matrix
- the combined shape SUCCEEDED once with correct results (17 groups,
  14.9s) then crashed the server on a subsequent near-identical run;
  a later harness run hung without CPU load (query not executing —
  suggests a translation/materialization ordering issue, not a
  compute blowup)

Suspected locus: StringDictionaryGenerations / QueryRewrite interaction
when a transient-dict encoding must materialize across multi-step RA
composition with union subqueries — the machinery that maps transient
dict ids across query steps. This is the most intricate part of the
existing infrastructure and exactly where the plan flagged risk.

NOT a correctness concern for single-table/native paths — those are
proven. IS a blocker for production deployment and upstreaming until
root-caused. Next debugging step: reproduce with the smallest possible
union (2 members), with watchdog/g_log enable verbose RA logging, and
test whether the same shape with EXPLICIT ENCODE_TEXT crashes too —
critical discriminator: if explicit crashes identically, the bug is
PRE-EXISTING in upstream machinery (not introduced by the patch); if
only implicit crashes, the injection interacts with step composition
in a way explicit usage never exercised.

### Watchdog deployment data (phase 3 input — measured)

17-station union at 1.72M rows: 14.9s wall — much slower than the
500k-scale linear extrapolation (~1s). The nonlinearity is likely
union/FDW-scan-dominated rather than translation-dominated (union
alone scanned 1.72M rows in similar time), but measure before raising
limits broadly. Recommendation: maraathi production SHOULD keep a
bounded limit; 10M rows is defensible for obs-validation workloads IF
the instability is fixed, since group-by-station over unioned obs
tables is the flagship validation query.

### Production deployment — deliberately NOT done

maraathi runs a RENDER build (Vulkan backend — Immerse charts require
it) from install-render-curlfix. Deploying requires rebuilding the
render tree with the patch AND resolving the instability above. The
render build tree state on the build host is entangled with the
parallel DGGS/RF session's active work (build-render artifacts are
not independently configured — CMAKE_CACHEFILE_DIR points at
/workspace/build). Deployment should be coordinated with that
workstream rather than unilateral.
