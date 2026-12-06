# heavydb geo-literal-test worktree — operational notes

## Build
- Build dir: `~/heavydb-geo-literal-build` (ninja). Incremental ~6 min;
  touching a table-function HEADER regenerates all factory TUs (~15-20 min).
- Package output: `heavyai-*-cpu.tar.gz` in build dir.

## Staging deploy (port 6474)
- Untar package over staging install; restart with:
  `--allowed-import-paths` (array-style flag) covering /tmp/p5 or COPY fails silently.
- Data dir `/tmp/h3tf-staging-data`. Start detached (`nohup`/setsid) — server
  dies with the ssh session otherwise. Health signal: calcite loaded in log.
- GEOS is NOT in the cpu tarball: `ST_Contains` works natively but
  `ST_Buffer`/`ST_Intersection` need libgeos extracted from the deps image.

## heavysql
- No `-e` flag — pipe SQL via stdin. COPY DDL quoting through ssh is fragile:
  write SQL with python or base64-transfer scripts instead of nested quoting.

## Extension table-function dev (hard-won patterns)
- Concrete functions in TF headers need internal linkage
  (`static __attribute__((unused))`) or generated factory TUs fail with
  duplicate symbols.
- h3api.h v4 typedefs GeoPolygon/GeoMultiPolygon which collide with
  heavydbTypes.h — macro-rename around the include (see
  QueryEngine/TableFunctions/ geometric examples in-tree).
- Multi-column cursors unpack into separate consecutive function params.
- A TF consumes ALL cursor rows — round-1 polyfill silently read only the
  first row (LA county polyfilled one island fragment: 1,226 cells instead
  of 90,498). Echo `rowid` for provenance.
- Scalar UDFs need no Calcite/Java registration — auto-registered via the
  extension-function AST scan.
- Validate with server-generated cells; hand-written test cell
  622236750436974591 is malformed in every H3 version.

## Benchmark harness
- `/tmp/p5/`: scripts + result JSONs (10M pts x 3,429 counties).
  Oracle: 5,319,305 pairs. See local report
  sandtech/technical_plans/Spatial Join Evaluation - heavydb overlap vs H3 vs cuGeo.md
- `/tmp/h3migration/`: v3→v4 migration analysis, bit-exactness harness,
  patched-port proof (GO verdict, 10-16h).


## ArrowResultSetConverter NOT NULL crash + smoke instance traps (2026-12-06)

**The bug (fixed, internal `c4985e5173`):** `sql_execute_df` SIGSEGV'd ~0.5s
after "Finish query execution" on ANY query returning a NOT NULL
dict-encoded string, decimal, or text column — `is_valid` bitmap is only
populated for nullable cols, but several `appendTo*Builder` paths in
`ArrowResultSetConverter.cpp` dereferenced it unconditionally
(`(*is_valid)[i]` in dict remap loop + list-builder else-branches;
`CHECK_EQ(is_valid->size(), ...)` before the `nullable()` guard in
Decimal128/StringBuilder). Minimal repro that killed the server:
`SELECT 'a' AS s`. Upstream master already rewrote this file
(`ResultSetConversion.cpp`, class-based builders, all null-safe) — the
bug is lineage-only; no upstream PR needed. Verified on smoke via
dedicated worktree `/home/ubuntu/heavydb-arrowfix-src` @ b36e86955 +
patch → build-render binary survives int/string/decimal literals,
UNION ALL, dict strings, arrays, and the full 11-notebook heavyai
examples suite.

**Sibling data bug (same class, found by the new regression fixture):**
the non-nullable `TEXT[] DICT` list-builder branch also never called
`InsertMemoValues` — indices emitted into an empty Arrow dictionary
(client sees `ArrowIndexError: Index N out of bounds` at read). Fixed by
mirroring the nullable branch's `InsertMemoValues(*column_builder.string_array)`.

**Union dict-id namespaces (third bug class, fixed 2026-12-06):**
`SELECT dictcol UNION ALL SELECT 'lit'` SIGABRT'd the Arrow path in
`StringDictionary::getString` (`string_id < str_count_ (0 < 0)`). UNION
results live in `appended_storage_` per branch; raw row-buffer ids are in
the dict space of the *storage that produced the row* (post
`translateDictEncodedColumns` = branch-0's dict key), while the merged
`ResultSet::targets_` column type can advertise a different key
(`(0,0)` literal). `getUniqueStringsForDictEncodedTargetCol` resolved all
raw ids on `getColType`'s key → wrong proxy → CHECK abort. Row mode
survived because `getString`/`makeTargetValue` read `storage->targets_`
per row. **Rule: dict-encoded ids in a ResultSet are namespaced by the
producing storage's `targets_[col].sql_type` dict key — never resolve raw
ids through the merged/output column type.** The pluck now groups ids by
`findStorage(row).storage_ptr->targets_[col].getStringDictKey()` and
routes dict_id==0 to `getLiteralStringDictProxy` (like `getString`).
Residual risk: if storages ever coexist with *different* dict keys for
one column (translation skipped), the flat `int32→pos` string_remapping
collides — CHECK(.second) fails rather than silent corruption.

**Invariant for anyone touching this file:** `is_valid` is a
`shared_ptr<vector<bool>>` that is NULL whenever `!field->nullable()`
(`create_or_append_validity` returns early). Rules: (1) never deref
`is_valid` — including `is_valid->size()` in CHECKs — outside a
`field->nullable()` guard; (2) non-nullable dict-list branches still
need `InsertMemoValues` before `AppendIndices`; (3) literal projections
(`SELECT 'a'`, `SELECT 1.5`) produce NOT NULL columns — always include
them when testing Arrow conversion.

**Regression tests:** `Tests/ArrowIpcIntegrationTest.cpp` now has a
`test_data_notnull` fixture (all 8 crash-class column types) +
`IpcCpuNotNullColumns` / `IpcCpuLiteralProjections` /
`IpcCpuUnionDictColumns`. Every pre-existing
fixture column was nullable — that's why the bugs survived for years.
heavyai `tests/test_loaders.py::test_build_row_desc_string_dtype` covers
the pandas-3 `str` dtype fix (`4d4df55`).

**Smoke traps that burned a day:**
- `--enable-runtime-udfs` + missing libtorch → server SIGSEGVs ~90s
  post-boot (runtime-lib loader crash). Drop the flag; nb06-style UDF
  demos skip gracefully.
- heavydb binds FOUR ports: `--port`, `--http-port`, `--calcite-port`,
  AND `--http-binary-port` (default 6276 — collides with p32's). Any
  test instance launch needs all four explicit or it dies at bind.
- `install-fb4-20261203` render build is unstable (segfaults under
  light load even with cuda-stubs + --cpu-only) — don't use it for
  verification; use build-render or install-geo-literal packages.
- ssh `-L` tunnels launched via `&` inside exec go half-dead (process
  alive, listener dead). Use `ssh -fN -o ExitOnForwardFailure=yes
  -o ServerAliveInterval=15`.
- The geo-literal-src worktree is another session's dirty WIP
  (CuGeoDistanceTableFunctions.hpp referenced but missing → its build
  fails at TF-factory gen). For isolated builds: `git worktree add` a
  clean tree and reuse `/home/ubuntu/heavydb/build-render` (CMakeCache
  is `/workspace`-relative, so any mounted worktree shares objects).


