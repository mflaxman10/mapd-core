#!/usr/bin/env python3
"""Generalized climate/weather extraction for heavydb import.

Sources: anonymous-public icechunk/zarr stores (Earthmover + dynamical.org).
Subscription (Arraylake) sources can be added by swapping storage setup only.

Contract:
  - units-aware: reads CF `units` attr per variable; converts K->degC only
    when source is Kelvin; precipitation m->mm only when source is metres.
    Never hardcodes conversions.
  - xarray decode_cf applies scale_factor/add_offset automatically at open;
    values here are already geophysically scaled -- never re-apply.
  - outputs per extraction:
      <out>/<name>.parquet  -- long-format rows (lon, lat, time?, vars) true WGS84 coords
      <out>/<name>.zarr     -- regular-grid raster store for heavydb COPY
      <out>/catalog_item.json -- Portolan catalog entry stub
"""
import argparse, json, sys
import numpy as np
import xarray as xr
import icechunk

DATASETS = {
    "era5": {
        "bucket": "earthmover-icechunk-era5", "prefix": "icechunkV2",
        "region": "us-east-1", "group": "single/temporal",
        "pl_group": "pressure/temporal", "pl_dim": "pressure_level",
        "time_coord": "valid_time", "grid": "latlon",
        "vars": {"t2m": "2m temperature", "tp": "total precipitation"},
    },
    "hrrr-analysis": {
        "bucket": "dynamical-noaa-hrrr", "prefix": "noaa-hrrr-analysis/v0.2.0.icechunk",
        "region": "us-west-2", "group": None,
        "time_coord": "time", "grid": "lambert",
        "vars": {"temperature_2m": "2m temperature", "precipitation_surface": "surface precip"},
    },
    "gfs-analysis": {
        "bucket": "dynamical-noaa-gfs", "prefix": "noaa-gfs-analysis/v0.1.0.icechunk",
        "region": "us-west-2", "group": None,
        "time_coord": "time", "grid": "latlon",
        "vars": {"temperature_2m": "2m temperature", "precipitation_surface": "surface precip"},
    },
    "gefs-analysis": {
        "bucket": "dynamical-noaa-gefs", "prefix": "noaa-gefs-analysis/v0.1.2.icechunk",
        "region": "us-west-2", "group": None,
        "time_coord": "time", "grid": "latlon",
        "vars": {"temperature_2m": "2m temperature", "precipitation_surface": "surface precip"},
    },
    "imerg-analysis": {
        "bucket": "dynamical-nasa-imerg", "prefix": "nasa-imerg-analysis-late/v0.1.0.icechunk",
        "region": "us-west-2", "group": None,
        "time_coord": "time", "grid": "latlon",
        "vars": {"precipitation_surface": "half-hourly precipitation"},
    },
    # forecast cubes: time structure is init_time x lead_time rather than a
    # single time axis. mean mode extracts the operational forecast: latest
    # init_time <= window start, valid-time window [t0-init, t1-init].
    "ecmwf-aifs-single": {
        "bucket": "dynamical-ecmwf-aifs-single", "prefix": "ecmwf-aifs-single-forecast/v0.1.0.icechunk",
        "region": "us-west-2", "group": None,
        "time_coord": "lead_time", "grid": "latlon", "time_structure": "forecast",
        "vars": {"temperature_2m": "2m temperature", "precipitation_surface": "surface precip"},
    },
    "dwd-icon-eu": {
        "bucket": "dynamical-dwd-icon-eu", "prefix": "dwd-icon-eu-forecast-5-day/v0.2.0.icechunk",
        "region": "us-west-2", "group": None,
        "time_coord": "lead_time", "grid": "latlon", "time_structure": "forecast",
        "vars": {"temperature_2m": "2m temperature", "precipitation_surface": "surface precip"},
    },
    # NEX-GDDP-CMIP6 downscaled projections — carbonplan virtual icechunk store.
    # Group path selects model/scenario, e.g. "GISS-E2-1-G/ssp245". Daily data.
    # Virtual chunks live in s3://nex-gddp-cmip6/ (anonymous netcdf).
    "cmip6": {
        "bucket": "us-west-2.opendata.source.coop",
        "prefix": "carbonplan/virtual-datasets/nex-gddp-cmip6/store.icechunk",
        "region": "us-west-2", "group": None,  # group chosen via --group arg
        "time_coord": "time", "grid": "latlon", "virtual": True,
        "lon_coord": "lon", "lat_coord": "lat",
        "vars": {"tas": "near-surface air temperature", "pr": "precipitation"},
    },
}

