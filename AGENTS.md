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
