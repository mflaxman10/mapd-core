# Design: HeavyConnect over remote GeoParquet — ST-bounded fast reads

Goal: foreign tables backed by **remote GeoParquet** (S3/HTTPS) answer
spatiotemporally-bounded queries in interactive time, by exploiting the
indices that already exist inside well-formed files — hive partitions,
row-group zone maps, bbox covering columns, cell-index columns — instead
of scanning. Correctness never depends on the index tiers: zone maps only
skip provably-disjoint data and exact predicates always re-verify.

## Non-goals

- Writing GeoParquet in the FDW path (writes stay in import/export tooling;
  the layout contract below constrains what we produce, not the scan path).
- Replacing `S3SelectDataWrapper` — it survives for CSV-ish text tables but
  is the wrong tool for parquet (per-scanned-byte cost, no zone maps, no
  geometry semantics).
- GeoArrow-native geometry encoding in v1 — WKB decode cost is acceptable
  until arrow-cpp geoarrow support matures; the design does not depend on it.
- A distributed cache tier — the NVMe region cache is per-node.

## Current state — inventory and gaps

Existing bones in `DataMgr/ForeignStorage/`:

- Parquet FDW stack: `ParquetDataWrapper`, `LazyParquetChunkLoader`,
  `TypedParquetStorageBuffer`, per-type encoders incl.
  `ParquetGeospatialImportEncoder` (WKB → heavydb geometry).
- S3 transport: `ee/FileReaderS3`, `ee/ParquetS3FileSystem`, `ee/S3Utils`.
- Cache tier: `CachingForeignStorageMgr`, `ForeignStorageCache`,
  `FileRegions` (byte-region bookkeeping — currently text-file oriented).
- Raster analog: `ee/RasterDataWrapper` for remote COGs.
- GDAL vendored via `scripts/common-functions.sh`.

Confirmed gaps (as of writing):

1. **No GeoParquet awareness** — the `geo` key-value metadata (CRS,
   encoding, bbox covering) is never parsed; geometry arrives as opaque
   binary unless re-encoded.
2. **No filter pushdown into the FDW scan** — spatial/temporal predicates
   evaluate after full row-group materialization.
3. **No row-group pruning by statistics** — parquet zone maps are invisible
   to the planner; every referenced row group is fetched.
4. **`FileRegions` granularity is text-file rows**, not parquet row groups,
   so the cache can't pin "row group 7 of file X".

## Architecture — four planes

### 1. Data-layout plane (write-time contract)

Fast remote reads are mostly layout. Contract for any GeoParquet intended
for remote query — binding on files *we* produce (Portolan/ARD exports,
mirrored rewrites), aspirational for third-party files:

- **GeoParquet 1.1**: `geo` metadata, `"encoding": "WKB"`, and a bbox
  covering struct column (`bbox.xmin/ymin/xmax/ymax`) declared in
  `"covering"` — makes every row group self-indexing.
- **Spatially sorted** (Hilbert or quadkey order) before write. Row groups
  then carry tight min/max zones. This alone is the difference between
  pruning 95% vs 5% of row groups.
