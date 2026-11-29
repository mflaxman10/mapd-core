"""Unit tests for the pure-logic parts of extract_climate.py.

The extraction itself is validated empirically against live cubes
(SQL plausibility checks on maraathi); these tests pin the units
contract that empirical means can mask (e.g. a hardcoded K->C
conversion applied to already-Celsius dynamical cubes silently
produces -257C means that still 'look like numbers')."""
import sys, os
import numpy as np
import xarray as xr
import pytest

sys.path.insert(0, os.path.dirname(__file__))
from extract_climate import convert_units, DATASETS


def da(vals, units, name="temperature_2m", long_name="2m temperature"):
    arr = xr.DataArray(np.array(vals, dtype="float32"), dims=("x",), name=name)
    arr.attrs["units"] = units
    arr.attrs["long_name"] = long_name
    return arr


class TestConvertUnits:
    def test_kelvin_converts(self):
        out = convert_units(da([273.15, 283.15], "K"))
        assert np.allclose(out.values, [0.0, 10.0])
        assert out.attrs["units"] == "degree_Celsius"

    def test_celsius_untouched(self):
        # dynamical.org cubes are already Celsius — a hardcoded Kelvin
        # conversion here was the exact bug this contract prevents
        out = convert_units(da([15.5], "degree_Celsius"))
        assert np.allclose(out.values, [15.5])

    def test_metres_precip_to_mm(self):
        out = convert_units(da([0.001], "m", name="tp", long_name="total precipitation"))
        assert np.allclose(out.values, [1.0])
        assert out.attrs["units"] == "mm"

    def test_rate_units_untouched(self):
        # kg m-2 s-1 (IMERG) is numerically mm/s — must NOT be converted
        out = convert_units(da([2.7e-6], "kg m-2 s-1", name="precipitation_surface",
                               long_name="Precipitation rate"))
        assert np.allclose(out.values, [2.7e-6])


class TestRegistry:
    def test_forecast_cubes_declare_structure(self):
        for name in ("ecmwf-aifs-single", "dwd-icon-eu"):
            assert DATASETS[name].get("time_structure") == "forecast"
            assert DATASETS[name]["time_coord"] == "lead_time"

    def test_analysis_cubes_use_time_axis(self):
        for name in ("gfs-analysis", "gefs-analysis", "hrrr-analysis", "imerg-analysis", "era5"):
            assert "time_structure" not in DATASETS[name]

    def test_all_entries_have_storage_triple(self):
        for name, spec in DATASETS.items():
            assert spec["bucket"] and spec["prefix"] and spec["region"], name
