#include "QueryRenderer/Data/BaseQueryDataTable.h"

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

ResultCacheId BaseQueryDataTableSQL::getResultCacheId() const {
  CHECK(all_table_info_);
  return query_cache_ ? query_cache_->cache_id : QueryResultCache::kEmptyCacheId;
}

const RowIdHitTestOffsetData* BaseQueryDataTableSQL::getRowIdOffsetData() const {
  return query_cache_ ? query_cache_->row_id_offset_data.get() : nullptr;
}

BaseQueryDataTableSQLJSON::BaseQueryDataTableSQLJSON(
    QueryRendererContext& ctx,
    const std::string& name,
    const JSONLocation& json_loc,
    const RenderQuerySpecialtyType render_query_type)
    : BaseQueryDataTableJSON(ctx, name, json_loc)
    , BaseQueryDataTableSQL()
    , render_query_type_(render_query_type)
    , query_was_in_situ_(false)
    , layout_changed_flags_(QDTLayoutChangedFlags::kNone) {}

BaseQueryDataTableSQLJSON::~BaseQueryDataTableSQLJSON() {
  clearQueryCache();
}

gfx::BufferLayoutShPtr BaseQueryDataTableSQLJSON::getVboGLBufferLayout() const {
  auto layout = getVboQueryDataLayout();
  return layout ? layout->getBufferLayout() : nullptr;
}

gfx::BufferLayoutShPtr BaseQueryDataTableSQLJSON::getSsboGLBufferLayout() const {
  auto layout = getSsboQueryDataLayout();
  return layout ? layout->getBufferLayout() : nullptr;
}

void BaseQueryDataTableSQLJSON::updateFromJSONObjInternal(const JSONLocation& json_loc,
                                                          const bool force) {
  const auto sql_loc = json_loc.getMember(JSONSchema_v1::Data::kSqlProp);
  RUNTIME_EX_ASSERT(sql_loc.isValid() && sql_loc.isString(),
                    RapidJSONUtils::createJsonParseError(
                        (sql_loc.isValid() ? sql_loc : json_loc),
                        "SQL data object \"" + name_ + "\" must contain an \"" +
                            std::string(JSONSchema_v1::Data::kSqlProp) +
                            "\" property and it must be a string"));

  sql_query_str_ = sql_loc.getString();

  // TODO(croot) -- should we validate the sql?

  // remove newlines, linefeeds, and tabs not inside quotes (BE-3857)
  bool sql_string_has_consistent_quoting =
      remove_unquoted_newlines_linefeeds_and_tabs_from_sql_string(sql_query_str_);
  if (!sql_string_has_consistent_quoting) {
    LOG(WARNING) << "Render Query SQL string has inconsistent quoting!";
  }

  bool is_hit_testing_enabled = false;
  query_opts_.clearAllFlags();
  if (ctx_.doHitTest()) {  // enabled in RenderSession
    const auto hittest_loc = json_loc.getMember(
        JSONSchema_v1::Data::kEnableHitTestingProp, JSONValueType::kBool, false);
    // Check if "enableHitTesting" field is in the vega data block
    if (hittest_loc.isValid()) {
      is_hit_testing_enabled = hittest_loc.getBool();
      if (is_hit_testing_enabled) {
        // Inject rowid into RA if necessary
        query_opts_.setFlags(RenderQueryOptions::FlagBits::kInjectRowIdForHitTesting);
      }
    } else {
      // No "enableHitTesting" set in data block. Use legacy hit test logic
      // This will automatically add rowid to non-insitu queries
      query_opts_.setFlags(RenderQueryOptions::FlagBits::kLegacyHitTestLogic);
      is_hit_testing_enabled = true;  // attempt it
    }
  }
  if (is_hit_testing_enabled) {
    // All hit-testing requires physical tables to be present
    query_opts_.setFlags(RenderQueryOptions::FlagBits::kRequiresPhysicalTables);
  }

  // TODO(croot) - for backwards compatibility, the dbTableName doesn't have to be present
  // but should it be required? Or can we somehow extract it from the sql?
  all_table_info_ = std::make_shared<SQLSelectedTableContainer>();
  const auto db_table_loc = json_loc.getMember(JSONSchema_v1::Data::kDbNameProp);
  if (db_table_loc.isValid()) {
    RUNTIME_EX_ASSERT(db_table_loc.isString(),
                      RapidJSONUtils::createJsonParseError(
                          db_table_loc,
                          "\"" + std::string(JSONSchema_v1::Data::kDbNameProp) +
                              "\" property must be a string"));

    // TODO(croot): should we throw a deprecation warning? Also, remove support for this
    // very old poly structure
    all_table_info_->phys_tables.emplace_back(
        QueryResultCache::kEmptyCacheId, db_table_loc.getString(), 0);
  }
  // TODO(croot): call the query parse cb to get at all the tables used in the query here?

  json_path_ = json_loc.getPathRef();
}

void BaseQueryDataTableSQLJSON::postSceneGraphUpdate() {
  BaseQueryDataTableJSON::postSceneGraphUpdate();
  layout_changed_flags_ = QDTLayoutChangedFlags::kNone;
}

