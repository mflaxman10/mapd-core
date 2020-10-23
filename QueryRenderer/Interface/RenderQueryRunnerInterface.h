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

class RenderQueryRunnerInterface : public boost::noncopyable {
 public:
  virtual ~RenderQueryRunnerInterface() {}

  virtual void notifyQueryExecutionComplete() const = 0;

  virtual RenderQueryParseData executeQueryParse(RenderQueryExecuteTimer&,
                                                 const std::string&,
                                                 const JSONLocation*,
                                                 const std::optional<RenderQueryOptions>&,
                                                 const RenderQuerySpecialtyType) = 0;

  virtual RenderQueryExecuteData executeQuery(RenderQueryExecuteTimer&,
                                              const std::string&,
                                              const JSONLocation*,
                                              const std::optional<RenderQueryOptions>&,
                                              const RenderQuerySpecialtyType,
                                              bool) = 0;

  virtual std::vector<int32_t> getStringIds(const std::string& col_name,
                                            const std::vector<std::string>& col_vals,
                                            const QueryDataLayout* query_data_layout,
                                            const ResultSet* results,
                                            const bool warn = false) const = 0;

  virtual std::vector<std::string> getStringsFromIds(
      const std::string& col_name,
      const std::vector<int32_t>& ids,
      const QueryDataLayout* query_data_layout,
      const ResultSet* results) const = 0;
};

using RenderQueryRunnerUqPtr = std::unique_ptr<RenderQueryRunnerInterface>;

}  // namespace QueryRenderer
