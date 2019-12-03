#pragma once

#include <functional>

#include <boost/noncopyable.hpp>

#include "QueryRenderer/Interface/RenderQueryExecuteData.h"
#include "QueryRenderer/Interface/RenderQueryExecuteTimer.h"
#include "QueryRenderer/Interface/RenderQueryInterfaceDeclarations.h"
#include "Shared/Rendering/RenderQueryOptions.h"

class Executor;

namespace QueryRenderer {

class JSONLocation;
enum class RenderQuerySpecialtyType { NONE = 0, POLYS, LINES };

class RenderQueryExecutorInterface : public boost::noncopyable {
 public:
  virtual ~RenderQueryExecutorInterface() {}

  virtual void notifyQueryExecutionComplete() const = 0;

  virtual RenderQueryParseData executeQueryParse(RenderQueryExecuteTimer&,
                                                 const std::string&,
                                                 const JSONLocation*,
                                                 const RenderQueryOptions&,
                                                 const RenderQuerySpecialtyType) = 0;

  virtual RenderQueryExecuteData executeQuery(RenderQueryExecuteTimer&,
                                              const std::string&,
                                              const JSONLocation*,
                                              const RenderQueryOptions&,
                                              const RenderQuerySpecialtyType,
                                              bool) = 0;

  virtual std::vector<int32_t> getStringIds(
      const std::string& col_name,
      const std::vector<std::string>& col_vals,
      const QueryDataLayout* query_data_layout,
      const ResultSet* results,
      const std::shared_ptr<RowSetMemoryOwner> row_set_mem_owner,
      const bool warn = false) const = 0;

  virtual std::vector<std::string> getStringsFromIds(
      const std::string& col_name,
      const std::vector<int32_t>& ids,
      const QueryDataLayout* query_data_layout,
      const ResultSet* results,
      const std::shared_ptr<RowSetMemoryOwner> row_set_mem_owner) const = 0;

  const Executor& getExecutor() const {
    CHECK(executor_);
    return *executor_;
  }

  Executor& getExecutor() {
    CHECK(executor_);
    return *executor_;
  }

 protected:
  std::shared_ptr<Executor> executor_;
};

using RenderQueryExecutorUqPtr = std::unique_ptr<RenderQueryExecutorInterface>;

}  // namespace QueryRenderer
