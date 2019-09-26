Example Workflows
=========

This section goes through two different example workflows that should
help provide a better understanding of how the different components
interact with each other and details about the types of data that are
exchanged between components. Examples will use the following tables:

Customers
---------

+----+------------+-----------+--------------+
| id | first_name | last_name | phone_number |
+====+============+===========+==============+
| 1  | John       | Smith     | 1111111111   |
+----+------------+-----------+--------------+
| 2  | Sue        | Banks     | 2222222222   |
+----+------------+-----------+--------------+
| 3  | Sue        | Smith     | 3333333333   |
+----+------------+-----------+--------------+

.. code-block:: sql

    create table Customers(id integer, first_name text, last_name text, phone_number text encoding none);
    insert into Customers values(1, 'John', 'Smith', '1111111111');
    insert into Customers values(2, 'Sue', 'Banks', '2222222222');

Orders
------

+----+----------------------+-----------------+------------+-------------+
| id | order_date           | number_of_items | total_cost | customer_id |
+====+======================+=================+============+=============+
| 1  | 2019-07-01T20:00:00Z | 10              | 100        | 1           |
+----+----------------------+-----------------+------------+-------------+
| 2  | 2019-07-20T10:00:00Z | 2               | 50         | 2           |
+----+----------------------+-----------------+------------+-------------+
| 3  | 2019-08-01T20:00:00Z | 5               | 100        | 2           |
+----+----------------------+-----------------+------------+-------------+
| 4  | 2019-08-20T10:00:00Z | 1               | 50         | 1           |
+----+----------------------+-----------------+------------+-------------+
| 5  | 2019-09-01T20:00:00Z | 3               | 150        | 2           |
+----+----------------------+-----------------+------------+-------------+

.. code-block:: sql

    create table Orders(id integer, order_date text, number_of_items smallint, total_cost float, customer_id integer);
    insert into Orders values(1, '2019-07-01T20:00:00Z', 10, 100, 1);
    insert into Orders values(2, '2019-07-20T10:00:00Z', 2, 50, 2);
    insert into Orders values(3, '2019-08-01T20:00:00Z', 5, 100,  2);
    insert into Orders values(4, '2019-08-20T10:00:00Z', 1, 50, 1);
    insert into Orders values(5, '2019-09-01T20:00:00Z', 3, 150, 2);

Example 1 (Simple Projection Query):
------------------------------------

Query:

.. code-block:: sql

    select first_name, last_name from customers;

-  Query request comes in through the *sql_execute* Thrift interface and
   is handled by the MapDHandler class (Related code).
-  Request is determined to be one that should be forwarded to Calcite
   service for conversion to a relational algebra expression (Related
   code). Note that the Calcite service currently only handles `DML
   statements <https://docs.omnisci.com/latest/5_dml.html>`__ and not
   `DDL
   statements <https://docs.omnisci.com/latest/5_usersanddatabases.html>`__.
   For the "select first_name, last_name from customers;" example, the
   Calcite service provides the following relational algebra in JSON
   format:

.. code-block:: json

  {
    "rels": [
      {
        "id": "0",
        "relOp": "EnumerableTableScan",
        "fieldNames": [
          "id",
          "first_name",
          "last_name",
          "phone_number",
          "rowid"
        ],
        "table": [
          "omnisci",
          "Customers"
        ],
        "inputs": []
      },
      {
        "id": "1",
        "relOp": "LogicalProject",
        "fields": [
          "first_name",
          "last_name"
        ],
        "exprs": [
          {
            "input": 1
          },
          {
            "input": 2
          }
        ]
      }
    ]
  }

The above can be read as "scan/read all rows (ref: EnumerableTableScan)
of the *omnisci.Customers* table, which has the *id*, *first_name*,
*last_name*, *phone_number*, and *rowid* columns" AND THEN
"project/choose (ref: LogicalProject) column names *first_name* and
*last_name*, which corresponds to column indices 1 and 2 of the provided
input (input is a row that is scanned/read as a result of the previous
EnumerableTableScan sub-expression)"

