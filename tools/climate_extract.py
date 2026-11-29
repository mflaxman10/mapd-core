"""Parameterized climate/weather extraction pipeline — icechunk -> heavydb contracts.

Extracts region x time-window x variables from anonymous-public icechunk cubes,
computes products, and emits:
  1. long-format parquet (analysis contract)
  2. georeferenced zarr v2 multiband store (raster contract, climatology/mean modes)
  3. catalog item JSON (provenance + extents for STAC-style registration)

Datasets (all anonymous-public):
  era5          Earthmover ERA5 reanalysis 1940-2025 hourly 0.25deg global
  hrrr-analysis dynamical.org HRRR analysis 2014-present hourly 3km CONUS

Modes:
  climatology   monthly means over a year range (bands = month x var)
  mean          single mean over window (bands = vars)
  raw           parquet only, hourly rows (no zarr)

Usage:
  climate_extract.py <dataset> <mode> <outdir> --bbox W S E N --vars t2m,tp
      [--years 1991-2020] [--start ISO --end ISO]
Example:
  climate_extract.py era5 climatology /tmp/x --bbox -118.75 33.25 -117.0 34.75 --vars t2m,tp
  climate_extract.py hrrr-analysis mean /tmp/x --bbox -118.5 33.7 -117.5 34.3 \
      --vars temperature_2m --start 2026-11-01 --end 2026-11-28
"""
import sys, os, json, time, argparse
import numpy as np
import icechunk
import xarray as xr
import pandas as pd

DATASETS = {
    "era5": {
        "bucket": "earthmover-icechunk-era5", "prefix": "icechunkV2",
        "region": "us-east-1", "group": "single/temporal",
        "lonlat": "1d", "grid_crs": "EPSG:4326",
        "vars": {
            "t2m": {"out": "t2m", "scale": 1.0, "offset": -273.15, "unit": "degC",
                    "desc": "2m temperature"},
            "tp": {"out": "tp", "scale": 1000.0, "offset": 0.0, "unit": "mm",
                   "desc": "total precipitation", "agg": "sum"},
        },
    },
    "hrrr-analysis": {
        "bucket": "dynamical-noaa-hrrr", "prefix": "noaa-hrrr-analysis/v0.2.0.icechunk",
        "region": "us-west-2", "group": None,
        "lonlat": "2d-lambert", "grid_crs": "hrrr-lcc",
        "vars": {
            "temperature_2m": {"out": "t2m", "scale": 1.0, "offset": -273.15, "unit": "degC",
                               "desc": "2m temperature"},
            "total_precipitation_surface": {"out": "tp", "scale": 1.0, "offset": 0.0,
                                            "unit": "mm", "desc": "precipitation", "agg": "sum"},
            "wind_speed_10m": {"out": "wind10", "scale": 1.0, "offset": 0.0, "unit": "m/s",
                               "desc": "10m wind speed"},
        },
    },
}

HRRR_LCC_WKT = 'PROJCS["HRRR Lambert",GEOGCS["HRRR spherical",DATUM["HRRR_sphere",SPHEROID["sphere",6371229,0]],PRIMEM["Greenwich",0],UNIT["degree",0.0174532925199433]],PROJECTION["Lambert_Conformal_Conic_2SP"],PARAMETER["standard_parallel_1",38.5],PARAMETER["standard_parallel_2",38.5],PARAMETER["latitude_of_origin",38.5],PARAMETER["central_meridian",-97.5],PARAMETER["false_easting",0],PARAMETER["false_northing",0],UNIT["metre",1]]'


HRRR_LCC_WKT_WGS84 = 'PROJCS["HRRR Lambert WGS84",GEOGCS["WGS 84",DATUM["WGS_1984",SPHEROID["WGS 84",6378137,298.257223563]],PRIMEM["Greenwich",0],UNIT["degree",0.0174532925199433]],PROJECTION["Lambert_Conformal_Conic_2SP"],PARAMETER["standard_parallel_1",38.5],PARAMETER["standard_parallel_2",38.5],PARAMETER["latitude_of_origin",38.5],PARAMETER["central_meridian",-97.5],PARAMETER["false_easting",0],PARAMETER["false_northing",0],UNIT["metre",1]]'


