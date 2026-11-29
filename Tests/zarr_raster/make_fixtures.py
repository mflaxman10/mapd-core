#!/usr/bin/env python3
"""Generate zarr raster import test fixtures.

Creates in the output directory:
  v2_georef.zarr/   zarr v2, x/y coord arrays + _ARRAY_DIMENSIONS + _CRS  -> expect lon/lat
  v3_georef.zarr/   zarr v3, dimension_names + _CRS                       -> expect lon/lat
  v2_nocrs.zarr/    zarr v2, x/y arrays but NO _CRS                       -> expect raster_x/y pixel behavior
Each: 8x8 uint16, 2 bands (b02, b08), b02[r,c] = 1000 + r*100 + c, b08 = 2000 + r*100 + c.
Georef: EPSG:32611 UTM, 10m pixels at origin (408180, 3760040) — La Habra Heights area.
"""
import sys
import numpy as np
import zarr

OUT = sys.argv[1] if len(sys.argv) > 1 else "/tmp/zarr_fixtures"
WKT = 'PROJCS["WGS 84 / UTM zone 11N",GEOGCS["WGS 84",DATUM["WGS_1984",SPHEROID["WGS 84",6378137,298.257223563]],PRIMEM["Greenwich",0],UNIT["degree",0.0174532925199433]],PROJECTION["Transverse_Mercator"],PARAMETER["latitude_of_origin",0],PARAMETER["central_meridian",-117],PARAMETER["scale_factor",0.9996],PARAMETER["false_easting",500000],PARAMETER["false_northing",0],UNIT["metre",1],AXIS["Easting",EAST],AXIS["Northing",NORTH]]'
H = W = 8
X0, Y0, RES = 408180.0, 3760040.0, 10.0

def band(base):
    yy, xx = np.mgrid[0:H, 0:W]
    return (base + yy * 100 + xx).astype(np.uint16)

def coords():
    xs = X0 + (np.arange(W) + 0.5) * RES
    ys = Y0 - (np.arange(H) + 0.5) * RES
    return xs, ys

def write(fmt, name, with_crs):
    import shutil
    path = f"{OUT}/{name}"
    shutil.rmtree(path, ignore_errors=True)
    root = zarr.open_group(path, mode="w", zarr_format=fmt)
    xs, ys = coords()
    if fmt == 2:
        xa = root.create_array("x", data=xs, chunks=(W,))
        ya = root.create_array("y", data=ys, chunks=(H,))
        xa.attrs["_ARRAY_DIMENSIONS"] = ["x"]
        ya.attrs["_ARRAY_DIMENSIONS"] = ["y"]
    else:
        root.create_array("x", data=xs, chunks=(W,), dimension_names=["x"])
        root.create_array("y", data=ys, chunks=(H,), dimension_names=["y"])
    for bandname, base in [("b02", 1000), ("b08", 2000)]:
        if fmt == 2:
            a = root.create_array(bandname, data=band(base), chunks=(H, W))
            a.attrs["_ARRAY_DIMENSIONS"] = ["y", "x"]
        else:
            a = root.create_array(bandname, data=band(base), chunks=(H, W), dimension_names=["y", "x"])
        if with_crs:
            a.attrs["_CRS"] = {"wkt": WKT}
    print("wrote", path)

write(2, "v2_georef.zarr", True)
write(3, "v3_georef.zarr", True)
write(2, "v2_nocrs.zarr", False)
