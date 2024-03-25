#pragma once

#include "QueryRenderer/Interface/AggDataTypes.h"
#include "QueryRenderer/Types.h"

namespace QueryRenderer {

class QueryRendererContext;

//
// class AggregationContext
//
// Component class for QueryRendererContext
// Encapsulates functionality required to support distributed rendering
// aggregation
//
class AggregationContext {
 public:
  explicit AggregationContext(QueryRendererContext& render_ctx);

  // different write-modes for storing distributed aggregation data
  // kPreAggregation refers to the mode where the leaves are generating
  // aggregated data per-leaf, but hasn't been fully merged with the
  // other leaves' data.
  // kPostAggregation refers to leaf-merging has been performed, and
  // the aggregated data has been set by the aggregator.
  enum class DistribDataAggMode { kPreAggregation, kPostAggregation };

  size_t getNumAggRenderableMarks() const;
  size_t getNumSoloAggRenderableMarks() const;

  const AggDataMap& getAggDataMapRef(const DistribDataAggMode agg_mode) const;
  AggDataMap getAggDataMapAndClearOpp();

  bool hasPreAggDataForTable(const std::string table_name) const;

  bool hasAggData(const std::string& evaluator_name,
                  const std::string& table_name,
                  const std::string& attr_name,
                  const std::string& op_type,
                  const DistribDataAggMode agg_mode) const;
  const AggDataList& getAggData(const std::string& evaluator_name,
                                const std::string& table_name,
                                const std::string& attr_name,
                                const std::string& op_type,
                                const DistribDataAggMode agg_mode) const;
  void setAggDataMap(const AggDataMap& agg_map, const DistribDataAggMode agg_mode);
  void setAggData(const std::string& evaluator_name,
                  const std::string& table_name,
                  const std::string& attr_name,
                  const std::string& op_type,
                  const AggDataList& value,
                  const DistribDataAggMode agg_mode);

  void clearAggDataForEvaluator(const std::string& evaluator_name);

 private:
  QueryRendererContext& render_context_;
  DistribDataAggMode curr_write_mode_;
  AggDataMap pre_agg_data_;
  AggDataMap post_agg_data_;

  const AggDataMap* const getAggMapFromMode(const DistribDataAggMode agg_mode) const;
  std::pair<AggDataMap*, AggDataMap*> getAggMapAndOppositeFromMode(
      const DistribDataAggMode agg_mode);
};

}  // namespace QueryRenderer