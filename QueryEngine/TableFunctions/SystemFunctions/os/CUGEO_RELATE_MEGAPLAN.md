# Megaplan: complete the cuGeo SDK predicate surface (RELATE ops)

Goal: `tf_cugeo_st_crosses`, `tf_cugeo_st_overlaps`, `tf_cugeo_st_equals`
(+ optionally `tf_cugeo_st_relate` returning the 9-char DE-9IM matrix).

## SDK surface (vendored `include/cugeo/geometry/cuda/api.h`)

`cugeo_geometry_cuda_evaluate_selected_relate_device` — takes the SAME
`cugeo_geometry_cuda_cuda_region_pair_selection_desc` (device `(i,i)` pair
maps) the bridge already builds for `evaluate_selected_region_pairs_device`,
plus `cugeo_geometry_cuda_relate_request{struct_size, result_kind,
requirements[9], ...}`:

- **Matrix mode** (`result_kind=CUGEO_GEOMETRY_CUDA_RESULT_RELATIONS=14`,
  requirements all zero): 9 row-major ASCII cells `F/0/1/2` per pair via
  `result_copy_relations_host(cells, validity, capacity)` — cells buffer is
  9*capacity bytes. Also `result_export_relate_arrow_device` →
  Arrow FixedSizeBinary(9).
- **Boolean mode** (`result_kind=CUGEO_GEOMETRY_CUDA_RESULT_BOOLEANS`):
  `requirements[c]` is a 4-bit admit-set per cell, bits F=1,0=2,1=4,2=8
  (T = {0,1,2} = 14, `*` = 15). Output reuses `copy_booleans_host` — nearly
  free integration with existing plumbing.
- Contract: `cugeo-geometry/backends/cuda/contracts/selected-relate.md`.
  Missing map entries `UINT64_MAX` suppress the pair; different SRIDs →
  `CRS_MISMATCH`; unsupported families → `CUGEO_GEOMETRY_CUDA_UNSUPPORTED`
  (capability gap).

## Hard constraint — relate domain

Contract admission: **each demanded pair must contain at least one Point
family; the other operand is Point, Polygon or MultiPolygon.**
LineString pairs and polygonal/polygonal pairs are refused
(`CUGEO_GEOMETRY_CUDA_UNSUPPORTED`). Consequences:

- `st_equals`: shippable for Point/Point only today (mask `T*F**FFF*` →
  requirements `{14,15,1,15,15,1,1,1,15}`). Poly/poly etc. = capability gap.
- `st_crosses`: needs a line or equal-dim interior/boundary interplay —
  NOTHING in the current domain crosses (P/P, P/A can't). Dead until SDK
  widens. Ship TF anyway for domain completeness? Prefer ship: callers get
  honest `UNSUPPORTED` capability refusals instead of a missing function —
  BUT HeavyAI TF errors abort the query rather than per-row NULL. Decide:
  better to keep TFs unregistered until domain exists, and record the gap
  in the oracle suite as capability-gap.
- `st_overlaps`: same situation — needs same-dim non-point pairs.
- `st_relate`: real value — P/P, P/A, A/P, P/MP, MP/P all in domain.

## Phases

### Phase A — bridge work, shippable now
1. `tf_cugeo_st_equals` — restrict instantiation to `GeoPoint×GeoPoint`
   (generator comment: TL=TR=[GeoPoint]). Boolean-mode request, mask above.
   Reuse existing `WkbColumn`/selection-desc/`copy_booleans_host` path;
   only the request struct + entry point differ.
2. `tf_cugeo_st_relate` — matrix mode, out `Column<Text>` 9-char DE-9IM.
   Admit TL=[GeoPoint], TR=[GeoPoint,GeoPolygon,GeoMultiPolygon] and the
   swapped instantiations. Host copy cells → std::string(9) → Text output.
   NULL/empty rows already masked upstream → NULL text.
3. Whitelist both names (ALPHABETICALLY — `crosses` reserved slot exists
   already? no — add `cugeo_st_equals`, `cugeo_st_relate` sorted in).
4. `.cpp`: `evaluate_selected_relate` next to `evaluate_region_pairs`;
   symbol-load check alongside existing entry points.
5. Rebuild on smoke (`/home/ubuntu/build-cugeo-bridge.sh`), deploy as
   install-cugeo-v5, run `Tests/geo/cugeo_oracle` suite — `st_equals`
   rows for non-P/P cases stay capability-gap.

### Phase B — SDK-side widening (upstream cugeo-geometry, not this repo)
Extend `selected-relate.md` admission + kernels to LineString operands and
polygonal/polygonal pairs. Then unlock in the bridge:
- `st_equals` all families (`T*F**FFF*`).
- `st_overlaps`: masks by dim pair — P/P & A/A: `T*T***T**`; L/L:
  `1*T***T**`. Mask selection is static per template instantiation
  (column family fixes dimension: P=0, L=1, A=2; MultiPolygon counts as A).
- `st_crosses`: masks by (dimA,dimB): P/L, P/A, L/A → `T*T***T**`;
  L/P, A/P, A/L → `T*****T**`; L/L → `0********`.
- Mixed-family batches: family is fixed per column → per-instantiation
  mask is correct.

### Phase C — verification & suite
- `Tests/geo/cugeo_oracle/answers_cugeo_expected.csv` already carries
  crosses/overlaps/equals rows (PostGIS 3.6): they read capability-gap
  until Phase B lands; flip as support grows. Add probe ops to
  `gen_probes.py` `OPS` map as TFs ship (`st_relate` needs a text-value
  compare path — compare.py treats it as exact string match).
- Regressions: NULL row, computed-empty row, Phx/LA distance suite.

## Open questions to resolve empirically
- Is `GeoMultiPoint` a "Point family" operand for relate admission?
  (Contract says "at least one Point family" — verify on maraathi.)
- EMPTY handling inside relate (contract defines `FFFFFFFF2` for
  empty/empty) — bridge masks upstream → NULL regardless; verify no
  crash on the masked rows (payload skipped already).
- `row_id` output column: keep for TF convention.

## Effort estimate
Phase A: ~1 build cycle (relate call mirrors existing ~80-line
`evaluate_region_pairs` plumbing + 2 TF decls). Phase B is upstream
cugeo-geometry contract+kernel work — separate repo, separate session.

## Operational trap — derive_operand re-images multi families (2026-12-06)

The bridge's `derive_operand(INTERSECTS_OPERAND)` runs
`intersects_operand.cu`, which copies only WKB families 1,2,3,6
verbatim (`row.whole = family<=3 || family==6`). Families 4/5/7 are
*imaged*: a 1-member MultiPoint collapses to Point; multi-member rows
are wrapped in a synthetic family-6 record. Downstream kernels never
see the original family — new relate domains (issue #6 MP×P hit this)
must be verified through the derive seam, not just direct
`evaluate_selected_relate`. Verify each new family's operand imaging
before widening bridge stanzas.