**Hint**: Running the SQL command with an "explain calcite" prefix (e.g
"explain calcite select first_name, last_name from customers;") will
provide similar relational algebra expression in plain text form.

-  Now that we have the relational algebra expression in JSON format, it
   is sent to the relational algebra executor for execution (Related
   `code <https://github.com/omnisci/omniscidb-internal/blob/3fa8008cbf42a5fcb60e689b0db4c79fe14d9d65/ThriftHandler/MapDHandler.cpp#L4436-L4502>`__).
   The JSON object is first converted to an internal representation
   that, in code, is a collection/vector of objects with classes that
   inherit from the RelAlgNode class (Related
   `code <https://github.com/omnisci/omniscidb-internal/blob/32da6ef12ce9678c1c79d4c468f35d3c88eff3db/QueryEngine/RelAlgAbstractInterpreter.h#L608-L692>`__).
   This internal representation will be referred to as relational
   algebra nodes for the rest of this wiki.

Internal representation for this example ends up looking something like
this:

.. code-block:: cpp

  vector<RelAlgNode> [
    RelScan < RelAlgNode { // Corresponds to the "EnumerableTableScan" object from the Calcite JSON object
      TableDescriptor td (table_descriptor); // Detailed metadata about the Customers table, gotten from the catalog
      vector<string> field_names; // Vector of strings containing the same information as seen in the Calcite JSON object
    },
    RelProject < RelAlgNode { // Corresponds to the "LogicalProject" object from the Calcite JSON object
      vector<RexScalar> exprs (scalar_expressions); // Vector of RexScalar objects, in this case, RexAbstractInput objects (sub-type of RexScalar) that contain the indices seen in the Calcite JSON object
      vector<string> fields; // Vector of strings containing the same information as seen in the Calcite JSON object
      vector<RelAlgNode> inputs; // Vector with containing an object that is a reference to the above RelScan object
    }
  ]

-  Next, an "input binding" process occurs, which only affects the
   project expression (RelProject). The input binding process results in
   each scalar expression in the RelProject object referencing
   corresponding columns in the RelScan object (Related
   `code <https://github.com/omnisci/omniscidb-internal/blob/2990eae8cde7ff5830e4a2cc34e1379980e65b67/QueryEngine/RelAlgAbstractInterpreter.cpp#L879-L891>`__).

-  Next, optimizations are applied to the relational algebra nodes. For
   this example, no optimization is applicable.

-  Next, a simple directed acyclic graph is built (Related
   `code <https://github.com/omnisci/omniscidb-internal/blob/41b7e5a189901c05af6ed0482d6922d3c0bd805c/QueryEngine/Descriptors/RelAlgExecutionDescriptor.cpp#L157-L192>`__)
   that looks like the following: "(1: RelScan) -> (0: RelProject)" i.e
   the RelScan node points to the RelProject node.

-  Next, the vertices in the graph are topologically sorted. This
   results in a vector where the RelScan node comes first and then
   RelProject comes second. RelScan nodes are then removed from the
   vector (since they are already referenced by dependent nodes).

-  For each node in the above vector, an execution work unit object is
   created. Only one execution work unit object is created in this case,
   since the vector now contains only the RelProject node. As part of
   work unit object creation, the scalar expressions (vector<RexScalar>
   from above) for the RelProject object are converted to analyzer
   expression objects (which contain column type information, table id,
   and column id).  In general, nodes in this vector are broken down
   into a collection of, usually nested, analyzer expressions. The
   analyzer expressions are then converted to target metadata with
   similar information (this is specific to the project/RelProject use
   case). Target metadata communicates the expected output columns of
   the query.

-  In order to determine the output buffer/result set size, the executor
   first runs the equivalent of a "select count(*) from Customers;"
   query and capture the resulting count.

