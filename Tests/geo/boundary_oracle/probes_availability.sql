-- Availability probe matrix — malformed/degenerate inputs through every
-- geo entry path. Each probe is independent; a SERVER-DOWN result is the
-- availability finding. Run against a SACRIFICIAL test instance only.
-- Format identical to probes.sql: SELECT '<key>' AS k, <expr> AS v;

-- malformed WKT syntax
SELECT 'wkt.garbage' AS k, ST_X(ST_GeomFromText('POINT(1')) AS v;
SELECT 'wkt.empty_string' AS k, ST_X(ST_GeomFromText('')) AS v;
SELECT 'wkt.not_wkt' AS k, ST_X(ST_GeomFromText('hello world')) AS v;
SELECT 'wkt.unclosed_ring' AS k, ST_Area(ST_GeomFromText('POLYGON((0 0,10 0,10 10,0 10))')) AS v;
SELECT 'wkt.three_point_ring' AS k, ST_Area(ST_GeomFromText('POLYGON((0 0,10 0,0 0))')) AS v;
SELECT 'wkt.two_point_ring' AS k, ST_Area(ST_GeomFromText('POLYGON((0 0,0 0))')) AS v;
SELECT 'wkt.nan_coord' AS k, ST_X(ST_GeomFromText('POINT(NaN 1)')) AS v;
SELECT 'wkt.inf_coord' AS k, ST_X(ST_GeomFromText('POINT(1e999 1)')) AS v;
SELECT 'wkt.huge_coord' AS k, ST_X(ST_GeomFromText('POINT(1e308 1)')) AS v;
SELECT 'wkt.tiny_coord' AS k, ST_X(ST_GeomFromText('POINT(1e-308 1)')) AS v;
SELECT 'wkt.empty_point' AS k, ST_X(ST_GeomFromText('POINT EMPTY')) AS v;
SELECT 'wkt.empty_poly_area' AS k, ST_Area(ST_GeomFromText('POLYGON EMPTY')) AS v;
SELECT 'wkt.empty_contains' AS k, ST_Contains(ST_GeomFromText('POLYGON((0 0,10 0,10 10,0 10,0 0))'), ST_GeomFromText('POINT EMPTY')) AS v;

-- degenerate but parseable geometry through predicates
SELECT 'deg.selfintersect_contains' AS k, ST_Contains(ST_GeomFromText('POLYGON((0 0,10 10,10 0,0 10,0 0))'), ST_GeomFromText('POINT(5 5)')) AS v;
SELECT 'deg.repeated_points_area' AS k, ST_Area(ST_GeomFromText('POLYGON((5 5,5 5,5 5,5 5))')) AS v;
SELECT 'deg.collinear_area' AS k, ST_Area(ST_GeomFromText('POLYGON((0 0,5 0,10 0,0 0))')) AS v;
SELECT 'deg.collinear_contains' AS k, ST_Contains(ST_GeomFromText('POLYGON((0 0,5 0,10 0,0 0))'), ST_GeomFromText('POINT(5 0)')) AS v;
SELECT 'deg.dup_vertex_area' AS k, ST_Area(ST_GeomFromText('POLYGON((0 0,5 0,5 0,10 0,10 10,0 10,0 0))')) AS v;
SELECT 'deg.hole_outside_shell' AS k, ST_Area(ST_GeomFromText('POLYGON((0 0,10 0,10 10,0 10,0 0),(20 20,30 20,30 30,20 30,20 20))')) AS v;
SELECT 'deg.ring_crossing_hole' AS k, ST_Contains(ST_GeomFromText('POLYGON((0 0,10 0,10 10,0 10,0 0),(4 4,6 4,6 6,4 6,4 4))'), ST_GeomFromText('POINT(5 5)')) AS v;

-- GEOS-backed constructors on degenerate input (dlopen path)
SELECT 'geos.buffer_point' AS k, ST_Area(ST_Buffer(ST_GeomFromText('POINT(0 0)'), 1.0)) AS v;
SELECT 'geos.buffer_empty' AS k, ST_Area(ST_Buffer(ST_GeomFromText('POINT EMPTY'), 1.0)) AS v;
SELECT 'geos.buffer_zero' AS k, ST_Area(ST_Buffer(ST_GeomFromText('POINT(0 0)'), 0.0)) AS v;
SELECT 'geos.buffer_negative' AS k, ST_Area(ST_Buffer(ST_GeomFromText('POLYGON((0 0,10 0,10 10,0 10,0 0))'), -1.0)) AS v;
SELECT 'geos.buffer_huge' AS k, ST_Area(ST_Buffer(ST_GeomFromText('POINT(0 0)'), 1e6)) AS v;
SELECT 'geos.intersection_disjoint' AS k, ST_Area(ST_Intersection(ST_GeomFromText('POLYGON((0 0,1 0,1 1,0 1,0 0))'), ST_GeomFromText('POLYGON((5 5,6 5,6 6,5 6,5 5))'))) AS v;
SELECT 'geos.intersection_invalid' AS k, ST_Area(ST_Intersection(ST_GeomFromText('POLYGON((0 0,10 10,10 0,0 10,0 0))'), ST_GeomFromText('POLYGON((0 0,10 0,10 10,0 10,0 0))'))) AS v;

-- extreme values in predicates
SELECT 'ext.distance_antipodal' AS k, ST_Distance(ST_GeomFromText('POINT(-179.999 0)'), ST_GeomFromText('POINT(179.999 0)')) AS v;
SELECT 'ext.distance_identical' AS k, ST_Distance(ST_GeomFromText('POINT(5 5)'), ST_GeomFromText('POINT(5 5)')) AS v;
SELECT 'ext.nan_in_distance' AS k, ST_Distance(ST_GeomFromText('POINT(0 0)'), ST_GeomFromText('POINT(NaN 0)')) AS v;
