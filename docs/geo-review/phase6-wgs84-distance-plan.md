# Phase 6 — Broad WGS84 Geography `ST_Distance` / `ST_DWithin`

Status: active planning and initial implementation, 2026-12-05.
Builds on the cuGeo/heavydb function-surface comparison and the geo comparison
contract in `AGENTS.md`.

## Goal

Bring heavydb's WGS 84 `GEOGRAPHY` distance surface much closer to PostGIS and
cuGeo:

- `ST_Distance(geography, geography)` in metres over Point, LineString,
  Polygon, their Multi families, and ultimately GeometryCollection inputs.
- `ST_DWithin(geography, geography, radius_m)` over the same families.
- Correct zero distance for intersecting or contained inputs.
- Correct interior distance for disjoint inputs, measured to geodesic/great-circle
  feature boundaries rather than merely to vertices.
- A strict optional spheroid/sphere selector where the SQL surface admits it;
  absent that selector, PostGIS-compatible spheroid behavior is the default.

This is a correctness-first geometry program, not a port of cuGeo's planner or
GPU architecture. cuGeo is the capability reference and an implementation
reference; PostGIS remains the independent semantic oracle.

## Current heavydb state

Measured from source, not assumed:

- `ST_Distance` recognizes geography only for Point–Point and
  Point–LineString/LineString–Point. Other geography combinations are rejected.
- `ST_DWithin` recognizes geography only for Point–Point and explicitly rejects
  non-Point geography inputs.
- `ST_Distance_Point_Point_Geodesic` is actually a spherical haversine distance,
  not WGS 84 spheroidal inverse distance.
- `ST_Distance_Point_LineString_Geodesic` measures only to the line's final
  vertex. It is not a line distance and is not valid even as an endpoint-minimum
  implementation.
- Planar `ST_Distance` has broad family coverage but operates in Cartesian
  coordinate units and cannot be reused as geography semantics.
- Heavydb exposes two-argument `ST_Distance`; the optional PostGIS
  `use_spheroid` boolean is not yet part of the translated surface.

## cuGeo capability target

The relevant cuGeo behaviors to match or consciously diverge from are:

- WGS 84 geography `ST_Distance` and `ST_DWithin` in metres.
- Coverage across Point, LineString, Polygon, Multi families, and nested
  GeometryCollection.
- Optional strict `use_spheroid`, default true; false selects a sphere.
- Exact inclusive radius comparison for `DWithin` within the stated numerical
  contract.
- Missing capabilities are classified, never silently answered by a different
  geometric model.

## Semantic rulings

1. **No spherical substitution for the default.** The default geography distance
   is WGS 84 spheroidal. Existing haversine behavior is legacy compatibility,
   not the target contract.
2. **Geography edges are great-circle/geodesic feature edges.** Vertex-only
   distances are incorrect. Boundary-crossing and containment make distance zero.
3. **Rows before aggregates.** Tests compare row-level answers before count or
   boolean aggregate summaries.
4. **Exact booleans, stated numeric tolerance.** `DWithin` truth is a boolean
   contract and must not flicker because a fast path used a different metric.
   Distance values are compared within a documented metre-scale tolerance;
   copied inputs, NULLs, and empties remain exact.
5. **One quantity, one engine.** Literal, physical-column, CPU, and GPU paths
   must implement the same metric. A CPU-only path is a stated execution
   limitation, not license to return a different value.
6. **No silent degradation.** If a family combination or antipodal numerical
   case is not yet supported, it must remain a capability refusal until its
   correctness oracle exists.

## Implementation architecture

### Stage 6.1 — spheroidal point-inverse primitive [initial implementation slice]

Add a scalar WGS 84 inverse-distance primitive in the extension-function layer:

- input: normalized longitude/latitude degrees;
- output: spheroidal metres;
- implementation must be device-compilable basic arithmetic so CPU and GPU
  codegen share one quantity;
- validate against `pyproj.Geod` as an independent oracle in focused tests.

