# cugeo_oracle — differential oracle for the cuGeo TF bridge

PostGIS-oracle differential suite for `tf_cugeo_*` table functions
(`QueryEngine/TableFunctions/SystemFunctions/os/CuGeoDistanceTableFunctions.*`).
Reuses `../boundary_oracle/cases.jsonl` (46 WKT pairs); reference engine is
PostGIS 3.6 (utility-postgres MCP).

## Files

- `answers_postgis.csv` — raw PostGIS answers, 46 cases x 11 ops
- `answers_cugeo_expected.csv` — bridge-expected: same, except `null.*` cases
  expect NULL for every op (bridge masks EMPTY->NULL uniformly; PostGIS
  returns false per-op — documented divergence)
- `gen_probes.py` — emits `probes_<op>.sql` + `probes_all.sql` (506 probes)
- `capture_cugeo.py` — runs on the maraathi host, one heavysql call/probe
- `compare.py` — classification: match / numeric-close / divergence /
  capability-gap / both-error / server-down

## Ops under test

`st_contains st_within st_covers st_coveredby st_touches st_intersects
st_disjoint` (planar, PostGIS semantics); `st_crosses st_overlaps st_equals`
(once the RELATE TFs land — expect capability-gap until then);
`geog_distance` (WGS84 meters vs `ST_Distance(geography)`, 1e-4 rel tol).
`geog_dwithin` is `<=` on geog_distance — no separate oracle rows needed.

## Semantics contract

- `st_*` TFs are PLANAR (SDK `PROFILE_POSTGIS`), `geog_*` are WGS84 geodesic.
  A point planar-on a segment can be 84 m off the geodesic — both correct.
- NULL input -> NULL output. EMPTY input -> NULL output (bridge mask).
  Stored-COMPRESSED(32) empties lose the sentinel — engine-level limitation,
  they read back as tiny real polygons.
- `tf_cugeo_st_coveredby(a,b)` = ST_CoveredBy(a,b) = ST_Within(a,b).

## Running

    python3 gen_probes.py                    # emits probes_*.sql
    scp probes_all.sql capture_cugeo.py maraathi:/tmp/
    ssh tunnel 'python3 /tmp/capture_cugeo.py /tmp/probes_all.sql /tmp/cugeo_cap \
      /data/heavyai/install-cugeo-v4/bin/heavysql 17274'
    scp maraathi:/tmp/cugeo_cap/answers_cugeo.csv .
    python3 compare.py answers_cugeo_expected.csv answers_cugeo.csv

Regenerate oracle answers via utility-postgres MCP (PostGIS 3.6):
`SELECT id||'.'||op, ST_<Op>(ST_GeomFromText(a),ST_GeomFromText(b)) ...`
over a VALUES list of cases.jsonl WKTs.

## First full run (install-cugeo-v4, 2026-12-04): 341/506 green

- 301 match + 40 numeric-close; 147 capability-gap — 138 are the 3
  unshipped RELATE TFs (46 x st_crosses/overlaps/equals), 9 real SDK
  refusals: `deg.point_ring` (all ops) "invalid ring: too few [verts]" and
  `deg.selftouch.geog_distance` status 15 "requires further numerical
  refinement" — named refusal classes, correct behavior.
- 18 divergences, one coherent class: **boundary-epsilon snapping**.
  cuGeo classifies eps-offset points as ON the boundary: eps_in→
  touches+!contains, eps_out→intersects+touches, near_vertex_in→touches,
  tri.hyp_eps_in→disjoint(!inside), tri.on_hyp→**disjoint** for an
  exactly-on-hypotenuse point. PostGIS and the exact answer disagree —
  candidate SDK finding under cuGeo's exact-predicates doctrine
  (investigate: point-vs-edge exactness/tolerance in region_pairs).
- `hole.in_hole.geog_distance`: 110898.66 vs 110513.98 m (0.35%) —
  nearest-point-on-hole-edge discrepancy vs PostGIS geography; needs
  investigation (bridge WKB, hole handling, or SDK distance choice).
- `pip.eps_out.geog_distance` 0.000111 vs 0: consistent with the snapping
  class (sees it as on-boundary).