-  With the work unit object created and result set size determined, the
   execution dispatcher calls the native code generator to
   generate/compile corresponding code for the work unit. The code
   generator creates an LLVM module that is prepared for the specific
   device type (GPU by default) and builds a series of function calls
   corresponding to the work unit. This is mainly done through
   corresponding code generation functions that exist for each type of
   analyzer expression i.e each analyzer expression has a function that
   generates code that maps to that expression (See examples
   `here <https://github.com/omnisci/omniscidb-internal/blob/d6981f8a0bc412a3a1578d3626f64bfa1ad648ef/QueryEngine/IRCodegen.cpp#L31-L125>`__).
   Generated code is cached for reuse when appropriate (Related
   `code <https://github.com/omnisci/omniscidb-internal/blob/21e0f8b7a361d54adbe738196f8f050d8efa86c3/QueryEngine/NativeCodegen.cpp#L187-L219>`__).

Generated code looks like that contained in this
`document <https://docs.google.com/document/d/1z4PecBPpTlIyOgwXDby2TOJzYdR4gUOm83dHJQK-Uow/>`__.

.. code-block:: llvm

  define dso_local void @multifrag_query_hoisted_literals(i8*** readonly, i64* nocapture readonly, i8* readnone, i64* readnone, i64* readnone, i32* readnone, i32* readnone, i64* readnone, i64** readnone, i32* readnone, i32* nocapture readonly, i64* readnone) local_unnamed_addr #0 {
    %13 = load i64, i64* %1, align 8, !tbaa !3
    %14 = icmp eq i64 %13, 0
    br i1 %14, label %28, label %15

  ; <label>:15:                                     ; preds = %12
    %16 = icmp eq i8*** %0, null
    br i1 %16, label %.preheader, label %.preheader1

  .preheader1:                                      ; preds = %15
    br label %29

  .preheader:                                       ; preds = %15
    br label %17

  ; <label>:17:                                     ; preds = %.preheader, %17
    %18 = phi i32 [ %24, %17 ], [ 0, %.preheader ]
    %19 = load i32, i32* %10, align 4, !tbaa !7
    %20 = mul i32 %19, %18
    %21 = zext i32 %20 to i64
    %22 = getelementptr inbounds i64, i64* %3, i64 %21
    %23 = getelementptr inbounds i64, i64* %4, i64 %21
    call void @query_group_by_template(i8** null, i8* %2, i64* %22, i64* %23, i32* %5, i64* %7, i64** %8, i32 %18, i64* %11, i32* %6, i32* %9) #1
    %24 = add i32 %18, 1
    %25 = zext i32 %24 to i64
    %26 = load i64, i64* %1, align 8, !tbaa !3
    %27 = icmp ugt i64 %26, %25
    br i1 %27, label %17, label %.loopexit

  .loopexit:                                        ; preds = %17
    br label %28

  .loopexit2:                                       ; preds = %29
    br label %28

  ; <label>:28:                                     ; preds = %.loopexit2, %.loopexit, %12
    ret void

  ; <label>:29:                                     ; preds = %.preheader1, %29
    %30 = phi i64 [ %40, %29 ], [ 0, %.preheader1 ]
    %31 = phi i32 [ %39, %29 ], [ 0, %.preheader1 ]
    %32 = getelementptr inbounds i8**, i8*** %0, i64 %30
    %33 = load i8**, i8*** %32, align 8, !tbaa !9
    %34 = load i32, i32* %10, align 4, !tbaa !7
    %35 = mul i32 %34, %31
    %36 = zext i32 %35 to i64
    %37 = getelementptr inbounds i64, i64* %3, i64 %36
    %38 = getelementptr inbounds i64, i64* %4, i64 %36
    call void @query_group_by_template(i8** %33, i8* %2, i64* %37, i64* %38, i32* %5, i64* %7, i64** %8, i32 %31, i64* %11, i32* %6, i32* %9) #1
    %39 = add i32 %31, 1
    %40 = zext i32 %39 to i64
    %41 = load i64, i64* %1, align 8, !tbaa !3
    %42 = icmp ugt i64 %41, %40
    br i1 %42, label %29, label %.loopexit2
  }

  define void @query_group_by_template(i8** %byte_stream, i8* %literals, i64* %row_count_ptr, i64* %frag_row_off_ptr, i32* %max_matched_ptr, i64* %agg_init_val, i64** %group_by_buffers, i32 %frag_idx, i64* %join_hash_tables, i32* %total_matched, i32* %error_code) local_unnamed_addr {
  .entry:
    %row_count = load i64, i64* %row_count_ptr, align 8
    %0 = load i32, i32* %max_matched_ptr, align 4
    %1 = call i32 @pos_start_impl(i32* %error_code)
    %2 = call i32 @group_buff_idx_impl()
    %3 = sext i32 %1 to i64
    %4 = sext i32 %2 to i64
    %5 = getelementptr i64*, i64** %group_by_buffers, i64 %4
    %col_buffer = load i64*, i64** %5, align 8
    %result_buffer = call i64* @init_shared_mem_nop(i64* %col_buffer, i32 0)
    %6 = icmp sgt i64 %row_count, %3
    br i1 %6, label %.loop.preheader, label %.exit

  .loop.preheader:                                  ; preds = %.entry
    %7 = call i32 @pos_step_impl()
    %8 = sext i32 %7 to i64
    br label %.forbody

  .forbody:                                         ; preds = %filter_match, %.loop.preheader
    %pos = phi i64 [ %3, %.loop.preheader ], [ %31, %filter_match ]
    %9 = atomicrmw add i32* %total_matched, i32 1 monotonic
    %10 = icmp ult i32 %9, 3
    br i1 %10, label %11, label %get_scan_output_slot.exit.i

  ; <label>:11:                                     ; preds = %.forbody
    %12 = zext i32 %9 to i64
    %13 = getelementptr inbounds i64, i64* %col_buffer, i64 %12
    store i64 %pos, i64* %13, align 8, !tbaa !3
    br label %get_scan_output_slot.exit.i

  get_scan_output_slot.exit.i:                      ; preds = %11, %.forbody
    %14 = phi i1 [ true, %11 ], [ false, %.forbody ]
    br i1 %14, label %groupby_nullcheck_true.i, label %groupby_nullcheck_false.i

  groupby_nullcheck_true.i:                         ; preds = %get_scan_output_slot.exit.i
    br label %row_func.exit

  groupby_nullcheck_false.i:                        ; preds = %get_scan_output_slot.exit.i
    %15 = trunc i64 %pos to i32
    %16 = sub i32 0, %15
    br label %row_func.exit

  row_func.exit:                                    ; preds = %groupby_nullcheck_false.i, %groupby_nullcheck_true.i
    %17 = phi i32 [ 0, %groupby_nullcheck_true.i ], [ %16, %groupby_nullcheck_false.i ]
    %18 = icmp eq i32 %17, 0
    br i1 %18, label %record_error_code.exit, label %19

  ; <label>:19:                                     ; preds = %row_func.exit
    %20 = call i32 @pos_start_impl(i32* null) #1
    %21 = sext i32 %20 to i64
    %22 = getelementptr inbounds i32, i32* %error_code, i64 %21
    %23 = load i32, i32* %22, align 4, !tbaa !7
    %24 = icmp slt i32 %23, 1
    br i1 %24, label %25, label %record_error_code.exit

  ; <label>:25:                                     ; preds = %19
    %26 = call i32 @pos_start_impl(i32* null) #1
    %27 = sext i32 %26 to i64
    %28 = getelementptr inbounds i32, i32* %error_code, i64 %27
    store i32 %17, i32* %28, align 4, !tbaa !7
    br label %record_error_code.exit

  record_error_code.exit:                           ; preds = %row_func.exit, %19, %25
    %29 = icmp eq i32 %17, 9
    br i1 %29, label %.error_exit, label %30

  .error_exit:                                      ; preds = %record_error_code.exit
    ret void

  ; <label>:30:                                     ; preds = %record_error_code.exit
    %31 = add i64 %pos, %8
    %32 = icmp slt i64 %31, %row_count
    br label %filter_match

  filter_match:                                     ; preds = %30
    %33 = add i32 %9, 1
    %limit_not_reached = icmp slt i32 %33, %0
    %34 = and i1 %32, %limit_not_reached
    br i1 %34, label %.forbody, label %._crit_edge

  ._crit_edge:                                      ; preds = %filter_match
    br label %.exit

  .exit:                                            ; preds = %._crit_edge, %.entry
    call void @write_back_nop(i64* %col_buffer, i64* %result_buffer, i32 0)
    ret void
  }

