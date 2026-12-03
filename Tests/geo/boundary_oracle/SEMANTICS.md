# Geosql semantics rulings — Phase 3.2 decision doc (2026-12-03)

Each cataloged divergence gets exactly one ruling:

- **CONFORM** — change heavydb to match the sealed PostGIS oracle / OGC
  semantics. The current behavior is a bug.
- **DEVIATION** — keep heavydb behavior, document it. Chosen only when the
  deviation is defensible and conformance cost is disproportionate.
- **FIX-INDEPENDENT** — the oracle doesn't decide this: internal
  contradiction or engine-defined territory. Rule by first principles.

Executable side: `p32_null_matrix.py` (baseline capture +
internal-consistency invariants). Baseline: `p32_baseline_8a13769e10.csv`
(pre-12ce339ef build). Rulings marked [VERIFY] need live re-probe after the
fix lands.

---

## R1 — internal consistency is non-negotiable law (FIX-INDEPENDENT)

A predicate answer must be the exact answer *and* the engine must not
contradict itself. These invariants hold in every semantics, on every input,
with no oracle needed:

1. `ST_Contains(a,b) ⟹ ST_Intersects(a,b)`
2. `ST_Intersects(a,b) ⟺ ¬ST_Disjoint(a,b)`
3. `ST_Within(b,a) ⟺ ST_Contains(a,b)`
4. `ST_Equals(a,b) ⟺ ST_Equals(b,a)` (symmetry)
5. `ST_Disjoint(a,b) ⟺ ST_Disjoint(b,a)`
6. `ST_Distance(a,b) = 0 ⟺ ST_Intersects(a,b)` for closed geometries

**Violations measured live (8a13769e10, p32 baseline):**

| pair | contains | intersects | disjoint | broken law |
|---|---|---|---|---|
| `hole.on_hole_edge`  | TRUE | FALSE | **TRUE** | #1 (and absurdly contains∧disjoint) |
| `hole.on_hole_vertex`| TRUE | FALSE | **TRUE** | #1 |

Ruling: **BUG.** The contains-with-hole crossing-count treats hole rings as
interior-containing while intersects treats them as boundary-excluding.
Root cause to verify: independent ring-winding implementations per
predicate (Phase-0 hypothesis). Fix = unify on one ring-semantics
implementation, then re-derive both predicates from it. [VERIFY]

**Update (b36e86955d+patch, 2026-12-03):** a `point_in_polygon_winding_number`
fix (exact on-segment test for both edge modes, incl. horizontal edges;
`ExtensionFunctionsGeo.hpp` ~line 653) landed and CHANGED the POLYGON path:
`hole.on_hole_edge` is now contains=FALSE / intersects=TRUE on physical
POLYGON — internally consistent and PostGIS-conformant. **However the
MULTIPOLYGON impl (`Contains_MultiPolygon_Point_Impl`, ~line 4819) still
returns intersects=FALSE for the same pair** — physical MULTIPOLYGON and
flatbuffer MULTIPOLYGON agree with each other, disagreeing with POLYGON.
Residual ruling: same BUG, narrowed to the multipolygon impl — the winding
fix needs to be applied to (or shared with) the multipolygon point-in-poly
walk. Flatbuffer operands verified at exact parity with physical columns on
this case.

## R2 — point-in-polygon boundary contact (Finding 1, first half)

`pip.on_edge`/`tri.on_slant`/`mag.large_on_edge`/`mag.tiny_coords`: point
exactly on a polygon edge → oracle FALSE, heavydb TRUE for both
ST_Contains and ST_Within.

Ruling: **CONFORM.** OGC DE-9IM Contains excludes boundary; Covers is the
boundary-inclusive predicate. heavydb's pip is covers-flavored. Options:
(a) make Contains/Within boundary-exclusive (PostGIS-exact) and expose
ST_Covers/ST_CoveredBy for the inclusive semantics — the types exist in
GEOS; (b) document covers-flavored deviation. Preference: (a) — the
boundary surface is exactly where downstream correctness lives, and
"contained means strictly interior" is the defensible contract. The
distinct predicate ST_Covers gives users who want the old behavior an
explicit route. [USER SIGN-OFF NEEDED — observable behavior change]

## R3 — polygon-polygon self-containment (Finding 1, second half)

