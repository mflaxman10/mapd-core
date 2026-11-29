# GeoParquet FDW port — build host state (handoff)

## Build host: heavydb-smoke (us-east-1)
ssh -i ~/.ssh/firescore_keypair.pem ubuntu@3.93.54.114
Repo ~/heavydb = PUBLIC heavyai/heavydb + uncommitted rf-knife-edge mods
(backup: ~/rf-knife-edge-backup-20261129.patch — do not clobber).
Build: cd ~/heavydb && ./dev-tools/dev.sh build heavydb \
  --deps-image=ghcr.io/heavyai/heavydb/core-build-ubuntu22.04-static-cuda12.9.2-x86_64:20261121
(needs = sign; dockerized). DO NOT pass --cpu: production recipe is
"gcc / renderer / cuda / static / Release" building incrementally into
~/heavydb/build-render (warm tree, ENABLE_CUDA=ON). --cpu builds into
~/heavydb/build AND FAILS — rf-knife-edge thrust/render code needs CUDA
headers (38 pre-existing __host__ errors, none in geoparquet files).
compile iterations 1-3 fixed: arrow kv-metadata include, geo_encoding_
member placement (protected in base class), Column(i)→Column(pcol_idx)
in stats exemption. Real build log: ~/heavydb/build-render/logs/heavydb.log

## What was ported (fuzz-patched from heavydb-internal commits 1e784072a..5e9dbe8bb)
- New files: WkbDecoder.{h,cpp}, GeoParquetMetadata.{h,cpp} in DataMgr/ForeignStorage/
- GeospatialEncoder.h: processWkbElement + finishGeoElement refactor (fuzz-applied)
- ParquetGeospatialEncoder.h: GeoEncoding enum, ctor threading, WKB branch in appendData,
  geo_encoding_ member NOW protected in base class (was misplaced into LatLon subclass — fixed)
- LazyParquetChunkLoader.cpp: 9/10 hunks fuzz-applied; stats exemption for opaque binary,
  detect-time geometry typing, scan-path encoding resolution at ~line 2028,
  geo_encoding_for_column helper at ~897, factory threading
- DataMgr/CMakeLists.txt: WkbDecoder.cpp + GeoParquetMetadata.cpp added

## Compile iteration state
build-geoparquet1.log errors fixed so far: (1) arrow/util/key_value_metadata.h include
added to GeoParquetMetadata.h; (2) geo_encoding_ member placement. Build 2 running —
check ~/build-geoparquet2.log for next errors. Expect more iterations.

## NOT yet done
- gap 4: bbox-covering pruning/pushdown (largest piece, unstarted)
- end-to-end scan test of landuse.parquet mirror on maraathi after deploy
- deploy pipeline: heavyai-install packaging → maraathi

## 2026-11-29 — END-TO-END VALIDATED on heavydb-smoke
- build7 (shim) linked: binary + tarball in build-render. gomp link fix
  appended to GDAL_LIBRARIES in CMakeLists.txt (static libgdal needs it).
- gdal313/pdal ABI mismatch root cause: user bumped GDAL 3.10.3→3.13.3
  in scripts/common-functions.sh but PDAL_VERSION stayed 2.4.2 — deps
  image internally inconsistent. Chosen fix: rebuild pdal 2.8.4 in
  container layer (~/build-pdal2.sh). State: builds to 96% then H3
  symbol collision (pdal vendored H3 vs mapd-deps H3, PDALH3 prefix
  mismatch). Shim (Geospatial/Gdal313CompatShim.cpp) bridges meanwhile.
- smoke instance: ~/start-smoke.sh (LD_LIBRARY_PATH=~/cuda-stubs —
  cuda compat lib + vulkan/EGL/GL extracted from deps image; CPU
  fallback works). heavysql admin/HyperInteractive.
- VALIDATED: foreign table landuse_ll over local copy of landuse
  mirror parquet — 1594/1594 geoms decode, ST_Area byte-exact vs
  independent python oracle (4380.1499 etc). German landuse, UTM32N.
- Two scan-path fixes applied on host AND mirrored to internal repo:
  Column(i)→Column(pcol_idx) in stats exemption; encoding resolution
  must use parquet-side column name (DDL renames, e.g. geometry is a
  reserved word → geom, but geo metadata keys the parquet name).
- pkill footgun: use pattern "[b]in/heavydb" — bare pattern self-matches
  the invoking shell through ssh.
