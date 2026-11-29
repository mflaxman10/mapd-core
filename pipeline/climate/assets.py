"""Dagster assets for climate/weather extraction into heavydb.

Wraps Tests/climate/extract_climate.py as a subprocess — the extraction
venv (icechunk/xarray/pcodec) stays independent of the dagster env.

Two assets:
  climate_extraction  — runs the extractor, produces parquet+zarr+vrt+catalog stub
  heavydb_registration — transfers artifacts to the heavydb host and COPYs
                         the VRT + parquet into tables

Dagster is an optional dependency of heavydb-internal: this module is only
imported within a dagster project that provides it.
"""
import json
import os
import subprocess

try:
    import dagster as dg
except ImportError:  # pragma: no cover - allows non-dagster use of the package
    dg = None


if dg is not None:

    class ClimateExtractionConfig(dg.Config):
        dataset: str            # registry key: era5 | hrrr-analysis | ...
        bbox: str               # "west,south,east,north"
        time_range: str         # "start,end" ISO
        variables: str          # comma list, dataset-native names
        mode: str = "climatology"  # mean | timeseries | climatology
        out_dir: str = "/tmp/climate_extract"
        name: str = ""
        python_bin: str = os.environ.get(
            "CLIMATE_EXTRACT_PYTHON",
            os.path.expanduser(
                "~/CascadeProjects/consulting/firescore-trivy/backend/.venv/bin/python"
            ),
        )

    @dg.asset
    def climate_extraction(config: ClimateExtractionConfig) -> dict:
        """Extract region x window x vars from a public icechunk store.

        Produces <out>/<name>.{parquet,zarr,vrt} + catalog_item.json.
        """
        script = os.path.join(
            os.path.dirname(__file__), "..", "..", "Tests", "climate", "extract_climate.py"
        )
        script = os.path.abspath(script)
        name = config.name or f"{config.dataset}_{config.mode}"
        cmd = [
            config.python_bin, script, config.dataset,
            f"--bbox={config.bbox}",
            "--time", config.time_range,
            "--vars", config.variables,
            "--mode", config.mode,
            "--out", config.out_dir,
            "--name", name,
        ]
        result = subprocess.run(cmd, capture_output=True, text=True, timeout=7200)
        if result.returncode != 0:
            raise RuntimeError(f"extraction failed:\n{result.stderr[-2000:]}")
        with open(os.path.join(config.out_dir, "catalog_item.json")) as f:
            item = json.load(f)
        return item

    class HeavydbRegistrationConfig(dg.Config):
        heavydb_host: str = ""       # ssh target; empty = local import
        ssh_key: str = os.path.expanduser("~/.ssh/firescore_keypair.pem")
        heavydb_user: str = "admin"
        heavydb_password: str = "HyperInteractive"
        heavysql_bin: str = "bin/heavysql"   # relative to heavydb build dir on host
        heavydb_build_dir: str = "~/heavydb/build-render"
        remote_dir: str = "/tmp/climate_extract"
        table_prefix: str = "climate"

    @dg.asset
    def heavydb_registration(
        config: HeavydbRegistrationConfig, climate_extraction: dict
    ) -> dict:
        """Register extraction artifacts as heavydb raster + parquet tables.

        Raster table: COPY of the VRT (semantic band order, scaled values).
        Parquet table: COPY of the long-format rows.
        Both artifacts must land at identical absolute paths on the heavydb
        host — VRTs reference the zarr by absolute path.
        """
        item = climate_extraction
        name = item["id"]
        raster_table = f"{config.table_prefix}_{name}_raster"
        rows_table = f"{config.table_prefix}_{name}_rows"

        if config.heavydb_host:
            subprocess.run(
                ["rsync", "-az", "--delete",
                 "-e", f"ssh -o BatchMode=yes -i {config.ssh_key}",
                 item["assets"]["zarr"], item["assets"]["vrt"], item["assets"]["parquet"],
                 f"{config.heavydb_host}:{config.remote_dir}/"],
                check=True, timeout=3600,
            )
            sql_runner = _remote_sql(config)
        else:
            sql_runner = _local_sql(config)

        ddl = _registration_sql(item, raster_table, rows_table, config.remote_dir)
        sql_runner(ddl)
        return {"raster_table": raster_table, "rows_table": rows_table,
                "rows": item.get("heavydb", {}), "catalog_item": item["id"]}

    def _registration_sql(item, raster_table, rows_table, remote_dir):
        vrt = item["assets"]["vrt"]
        pq = item["assets"]["parquet"]
        if item["vars"] and item["mode"] == "climatology":
            band_cols = []
            col_defs = []
            for v in item["vars"]:
                for m in range(1, 13):
                    band_cols.append(f"{v}_m{m:02d}")
                    col_defs.append(f"{v}_m{m:02d} FLOAT")
            bands = ",".join(f"band_{i+1}" for i in range(len(band_cols)))
            cols = ", ".join(col_defs)
        else:
            cols = ", ".join(f"{v} FLOAT" for v in item["vars"])
            bands = ""
        raster_ddl = f"""
DROP TABLE IF EXISTS {raster_table};
CREATE TABLE {raster_table} (raster_lon DOUBLE, raster_lat DOUBLE, {cols});
COPY {raster_table} FROM '{vrt}' WITH (source_type='raster_file');
"""
        rows_ddl = f"""
DROP TABLE IF EXISTS {rows_table};
CREATE TABLE {rows_table} (lon DOUBLE, lat DOUBLE, month_num INT,
  {', '.join(f'{v} FLOAT' for v in item['vars'])});
COPY {rows_table} FROM '{pq}' WITH (source_type='parquet_file');
"""
        return raster_ddl + rows_ddl

    def _remote_sql(config):
        def run(ddl):
            # file-transfer pattern: nested shell quoting of DDL over ssh is fragile
            import tempfile
            with tempfile.NamedTemporaryFile("w", suffix=".sql", delete=False) as tf:
                tf.write(ddl)
                local_sql = tf.name
            remote_sql = f"/tmp/heavydb_reg_{os.getpid()}.sql"
            subprocess.run(
                ["scp", "-o", "BatchMode=yes", "-i", config.ssh_key,
                 local_sql, f"{config.heavydb_host}:{remote_sql}"],
                check=True, timeout=120,
            )
            subprocess.run(
                ["ssh", "-o", "BatchMode=yes", "-i", config.ssh_key, config.heavydb_host,
                 f"cd {config.heavydb_build_dir} && "
                 f"LD_LIBRARY_PATH=/home/ubuntu/cuda-stubs "
                 f"{config.heavysql_bin} -u {config.heavydb_user} "
                 f"-p {config.heavydb_password} < {remote_sql}"],
                check=True, timeout=3600,
            )
        return run

    def _local_sql(config):
        def run(ddl):
            subprocess.run(
                [config.heavysql_bin, "-u", config.heavydb_user, "-p", config.heavydb_password],
                input=ddl, text=True, check=True, timeout=3600,
                cwd=os.path.expanduser(config.heavydb_build_dir),
            )
        return run

    defs = dg.Definitions(assets=[climate_extraction, heavydb_registration])