def open_store(spec, group_override=None):
    storage = icechunk.s3_storage(bucket=spec["bucket"], prefix=spec["prefix"],
                                  region=spec["region"], anonymous=True)
    if spec.get("virtual"):
        # virtual stores reference chunks in other buckets; authorize access
        creds = icechunk.containers_credentials(
            {"s3://nex-gddp-cmip6/": icechunk.s3_anonymous_credentials()})
        repo = icechunk.Repository.open(storage, authorize_virtual_chunk_access=creds)
    else:
        repo = icechunk.Repository.open(storage)
    group = group_override or spec["group"]
    # decode_times=False fallback is caller's concern (cftime in cmip6 calendars)
    ds = xr.open_zarr(repo.readonly_session("main").store, consolidated=False,
                      group=group, chunks=None)
    return ds

def convert_units(da):
    """Units-aware conversion to analysis-ready SI display units. Reads CF attrs."""
    units = (da.attrs.get("units") or "").lower()
    if units in ("k", "kelvin"):
        da = da - 273.15
        da.attrs["units"] = "degree_Celsius"
    elif units in ("m", "metre", "meter", "meters", "metres") and "precip" in (da.attrs.get("long_name") or "").lower() + da.name.lower():
        da = da * 1000.0
        da.attrs["units"] = "mm"
    return da

