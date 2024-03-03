#include "QueryRenderer/Data/BaseQueryDataTable.h"

#include "GfxDriver/RenderLogger.h"
#include "QueryRenderer/Cache/ResultCache.h"
#include "QueryRenderer/Data/Types.h"
#include "QueryRenderer/Data/Utils.h"
#include "QueryRenderer/GlobalRenderContext.h"
#include "QueryRenderer/QueryDataLayout.h"
#include "QueryRenderer/QueryRendererContext.h"
#include "QueryRenderer/Utils/RapidJSONUtils.h"
#include "Shared/StringTransform.h"

namespace QueryRenderer {

BaseQueryDataTableJSON::BaseQueryDataTableJSON(QueryRendererContext& ctx,
                                               const std::string& name,
                                               const JSONLocation& json_loc)
    : JSONRefObject(ctx, RefType::kData, name, json_loc.getPathRef()) {}

bool BaseQueryDataTableJSON::updateFromJSONObj(const JSONLocation& json_loc,
                                               const bool force_update) {
  RENDER_LOG_SCOPE();
  bool cache_up_to_date = true;
  if (!force_update && ctx_.isJSONCacheUpToDate(json_path_, json_loc) &&
      (cache_up_to_date = isInternalCacheUpToDate())) {
    json_path_ = json_loc.getPathRef();
    return false;
  }
  updateFromJSONObjInternal(json_loc, force_update || !cache_up_to_date);
  json_path_ = json_loc.getPathRef();

  return true;
}

BaseQueryDataTableSQLJSON::BaseQueryDataTableSQLJSON(
    QueryRendererContext& ctx,
    const std::string& name,
    const JSONLocation& json_loc,
    const RenderQuerySpecialtyType render_query_type)
    : BaseQueryDataTableJSON(ctx, name, json_loc)
    , render_query_type_(render_query_type)
    , layout_changed_flags_(QDTLayoutChangedFlags::kNone) {}

BaseQueryDataTableSQLJSON::~BaseQueryDataTableSQLJSON() {
  clearQueryCache();
}

gfx::BufferLayoutShPtr BaseQueryDataTableSQLJSON::getVboBufferLayout() const {
  auto layout = getVboQueryDataLayout();
  return layout ? layout->getBufferLayout() : nullptr;
}

gfx::BufferLayoutShPtr BaseQueryDataTableSQLJSON::getSsboBufferLayout() const {
  auto layout = getSsboQueryDataLayout();
  return layout ? layout->getBufferLayout() : nullptr;
}

void BaseQueryDataTableSQLJSON::updateFromJSONObjInternal(const JSONLocation& json_loc,
                                                          const bool force) {
  query_sql_.updateFromJSONObj(json_loc, ctx_.doHitTest(), name_);
}

void BaseQueryDataTableSQLJSON::postSceneGraphUpdate() {
  BaseQueryDataTableJSON::postSceneGraphUpdate();
  layout_changed_flags_ = QDTLayoutChangedFlags::kNone;
}

void BaseQueryDataTableSQLJSON::clearQueryCache() {
  query_sql_.clearCache(ctx_.getGlobalContext().getRenderQueryCacheMap());
}

void BaseQueryDataTableSQLJSON::clear() {
  query_sql_.getAllTableInfoPtr()->clear();
  clearQueryCache();
  render_query_result_.clear();
}

void BaseQueryDataTableSQLJSON::addNonInSituResultsToHitTestCache(
    const std::string& sql_query,
    RenderQueryOutput render_query_output) {
  query_sql_.addQueryToCache(
      sql_query, render_query_output, ctx_.getGlobalContext().getRenderQueryCacheMap());
}

void BaseQueryDataTableSQLJSON::compareLayoutsAndUpdateChangedFlags(
    QDTLayoutChangedFlags layout_change_type,
    const QueryDataLayout* orig_layout,
    const QueryDataLayout* curr_layout) {
  if (orig_layout != curr_layout &&
      (!orig_layout || !curr_layout || *orig_layout != *curr_layout)) {
    layout_changed_flags_ |= layout_change_type;
  } else {
    layout_changed_flags_ &= ~layout_change_type;
  }
}

bool BaseQueryDataTableSQLJSON::executeQuery(const JSONLocation* json_loc,
                                             const OptionalStr& sql_query_override,
                                             const heavyai::InSituFlags insitu_flags) {
  // now execute the query
  // TODO(croot): should this be a lazy load? The only time executing here could
  // be wasteful to do here is if this data is not referenced at all when
  // performing a render In that case, it's probably better to throw a warning
  // or something instead to notify the user that there is unused data.

  // NOTE: "select x, y from tweets;" was a placeholder sql in the vega
  // Need to check for that for backwards compatibility.
  if (query_sql_.hasExecutableSql()) {
    auto render_query_runner = ctx_.getRenderQueryRunner();
    if (render_query_runner) {
      const std::string& sql_query_to_use{
          sql_query_override ? *sql_query_override : query_sql_.getSqlQueryStr()};
      auto render_timer = ctx_.getRenderTimer();
      JSONLocation loc = (json_loc ? *json_loc : ctx_.getJSONObj(json_path_));
      CHECK(loc.isValid());
      auto render_execute_info =
          render_query_runner->executeQuery(*render_timer,
                                            sql_query_to_use,
                                            &loc,
                                            query_sql_.getRenderQueryOptions(),
                                            render_query_type_,
                                            insitu_flags);

      auto orig_buffer_layouts = buffer_layouts_;
      buffer_layouts_ = render_execute_info.render_buffer_layouts;

      compareLayoutsAndUpdateChangedFlags(QDTLayoutChangedFlags::kVboContents,
                                          orig_buffer_layouts.vbo_layout.get(),
                                          buffer_layouts_.vbo_layout.get());

      compareLayoutsAndUpdateChangedFlags(QDTLayoutChangedFlags::kSsboContents,
                                          orig_buffer_layouts.ssbo_layout.get(),
                                          buffer_layouts_.ssbo_layout.get());

      CHECK(render_execute_info.getResultSetPtr());
      query_sql_.updateAllTableInfo(render_execute_info.getSqlSelectedTables());
      render_query_result_ = render_execute_info.render_query_output.render_query_result;

      if (query_sql_.getRenderQueryOptions().isHitTestingEnabled()) {
        // always adding query execution info to hit-test cache as the
        // output_target_entries may be used when resolving a positive hit-test
        addNonInSituResultsToHitTestCache(
            sql_query_to_use, std::move(render_execute_info.render_query_output));
      } else {
        clearQueryCache();
      }

      return true;
    }
  } else {
    buffer_layouts_.reset();
  }

  return false;
}

}  // namespace QueryRenderer