`pp.identical`/`pp.reversed_ring`: oracle TRUE (a polygon contains itself),
heavydb FALSE.

Ruling: **CONFORM (coupled to R2).** The two halves of Finding 1 cannot be
repaired independently — they are the same incoherence seen from two type
combinations. The fix is one DE-9IM-consistent contains implementation
applied uniformly: strictly-interior for pip AND self-containing for pp.
With a unified implementation both halves conform simultaneously.
[VERIFY against oracle after R2/R6 fixes]

## R4 — epsilon-scale boundary classification (Finding 3)

Sub-1e-8 distances snap to 0; epsilon-adjacent points invert inside/outside
in BOTH directions; distance kernel returns exactly 0 for (0,0)-(0,1e-9).

Ruling: **BUG — CONFORM to exact-double evaluation.** The comparison
contract already rules: predicate answers must be exact for the input
coordinates, and constructed-coordinate outputs get stated tolerance. A
1e-9 gap is an input-coordinate fact, not a rounding artifact; snapping it
violates "exact where the contract is exact." Mechanism is Phase-3.2+
investigation (FP32 evaluation or explicit epsilon in the
distance/predicate path). Until fixed, this is cataloged as the known
exact-predicates gap: boolean verdicts within ~1e-8 of a boundary are
unreliable in both directions.

## R5 — ST_Perimeter excludes hole rings (Finding 4)

Oracle counts all rings (48 for the holed square); heavydb counts the
shell only (40).

Ruling: **CONFORM.** PostGIS's definition (sum of all ring lengths) is
the defensible reference; shell-only is not a documented-semantic choice,
it's an implementation shortcut — the shell is physical-column slot 0 while
hole rings need the sizes arrays. The 3.1 slot decoders make all rings
reachable; fix is mechanical. [VERIFY]

## R6 — degenerate ring intersection (Finding 5)

