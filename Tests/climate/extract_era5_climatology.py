"""ERA5 1991-2020 monthly climatology extractor — Earthmover public icechunk bucket.

Produces:
  1. Parquet long-format rows: (lon, lat, month, t2m_c, tp_mm)
  2. zarr v2 georeferenced multiband store: 24 arrays (t2m_m01..12, tp_m01..12),
     float32, x/y coordinate arrays + _CRS per GDAL zarr georef recipe.

Usage: python extract_era5_climatology.py <outdir> [lonmin lonmax latmin latmax]
"""
import sys, os, json, time
import numpy as np
import icechunk
import xarray as xr
import pandas as pd

OUT = sys.argv[1] if len(sys.argv) > 1 else "/tmp/era5_clim"
LONMIN, LONMAX = float(sys.argv[2]) if len(sys.argv) > 2 else -118.75, float(sys.argv[3]) if len(sys.argv) > 3 else -117.0
LATMIN, LATMAX = float(sys.argv[4]) if len(sys.argv) > 4 else 33.25, float(sys.argv[5]) if len(sys.argv) > 5 else 34.75
YEARS = range(1991, 2021)
os.makedirs(OUT, exist_ok=True)
print(f"===STAGE connect===", flush=True)

storage = icechunk.s3_storage(
    bucket="earthmover-icechunk-era5", prefix="icechunkV2",
    region="us-east-1", anonymous=True)
repo = icechunk.Repository.open(storage)
session = repo.readonly_session("main")
ds = xr.open_zarr(session.store, group="single/temporal", consolidated=False, chunks=None)

print("===STAGE select===", flush=True)
print("coords:", list(ds.coords)[:8], flush=True)
time_coord = next((c for c in ds.coords if "time" in c.lower()), None)
print("time coord:", time_coord, flush=True)
lon_name = "longitude" if "longitude" in ds.coords else "lon"
lat_name = "latitude" if "latitude" in ds.coords else "lat"

# longitude is 0-360: convert negative west lons
lo = LONMIN % 360 if LONMIN < 0 else LONMIN
hi = LONMAX % 360 if LONMAX < 0 else LONMAX
lat_vals = ds[lat_name].values
lat_slice = slice(LATMAX, LATMIN) if lat_vals[0] > lat_vals[-1] else slice(LATMIN, LATMAX)

sub = ds[["t2m", "tp"]].sel(
    {lon_name: slice(lo, hi), lat_name: lat_slice,
     time_coord: slice("1991-01-01", "2020-12-31T23")})
print(f"selected shape: t2m={sub['t2m'].shape}, lons={sub[lon_name].size}, lats={sub[lat_name].size}", flush=True)

print("===STAGE compute (streaming monthly climatology)===", flush=True)
t0 = time.time()
sub = sub.chunk({time_coord: 8736})  # align with storage chunks
# monthly mean temperature: mean of hourly; monthly precip total: sum of hourly, then mean over years
t2m_monthly = sub["t2m"].groupby(f"{time_coord}.month").mean() - 273.15  # degC
tp_hourly_sum = sub["tp"].groupby(f"{time_coord}.month").sum() * 1000.0   # mm, approx: sum over all hours in group
# NOTE: groupby().sum() over month sums ALL years' hours for that month; divide by nyears below
nyears = len(list(YEARS))
tp_monthly = tp_hourly_sum / nyears  # mean monthly total mm
print(f"computed in {time.time()-t0:.0f}s", flush=True)

print("===STAGE load===", flush=True)
t2m_arr = t2m_monthly.compute().values  # (month, lat, lon)
tp_arr = tp_monthly.compute().values
lons = sub[lon_name].values
lats = sub[lat_name].values
print(f"shapes: t2m={t2m_arr.shape}, tp={tp_arr.shape}", flush=True)

print("===STAGE parquet===", flush=True)
rows = []
for mi in range(12):
    for yi, latv in enumerate(lats):
        for xi, lonv in enumerate(lons):
            rows.append((float(lonv if lonv <= 180 else lonv - 360), float(latv), mi + 1,
                         float(t2m_arr[mi, yi, xi]), float(tp_arr[mi, yi, xi])))
df = pd.DataFrame(rows, columns=["lon", "lat", "month", "t2m_c", "tp_mm"])
pq = os.path.join(OUT, "era5_clim_socal.parquet")
df.to_parquet(pq, index=False)
print(f"parquet: {pq} rows={len(df)}", flush=True)

print("===STAGE zarr===", flush=True)
import zarr
zpath = os.path.join(OUT, "era5_clim_socal.zarr")
g = zarr.open_group(zpath, mode="w", zarr_format=2)
ny, nx = len(lats), len(lons)
# x/y 1D coordinate arrays (center coords), y ascending or descending as in source
x = g.create_array("x", shape=(nx,), dtype="float64", chunks=(nx,))
x[:] = (lons - 360.0) if lons[0] > 180 else lons
y = g.create_array("y", shape=(ny,), dtype="float64", chunks=(ny,))
y[:] = lats
x.attrs["_ARRAY_DIMENSIONS"] = ["x"]
y.attrs["_ARRAY_DIMENSIONS"] = ["y"]
crs_wkt = 'GEOGCS["WGS 84",DATUM["WGS_1984",SPHEROID["WGS 84",6378137,298.257223563]],PRIMEM["Greenwich",0],UNIT["degree",0.0174532925199433],AXIS["Longitude",EAST],AXIS["Latitude",NORTH],AUTHORITY["EPSG","4326"]]'
for mi in range(12):
    for var, arr in (("t2m", t2m_arr), ("tp", tp_arr)):
        name = f"{var}_m{mi+1:02d}"
        a = g.create_array(name, shape=(ny, nx), dtype="float32", chunks=(ny, nx))
        a[:] = arr[mi].astype("float32")
        a.attrs["_ARRAY_DIMENSIONS"] = ["y", "x"]
        a.attrs["_CRS"] = {"wkt": crs_wkt}
print(f"zarr: {zpath} arrays={len(g.array_keys()) if hasattr(g,'array_keys') else 26}", flush=True)

meta = {"bbox": [LONMIN, LATMIN, LONMAX, LATMAX], "years": "1991-2020",
        "source": "earthmover-icechunk-era5/icechunkV2 single/temporal",
        "vars": {"t2m": "2m temperature monthly mean degC", "tp": "total precipitation monthly mean mm"},
        "lons": len(lons), "lats": len(lats)}
json.dump(meta, open(os.path.join(OUT, "extract_meta.json"), "w"), indent=1)
print("===STAGE done===", flush=True)
print(f"sample t2m m07 range: {np.nanmin(t2m_arr[6]):.1f}..{np.nanmax(t2m_arr[6]):.1f} C", flush=True)
print(f"sample tp m01 range: {np.nanmin(tp_arr[0]):.1f}..{np.nanmax(tp_arr[0]):.1f} mm", flush=True)
