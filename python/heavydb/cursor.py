import re

import heavydb.thrift.ttypes as T
from .exceptions import _translate_exception
from ._parsers import _bind_parameters, _extract_description, _extract_col_vals

# Conservative matcher for single-tuple INSERT statements of the form
#   INSERT INTO <target> [(<cols>)] VALUES (<tuple>) [;]
# used by executemany to batch parameter sets into multi-row VALUES
# statements. Anything that does not match falls back to per-row execution.
_INSERT_VALUES_RE = re.compile(
    r"^\s*(INSERT\s+INTO\s+\S+(?:\s*\([^)]*\))?)\s*VALUES\s*(\(.*\))\s*;?\s*$",
    re.IGNORECASE | re.DOTALL,
)

# Server parser friendliness: cap how many rows go into a single
# multi-row INSERT statement.
_INSERT_BATCH_SIZE = 10000


def _match_insert_values(operation):
    """Return (prefix, values_tuple) for simple INSERT ... VALUES statements.

    ``prefix`` is everything through the target table (and optional column
    list), ``values_tuple`` is the single parenthesized VALUES tuple
    (with placeholders). Returns None for anything even slightly unusual,
    in which case callers must fall back to per-row execution.
    """
    match = _INSERT_VALUES_RE.match(operation)
    if match is None:
        return None
    prefix, values_tpl = match.group(1), match.group(2)
    # sanity check: the captured values text must be exactly one balanced
    # parenthesized tuple, so that concatenating several of them with ","
    # yields a valid multi-row VALUES list. Reject anything with trailing
    # clauses (e.g. RETURNING) or multiple pre-existing tuples.
    depth = 0
    in_str = None
    end = -1
    for i, ch in enumerate(values_tpl):
        if in_str is not None:
            if ch == in_str:
                in_str = None
            continue
        if ch in ("'", '"'):
            in_str = ch
        elif ch == '(':
            depth += 1
        elif ch == ')':
            depth -= 1
            if depth == 0:
                end = i
                break
        if depth < 0:
            return None
    if depth != 0 or end != len(values_tpl) - 1:
        return None
    return prefix, values_tpl