Repeated-single-point ring `POLYGON((3 3,3 3,3 3,3 3))` vs `POINT(3 3)`:
oracle intersects FALSE (degenerate ring isn't a valid polygon boundary),
heavydb TRUE.

Ruling: **DEVIATION-DOCUMENTED, deferred.** Degenerate rings are invalid
input (unclosed/zero-area); OGC semantics on invalid input is
unspecified — PostGIS's FALSE is itself an artifact of its validation
order. Catalog as known-divergence-on-invalid-input; do not engineer to
match. Revisit if invalid-input handling is formalized.

## R7 — NULL propagation (null-input-garbage)

Ruling (from Phase-1.2, now executable): **NULL in → NULL out, for every
geo function family. This is plain SQL correctness, not an error-model
choice.**

Measured baseline (8a13769e10 — pre-12ce339ef):

| input × family | current | required | verdict |
|---|---|---|---|
| NULL col → accessors (X,Y,Area,Perimeter,NPoints,NRings,NumGeoms,YMax,Centroid) | NULL | NULL | already correct |
| NULL col → **ST_XMin** | **4.45e-308** (geo-null sentinel leaks as value) | NULL | **BUG** |
| NULL col → predicates (Contains,Intersects,Within,Distance,DWithin,contains_rhs) | NULL | NULL | already correct |
| NULL col → **ST_Equals** | **false** | NULL | **BUG** |
| NULL col → Transform/SetSRID | NULL | NULL | already correct |
| NULL col → **ST_Buffer** | phantom `MULTIPOLYGON(((0 0,1.23e-7 …)))`, area ~7.6e-15 | NULL | **BUG** (12ce339ef claims to fix GEOS-op leg [VERIFY on new build]) |
| NULL col → `g IS NULL` | true | true | correct |
| NULL literal → ST_AsText(NULL), ST_Area(CAST(NULL AS GEOMETRY)), ST_Contains(CAST(NULL…)) | controlled type errors | NULL (PostGIS) | capability gap — NULL geo literal is untypeable; rule: **defer**, low value, type-system work |
| ST_GeomFromText(NULL) | controlled error | error or NULL — both defensible | controlled error acceptable |

Boundary cases needing rulings:
- `ST_Equals(a, NULL)` → NULL not false (equals is a predicate; NULL
  propagates). **BUG.**
- Sentinel leak (`ST_XMin`): the 4.45e-308 geo-null sentinel must become
  SQL NULL at the accessor boundary, not surface as a value. **BUG.**

## R8 — EMPTY geometry

Current state (measured): POINT EMPTY / LINESTRING EMPTY **parse**
(error only fires at arg-type check downstream); POLYGON / MULTIPOLYGON
EMPTY fail WKT parse with controlled error; **GEOMETRYCOLLECTION EMPTY →
server-fatal SIGABRT** (`UNREACHABLE` at RelAlgTranslatorGeo.cpp:260 —
GeoGeometryCollection is a stub; empty collection constructs, then the
type-map switch aborts).

Rulings:
1. **GEOMETRYCOLLECTION EMPTY must be a controlled error, not SIGABRT —
   BUG, availability.** Convert the UNREACHABLE default to a thrown
   "unsupported geometry type" error. Cheapest fix, highest value —
   any parseable-but-unsupported type (collection, curved types later)
   takes this path.
2. **EMPTY overall: DEVIATION-DOCUMENTED for now.** PostGIS mostly
   answers NULL for EMPTY probes (some FALSE). heavydb: reject at parse
   with a controlled error — preferable to half-support, which is what
   produced the SIGABRT. Consistent rejection > inconsistent acceptance.
   Full EMPTY support is a separate feature decision (oracle answers
   already captured in oracle_capture/ for whenever it lands).
3. Where EMPTY does parse (POINT/LINESTRING), downstream functions must
   still not crash — same controlled-error contract.

## R9 — silent-acceptance ingestion (av_matrix findings)

| input | current | ruling |
|---|---|---|
| unclosed ring | auto-closes, area 100 | **DEVIATION** — lenient ingest acceptable; PostGIS also tolerates in some paths; document |
| NaN coord | accepted, propagates NaN | **BUG-lite: document now; reject-or-NULL decision deferred to input-validation pass** |
| 1e308 / 1e-308 coords | accepted | DEVIATION — parseable doubles; downstream semantics is the caller's problem |
| zero-width buffer | ~5e-15 residue | **BUG** — should be EMPTY-or-NULL per GEOS contract; same null-garbage class as R7 |
| disjoint intersection | ~7.6e-15 residue | **BUG** — empty intersection should yield EMPTY-or-NULL, not epsilon-area |
| hole outside shell | area 0 | DEVIATION — invalid input, meaningless output, no crash; document |
| antimeridian planar distance | 359.998° planar | already ruled: D6 — SRID-dependent semantics live in typed columns; literal eval is planar by design |

## R10 — `ST_Equals(NULL)` symmetry edge

`colnull.pred.equals` → false on NULL row. Combined with R7: equals must
propagate NULL. Note the type-combo angle: `equals_ba` on identical
polygons → false (R3 covers identical-polygon handling).

---

## Execution map

| ruling | fix site (candidate) | verify |
|---|---|---|
| R1 hole contradiction | ring-crossing impl shared by Contains/Intersects kernels (Geos_* or native pip) | p32_null_matrix invariants + oracle |
| R2/R3 contains coherence | single DE-9IM-consistent contains (GEOS path) or ruled covers-flavored native impl | boundary_oracle re-run |
| R4 epsilon snap | find FP32/epsilon in distance+predicate path | eps probes at 1e-7..1e-10 ladder |
| R5 perimeter holes | AreaPerimeter codegen iterate all rings via slot decoders | unary.hole_area probe |
| R7 sentinel leak | XMin/XMax/YMin/YMax accessors map sentinel→NULL at codegen nullcheck | colnull.accessor.xmin |
| R7 buffer garbage | GEOS-op null propagation (12ce339ef — verify) + non-GEOS ctor paths | ctornull.buffer |
| R7 equals-null | equals kernel null propagation | colnull.pred.equals |
| R8 collection abort | UNREACHABLE → throw in translateGeoFunctionArg type map | empty.parse.geometrycollection_empty |
| R9 zero-buffer/disjoint-intersection residue | GEOS empty→NULL/EMPTY normalization at output boundary | degen.* |

Sealed artifacts: `p32_null_matrix.py` (probe+capture+invariants),
`p32_baseline_8a13769e10.csv` (pre-fix truth). Post-fix re-capture diffs
against this baseline — no silent rebaselining.
