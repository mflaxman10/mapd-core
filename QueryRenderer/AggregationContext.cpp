#include "QueryRenderer/AggregationContext.h"

#include "GfxDriver/RenderError.h"
#include "Logger/Logger.h"
#include "QueryRenderer/Data/QuerySourceDataTable.h"
#include "QueryRenderer/Marks/BaseMark.h"
#include "QueryRenderer/QueryRendererContext.h"
#include "QueryRenderer/Types.h"
#include "QueryRenderer/VegaElements.h"

namespace QueryRenderer {

AggregationContext::AggregationContext(QueryRendererContext& render_context)
    : render_context_(render_context)
    , curr_write_mode_{DistribDataAggMode::kPostAggregation} {}

namespace {
bool is_agg_renderable_mark(const BaseQueryDataTableSQLJSON* query_data) {
  if (!query_data || (query_data->getResultSet() && query_data->isNonInSitu())) {
    return true;
  }
  return false;
}
}  // namespace

size_t AggregationContext::getNumAggRenderableMarks() const {
  // TODO(croot): Improve the logic here to determine what's determined an agg query and
  // what's not. Perhaps add a bool to BaseQueryDataTableJSON that is true if it's an agg
  // query or not.
  // TODO(scb): elaborating on the above, I would generalize this even further by having
  // some way to pass along query properties. A set of bit flags for boolean stuff, and if
  // needed a lightweight class or struct that carries additional information / has
  // useful functions. Another use case is the sql string parsing I had to add to symbols
  // to handle the binning case.
  auto const& mark_vector = render_context_.getVegaElements().getMarkVector();
  return std::count_if(
      mark_vector.begin(), mark_vector.end(), [](const BaseMarkUqPtr& mark) {
        auto data_table = mark->getDataPtr();
        if (data_table) {
          auto query_data =
              std::dynamic_pointer_cast<const BaseQueryDataTableSQLJSON>(data_table);
          return is_agg_renderable_mark(query_data.get());
        } else {
          return true;
        }
        return false;
      });
}

size_t AggregationContext::getNumSoloAggRenderableMarks() const {
  auto const& mark_vector = render_context_.getVegaElements().getMarkVector();
  return std::count_if(
      mark_vector.begin(), mark_vector.end(), [](const BaseMarkUqPtr& mark) {
        const auto data_refs = mark->getDataRefs();
        for (const auto& data_ref : data_refs) {
          auto* query_data = dynamic_cast<BaseQueryDataTableSQLJSON*>(data_ref.get());
          if (!is_agg_renderable_mark(query_data)) {
            return false;
          } else if (!query_data) {
            auto* query_source_data = dynamic_cast<QuerySourceDataTable*>(data_ref.get());
            if (query_source_data) {
              auto source = query_source_data->getSourceDataRef();
              query_data = dynamic_cast<BaseQueryDataTableSQLJSON*>(source.get());
              if (!is_agg_renderable_mark(query_data)) {
                return false;
              }
            }
          }
        }
        return true;
      });
}

bool AggregationContext::hasPreAggDataForTable(const std::string table_name) const {
  return pre_agg_data_.find(table_name) != pre_agg_data_.end();
}

const AggDataMap& AggregationContext::getAggDataMapRef(
    const DistribDataAggMode agg_mode) const {
  auto const* used_agg_data = getAggMapFromMode(agg_mode);
  return *used_agg_data;
}

AggDataMap AggregationContext::getAggDataMapAndClearOpp() {
  auto [curr_agg_data, opp_agg_data] = getAggMapAndOppositeFromMode(
      render_context_.isAggregatorRender() ? DistribDataAggMode::kPostAggregation
                                           : DistribDataAggMode::kPreAggregation);
  opp_agg_data->clear();
  return *curr_agg_data;
}

bool AggregationContext::hasAggData(const std::string& evaluator_name,
                                    const std::string& table_name,
                                    const std::string& attr_name,
                                    const std::string& op_type,
                                    const DistribDataAggMode agg_mode) const {
  auto const* used_agg_data = getAggMapFromMode(agg_mode);

  try {
    auto& eval_map = used_agg_data->at(evaluator_name);
    auto& attr_map = eval_map.at(table_name);
    auto& op_map = attr_map.at(attr_name);
    op_map.at(op_type);
  } catch (std::out_of_range& err) {
    return false;
  }

  return true;
}

namespace {
std::string to_string(const AggregationContext::DistribDataAggMode mode) {
  switch (mode) {
    case AggregationContext::DistribDataAggMode::kPreAggregation:
      return "pre";
    case AggregationContext::DistribDataAggMode::kPostAggregation:
      return "post";
  }
  CHECK(false);
  return "";
}
}  // namespace

const AggDataList& AggregationContext::getAggData(
    const std::string& evaluator_name,
    const std::string& table_name,
    const std::string& attr_name,
    const std::string& op_type,
    const DistribDataAggMode agg_mode) const {
  auto const* used_agg_data = getAggMapFromMode(agg_mode);

  // Get table map from AggMap
  RUNTIME_EX_ASSERT(used_agg_data->count(evaluator_name),
                    "Cannot get " + to_string(agg_mode) +
                        " aggregate data for evaluator \"" + evaluator_name + "\".");
  auto& table_map = used_agg_data->at(evaluator_name);

  // Get attr map from table map
  RUNTIME_EX_ASSERT(table_map.count(table_name),
                    "Cannot get " + to_string(agg_mode) + " aggregate data for table \"" +
                        table_name + "\" for evaluator \"" + evaluator_name + "\".");
  auto& attr_map = table_map.at(table_name);

  // Get op map from attr map
  RUNTIME_EX_ASSERT(attr_map.count(attr_name),
                    "Cannot get " + to_string(agg_mode) + " aggregate data for attr \"" +
                        attr_name + "\" in table \"" + table_name +
                        "\" for evaluator \"" + evaluator_name + "\".");
  auto& op_map = attr_map.at(attr_name);

  // return AggDataList for op type from op map
  RUNTIME_EX_ASSERT(op_map.count(op_type),
                    "Cannot get " + to_string(agg_mode) +
                        " aggregate data for operator " + op_type + " for attr \"" +
                        attr_name + "\" in table \"" + table_name +
                        "\" for evaluator \"" + evaluator_name + "\".")
  return op_map.at(op_type);
}

void AggregationContext::setAggDataMap(const AggDataMap& agg_map,
                                       const DistribDataAggMode agg_mode) {
  auto [curr_agg_data, opp_agg_data] = getAggMapAndOppositeFromMode(agg_mode);
  opp_agg_data->clear();  // clear out the other map
  *curr_agg_data = agg_map;
  curr_write_mode_ = agg_mode;

  if (agg_mode == DistribDataAggMode::kPostAggregation) {
    // force an update of any marks/scales that reference the data tables in the agg map.
    for (auto& eval_item : agg_map) {
      // auto data_table = vega_elements_->getDataTableMap().get(eval_item.first);
      auto data_table = render_context_.getDataTableSQLJSON(eval_item.first).get();
      if (data_table) {
        auto source_data_table = dynamic_cast<QuerySourceDataTable*>(data_table);
        CHECK(source_data_table);
        source_data_table->markAggXformsDirtyAfterRenderStep();
        render_context_.notifyRefEvent(RefEventType::kUpdate, data_table);
      }
    }
    render_context_.postJSONUpdate();  // clear out any post-update flags that might have
                                       // been set in the above UPDATE event fire.
  }
}

void AggregationContext::setAggData(const std::string& evaluator_name,
                                    const std::string& table_name,
                                    const std::string& attr_name,
                                    const std::string& op_type,
                                    const AggDataList& value,
                                    const DistribDataAggMode agg_mode) {
  AggDataMap* used_agg_data = nullptr;
  switch (agg_mode) {
    case DistribDataAggMode::kPreAggregation:
      used_agg_data = &pre_agg_data_;
      break;
    case DistribDataAggMode::kPostAggregation:
      used_agg_data = &post_agg_data_;
      break;
  }
  CHECK(used_agg_data);
  (*used_agg_data)[evaluator_name][table_name][attr_name][op_type] = value;
  curr_write_mode_ = agg_mode;
}

void AggregationContext::clearAggDataForEvaluator(const std::string& evaluator_name) {
  auto* agg_map = render_context_.isAggregatorRender() ? &post_agg_data_ : &pre_agg_data_;
  agg_map->erase(evaluator_name);
}

const AggDataMap* const AggregationContext::getAggMapFromMode(
    const DistribDataAggMode agg_mode) const {
  switch (agg_mode) {
    case DistribDataAggMode::kPreAggregation:
      return &pre_agg_data_;
    case DistribDataAggMode::kPostAggregation:
      return &post_agg_data_;
  }
  CHECK(false);
  return &pre_agg_data_;
}

std::pair<AggDataMap*, AggDataMap*> AggregationContext::getAggMapAndOppositeFromMode(
    const DistribDataAggMode agg_mode) {
  switch (agg_mode) {
    case DistribDataAggMode::kPreAggregation:
      return std::make_pair(&pre_agg_data_, &post_agg_data_);
    case DistribDataAggMode::kPostAggregation:
      return std::make_pair(&post_agg_data_, &pre_agg_data_);
  }
  CHECK(false);
  return std::make_pair(&pre_agg_data_, &post_agg_data_);
}

}  // namespace QueryRenderer