- **Hive partitioning** beyond ~1GB: `tile=<quadkey-prefix>/` or
  `dt=<date>/` prefixes (mirroring Overture's `theme=/type=` layout) —
  partition pruning eliminates whole files before footers are read.
- **Time as a first-class column** (`datetime`, sorted within spatial
  tiles) so row-group stats double as a temporal zone map.
- Row groups ~64–256MB uncompressed / 50k–500k rows — big enough for
  range-read efficiency, small enough for meaningful pruning.
- For billion-row point datasets: an **`h3_cell`/`quadkey` column** (tier-3
  index, below).

### 2. Index plane — "remote indices" in three tiers

**Tier 1 — dataset/file index: the STAC catalog** (already built in
heavyai/webserver). Collections carry bbox + datetime extents; assets point
at specific files/partitions. Answers "*which files could possibly match*"
without network. Extension: foreign tables register as collections with
`via:heavyconnect` provenance keywords (the `COMMENT ON TABLE` provenance
machinery is the carrier); per-file extents live in collection `summaries`
or a sidecar manifest so file selection is a local lookup.

**Tier 2 — footer zone-map cache (the new piece).** Parquet footers are the
remote index already inside every well-formed file; the trick is not
re-fetching them per query. Persistent cache inside heavydb:

```
table: heavyai.parquet_footer_cache
key:   (url, etag | last-modified)
rows:  per row-group {
         row_group_idx, byte_offset, compressed_size, row_count,
         bbox xmin/ymin/xmax/ymax,      -- from covering col stats
         datetime min/max,              -- when present
         column_stats_json              -- remaining stats, passthrough
       }
```

Populated lazily on first touch (tail probe + footer range read — two HTTP
requests per file), etag-invalidated. At query time, row-group selection is
a **local relational scan** — zero network in the pruning loop.

**Tier 3 — in-file cell index columns.** For point-heavy datasets even zone
maps saturate; the layout contract adds `h3_cell`/`quadkey`. heavydb
computes the covering cell set for the query envelope locally (pure math)
and pushes `h3_cell IN (...)` as a zone-map/equality predicate — pruning
*within* row groups via page-level statistics. This is what keeps
Overture-scale data interactive.

### 3. Execution plane — the pushdown pipeline

Query flow for
`SELECT ... FROM ft_x WHERE ST_Intersects(geom, env) AND datetime BETWEEN ...`:

```
planner extracts spatial/temporal predicates on the foreign table
  → scan node receives PushDownExpr {column → envelope/interval}
  → ParquetDataWrapper consults footer cache; row groups whose zone
    maps are provably disjoint are dropped
  → surviving row groups fetched by HTTP range read, parallel, through
    FileReaderS3; adjacent survivors coalesced into single range reads
    (range latency ~30–80ms dominates — coalescing + parallelism matter
    more than bandwidth)
  → byte regions cached locally: FileRegions generalized to row-group
    granularity, key (url, etag, byte_range), LRU on NVMe — repeat
    queries never re-download
  → decode: WKB via existing ParquetGeospatialImportEncoder path;
    scalars through the in-place encoders
  → exact ST predicates re-verify rows (zone maps are conservative —
    correct by construction)
```

heavydb-internal changes by component:

| Component | Change |
|---|---|
| `ParquetDataWrapper` | parse `geo` kv-metadata; accept `PushDownExpr`; prune against footer-cache zone maps |
| `ParquetFooterCache` (new) | internal table + lazy populate + etag invalidation; reuse `ForeignStorageCache` infra |
| `FileRegions` | generalize to byte ranges of parquet row groups (already byte-offset based — small extension) |
| `LazyParquetChunkLoader` | row-group-level lazy loading keyed by the pruned set |
| scan/optimizer seam | minimal protocol passing spatial intersector + interval constraints down through `ForeignDataWrapper::scan` |
| arrow/parquet-cpp | upgrade to current release — page index, DELTA encodings, bloom filters, async ranged-read IO with coalescing (`arrow::io::RandomAccessFile` over S3) |
| GDAL | 3.10/3.11+: its Parquet driver reads GeoParquet 1.1 with bbox-covering spatial filtering — roles: reference impl for covering-metadata parsing, validation/QA of files we write, writer side for our own exports. Not the runtime scan path. |

### 4. Serving plane

- Foreign tables surface as STAC collections (`via:heavyconnect` keyword);
  existing preview pipeline works unchanged once rows materialize —
  thumbnails for remote datasets with zero copy.
- Federation composes: a peer catalog advertising GeoParquet assets →
  register → query; the STAC extent is the tier-1 index for free.

## Layout quality caveat

Zone-map quality is a function of write-time sort order. Third-party files
we don't control — including Overture, which is not Hilbert-sorted within
types — prune poorly. Degradation is graceful (more row groups fetched,
never wrong answers), but the mitigation for hot datasets is
**mirror-and-rewrite** into our own layout on our own bucket — a one-pass
GDAL/DuckDB job per refresh.

## Phasing

1. **Layout contract + registration tooling** — scripts/config only: write
   exports to the contract (GDAL CLI suffices), register existing remote
   parquet (Overture divisions/buildings) as foreign tables today, catalog
   them. Correctness immediate; partial perf via partition pruning.
2. **Footer cache + zone-map pruning** — the core C++ win; this is where
   "quick response given ST bounds" is actually decided.
3. **Row-group region cache** — NVMe tiering for repeat/interactive loads.
4. **Cell-index columns + bloom filters** — billion-row datasets; needs the
   arrow upgrade.
5. **GeoArrow native** — drops WKB decode (~30–40% of scan CPU on
   geometry-heavy scans); adopt when arrow-cpp support matures.

## Verification approach

- Correctness: queries over FT vs the same data imported natively must
  match exactly — zone-map pruning is skip-only, but the harness catches
  stats edge cases (null stats, NaN bboxes, antimeridian).
- Perf harness: fixed ST-bounded query set against a spatially-sorted
  reference dataset; measure bytes-fetched and wall time per phase gate.
  Bytes-fetched is the honest metric — it isolates pruning quality from
  network weather.

---

## Addendum: native WKB decode — the throughput-critical core (phase 2 prerequisite)

Found while grounding the live-link work (2026-11-29): heavydb's parquet
geo support was built for **WKT-in-string-columns**. Every existing WKB
path — scan and import alike — is OGR-mediated
(`Geospatial/Types.cpp: createFromWkbView → OGRGeometryFactory::createFromWkb`).
For scan throughput on geometry-heavy files this is the dominant cost,
not I/O.

### Why OGR is the wrong shape for the scan hot loop

The OGR roundtrip per row is: allocate an `OGRGeometry` object tree
(heap nodes per ring/point sequence, virtual dispatch per type), walk
the WKB once to build it, walk the object tree again to extract
coordinates into heavydb's buffers, then destroy the tree. Two
traversals + allocation churn per row, single-threaded latency
dominated by malloc, not bytes.

heavydb's physical geometry storage is **decomposed sub-columns** — a
flat `coords` double array, `bounds` (4 doubles), ring/line sizes,
poly ring counts. WKB's wire layout is nearly the same shape: polygon
rings are contiguous little-endian double runs separated only by count
prefixes. A native decoder can therefore be **single-pass,
zero-allocation in the loop**:

```
per row:
  read endianness byte + type word (fixed 5-byte header)
  switch(type):
    POINT:      append 2 doubles; bounds = the point
    LINESTRING: read count; bulk-copy count*2 doubles; line size = count
    POLYGON:    per ring: read count; bulk-copy; ring size append
    MULTI*:     recurse over members sharing the row's buffers
  bounds min/max accumulated inline during the copies
```

- Little-endian WKB on x86 (the overwhelmingly common case — geopandas,
  GDAL, duckdb all default to it) makes each ring copy a **memcpy plus
  a running min/max** — memory-bandwidth speed, hundreds of MB/s/core.
- Big-endian rows (legal but rare) take a byte-swap branch per double;
  correct, slower, never wrong.
- Z/M ordinates: GeoParquet 1.1 practice is XY-only for most holdings,
  but the type word carries the dimensionality — stride handling is a
  constant, not a redesign.
- Output buffers are the chunk's own column buffers — no per-row
  allocation at all beyond the amortized buffer growth.

Expected gap versus OGR: conservatively 3–10× on polygon-heavy scans,
more on point clouds (where per-row fixed costs dominate entirely).

### Correctness posture

WKB is a dead-simple format — the risk is not complexity but edge
coverage: empty geometries, empty rings, multi-type heterogeneity,
endianness mix within a file, NaN coordinates, truncated/corrupt rows
(must fail the row, not the scan). The decoder is exactly the kind of
component that should be built **standalone-first with a fuzz-ish test
corpus** — round-trip against OGR's parser as the reference oracle on
real files (Overture, geopandas output, our own mirrors) — before the
scan path integration, which is then mechanical:

1. `geo` kv-metadata parse (gap 1) feeds encoding detection.
2. `ParquetGeospatialEncoder` gains a WKB branch selected by that
   metadata — WKT path untouched, no regression surface for
   string-column geo.
3. Validation: `geos_validate_wkb`-equivalent checks only under the
   existing `geo_validate_geometry` table option; default is trust
   (validation is per-row cost the format rarely justifies).

### What this buys beyond scan speed

The same decoder is the import-path win too — GeoParquet imports
currently pay the same OGR tax. One component, two hot paths.
And it is the prerequisite for everything downstream in the execution
plane: pruning only matters when decode isn't the bottleneck anyway,
so this sequences strictly before the pushdown work in gap 4.

---

## Addendum 2: gap 4 implementation plan — grounded in scan-path archaeology (2026-11-29)

What the source actually showed (correcting earlier assumptions):

- **Row groups already map to fragments** (`fragment_to_row_group_interval_map_`,
  `ParquetDataWrapper::metadataScanRowGroupMetadata`) — the granularity
  substrate exists.
- **The executor already fragment-skips** (`Executor::skipFragment`,
  Execute.cpp:4656) comparing conjunctive simple quals against per-fragment
  chunk-metadata min/max — generically, foreign tables included. No planner
  surgery is needed for scalar/temporal pruning: it engages automatically
  once chunk stats exist.
- **CORRECTION (same day, closer read): scalar chunk stats ALREADY come
  from footer statistics, not data scans** — `ParquetInPlaceEncoder::
  getRowGroupMetadata` reads `stats->EncodeMin/EncodeMax` directly.
  Metadata scan does NOT scan data for scalar columns. The original
  tier-2 sketch overstated the problem; what remains is genuinely
  spatial-only.

### Increment 0 — verify scalar pruning end-to-end (empirical gate)

The chain footer-stats → chunk metadata → fragment skipping *should*
already prune scalar/temporal predicates on foreign tables. Verify on a
multi-row-group test file before building anything: bytes-fetched or
scan time for a selective scalar predicate vs full scan. If it already
works, increment 1 as originally scoped is unnecessary — the substrate
exists and only the spatial half of gap 4 is real work.

### Increment 1 — spatial zone maps on geometry physical columns

The genuine gap: geometry columns carry no usable zone maps. heavydb
geo physical layout includes a `bounds` fixed-array column (4 doubles
per row: xmin/ymin/xmax/ymax per row). Footer stats don't cover arrays,
but GeoParquet 1.1 bbox covering leaves are scalar floats WITH stats —
the zone map data exists in the file, one indirection removed.

Implementation: during metadata scan, when the geo metadata declares a
covering for the geometry column, read the bbox leaf stats and populate
chunk stats for the geometry column's `bounds` physical column —
per-dimension min/max across the row group. This requires chunk stats
on fixed-length arrays to mean elementwise min/max (check how
ChunkStats encodes array bounds — may already exist for geo import
path, which computes bounds stats per chunk natively).

### Increment 2 — spatial-aware fragment skipping in the executor

Teach the qual extraction: `ST_Intersects(geom_col, <const envelope>)`
(and the ST_Contains/ST_Within family where semantics allow) →
envelope-overlap test against the bounds physical column's fragment
stats. Conservative skip-only: fragment pruned iff provably disjoint.
Envelope extraction handles the constant-geometry cases first —
parameterized/dynamic envelopes fall back to scan.
### Increment 2 — bbox columns as user-visible pruning substrate

GeoParquet 1.1 covering bbox struct leaves are scalar float columns in
the parquet schema. When present, they can be mapped as ordinary foreign
table columns (xmin/ymin/xmax/ymax DOUBLE) — queries written as
`WHERE xmax >= :x1 AND xmin <= :x2 AND ymax >= :y1 AND ymin <= :y2`
then prune through increment 1 with zero additional code. This is the
manual-but-honest spatial path; document the pattern in the livelink
endpoint's DDL generation so linked bbox-aware tables expose the columns
by default.

### Increment 3 — automatic spatial seam (sized after 1+2 land)

Teaching skipFragment spatial semantics: ST_Intersects(geom, const-env)
on a geo column → envelope overlap test against the bounds physical
column's stats. Requires (a) bounds array stats populated per fragment
(min/max per dimension — computable from bbox footer stats covering
the row group), (b) executor qual extraction for geo function forms.
This is the planner-adjacent work; do not start before increments 1-2
prove the substrate.

### What is deliberately out

- The relational `parquet_footer_cache` table from the original tier-2
  sketch — unnecessary for v1: footers are already cached in-process by
  FileReaderCache; a persistent cross-restart cache is a refinement, not
  the critical path.
- Row-group byte-region NVMe cache (design phase 3) — orthogonal,
  unchanged.