bool BaseQueryDataTableSQLJSON::hasExecutableSql() const {
  return (sql_query_str_.length() && sql_query_str_ != "select x, y from tweets;");
}

void BaseQueryDataTableSQLJSON::clearQueryCache() {
  if (query_cache_) {
    ctx_.getGlobalContext().getRenderQueryCacheMap().removeQueryResultsFromCache(
        query_cache_);
  }
  query_cache_ = nullptr;
}

void BaseQueryDataTableSQLJSON::clear() {
  CHECK(all_table_info_);
  all_table_info_->clear();
  clearQueryCache();
  result_rows_ = nullptr;
  query_was_in_situ_ = false;
}

void BaseQueryDataTableSQLJSON::addNonInSituResultsToHitTestCache(
    const std::shared_ptr<ResultSet>& results,
    const std::string& sql_query,
    TargetEntries&& target_entries,
    const std::shared_ptr<SQLSelectedTableContainer>& all_table_info,
    const bool could_run_insitu) {
  auto& query_cache_map = ctx_.getGlobalContext().getRenderQueryCacheMap();

  // caches non-insitu results for later hit-testing
  if (!query_cache_map.hasQueryCache(sql_query)) {
    if (query_cache_) {
      query_cache_map.removeQueryResultsFromCache(query_cache_);
    }
    query_cache_ = query_cache_map.addQueryResultToCache(
        sql_query, results, std::move(target_entries), all_table_info, could_run_insitu);
  } else {
    query_cache_ = query_cache_map.updateQueryResultsInCache(
        sql_query, results, std::move(target_entries), all_table_info);
  }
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
                                             const bool force_non_in_situ_render) {
  // now execute the query
  // TODO(croot): should this be a lazy load? The only time executing here could
  // be wasteful to do here is if this data is not referenced at all when
  // performing a render In that case, it's probably better to throw a warning
  // or something instead to notify the user that there is unused data.

  // NOTE: "select x, y from tweets;" was a placeholder sql in the vega
  // Need to check for that for backwards compatibility.
  if (hasExecutableSql()) {
    auto render_query_runner = ctx_.getRenderQueryRunner();
    if (render_query_runner) {
      const std::string& sql_query_to_use{sql_query_override ? *sql_query_override
                                                             : sql_query_str_};
      auto render_timer = ctx_.getRenderTimer();
      JSONLocation loc = (json_loc ? *json_loc : ctx_.getJSONObj(json_path_));
      CHECK(loc.isValid());
      auto render_execute_info =
          render_query_runner->executeQuery(*render_timer,
                                            sql_query_to_use,
                                            &loc,
                                            query_opts_,
                                            render_query_type_,
                                            force_non_in_situ_render);

      // capture whether the render was in-situ
      query_was_in_situ_ = render_execute_info.in_situ_data;
      query_could_run_in_situ_ = render_execute_info.could_run_insitu;

      auto orig_vbo_layout = vbo_query_data_layout_;
      auto orig_ssbo_layout = ssbo_query_data_layout_;

      vbo_query_data_layout_ = render_execute_info.vbo_data_layout;
      ssbo_query_data_layout_ = render_execute_info.ssbo_data_layout;

      compareLayoutsAndUpdateChangedFlags(QDTLayoutChangedFlags::kVboContents,
                                          orig_vbo_layout.get(),
                                          vbo_query_data_layout_.get());

      compareLayoutsAndUpdateChangedFlags(QDTLayoutChangedFlags::kSsboContents,
                                          orig_ssbo_layout.get(),
                                          ssbo_query_data_layout_.get());

      CHECK(render_execute_info.result_rows);
      auto& table_info = render_execute_info.referenced_tables;
      if (query_opts_.requiresPhysicalTables()) {
        RUNTIME_EX_ASSERT(!table_info.phys_tables.empty(),
                          "Physical table references are required by the renderer. "
                          "Hit-testing must be disabled.");
      }
      CHECK(all_table_info_);
      LOG_IF(WARNING,
             !all_table_info_->phys_tables.empty() &&
                 all_table_info_->phys_tables[0].table_name !=
                     table_info.phys_tables[0].table_name)
          << "The primary table to render \"" << table_info.phys_tables[0].table_name
          << "\" does not match the dbTableName json attribute: "
          << all_table_info_->phys_tables[0].table_name
          << ". Using the table referenced in the query.";
      all_table_info_ =
          std::make_shared<SQLSelectedTableContainer>(std::move(table_info));

      result_rows_ = render_execute_info.result_rows;

      if (query_opts_.isHitTestingEnabled()) {
        // always adding query execution info to hit-test cache as the target_entries may
        // be used when resolving a positive hit-test
        addNonInSituResultsToHitTestCache(
            result_rows_,
            sql_query_to_use,
            std::move(render_execute_info.target_entries),
            all_table_info_,
            render_execute_info.in_situ_data || render_execute_info.could_run_insitu);
      } else {
        clearQueryCache();
      }

      return true;
    }
  } else {
    vbo_query_data_layout_.reset();
    ssbo_query_data_layout_.reset();
  }

  return false;
}

}  // namespace QueryRenderer
