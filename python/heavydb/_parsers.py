"""
Utility methods for parsing data returned from HeavyDB
"""

import datetime
from collections import namedtuple

import numpy as np
from sqlalchemy import text
import heavydb.common.ttypes as T

Description = namedtuple(
    "Description",
    [
        "name",
        "type_code",
        "display_size",
        "internal_size",
        "precision",
        "scale",
        "null_ok",
    ],
)
ColumnDetails = namedtuple(
    "ColumnDetails",
    [
        "name",
        "type",
        "nullable",
        "precision",
        "scale",
        "comp_param",
        "encoding",
        "is_array",
    ],
)

_typeattr = {
    'SMALLINT': 'int',
    'INT': 'int',
    'BIGINT': 'int',
    'TIME': 'int',
    'TIMESTAMP': 'int',
    'DATE': 'int',
    'BOOL': 'int',
    'FLOAT': 'real',
    'DECIMAL': 'real',
    'DOUBLE': 'real',
    'STR': 'str',
    'POINT': 'str',
    'MULTIPOINT': 'str',
    'LINESTRING': 'str',
    'MULTILINESTRING': 'str',
    'POLYGON': 'str',
    'MULTIPOLYGON': 'str',
    'TINYINT': 'int',
    'GEOMETRY': 'str',
    'GEOGRAPHY': 'str',
}
_thrift_types_to_values = T.TDatumType._NAMES_TO_VALUES
_thrift_values_to_types = T.TDatumType._VALUES_TO_NAMES
_thrift_encodings_to_values = T.TEncodingType._NAMES_TO_VALUES
_thrift_values_to_encodings = T.TEncodingType._VALUES_TO_NAMES


# Multipliers converting epoch values at timestamp precision 0/3/6
# (s/ms/us) into microseconds, for vectorized numpy datetime64[us]
# conversion. Precision 9 (ns) is handled separately as np.datetime64.
_TIMESTAMP_PRECISION_TO_US = {0: 1_000_000, 3: 1_000, 6: 1}

_SECONDS_PER_DAY = 86400


def _patch_nulls(vals, nulls):
    """Replace entries with None wherever the thrift null flag is set."""
    if nulls is not None and any(nulls):
        return [None if null else v for null, v in zip(nulls, vals)]
    return vals


def _format_result_timestamp(desc, arr, nulls=None):
    """Convert a column of epoch values to datetimes, vectorized with numpy.

    ``arr`` is the raw (non-null-patched) int column; ``nulls`` is the
    thrift null-flag list, or None when no null masking is needed (array
    element sublists). Produces exactly the same objects as the original
    per-value ``datetime_in_precisions`` construction: naive
    ``datetime.datetime`` for precisions 0/3/6, ``np.datetime64`` for 9.
    """
    precision = desc.col_type.precision
    values = np.asarray(arr, dtype=np.int64)
    if precision == 9:
        # iterating a datetime64 array yields np.datetime64 scalars,
        # the same objects as np.datetime64(epoch, 'ns')
        converted = list(values.astype('datetime64[ns]'))
    elif precision in _TIMESTAMP_PRECISION_TO_US:
        us = values * _TIMESTAMP_PRECISION_TO_US[precision]
        # datetime64[us].tolist() yields naive datetime.datetime objects
        converted = us.astype('datetime64[us]').tolist()
    else:
        raise TypeError("Invalid timestamp precision: {}".format(precision))
    return _patch_nulls(converted, nulls)


def _format_result_date(arr, nulls=None):

    values = np.asarray(arr, dtype=np.int64)
    # floor division matches (epoch_base + timedelta(seconds=v)).date()
    # for negative as well as positive values
    converted = (values // _SECONDS_PER_DAY).astype('datetime64[D]').tolist()
    return _patch_nulls(converted, nulls)


def _format_result_time(arr, nulls=None):

    time_ = datetime.time
    out = []
    append = out.append
    if nulls is None:
        for v in arr:
            m, s = divmod(v, 60)
            h, m = divmod(m, 60)
            append(time_(h, m, s))
    else:
        for null, v in zip(nulls, arr):
            if null:
                append(None)
            else:
                m, s = divmod(v, 60)
                h, m = divmod(m, 60)
                append(time_(h, m, s))
    return out


def _extract_col_vals(desc, val):

    typename = T.TDatumType._VALUES_TO_NAMES[desc.col_type.type]
    nulls = val.nulls

    # arr_col has multiple levels to parse, not accounted for in original code
    # https://github.com/omnisci/pymapd/issues/68
    if hasattr(val.data, 'arr_col') and val.data.arr_col:
        vals = [
            None if null else getattr(v.data, _typeattr[typename] + '_col')
            for null, v in zip(nulls, val.data.arr_col)
        ]

        if typename == 'TIMESTAMP':
            vals = [_format_result_timestamp(desc, v) for v in vals]
        elif typename == 'DATE':
            vals = [_format_result_date(v) for v in vals]
        elif typename == 'TIME':
            vals = [_format_result_time(v) for v in vals]

    # else clause original code path
    else:
        vals = getattr(val.data, _typeattr[typename] + '_col')

        if typename == 'TIMESTAMP':
            vals = _format_result_timestamp(desc, vals, nulls)
        elif typename == 'DATE':
            vals = _format_result_date(vals, nulls)
        elif typename == 'TIME':
            vals = _format_result_time(vals, nulls)
        else:
            vals = [None if null else v for null, v in zip(nulls, vals)]

    return vals


def _extract_description(row_desc):
    """
    Return a tuple of (name, type_code, display_size, internal_size,
                       precision, scale, null_ok)

    https://www.python.org/dev/peps/pep-0249/#description
    """
    return [
        Description(
            col.col_name,
            col.col_type.type,
            None,
            None,
            None,
            None,
            col.col_type.nullable,
        )
        for col in row_desc
    ]


def _extract_column_details(row_desc):
    # For Connection.get_table_details
    return [
        ColumnDetails(
            x.col_name,
            _thrift_values_to_types[x.col_type.type],
            x.col_type.nullable,
            x.col_type.precision,
            x.col_type.scale,
            x.col_type.comp_param,
            _thrift_values_to_encodings[x.col_type.encoding],
            x.col_type.is_array,
        )
        for x in row_desc
    ]


def _bind_parameters(operation, parameters):
    return (
        text(operation)
        .bindparams(**parameters)
        .compile(compile_kwargs={"literal_binds": True})
    )