def main():
    p = argparse.ArgumentParser()
    p.add_argument("dataset", choices=list(DATASETS))
    p.add_argument("--bbox", required=True, help="west,south,east,north")
    p.add_argument("--time", required=True, help="start,end ISO")
    p.add_argument("--vars", required=True, help="comma list")
    p.add_argument("--mode", default="mean", choices=["mean", "timeseries", "climatology"])
    p.add_argument("--out", required=True)
    p.add_argument("--name", default=None)
    p.add_argument("--group", default=None, help="override dataset group path (e.g. cmip6 model/scenario)")
    p.add_argument("--levels", default=None,
        help="comma list of pressure levels (hPa); required for pressure-group vars")
    p.add_argument("--s3-upload", default=None, help="dest prefix, e.g. s3://firescore-data/climate/<name>")
    a = p.parse_args()

    spec = DATASETS[a.dataset]
    west, south, east, north = [float(x) for x in a.bbox.split(",")]
    t0, t1 = a.time.split(",")
    varnames = a.vars.split(",")
    name = a.name or f"{a.dataset}_{a.mode}"
    import os
    os.makedirs(a.out, exist_ok=True)

    ds = open_store(spec, group_override=a.group)
    tc = spec["time_coord"]
    if spec.get("time_structure") == "forecast":
        if a.mode != "mean":
            raise RuntimeError(f"{a.dataset} is a forecast cube (init_time x lead_time) -- "
                               "only mean mode is meaningful for forecasts")
        # operational-forecast semantics: latest init <= window start, then
        # lead times whose valid time (init + lead) falls in [t0, t1].
        inits = ds["init_time"].values
        t0np = np.datetime64(t0)
        valid = inits[inits <= t0np]
        init = valid.max() if len(valid) else inits.min()
        lead0 = t0np - init
        lead1 = np.datetime64(t1) - init
        sub = ds.sel(init_time=init).sel({tc: slice(lead0, lead1)})
        print(f"forecast init {str(init)[:19]}, lead window {lead0}..{lead1}, "
              f"{sub.sizes.get(tc, 0)} leads", file=sys.stderr)
        if sub.sizes.get(tc, 0) == 0:
            raise RuntimeError("empty lead-time selection: window does not overlap the forecast range")
    else:
        sub = ds.sel({tc: slice(t0, t1)})

    if spec["grid"] == "latlon":
        latc = spec.get("lat_coord", "latitude")
        lonc = spec.get("lon_coord", "longitude")
        # earthmover era5 lat descending; slice accordingly
        lat0, lat1 = (north, south) if sub[latc].values[0] > sub[latc].values[-1] else (south, north)
        # longitude convention normalization: datasets may be 0..360 rather than +-180.
        lons = sub[lonc].values
        w, e = west, east
        if float(lons.min()) >= 0.0 and w < 0.0:
            w, e = w + 360.0, e + 360.0
        sub = sub.sel({latc: slice(lat0, lat1), lonc: slice(w, e)})
        if sub.sizes.get(lonc, 0) == 0:
            raise RuntimeError(f"empty longitude selection: bbox {west},{east} vs dataset lon range {float(lons.min())}..{float(lons.max())}")
    else:
        # lambert: need x/y window covering bbox. compute in spherical-lambert grid coords.
        import pyproj
        crs = pyproj.CRS("+proj=lcc +lat_1=38.5 +lat_2=38.5 +lat_0=38.5 +lon_0=-97.5 +a=6371229 +b=6371229 +units=m +no_defs")
        tf = pyproj.Transformer.from_crs("EPSG:4326", crs, always_xy=True)
        xs, ys = [], []
        for lo, la in [(west, south), (east, south), (west, north), (east, north)]:
            xx, yy = tf.transform(lo, la)
            xs.append(xx); ys.append(yy)
        x0, x1, y0, y1 = min(xs), max(xs), min(ys), max(ys)
        xc, yc = sub["x"].values, sub["y"].values
        xi = np.where((xc >= x0 - 3000) & (xc <= x1 + 3000))[0]
        yi = np.where((yc >= y0 - 3000) & (yc <= y1 + 3000))[0]
        sub = sub.isel(x=slice(int(xi.min()), int(xi.max()) + 1),
                       y=slice(int(yi.min()), int(yi.max()) + 1))

    # pressure-level routing: vars absent from the surface group but present
    # in the dataset's pressure group extract per-level. Requires --levels.
    levels = [float(x) for x in a.levels.split(",")] if a.levels else []
    pl_vars, sf_vars = [], []
    plsub = None
    if spec.get("pl_group"):
        plsub = open_store(spec, group_override=spec["pl_group"])
        # same time + bbox slicing as the surface group
        tc0 = spec["time_coord"]
        plsub = plsub.sel({tc0: slice(t0, t1)})
        if spec["grid"] == "latlon":
            latc = spec.get("lat_coord", "latitude")
            lonc = spec.get("lon_coord", "longitude")
            lat0, lat1 = (north, south) if plsub[latc].values[0] > plsub[latc].values[-1] else (south, north)
            lons = plsub[lonc].values
            w, e = west, east
            if float(lons.min()) >= 0.0 and w < 0.0:
                w, e = w + 360.0, e + 360.0
            plsub = plsub.sel({latc: slice(lat0, lat1), lonc: slice(w, e)})
    for v in varnames:
        if v in sub:
            sf_vars.append(v)
        elif plsub is not None and v in plsub:
            pl_vars.append(v)
    if pl_vars and not levels:
        raise RuntimeError(
            f"vars {pl_vars} are pressure-level fields — pass --levels (hPa), "
            f"e.g. --levels=850,500")

    rows = []
    out = {}
    for v in sf_vars:
        if v not in sub:
            print(f"SKIP {v}: not in dataset", file=sys.stderr); continue
        da = sub[v]
        da = convert_units(da)  # xarray already decoded CF scale/offset at open
        # compute() the small spatial subset FIRST, then aggregate in memory —
        # lazy groupby/resample graphs over icechunk stores are pathologically slow.
        if a.mode == "mean":
            agg = da.mean(dim=tc).compute()
        elif a.mode == "climatology":
            agg = da.compute().groupby(f"{tc}.month").mean(dim=tc)
        else:
            agg = da.compute()
        out[v] = agg
        print(f"{v}: units={agg.attrs.get('units')} mean={float(agg.mean()):.3f}")

    # parquet long-format with true lon/lat
    import pandas as pd
    if spec["grid"] == "lambert":
        lon2d = sub["longitude"].values if "longitude" in sub else None
        lat2d = sub["latitude"].values if "latitude" in sub else None
        if lon2d is None or lat2d is None:
            # compute from grid coords
            yy, xx = np.meshgrid(sub["y"].values, sub["x"].values, indexing="ij")
            inv = pyproj.Transformer.from_crs(crs, "EPSG:4326", always_xy=True)
            lon2d, lat2d = inv.transform(xx, yy)
    else:
        _lonc = spec.get("lon_coord", "longitude"); _latc = spec.get("lat_coord", "latitude")
        xlon = sub[_lonc].values
        xlon = np.where(xlon > 180.0, xlon - 360.0, xlon)
        lon2d, lat2d = np.meshgrid(xlon, sub[_latc].values)
    if a.mode == "climatology":
        # xarray groupby puts month first: agg is (12, y, x); ravel() is month-slowest,
        # matching np.repeat(month, npix) row ordering below.
        npix = lon2d.size
        base = {"lon": np.tile(lon2d.ravel(), 12), "lat": np.tile(lat2d.ravel(), 12),
                "month_num": np.repeat(np.arange(1, 13), npix)}
        for v, agg in out.items():
            base[v] = agg.values.ravel()
    elif a.mode == "timeseries":
        # rows per (time, pixel); time-slowest ordering matches (time, y, x) ravel
        npix = lon2d.size
        times = out[sf_vars[0] if sf_vars and sf_vars[0] in out else list(out)[0]][tc].values if out else np.array([])
        nt = len(times)
        base = {"time": np.repeat(times, npix),
                "lon": np.tile(lon2d.ravel(), nt), "lat": np.tile(lat2d.ravel(), nt)}
        for v, agg in out.items():
            base[v] = agg.values.ravel()  # (time,y,x) C-order ravel is already time-slowest
    else:
        base = {"lon": lon2d.ravel(), "lat": lat2d.ravel()}
        for v, agg in out.items():
            vals = agg.values
            if a.mode == "mean":
                base[v] = vals[0].ravel() if vals.ndim == 3 else vals.ravel()
    # uniform float64 contract: heavydb COPY parquet type-matching is strict
    # (float32 parquet columns reject DOUBLE targets). Coordinates want f64 anyway.
    base = {k: (v.astype("float64") if hasattr(v, "dtype") and v.dtype.kind == "f" else v)
            for k, v in base.items()}
    df = pd.DataFrame(base)

    # pressure-level extraction: per-level frames share the mode's row
    # ordering because each level slice is itself a complete mini-extraction.
    # Surface vars appear once with NaN level; pressure vars once per level.
    if pl_vars:
        pldim = spec.get("pl_dim", "pressure_level")
        frames = []
        for lv in levels:
            plout = {}
            for v in pl_vars:
                da = plsub[v].sel({pldim: lv}, method="nearest")
                da = convert_units(da)
                if a.mode == "mean":
                    agg = da.mean(dim=tc).compute()
                elif a.mode == "climatology":
                    agg = da.compute().groupby(f"{tc}.month").mean(dim=tc)
                else:
                    agg = da.compute()
                plout[v] = agg
                print(f"{v}@{lv}: units={agg.attrs.get('units')} mean={float(agg.mean()):.3f}")
            # per-mode row construction mirrors the surface path exactly
            if a.mode == "climatology":
                npix = lon2d.size
                lb = {"lon": np.tile(lon2d.ravel(), 12), "lat": np.tile(lat2d.ravel(), 12),
                      "month_num": np.repeat(np.arange(1, 13), npix),
                      "level": np.full(12 * npix, lv)}
                for v, agg in plout.items():
                    lb[v] = agg.values.ravel()
            elif a.mode == "timeseries":
                npix = lon2d.size
                times_pl = plout[pl_vars[0]][tc].values
                nt = len(times_pl)
                lb = {"time": np.repeat(times_pl, npix),
                      "lon": np.tile(lon2d.ravel(), nt), "lat": np.tile(lat2d.ravel(), nt),
                      "level": np.full(nt * npix, lv)}
                for v, agg in plout.items():
                    lb[v] = agg.values.ravel()
            else:
                npix = lon2d.size
                lb = {"lon": lon2d.ravel(), "lat": lat2d.ravel(),
                      "level": np.full(npix, lv)}
                for v, agg in plout.items():
                    vals = agg.values
                    lb[v] = vals[0].ravel() if vals.ndim == 3 else vals.ravel()
            frames.append(pd.DataFrame(lb))
        plf = pd.concat(frames, ignore_index=True)
        if len(df):
            df["level"] = np.nan
            df = pd.concat([df, plf], ignore_index=True)
        else:
            df = plf
        # uniform float64 for the new column set
        for c in df.columns:
            if hasattr(df[c].dtype, "kind") and df[c].dtype.kind == "f":
                df[c] = df[c].astype("float64")

    pq = f"{a.out}/{name}.parquet"
    df.to_parquet(pq, index=False)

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
    cols_ddl = ", ".join(f'"{c}" {sqltype(df[c].dtype)}' for c in df.columns)
    sqltxt = (f'CREATE TABLE IF NOT EXISTS "{name}" ({cols_ddl});\n'
              f'COPY "{name}" FROM \'{pq}\' WITH (source_type=\'parquet_file\');\n')
    open(f"{a.out}/{name}.sql", "w").write(sqltxt)

    # zarr regular-grid store for heavydb raster import.
    # timeseries mode is parquet-only: hundreds of 2D bands is not a raster contract.
    import zarr
    zpath = f"{a.out}/{name}.zarr"
    # raster output is surface-only for now: multi-level band naming is
    # out of scope — the parquet/table artifact is the pressure deliverable.
    skip_raster = (a.mode == "timeseries") or (pl_vars and not out)
    if pl_vars and not out and a.mode != "timeseries":
        print("raster output skipped: pressure-only extraction is parquet-only",
              file=sys.stderr)
    bandnames = []
    if not skip_raster:
        root = zarr.open_group(zpath, mode="w", zarr_format=2)
        if spec["grid"] == "lambert":
            xs_reg = sub["x"].values.astype("float64"); ys_reg = sub["y"].values.astype("float64")
            # snap to regular spacing
            dxs = np.diff(xs_reg); dys = np.diff(ys_reg)
            xs_reg = xs_reg[0] + np.arange(len(xs_reg)) * dxs.mean()
            ys_reg = ys_reg[0] + np.arange(len(ys_reg)) * dys.mean()
            root.create_array("x", data=xs_reg)
            root.create_array("y", data=ys_reg)
            wkt = 'PROJCS["lcc-wgs84-contract",GEOGCS["WGS 84",DATUM["WGS_1984",SPHEROID["WGS 84",6378137,298.257223563]],PRIMEM["Greenwich",0],UNIT["degree",0.0174532925199433]],PROJECTION["Lambert_Conformal_Conic_2SP"],PARAMETER["standard_parallel_1",38.5],PARAMETER["standard_parallel_2",38.5],PARAMETER["latitude_of_origin",38.5],PARAMETER["central_meridian",-97.5],PARAMETER["false_easting",0],PARAMETER["false_northing",0],UNIT["metre",1]]'
        else:
            _lonc = spec.get("lon_coord", "longitude"); _latc = spec.get("lat_coord", "latitude")
            xout = sub[_lonc].values.astype("float64")
            xout = np.where(xout > 180.0, xout - 360.0, xout)  # +-180 output contract
            root.create_array("x", data=xout)
            root.create_array("y", data=sub[_latc].values.astype("float64"))
            wkt = 'GEOGCS["WGS 84",DATUM["WGS_1984",SPHEROID["WGS 84",6378137,298.257223563]],PRIMEM["Greenwich",0],UNIT["degree",0.0174532925199433]]'
        bandnames = []
        crs_attr = {"wkt": wkt}
        for v, agg in out.items():
            vals = agg.values.astype("float32")
            if a.mode == "climatology":
                # one 2D array per month: heavydb raster bands are strictly 2D
                slices = [(f"{v}_m{m:02d}", vals[mi]) for mi, m in enumerate(range(1, 13))]
            else:
                if a.mode == "mean" and vals.ndim == 3:
                    vals = vals[0]
                slices = [(f"{v}_{a.mode}", vals)]
            for arrname, arr2d in slices:
                arr = root.create_array(arrname, data=arr2d)
                arr.attrs["_ARRAY_DIMENSIONS"] = ["y", "x"]
                arr.attrs["_CRS"] = crs_attr
                bandnames.append(arrname)
        root["x"].attrs["_ARRAY_DIMENSIONS"] = ["x"]
        root["y"].attrs["_ARRAY_DIMENSIONS"] = ["y"]

        # VRT import interface: deterministic band order + baked CRS/geotransform.
        # This is the heavydb-facing artifact (immune to zarr version/naming quirks).
        xs_arr = root["x"][:]
        ys_arr = root["y"][:]
        dx = float(np.abs(np.diff(xs_arr).mean()))
        dy = float(np.abs(np.diff(ys_arr).mean()))
        gt_x = float(xs_arr[0]) - dx / 2.0
        if ys_arr[-1] < ys_arr[0]:
            gt_y = float(ys_arr[0]) + dy / 2.0
            py = -dy
        else:
            gt_y = float(ys_arr[0]) - dy / 2.0
            py = dy
        ny, nx = root[bandnames[0]].shape
        esc = lambda s: s.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;").replace('"', "&quot;")
        lines = [f'<VRTDataset rasterXSize="{nx}" rasterYSize="{ny}">',
                 f'  <SRS>{esc(wkt)}</SRS>',
                 f'  <GeoTransform>{gt_x!r}, {dx!r}, 0.0, {gt_y!r}, 0.0, {py!r}</GeoTransform>']
        zabs = os.path.abspath(zpath)
        for bi, bn in enumerate(bandnames, 1):
            lines += [
                f'  <VRTRasterBand dataType="Float32" band="{bi}">',
                f'    <ComplexSource>',
                f'      <SourceFilename>ZARR:"{zabs}":/{bn}</SourceFilename>',
                f'      <SourceBand>1</SourceBand>',
                f'    </ComplexSource>',
                f'  </VRTRasterBand>']
        lines.append('</VRTDataset>')
        vrt_path = f"{a.out}/{name}.vrt"
        with open(vrt_path, "w") as vf:
            vf.write("\n".join(lines) + "\n")

    item = {
        "id": name, "dataset": a.dataset, "bbox": [west, south, east, north],
        "time_range": [t0, t1], "vars": varnames, "mode": a.mode,
        "assets": {"parquet": pq, **({} if skip_raster else {"zarr": zpath, "vrt": vrt_path})},
        "heavydb": {"raster_bands": "" if skip_raster else ",".join("_" + b for b in bandnames)},
    }
    with open(f"{a.out}/catalog_item.json", "w") as f:
        json.dump(item, f, indent=2)

    # Portolan MANIFEST.json — the catalog generator's source of truth.
    # bbox is read by build_catalog (extent_source "manifest").
    import datetime as _dt
    manifest = {
        "schema": "firescore-climate-extraction/1",
        "dataset": a.dataset,
        "version": _dt.datetime.utcnow().strftime("%Y-%m-%d.r1"),
        "immutable": False,
        "created": _dt.datetime.utcnow().strftime("%Y-%m-%dT%H:%M:%SZ"),
        "created_by": "extract_climate.py",
        "bbox": [west, south, east, north],
        "time_range": [t0, t1],
        "mode": a.mode,
        "variables": varnames,
        "licence": "copernicus/NOAA/NASA public data — see dataset source terms",
        "status": "analysis-ready extraction: scaled units, true WGS84 coords",
        "heavydb": item["heavydb"],
    }
    with open(f"{a.out}/MANIFEST.json", "w") as f:
        json.dump(manifest, f, indent=1)

    # optional S3 publish: artifacts land at the portolan-discoverable layout
    if getattr(a, "s3_upload", None):
        import subprocess
        dest = a.s3_upload.rstrip("/") + "/"
        subprocess.run(["aws", "s3", "sync", a.out, dest, "--exclude", "*.log"],
                       check=True)
        item["s3_prefix"] = dest
        print(f"uploaded to {dest}")
    print(f"OK parquet={pq} rows={len(df)}" + ("" if skip_raster else f" vrt={vrt_path}"))

if __name__ == "__main__":
    main()
