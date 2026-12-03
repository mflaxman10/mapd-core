"""
Helpers for moving data between pyarrow objects and the HeavyDB
thrift wire format.

Used by :meth:`heavydb.connection.Connection.select_ipc_arrow`,
:meth:`heavydb.connection.Connection.load_table_arrow` and
:meth:`heavydb.connection.Connection.load_table_columnar`.
"""
import heavydb.thrift.ttypes as T


def _require_pyarrow():
    try:
        import pyarrow
    except ImportError as e:
        raise ImportError(
            "The 'pyarrow' package is required for arrow-based data "
            "transfer. Install it with `pip install pyarrow`."
        ) from e
    return pyarrow


def as_arrow_table(data):
    """Coerce ``data`` into a ``pyarrow.Table``.

    Accepts a ``pyarrow.Table``, a ``pyarrow.RecordBatch``, an iterable
    of ``pyarrow.RecordBatch`` (e.g. a ``RecordBatchReader``), or a
    pandas ``DataFrame``.
    """
    pa = _require_pyarrow()

    if isinstance(data, pa.Table):
        return data
    if isinstance(data, pa.RecordBatch):
        return pa.Table.from_batches([data])
    if isinstance(data, pa.RecordBatchReader) or (
        not isinstance(data, (str, bytes))
        and hasattr(data, "__iter__")
    ):
        try:
            batches = list(data)
        except TypeError:
            batches = None
        if batches and all(isinstance(b, pa.RecordBatch) for b in batches):
            return pa.Table.from_batches(batches)
    # pandas DataFrame (checked late so pandas is not a hard dep here)
    try:
        import pandas as pd
    except ImportError:
        pd = None
    if pd is not None and isinstance(data, pd.DataFrame):
        return pa.Table.from_pandas(data, preserve_index=False)
    raise TypeError(
        "Expected a pyarrow.Table, pyarrow.RecordBatch, iterable of "
        "pyarrow.RecordBatch or pandas.DataFrame, got "
        "{}".format(type(data))
    )


def table_to_ipc_stream(data):
    """Serialize ``data`` to a single-record-batch Arrow IPC stream.

    The HeavyDB server parses the payload with
    ``arrow::ipc::RecordBatchStreamReader`` and requires *exactly one*
    record batch (see ``loadArrowStream`` in DBHandler.cpp), so chunks
    are combined before serialization.

    Parameters
    ----------
    data : pyarrow.Table, pyarrow.RecordBatch, iterable of RecordBatch,
           or pandas.DataFrame

    Returns
    -------
    bytes
        The serialized IPC stream.
    """
    pa = _require_pyarrow()
    table = as_arrow_table(data)
    table = table.combine_chunks()
    batch = table.to_batches(max_chunksize=None)
    if len(batch) != 1:
        # An empty table yields zero batches; write it as-is and let
        # the server report the error, matching server-side semantics.
        batches = table.to_batches()
    else:
        batches = batch

    sink = pa.BufferOutputStream()
    with pa.ipc.new_stream(sink, table.schema) as writer:
        for b in batches:
            writer.write_batch(b)
    return sink.getvalue().to_pybytes()


def ipc_stream_to_table(buf):
    """Parse an Arrow IPC stream (as returned in ``TDataFrame.df_buffer``
    for WIRE transport) into a ``pyarrow.Table``.

    The server writes schema (+ optional dictionaries) followed by the
    serialized record batch with no end-of-stream marker, which
    ``pyarrow.ipc.open_stream`` tolerates.
    """
    pa = _require_pyarrow()
    if isinstance(buf, str):
        buf = buf.encode("latin1")
    if not buf:
        raise ValueError(
            "Server returned an empty arrow buffer. This usually means "
            "the query produced no arrow-convertible result."
        )
    reader = pa.ipc.open_stream(pa.py_buffer(buf))
    return reader.read_all()


def _is_int_type(t):
    pa = _require_pyarrow()
    return (
        pa.types.is_int8(t) or pa.types.is_int16(t) or pa.types.is_int32(t)
        or pa.types.is_int64(t) or pa.types.is_uint8(t)
        or pa.types.is_uint16(t) or pa.types.is_uint32(t)
        or pa.types.is_uint64(t) or pa.types.is_boolean(t)
    )


def table_to_thrift_columns(data):
    """Convert ``data`` to ``(column_names, list<TColumn>)`` for the
    ``load_table_binary_columnar`` endpoint.

    Only integer, boolean, floating point and string columns are
    supported; temporal, nested and binary columns raise ``TypeError``.
    Prefer the arrow path (:func:`table_to_ipc_stream`), which supports
    all types natively.
    """
    pa = _require_pyarrow()
    table = as_arrow_table(data).combine_chunks()

    columns = []
    for field in table.schema:
        col = table.column(field.name)
        arr = col.combine_chunks()
        t = field.type
        # TColumn.nulls semantics: True means the value IS null
        if arr.null_count:
            nulls = arr.is_null().to_pylist()
        else:
            nulls = [False] * len(arr)

        if _is_int_type(t):
            values = [
                0 if v is None else int(v) for v in arr.to_pylist()
            ]
            column_data = T.TColumnData(int_col=values)
        elif (
            pa.types.is_floating(t) or pa.types.is_decimal(t)
        ):
            values = [
                0.0 if v is None else float(v) for v in arr.to_pylist()
            ]
            column_data = T.TColumnData(real_col=values)
        elif pa.types.is_string(t) or pa.types.is_large_string(t):
            values = [
                "" if v is None else str(v) for v in arr.to_pylist()
            ]
            column_data = T.TColumnData(str_col=values)
        else:
            raise TypeError(
                "Column '{}' has type '{}' which is not supported by "
                "the columnar (non-arrow) loader. Use load_table_arrow "
                "instead, or cast the column to int/float/str.".format(
                    field.name, t
                )
            )
        columns.append(T.TColumn(data=column_data, nulls=nulls))

    return table.column_names, columns
