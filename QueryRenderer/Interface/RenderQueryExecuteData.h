#pragma once

#include <memory>

#include "QueryRenderer/Interface/RenderQueryInterfaceDeclarations.h"
#include "QueryRenderer/Interface/SqlSelectedTableInfo.h"

namespace QueryRenderer {

struct QueryDataLayout;
using QueryDataLayoutShPtr = std::shared_ptr<QueryDataLayout>;

struct RenderQueryParseData {
  TargetEntries target_entries;
  SQLSelectedTableContainer referenced_tables;
  QueryDataLayoutShPtr vbo_data_layout;
  QueryDataLayoutShPtr ssbo_data_layout;
};

struct RenderQueryExecuteData : public RenderQueryParseData {
  std::shared_ptr<ResultSet> result_rows;
  // true if query results are written directly to gl buffers.
  const bool in_situ_data = false;
  // true if the query could be run in-situ. It could be the case where in_situ_data =
  // false but could_run_insitu = true if the render query was forced to run non-insitu
  const bool could_run_insitu = true;
  const std::shared_ptr<RowSetMemoryOwner> row_set_mem_owner;
};

}  // namespace QueryRenderer
