#include "BaseQueryDataTable.h"
#include "QueryRenderer/Data/Types.h"
#include "Utils.h"

#include "QueryRenderer/Cache/ResultCache.h"
#include "QueryRenderer/GlobalRenderContext.h"
#include "QueryRenderer/QueryDataLayout.h"
#include "QueryRenderer/QueryRendererContext.h"
#include "QueryRenderer/Utils/RapidJSONUtils.h"

#include <Shared/StringTransform.h>

namespace QueryRenderer {

BaseQueryDataTableJSON::BaseQueryDataTableJSON(QueryRendererContext& ctx,
                                               const std::string& name,
                                               const JSONLocation& json_loc)
    : JSONRefObject(ctx, RefType::DATA, name, json_loc.getPathRef()) {}

bool BaseQueryDataTableJSON::updateFromJSONObj(const JSONLocation& json_loc,
                                               const bool force) {
  bool cacheUpToDate = true;
  if (!force && _ctx.isJSONCacheUpToDate(_jsonPath, json_loc) &&
      (cacheUpToDate = _isInternalCacheUpToDate())) {
    _jsonPath = json_loc.getPathRef();
    return false;
  }
  _updateFromJSONObj(json_loc, force || !cacheUpToDate);
  _jsonPath = json_loc.getPathRef();

  return true;
}

int32_t BaseQueryDataTableSQL::getPrimaryTableId() const {
  CHECK(_allTableInfo);
  return (_queryCachePtr ? _queryCachePtr->table_id
                         : (_allTableInfo->phys_tables.size()
                                ? _allTableInfo->phys_tables[0].table_id
                                : QueryResultCache::empty_table_id));
}

const RowIdHitTestOffsetData* BaseQueryDataTableSQL::getRowIdOffsetData() const {
  return _queryCachePtr ? _queryCachePtr->row_id_offset_data.get() : nullptr;
}

BaseQueryDataTableSQLJSON::BaseQueryDataTableSQLJSON(
    QueryRendererContext& ctx,
    const std::string& name,
    const JSONLocation& json_loc,
    const RenderQuerySpecialtyType renderQueryType)
    : BaseQueryDataTableJSON(ctx, name, json_loc)
    , BaseQueryDataTableSQL()
    , _renderQueryType(renderQueryType)
    , _query_was_in_situ(false)
    , _layoutChangedFlags(QDTLayoutChangedFlags::kNone) {}

BaseQueryDataTableSQLJSON::~BaseQueryDataTableSQLJSON() {
  _clearQueryCache();
}

::GfxDriver::BufferLayoutShPtr BaseQueryDataTableSQLJSON::getVboGLBufferLayout() const {
  auto qlayout = getVboQueryDataLayout();
  if (qlayout) {
    return qlayout->getBufferLayout();
  }
  return nullptr;
}

::GfxDriver::BufferLayoutShPtr BaseQueryDataTableSQLJSON::getSsboGLBufferLayout() const {
  auto qlayout = getSsboQueryDataLayout();
  if (qlayout) {
    return qlayout->getBufferLayout();
  }
  return nullptr;
}

void BaseQueryDataTableSQLJSON::_updateFromJSONObj(const JSONLocation& json_loc,
                                                   const bool force) {
  const auto sql_loc = json_loc.getMember(JSONSchema_v1::Data::kSqlProp);
  RUNTIME_EX_ASSERT(sql_loc.isValid() && sql_loc.isString(),
                    RapidJSONUtils::createJsonParseError(
                        (sql_loc.isValid() ? sql_loc : json_loc),
                        "SQL data object \"" + _name + "\" must contain an \"" +
                            std::string(JSONSchema_v1::Data::kSqlProp) +
                            "\" property and it must be a string"));

  _sqlQueryStr = sql_loc.getString();

  // TODO(croot) -- should we validate the sql?

  // remove newlines, linefeeds, and tabs not inside quotes (BE-3857)
  bool sql_string_has_consistent_quoting =
      remove_unquoted_newlines_linefeeds_and_tabs_from_sql_string(_sqlQueryStr);
  if (!sql_string_has_consistent_quoting) {
    LOG(WARNING) << "Render Query SQL string has inconsistent quoting!";
  }

  const auto hittest_loc = json_loc.getMember(
      JSONSchema_v1::Data::kEnableHitTestingProp, JSONValueType::kBool, false);
  if (hittest_loc.isValid()) {
    _queryOpts.inject_rowid = hittest_loc.getBool();
  } else {
    _queryOpts.inject_rowid = false;
  }

  // TODO(croot) - for backwards compatibility, the dbTableName doesn't have to be present
  // but should it be required? Or can we somehow extract it from the sql?
  _allTableInfo = std::make_shared<SQLSelectedTableContainer>();
  const auto db_table_loc = json_loc.getMember(JSONSchema_v1::Data::kDbNameProp);
  if (db_table_loc.isValid()) {
    RUNTIME_EX_ASSERT(db_table_loc.isString(),
                      RapidJSONUtils::createJsonParseError(
                          db_table_loc,
                          "\"" + std::string(JSONSchema_v1::Data::kDbNameProp) +
                              "\" property must be a string"));

    // TODO(croot): should we throw a deprecation warning? Also, remove support for this
    // very old poly structure
    _allTableInfo->phys_tables.emplace_back(
        QueryResultCache::empty_table_id, db_table_loc.getString(), 0);
  }
  // TODO(croot): call the query parse cb to get at all the tables used in the query here?

  _jsonPath = json_loc.getPathRef();
}

void BaseQueryDataTableSQLJSON::_postSceneGraphUpdate() {
  BaseQueryDataTableJSON::_postSceneGraphUpdate();
  _layoutChangedFlags = QDTLayoutChangedFlags::kNone;
}

bool BaseQueryDataTableSQLJSON::_hasExecutableSql() const {
  return (_sqlQueryStr.length() && _sqlQueryStr != "select x, y from tweets;");
}

void BaseQueryDataTableSQLJSON::_clearQueryCache() {
  if (_queryCachePtr) {
    _ctx.getGlobalContext().getRenderQueryCacheMap().removeQueryResultsFromCache(
        _queryCachePtr);
  }
  _queryCachePtr = nullptr;
}

void BaseQueryDataTableSQLJSON::_clear(const bool clear_row_set_mem_owner) {
  CHECK(_allTableInfo);
  _allTableInfo->clear();
  _clearQueryCache();
  _resultRows = nullptr;
  if (clear_row_set_mem_owner) {
    _rowSetMemOwner = nullptr;
  }
  _query_was_in_situ = false;
}

void BaseQueryDataTableSQLJSON::_addNonInSituResultsToHitTestCache(
    const std::shared_ptr<ResultSet>& results,
    const std::string& sql_query,
    TargetEntries&& target_entries,
    const std::shared_ptr<SQLSelectedTableContainer>& all_table_info,
    const bool could_run_insitu) {
  auto& queryCacheMap = _ctx.getGlobalContext().getRenderQueryCacheMap();

  // caches non-insitu results for later hit-testing
  if (!queryCacheMap.hasQueryCache(sql_query)) {
    if (_queryCachePtr) {
      queryCacheMap.removeQueryResultsFromCache(_queryCachePtr);
    }
    _queryCachePtr = queryCacheMap.addQueryResultToCache(
        sql_query, results, std::move(target_entries), all_table_info, could_run_insitu);
  } else {
    _queryCachePtr = queryCacheMap.updateQueryResultsInCache(
        sql_query, results, std::move(target_entries));
  }
}

void BaseQueryDataTableSQLJSON::_compareLayoutsAndUpdateChangedFlags(
    QDTLayoutChangedFlags layout_change_type,
    const QueryDataLayout* orig_layout,
    const QueryDataLayout* curr_layout) {
  if (orig_layout != curr_layout &&
      (!orig_layout || !curr_layout || *orig_layout != *curr_layout)) {
    _layoutChangedFlags |= layout_change_type;
  } else {
    _layoutChangedFlags &= ~layout_change_type;
  }
}

bool BaseQueryDataTableSQLJSON::_executeQuery(const JSONLocation* json_loc,
                                              const OptionalStr& sqlQueryOverride,
                                              const bool force_noninsitu_render) {
  // now execute the query
  // TODO(croot): should this be a lazy load? The only time executing here could
  // be wasteful to do here is if this data is not referenced at all when
  // performing a render In that case, it's probably better to throw a warning
  // or something instead to notify the user that there is unused data.

  // NOTE: "select x, y from tweets;" was a placeholder sql in the vega
  // Need to check for that for backwards compatibility.
  if (_hasExecutableSql()) {
    auto executor = _ctx.getQueryExecutor();
    if (executor) {
      const std::string& sqlQueryToUse(sqlQueryOverride ? *sqlQueryOverride
                                                        : _sqlQueryStr);
      auto renderTimerPtr = _ctx.getRenderTimer();
      JSONLocation loc = (json_loc ? *json_loc : _ctx.getJSONObj(_jsonPath));
      CHECK(loc.isValid());
      auto render_execute_info = executor->executeQuery(*renderTimerPtr,
                                                        sqlQueryToUse,
                                                        &loc,
                                                        _queryOpts,
                                                        _renderQueryType,
                                                        force_noninsitu_render);

      // capture whether the render was in-situ
      _query_was_in_situ = render_execute_info.in_situ_data;
      _query_could_run_in_situ = render_execute_info.could_run_insitu;

      auto origVboLayout = _vboQueryDataLayoutPtr;
      auto origSsboLayout = _ssboQueryDataLayoutPtr;

      _vboQueryDataLayoutPtr = render_execute_info.vbo_data_layout;
      _ssboQueryDataLayoutPtr = render_execute_info.ssbo_data_layout;

      _compareLayoutsAndUpdateChangedFlags(QDTLayoutChangedFlags::kVboContents,
                                           origVboLayout.get(),
                                           _vboQueryDataLayoutPtr.get());

      _compareLayoutsAndUpdateChangedFlags(QDTLayoutChangedFlags::kSsboContents,
                                           origSsboLayout.get(),
                                           _ssboQueryDataLayoutPtr.get());

      _rowSetMemOwner = render_execute_info.row_set_mem_owner;
      if (render_execute_info.result_rows) {
        auto& table_info = render_execute_info.referenced_tables;
        CHECK(table_info.phys_tables.size() > 0);
        CHECK(_allTableInfo);
        LOG_IF(WARNING,
               !_allTableInfo->phys_tables.empty() &&
                   _allTableInfo->phys_tables[0].table_name !=
                       table_info.phys_tables[0].table_name)
            << "The primary table to render \"" << table_info.phys_tables[0].table_name
            << "\" does not match the dbTableName json attribute: "
            << _allTableInfo->phys_tables[0].table_name
            << ". Using the table referenced in the query.";
        _allTableInfo =
            std::make_shared<SQLSelectedTableContainer>(std::move(table_info));

        _resultRows = render_execute_info.result_rows;

        // always adding query execution info to hit-test cache as the target_entries may
        // be used when resolving a positive hit-test
        _addNonInSituResultsToHitTestCache(
            _resultRows,
            sqlQueryToUse,
            std::move(render_execute_info.target_entries),
            _allTableInfo,
            render_execute_info.in_situ_data || render_execute_info.could_run_insitu);

        return true;
      } else {
        _clear(false);  // don't clear row_set_mem_owner here. We could use it for string
                        // id lookups later on even if there is not result_rows
      }
    }
  } else {
    _clear(true);  // clear the row_set_mem_owner here.
    _vboQueryDataLayoutPtr.reset();
    _ssboQueryDataLayoutPtr.reset();
  }

  return false;
}

}  // namespace QueryRenderer