class Cursor:
    """A database cursor."""

    def __init__(self, connection):
        # XXX: supposed to share state between cursors of the same connection
        self.connection = connection
        self.rowcount = -1
        self._description = None
        self._arraysize = 1
        self._result = None
        self._result_set = None
        if connection:
            connection.register_runtime_udfs()

    def __iter__(self):
        if self.result_set is None:
            return iter([])
        return self.result_set

    def __enter__(self):
        return self

    def __exit__(self, exc_type, exc_val, exc_tb):
        self.close()

    @property
    def description(self):
        """
        Read-only sequence describing columns of the result set.
        Each column is an instance of `Description` describing

        - name
        - type_code
        - display_size
        - internal_size
        - precision
        - scale
        - null_ok

        We only use name, type_code, and null_ok; The rest are always ``None``
        """
        return self._description

    @property
    def result_set(self):
        return self._result_set

    @property
    def arraysize(self):
        """The number of rows to fetch at a time with `fetchmany`. Default 1.

        See Also
        --------
        fetchmany
        """
        return self._arraysize

    @arraysize.setter
    def arraysize(self, value):
        """Number of items to fetch with :func:`fetchmany`."""
        if not isinstance(value, int):
            raise TypeError(
                "Value must be an integer, got {} instead".format(type(value))
            )
        self._arraysize = value

    def close(self):
        """Close this cursor."""
        # TODO
        pass

    def execute(self, operation, parameters=None, first_n=-1, at_most_n=-1):
        """Execute a SQL statement.

        Parameters
        ----------
        operation: str
            A SQL query
        parameters: dict
            Parameters to substitute into ``operation``.
        first_n: int, optional
            If positive, cap the number of rows returned by the server
            (passed through to the ``first_n`` argument of the thrift
            ``sql_execute`` call). Default -1 (no limit).
        at_most_n: int, optional
            If positive, upper bound on rows returned by the server
            (passed through to the ``at_most_n`` argument of the thrift
            ``sql_execute`` call). Default -1 (no limit).

        Returns
        -------
        self : Cursor

        Examples
        --------
        >>> c = conn.cursor()
        >>> c.execute("select symbol, qty from stocks")
        >>> list(c)
        [('RHAT', 100.0), ('IBM', 1000.0), ('MSFT', 1000.0), ('IBM', 500.0)]

        Passing in ``parameters``:

        >>> c.execute("select symbol qty from stocks where qty <= :max_qty",
        ...           parameters={"max_qty": 500})
        [('RHAT', 100.0), ('IBM', 500.0)]
        """

        # https://github.com/omnisci/pymapd/issues/263
        operation = operation.strip()

        if parameters is not None:
            operation = str(_bind_parameters(operation, parameters))
        self.rowcount = -1
        try:
            result = self.connection._client.sql_execute(
                self.connection._session,
                operation,
                column_format=True,
                nonce=None,
                first_n=first_n,
                at_most_n=at_most_n,
            )
        except T.TDBException as e:
            raise _translate_exception(e) from e
        self._description = _extract_description(result.row_set.row_desc)

        try:
            self.rowcount = len(result.row_set.columns[0].nulls)
        except IndexError:
            pass

        self._result_set = make_row_results_set(result)
        self._result = result
        return self

    def executemany(self, operation, parameters):
        """Execute a SQL statement for many sets of parameters.

        Parameters
        ----------
        operation: str
        parameters: list of dict

        Returns
        -------
        results: list of lists
        """
        if parameters:
            parsed = _match_insert_values(operation)
            if parsed is not None:
                batched = self._executemany_insert(parsed, parameters)
                if batched is not None:
                    return batched
        results = [
            list(self.execute(operation, params)) for params in parameters
        ]
        return results

    def _executemany_insert(self, parsed, parameters):
        """Batch a single-tuple INSERT into multi-row VALUES statements.

        Builds one statement per chunk of ``_INSERT_BATCH_SIZE`` rows by
        rendering each row's values tuple with the same literal-binding
        machinery used for single-row execution, then concatenating the
        tuples into a single VALUES list. Returns the executemany result
        (one empty result list per parameter set, matching per-row INSERT
        semantics), or None if anything cannot be composed safely — in
        which case the caller falls back to per-row execution.
        """
        prefix, values_tpl = parsed
        tuples = []
        try:
            for params in parameters:
                bound = _bind_parameters(values_tpl, params)
                tuples.append(str(bound))
        except Exception:
            # unbindable parameters, non-mapping rows, etc. — fall back
            # to the per-row path, which raises/behaves exactly as before
            return None

        for start in range(0, len(tuples), _INSERT_BATCH_SIZE):
            chunk = tuples[start:start + _INSERT_BATCH_SIZE]
            statement = prefix + " VALUES " + ",".join(chunk)
            self.execute(statement)
        # INSERT statements produce no result rows; per-row execution
        # yields one empty list per parameter set
        results = [[] for _ in parameters]
        return results

    def fetchone(self):
        """Fetch a single row from the results set"""
        try:
            return next(self.result_set)
        except StopIteration:
            return None

    def fetchmany(self, size=None):
        """Fetch ``size`` rows from the results set."""
        if size is None:
            size = self.arraysize
        results = [self.fetchone() for _ in range(size)]
        return [x for x in results if x is not None]

    def fetchall(self):
        return list(self)

    def setinputsizes(self, sizes):
        pass

    def setoutputsizes(self, size, column=None):
        pass


# -----------------------------------------------------------------------------
# Result Sets
# -----------------------------------------------------------------------------


def make_row_results_set(data):
    """
    Build a results set of python objects.

    Parameters
    ----------
    data: QueryResultSet

    Returns
    -------
    results: Iterator[tuple]
    """

    if data.row_set.columns:
        columns = [
            _extract_col_vals(desc, col)
            for desc, col in zip(data.row_set.row_desc, data.row_set.columns)
        ]
        if columns:
            # zip(*columns) transposes columnar data into row tuples in
            # a single C-level loop; all columns have the same length, so
            # zip's stop-at-shortest semantics never truncate
            yield from zip(*columns)
        else:
            # no row description: preserve the historical behavior of
            # yielding one empty tuple per row
            nrows = len(data.row_set.columns[0].nulls)
            for _ in range(nrows):
                yield tuple()