**Hint**: You can see similar generated code by prefixing your query
with the "explain" keyword (e.g "explain select first_name, last_name
from customers;").

-  Next step involves getting corresponding column buffers/chunks for
   the query execution, copying these buffers and generated code to GPU
   (if running on GPU), and launching the query function on the device
   i.e CPU or GPU (Related code for
   `CPU <https://github.com/omnisci/omniscidb-internal/blob/a509c16be1ad6c78fa0e2fd6d16c844d4589c17b/QueryEngine/QueryExecutionContext.cpp#L541-L710>`__
   and
   `GPU <https://github.com/omnisci/omniscidb-internal/blob/a509c16be1ad6c78fa0e2fd6d16c844d4589c17b/QueryEngine/QueryExecutionContext.cpp#L178-L539>`__).
   Query function execution also involves copying results to output
   buffers, which for GPU runs are also copied back to CPU. This step
   happens in parallel on different CPU cores (Related
   `code <https://github.com/omnisci/omniscidb-internal/blob/c05e3ddf9c0f0c53b076abab56b42b83d8b5ce56/QueryEngine/Execute.cpp#L1709-L1717>`__).
   Result sets from the different threads are merged together.

-  The merged result set is then sent back to MapDHandler, which
   transforms it to the expected Thrift response format.

Example 2 (More Complex Query):
-------------------------------

For the second example, we will go through a more complex query that
covers other aspects of the execution flow not discussed in the previous
example. The end-to-end flow is still similar to that of the previous
example, so we will only highlight differences or new aspects not
previously discussed.

Query:

.. code-block:: sql

  select 'Example 2', (1 + 1), now() as report_date, c.first_name, c.last_name, avg(o.total_cost), (select number_of_items from orders limit 1) as arbitrary_subquery
  from customers as c
  join orders as o on c.id = o.customer_id
  where c.last_name = 'Smith'
  group by c.first_name, c.last_name
  order by c.first_name desc
  limit 1;

|

-  Calcite service JSON response

.. code-block:: json

  {
    "rels": [
      {
        "id": "0",
        "relOp": "EnumerableTableScan",
        "fieldNames": [
          "id",
          "first_name",
          "last_name",
          "phone_number",
          "rowid"
        ],
        "table": [
          "omnisci",
          "Customers"
        ],
        "inputs": []
      },
      {
        "id": "1",
        "relOp": "EnumerableTableScan",
        "fieldNames": [
          "id",
          "order_date",
          "number_of_items",
          "total_cost",
          "customer_id",
          "rowid"
        ],
        "table": [
          "omnisci",
          "Orders"
        ],
        "inputs": []
      },
      {
        "id": "2",
        "relOp": "LogicalJoin",
        "condition": {
          "op": "=",
          "operands": [
            {
              "input": 0
            },
            {
              "input": 9
            }
          ],
          "type": {
            "type": "BOOLEAN",
            "nullable": true
          }
        },
        "joinType": "inner",
        "inputs": [
          "0",
          "1"
        ]
      },
      {
        "id": "3",
        "relOp": "LogicalFilter",
        "condition": {
          "op": "=",
          "operands": [
            {
              "input": 2
            },
            {
              "literal": "Smith",
              "type": "CHAR",
              "target_type": "VARCHAR",
              "scale": -2147483648,
              "precision": 50,
              "type_scale": -2147483648,
              "type_precision": 50
            }
          ],
          "type": {
            "type": "BOOLEAN",
            "nullable": true
          }
        }
      },
      {
        "id": "4",
        "relOp": "LogicalProject",
        "fields": [
          "first_name",
          "last_name",
          "total_cost"
        ],
        "exprs": [
          {
            "input": 1
          },
          {
            "input": 2
          },
          {
            "input": 8
          }
        ]
      },
      {
        "id": "5",
        "relOp": "LogicalAggregate",
        "fields": [
          "first_name",
          "last_name",
          "EXPR$5"
        ],
        "group": [
          0,
          1
        ],
        "aggs": [
          {
            "agg": "AVG",
            "type": {
              "type": "DOUBLE",
              "nullable": false
            },
            "distinct": false,
            "operands": [
              2
            ]
          }
        ]
      },
      {
        "id": "6",
        "relOp": "LogicalProject",
        "fields": [
          "EXPR$0",
          "EXPR$1",
          "report_date",
          "first_name",
          "last_name",
          "EXPR$5",
          "arbitrary_subquery"
        ],
        "exprs": [
          {
            "literal": "Example 2",
            "type": "CHAR",
            "target_type": "CHAR",
            "scale": -2147483648,
            "precision": 9,
            "type_scale": -2147483648,
            "type_precision": 9
          },
          {
            "op": "+",
            "operands": [
              {
                "literal": 1,
                "type": "DECIMAL",
                "target_type": "INTEGER",
                "scale": 0,
                "precision": 1,
                "type_scale": 0,
                "type_precision": 10
              },
              {
                "literal": 1,
                "type": "DECIMAL",
                "target_type": "INTEGER",
                "scale": 0,
                "precision": 1,
                "type_scale": 0,
                "type_precision": 10
              }
            ],
            "type": {
              "type": "INTEGER",
              "nullable": false
            }
          },
          {
            "op": "NOW",
            "operands": [],
            "type": {
              "type": "TIMESTAMP",
              "nullable": false,
              "precision": 0
            }
          },
          {
            "input": 0
          },
          {
            "input": 1
          },
          {
            "input": 2
          },
          {
            "op": "$SCALAR_QUERY",
            "operands": [],
            "type": {
              "type": "SMALLINT",
              "nullable": true
            },
            "subquery": {
              "rels": [
                {
                  "id": "0",
                  "relOp": "EnumerableTableScan",
                  "fieldNames": [
                    "id",
                    "order_date",
                    "number_of_items",
                    "total_cost",
                    "customer_id",
                    "rowid"
                  ],
                  "table": [
                    "omnisci",
                    "Orders"
                  ],
                  "inputs": []
                },
                {
                  "id": "1",
                  "relOp": "LogicalProject",
                  "fields": [
                    "number_of_items"
                  ],
                  "exprs": [
                    {
                      "input": 2
                    }
                  ]
                },
                {
                  "id": "2",
                  "relOp": "LogicalSort",
                  "collation": [],
                  "fetch": {
                    "literal": 1,
                    "type": "DECIMAL",
                    "target_type": "INTEGER",
                    "scale": 0,
                    "precision": 1,
                    "type_scale": 0,
                    "type_precision": 10
                  }
                }
              ]
            }
          }
        ]
      },
      {
        "id": "7",
        "relOp": "LogicalSort",
        "collation": [
          {
            "field": 3,
            "direction": "DESCENDING",
            "nulls": "FIRST"
          }
        ],
        "fetch": {
          "literal": 1,
          "type": "DECIMAL",
          "target_type": "INTEGER",
          "scale": 0,
          "precision": 1,
          "type_scale": 0,
          "type_precision": 10
        }
      }
    ]
  }
