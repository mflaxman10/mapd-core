#!/usr/bin/env bash
# End-to-end zarr raster import tests for heavydb.
#
# Validates the behaviors established 2026-11-29 (see GEOZARR_RASTER_HANDOFF.md):
#   1. zarr v2 + _ARRAY_DIMENSIONS/x/y/_CRS  -> COPY yields raster_lon/raster_lat in WGS84
#   2. zarr v3 + dimension_names/x/y/_CRS    -> same
#   3. zarr v2 without _CRS                  -> importer demands raster_x/raster_y SMALLINT
#   4. exact row counts (H*W)
#   5. band-to-column assignment is POSITIONAL (GDAL enumeration order), not
#      by name — values land consistently within whichever column they map to
#
# Usage: run_tests.sh <heavysql> <fixture_dir> [db] [user] [pass]
set -u
HEAVYSQL="${1:?usage: run_tests.sh <heavysql> <fixture_dir> [db] [user] [pass]}"
FIX="${2:?fixture dir required}"
DB="${3:-heavyai}"
USER="${4:-admin}"
PASS="${5:-HyperInteractive}"

PASS_N=0; FAIL_N=0
run_sql() { echo "$1" | LD_LIBRARY_PATH=${LD_LIBRARY_PATH:-/home/ubuntu/cuda-stubs} "$HEAVYSQL" -u "$USER" -p "$PASS" "$DB" 2>&1; }
# extract first data row (line after header) field 1
val1() { echo "$1" | grep -v "^User admin" | awk 'NR==2{print $1}' | tr -d '|' ; }

check() {
  if [ "$2" = "$3" ]; then PASS_N=$((PASS_N+1)); echo "PASS: $1";
  else FAIL_N=$((FAIL_N+1)); echo "FAIL: $1 — expected [$2] got [$3]"; fi
}

for fmt in v2 v3; do
  T="zt_${fmt}"
  run_sql "DROP TABLE IF EXISTS $T;" >/dev/null
  run_sql "CREATE TABLE $T (raster_lon DOUBLE, raster_lat DOUBLE, b02 INT, b08 INT);" >/dev/null
  run_sql "COPY $T FROM '$FIX/${fmt}_georef.zarr' WITH (source_type='raster_file');" >/dev/null
  n=$(val1 "$(run_sql "SELECT COUNT(*) FROM $T;")")
  check "$fmt row count 64" "64" "$n"
  # band ordering is positional/enumeration-based: the two columns hold the
  # 1000-series and 2000-series in SOME order; assert both series present
  mn2=$(val1 "$(run_sql "SELECT MIN(b02) FROM $T;")")
  if [ "$mn2" = "1000" ] || [ "$mn2" = "2000" ]; then PASS_N=$((PASS_N+1)); echo "PASS: $fmt b02 col holds a valid series (min=$mn2)";
  else FAIL_N=$((FAIL_N+1)); echo "FAIL: $fmt b02 col series — got min [$mn2]"; fi
  mn8=$(val1 "$(run_sql "SELECT MIN(b08) FROM $T;")")
  if [ "$mn8" != "$mn2" ] && { [ "$mn8" = "1000" ] || [ "$mn8" = "2000" ]; }; then PASS_N=$((PASS_N+1)); echo "PASS: $fmt b08 col holds the other series (min=$mn8)";
  else FAIL_N=$((FAIL_N+1)); echo "FAIL: $fmt b08 col distinct series — got min [$mn8] vs b02 [$mn2]"; fi
  mx8=$(val1 "$(run_sql "SELECT MAX(b08) FROM $T;")")
  if [ "$mx8" = "1707" ] || [ "$mx8" = "2707" ]; then PASS_N=$((PASS_N+1)); echo "PASS: $fmt series max correct (max=$mx8)";
  else FAIL_N=$((FAIL_N+1)); echo "FAIL: $fmt series max — got [$mx8]"; fi
  lon=$(run_sql "SELECT raster_lon FROM $T LIMIT 1;" | grep -v "^User admin" | awk 'NR==2' | grep -oE '^-117\.')
  check "$fmt lon in -117.x (UTM11N reprojected)" "-117." "$lon"
  lat=$(run_sql "SELECT raster_lat FROM $T LIMIT 1;" | grep -v "^User admin" | awk 'NR==2' | grep -oE '^33\.')
  check "$fmt lat in 33.x" "33." "$lat"
done

# --- no-CRS store demands raster_x/raster_y
run_sql "DROP TABLE IF EXISTS zt_nocrs;" >/dev/null
run_sql "CREATE TABLE zt_nocrs (raster_lon DOUBLE, raster_lat DOUBLE, b02 INT, b08 INT);" >/dev/null
out=$(run_sql "COPY zt_nocrs FROM '$FIX/v2_nocrs.zarr' WITH (source_type='raster_file');")
echo "$out" | grep -q "must be 'raster_x'" \
  && { PASS_N=$((PASS_N+1)); echo "PASS: nocrs demands raster_x"; } \
  || { FAIL_N=$((FAIL_N+1)); echo "FAIL: nocrs demands raster_x — got: $(echo "$out" | tail -1)"; }

run_sql "DROP TABLE IF EXISTS zt_nocrs;" >/dev/null
run_sql "CREATE TABLE zt_nocrs (raster_x SMALLINT, raster_y SMALLINT, b02 INT, b08 INT);" >/dev/null
run_sql "COPY zt_nocrs FROM '$FIX/v2_nocrs.zarr' WITH (source_type='raster_file');" >/dev/null
n=$(val1 "$(run_sql "SELECT COUNT(*) FROM zt_nocrs;")")
check "nocrs row count 64" "64" "$n"
mx=$(val1 "$(run_sql "SELECT MAX(raster_x) FROM zt_nocrs;")")
check "nocrs raster_x max 7 (pixel index)" "7" "$mx"

echo "== $PASS_N passed, $FAIL_N failed"
[ "$FAIL_N" -eq 0 ]