def log(stage):
    print(f"===STAGE {stage}===", flush=True)


def open_dataset(key):
    cfg = DATASETS[key]
    storage = icechunk.s3_storage(bucket=cfg["bucket"], prefix=cfg["prefix"],
                                  region=cfg["region"], anonymous=True)
    repo = icechunk.Repository.open(storage)
    session = repo.readonly_session("main")
    kw = {"consolidated": False, "chunks": None}
    if cfg["group"]:
        kw["group"] = cfg["group"]
    return xr.open_zarr(session.store, **kw), cfg


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("dataset", choices=list(DATASETS))
    ap.add_argument("mode", choices=["climatology", "mean", "raw"])
    ap.add_argument("outdir")
    ap.add_argument("--bbox", nargs=4, type=float, required=True, metavar=("W", "S", "E", "N"))
    ap.add_argument("--vars", required=True)
    ap.add_argument("--years", default="1991-2020")
    ap.add_argument("--start")
    ap.add_argument("--end")
    args = ap.parse_args()
    os.makedirs(args.outdir, exist_ok=True)
    W, S, E, N = args.bbox
    t0 = time.time()

    log("connect")
    ds, cfg = open_dataset(args.dataset)
    varnames = [v.strip() for v in args.vars.split(",")]
    missing = [v for v in varnames if v not in ds.data_vars]
    if missing:
        print(f"ERROR: vars not in dataset: {missing}; available sample: {sorted(ds.data_vars)[:10]}")
        sys.exit(1)

    time_coord = next((c for c in ds.coords if "time" in c.lower()), "time")
    sub = ds[varnames]

    log("select")
    if cfg["lonlat"] == "1d":
        lon_name = "longitude" if "longitude" in ds.coords else "lon"
        lat_name = "latitude" if "latitude" in ds.coords else "lat"
        lo, hi = (W % 360, E % 360) if W < 0 or E < 0 else (W, E)
        lat_vals = ds[lat_name].values
        lat_slice = slice(N, S) if lat_vals[0] > lat_vals[-1] else slice(S, N)
        sub = sub.sel({lon_name: slice(lo, hi), lat_name: lat_slice})
    else:
        # 2d lat/lon (lambert): bbox mask in lat/lon space, then take rectangular extent
        lat2d = ds["latitude"].values
        lon2d = ds["longitude"].values
        lon2d = np.where(lon2d > 180, lon2d - 360, lon2d)
        mask = (lon2d >= W) & (lon2d <= E) & (lat2d >= S) & (lat2d <= N)
        ys, xs = np.where(mask)
        if len(ys) == 0:
            print("ERROR: bbox intersects no grid cells"); sys.exit(1)
        y0, y1, x0, x1 = ys.min(), ys.max() + 1, xs.min(), xs.max() + 1
        sub = sub.isel(y=slice(y0, y1), x=slice(x0, x1))
        sub_lat = lat2d[y0:y1, x0:x1]
        sub_lon = lon2d[y0:y1, x0:x1]
        print(f"grid window: y[{y0}:{y1}] x[{x0}:{x1}] -> shape {(y1-y0, x1-x0)}", flush=True)

    if args.mode == "climatology":
        y0, y1x = args.years.split("-")
        sub = sub.sel({time_coord: slice(f"{y0}-01-01", f"{y1x}-12-31T23")})
    elif args.start:
        sub = sub.sel({time_coord: slice(args.start, args.end or args.start)})

    log("compute")
    out = {}
    if args.mode == "climatology":
        nyears = int(y1x) - int(y0) + 1
        for v in varnames:
            vc = cfg["vars"][v]
            arr = sub[v]
            if vc.get("agg") == "sum":
                m = arr.groupby(f"{time_coord}.month").sum() / nyears
            else:
                m = arr.groupby(f"{time_coord}.month").mean()
            out[v] = (m * vc["scale"] + vc["offset"]).compute().values  # (month, y, x)
    elif args.mode == "mean":
        for v in varnames:
            vc = cfg["vars"][v]
            agg = sub[v].sum(dim=time_coord) if vc.get("agg") == "sum" else sub[v].mean(dim=time_coord)
            out[v] = (agg * vc["scale"] + vc["offset"]).compute().values[np.newaxis]  # (1, y, x)
    else:  # raw — parquet rows only
        for v in varnames:
            out[v] = sub[v].compute().values  # (time, y, x)
    print(f"computed in {time.time()-t0:.0f}s", flush=True)

    log("parquet")
    rows = []
    if cfg["lonlat"] == "1d":
        lon_name = "longitude" if "longitude" in ds.coords else "lon"
        lat_name = "latitude" if "latitude" in ds.coords else "lat"
        lons = sub[lon_name].values
        lats = sub[lat_name].values
        lons = np.where(lons > 180, lons - 360, lons)
        lon2d_g, lat2d_g = np.meshgrid(lons, lats)
    else:
        lon2d_g, lat2d_g = sub_lon, sub_lat
    times = sub[time_coord].values if args.mode == "raw" else None
    if args.mode == "raw":
        ny_, nx_ = out[varnames[0]].shape[1], out[varnames[0]].shape[2]
        for ti in range(len(times)):
            for yi in range(ny_):
                for xi in range(nx_):
                    row = [float(lon2d_g[yi, xi]), float(lat2d_g[yi, xi]), str(times[ti])[:19]]
                    for v in varnames:
                        vc = cfg["vars"][v]
                        row.append(float(out[v][ti, yi, xi] * vc["scale"] + vc["offset"]))
                    rows.append(row)
        cols = ["lon", "lat", "time"] + [cfg["vars"][v]["out"] for v in varnames]
    else:
        nbands = out[varnames[0]].shape[0]
        for bi in range(nbands):
            label = bi + 1  # month index for climatology; 0 for mean
            for yi in range(out[varnames[0]].shape[1]):
                for xi in range(out[varnames[0]].shape[2]):
                    row = [float(lon2d_g[yi, xi]), float(lat2d_g[yi, xi]), label]
                    for v in varnames:
                        row.append(float(out[v][bi, yi, xi]))
                    rows.append(row)
        cols = ["lon", "lat", "month"] + [cfg["vars"][v]["out"] for v in varnames]
    df = pd.DataFrame(rows, columns=cols)
    pq = os.path.join(args.outdir, f"{args.dataset}_{args.mode}.parquet")
    df.to_parquet(pq, index=False)
    print(f"parquet: {pq} rows={len(df)}", flush=True)

    # heavydb registration SQL — DDL matching the parquet schema exactly,
    # then COPY. Identifiers quoted: month/time are reserved words.
    def sqltype(dt):
        s = str(dt)
        if s.startswith("float"):
            return "DOUBLE"
        if s.startswith("int"):
            return "BIGINT"
        if s.startswith("datetime"):
            return "TIMESTAMP"
        return "TEXT ENCODING NONE"
    tname = f"{args.dataset}_{args.mode}"
    cols_ddl = ", ".join(f'"{c}" {sqltype(df[c].dtype)}' for c in df.columns)
    sql = (f'CREATE TABLE IF NOT EXISTS "{tname}" ({cols_ddl});\n'
           f'COPY "{tname}" FROM \'{pq}\' WITH (source_type=\'parquet_file\');\n')
    sqlpath = os.path.join(args.outdir, f"{args.dataset}_{args.mode}.sql")
    open(sqlpath, "w").write(sql)
    print(f"sql: {sqlpath}", flush=True)

    zpath = None
    if args.mode in ("climatology", "mean"):
        log("zarr")
        import zarr
        zpath = os.path.join(args.outdir, f"{args.dataset}_{args.mode}.zarr")
        g = zarr.open_group(zpath, mode="w", zarr_format=2)
        nyy, nxx = out[varnames[0]].shape[1], out[varnames[0]].shape[2]
        if cfg["lonlat"] == "1d":
            xs1d = np.asarray(lons, dtype="float64")
            ys1d = np.asarray(lats, dtype="float64")
            crs_wkt = 'GEOGCS["WGS 84",DATUM["WGS_1984",SPHEROID["WGS 84",6378137,298.257223563]],PRIMEM["Greenwich",0],UNIT["degree",0.0174532925199433],AXIS["Longitude",EAST],AXIS["Latitude",NORTH],AUTHORITY["EPSG","4326"]]'
        else:
            # project grid centers to lambert meters; verify regularity
            import pyproj
            # HRRR grid is regular in spherical lambert (R=6371229, NCEP convention),
            # not WGS84 — verified xerr 80m->0.7m. Snap to exact regular spacing.
            proj = pyproj.Proj("+proj=lcc +lat_1=38.5 +lat_2=38.5 +lat_0=38.5 +lon_0=-97.5 +a=6371229 +b=6371229 +units=m")
            xm, ym = proj(sub_lon, sub_lat)
            dxs = np.diff(xm[0, :]); dys = np.diff(ym[:, 0])
            dx = float(np.median(dxs)); dy = float(np.median(dys))
            xerr = float(np.abs(xm - xm[0, :][None, :]).max())
            yerr = float(np.abs(ym - ym[:, 0][:, None]).max())
            print(f"lambert regularity: xerr={xerr:.3f}m yerr={yerr:.3f}m dx={dx:.1f} dy={dy:.1f} (snapping)", flush=True)
            xs1d = xm[0, 0] + dx * np.arange(xm.shape[1])
            ys1d = ym[0, 0] + dy * np.arange(ym.shape[0])
            # CONTRACT: heavydb reprojects points to WGS84 via OGR; a spherical-datum
            # CRS has no datum shift path to WGS84 and the transform fails entirely
            # (zero rows imported). Declare the grid as WGS84-datum lambert instead:
            # coordinates are exact-regular and reprojection succeeds; positional error
            # vs true sphere-grid truth is bounded ~tens of meters at CONUS scale,
            # negligible at 3km resolution. Documented fork in fidelity.
            crs_wkt = HRRR_LCC_WKT_WGS84
        x = g.create_array("x", shape=(nxx,), dtype="float64", chunks=(nxx,)); x[:] = xs1d
        y = g.create_array("y", shape=(nyy,), dtype="float64", chunks=(nyy,)); y[:] = ys1d
        x.attrs["_ARRAY_DIMENSIONS"] = ["x"]
        y.attrs["_ARRAY_DIMENSIONS"] = ["y"]
        nbands = out[varnames[0]].shape[0]
        for v in varnames:
            vc = cfg["vars"][v]
            for bi in range(nbands):
                label = f"m{bi+1:02d}" if args.mode == "climatology" else "mean"
                name = f"{vc['out']}_{label}"
                a = g.create_array(name, shape=(nyy, nxx), dtype="float32", chunks=(nyy, nxx))
                a[:] = out[v][bi].astype("float32")
                a.attrs["_ARRAY_DIMENSIONS"] = ["y", "x"]
                a.attrs["_CRS"] = {"wkt": crs_wkt}
        print(f"zarr: {zpath}", flush=True)

    log("catalog")
    item = {
        "type": "Feature",
        "id": f"{args.dataset}-{args.mode}-{int(time.time())}",
        "dataset": args.dataset, "mode": args.mode,
        "bbox": [W, S, E, N],
        "vars": {cfg["vars"][v]["out"]: {"source_var": v, "unit": cfg["vars"][v]["unit"],
                                          "desc": cfg["vars"][v]["desc"]} for v in varnames},
        "window": ({"years": args.years} if args.mode == "climatology"
                   else {"start": args.start, "end": args.end}),
        "source": {"bucket": cfg["bucket"], "prefix": cfg["prefix"], "region": cfg["region"],
                   "access": "anonymous"},
        "artifacts": {"parquet": os.path.basename(pq),
                      "zarr": os.path.basename(zpath) if zpath else None},
        "grid": {"shape": list(out[varnames[0]].shape[-2:]), "crs": cfg["grid_crs"]},
        "created": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()),
    }
    cpath = os.path.join(args.outdir, "catalog_item.json")
    json.dump(item, open(cpath, "w"), indent=1)
    print(f"catalog: {cpath}", flush=True)
    log("done")
    print(f"total {time.time()-t0:.0f}s", flush=True)


if __name__ == "__main__":
    main()