The first implementation may use a high-quality iterative inverse method with
an explicit antipodal fallback classification, but the plan's preferred end
state is a Karney/cuGeo-class inverse calculation with documented behavior for
near-antipodal inputs.

Acceptance gate: point–point agreement against pyproj at millimetre tolerance
over a deterministic global corpus, excluding only catalogued cases explicitly
classified as unsupported.

### Stage 6.2 — lineal distance core

Replace the erroneous final-vertex implementation with true point-to-line
distance:

- represent each geography edge as a great-circle arc;
- minimize spheroidal inverse distance along the arc, including interior
  minima rather than endpoints only;
- short-circuit on zero/intersection within the numerical contract;
- implement symmetric argument order by delegation;
- extend to MultiPoint and MultiLineString by exact minimum decomposition.

Initial numerical implementation may use robust iterative minimization over arc
parameter with convergence and fallback tests. The strategic implementation
should use certified interval/pruning logic modeled on cuGeo's spheroid-arc
contracts, but only after the correctness oracle and scalar primitive exist.

### Stage 6.3 — areal zero-distance topology and boundary distance

Implement Polygon and MultiPolygon combinations:

- if either input intersects or is contained/covered by the other under
  geography semantics, distance is zero;
- otherwise distance is the minimum distance to the exterior/hole boundaries;
- implement line–polygon, polygon–polygon, point–polygon and their Multi forms;
- reuse existing planar decomposition only for control flow and physical layout
  traversal, never for the final geography metric or spherical topology verdict
  unless proven equivalent for the case.

### Stage 6.4 — SQL surface expansion

Translator/codegen work:

1. Remove Point-only geography restrictions in
   `RelAlgTranslatorGeo.cpp` and `GeoOperators/Distance.h` only as runtime
   support lands per family pair.
2. Normalize symmetric pairs into canonical implementations where safe.
3. Implement `ST_DWithin` as a threshold-aware distance evaluation, not by a
   different metric. It may short-circuit but must agree exactly with
   `ST_Distance(...) <= radius` outside documented numerical boundary bands.
4. Add the optional `use_spheroid` boolean after Calcite/heavydb overload
   admission is mapped. Until then, two-argument geography calls mean
   spheroid=true.
5. Keep explicit refusals for unsupported combinations; do not silently fall
   back to Cartesian distance.

### Stage 6.5 — empty, NULL, SRID and compression matrix

Mandatory matrix:

- NULL propagation for both inputs;
- EMPTY point/line/polygon behavior matching the oracle or classified gaps;
- Geometry versus Geography mixing remains rejected;
- SRID mismatch remains rejected;
- uncompressed DOUBLE and GEOINT-compressed physical columns;
- literal, computed geometry, and physical-column paths;
- CPU and GPU compilation paths.

### Stage 6.6 — performance and pushdown

Only after correctness:

- bounding-circle/bounding-box rejection in geographic coordinates with safe
  metre padding;
- fragment and row prefilters using conservative spherical lower bounds that
  can only reject, never accept;
- arc-level early exit for `DWithin`;
- GPU offload assessment at the refinement seam.

No fast path is admitted without a force-off mode and differential equality
against the generic path.

## Immediate work items

1. Add focused inverse-distance oracle probes generated with `pyproj.Geod`.
2. Implement the scalar spheroidal inverse primitive in extension functions.
3. Replace `ST_Distance_Point_Point_Geodesic` internals with the spheroidal
   primitive.
4. Replace `ST_Distance_Point_LineString_Geodesic` with arc-interior minimization.
5. Enable Point–LineString `ST_DWithin` only after its boolean oracle matrix
   passes; keep all broader combinations refused until implemented.
6. Build the extension bitcode/target on the smoke host and run focused SQL
   probes before widening the surface.

## Non-goals for the first slice

- GeometryCollection support.
- `use_spheroid` parser overload exposure.
- Exact certified interval arithmetic for every arc case.
- Geographic `ST_Area`.
- PMTiles, choropleth rendering, or other serving-layer work.
