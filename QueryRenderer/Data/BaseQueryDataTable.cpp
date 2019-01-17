#include "BaseQueryDataTable.h"
#include "../QueryRendererContext.h"
#include "Utils.h"

namespace QueryRenderer {

BaseQueryDataTableJSON::BaseQueryDataTableJSON(const QueryRendererContextShPtr& ctx,
                                               const std::string& name,
                                               const JSONLocation& json_loc)
    : JSONRefObject(ctx, RefType::DATA, name, json_loc.getPathRef()) {}

bool BaseQueryDataTableJSON::updateFromJSONObj(const JSONLocation& json_loc) {
  bool cacheUpToDate = true;
  if (_ctx->isJSONCacheUpToDate(_jsonPath, json_loc) &&
      (cacheUpToDate = _isInternalCacheUpToDate())) {
    _jsonPath = json_loc.getPathRef();
    return false;
  }
  _updateFromJSONObj(json_loc, !cacheUpToDate);
  _jsonPath = json_loc.getPathRef();

  return true;
}

int32_t BaseQueryDataTableSQL::getPrimaryTableId() const {
  CHECK(_allTableInfo);
  return (_queryCachePtr
              ? _queryCachePtr->tableId
              : (_allTableInfo->size() ? (*_allTableInfo)[0].tableId
                                       : NonProjectionRenderQueryCacheMap::emptyTableId));
}

BaseQueryDataTableSQLJSON::BaseQueryDataTableSQLJSON(
    const QueryRendererContextShPtr& ctx,
    const std::string& name,
    const JSONLocation& json_loc,
    const RenderQuerySpecialtyType renderQueryType)
    : BaseQueryDataTableJSON(ctx, name, json_loc)
    , BaseQueryDataTableSQL()
    , _renderQueryType(renderQueryType)
    , _query_was_in_situ(false) {}

BaseQueryDataTableSQLJSON::~BaseQueryDataTableSQLJSON() {
  _clearQueryCache();
}

::GfxDriver::GL::GLBufferLayoutShPtr BaseQueryDataTableSQLJSON::getVboGLBufferLayout()
    const {
  auto qlayout = getVboQueryDataLayout();
  if (qlayout) {
    return qlayout->getBufferLayout();
  }
  return nullptr;
}

::GfxDriver::GL::GLBufferLayoutShPtr BaseQueryDataTableSQLJSON::getSsboGLBufferLayout()
    const {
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

  // TODO(croot) - for backwards compatibility, the dbTableName doesn't have to be present
  // but should it be required? Or can we somehow extract it from the sql?
  _allTableInfo.reset(new std::vector<DBTableInfo>());
  const auto db_table_loc = json_loc.getMember(JSONSchema_v1::Data::kDbNameProp);
  if (db_table_loc.isValid()) {
    RUNTIME_EX_ASSERT(db_table_loc.isString(),
                      RapidJSONUtils::createJsonParseError(
                          db_table_loc,
                          "\"" + std::string(JSONSchema_v1::Data::kDbNameProp) +
                              "\" property must be a string"));

    _allTableInfo->push_back(
        {NonProjectionRenderQueryCacheMap::emptyTableId, db_table_loc.getString()});
  }
  // TODO(croot): call the query parse cb to get at all the tables used in the query here?

  _jsonPath = json_loc.getPathRef();
}

bool BaseQueryDataTableSQLJSON::_hasExecutableSql() const {
  return (_sqlQueryStr.length() && _sqlQueryStr != "select x, y from tweets;");
}

void BaseQueryDataTableSQLJSON::_clearQueryCache() {
  if (_queryCachePtr) {
    _ctx->getRootGpuCache().getRenderQueryCacheMap().removeQueryResultsFromCache(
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
    const std::vector<TargetMetaInfo>&& target_meta_info,
    const std::shared_ptr<std::vector<DBTableInfo>>& all_table_info,
    const bool could_run_insitu) {
  auto& queryCacheMap = _ctx->getRootGpuCache().getRenderQueryCacheMap();

  // caches non-insitu results for later hit-testing
  if (!queryCacheMap.hasQueryCache(sql_query)) {
    if (_queryCachePtr) {
      queryCacheMap.removeQueryResultsFromCache(_queryCachePtr);
    }
    _queryCachePtr = queryCacheMap.addQueryResultToCache(sql_query,
                                                         results,
                                                         std::move(target_meta_info),
                                                         all_table_info,
                                                         could_run_insitu);
  } else {
    _queryCachePtr = queryCacheMap.updateQueryResultsInCache(
        sql_query, results, std::move(target_meta_info));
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
    auto executor = _ctx->getExecutor();
    const std::string& sqlQueryToUse(sqlQueryOverride ? *sqlQueryOverride : _sqlQueryStr);
    auto executeCB = _ctx->getQueryExecutionFunc();

    if (executeCB) {
      auto renderTimerPtr = _ctx->getRenderTimer();
      JSONLocation loc = (json_loc ? *json_loc : _ctx->getJSONObj(_jsonPath));
      CHECK(loc.isValid());
      auto render_execute_info = executeCB(*renderTimerPtr,
                                           executor,
                                           sqlQueryToUse,
                                           &loc,
                                           _renderQueryType,
                                           force_noninsitu_render);

      // capture whether the render was in-situ
      _query_was_in_situ = render_execute_info.in_situ_data;
      _query_could_run_in_situ = render_execute_info.could_run_insitu;

      _vboQueryDataLayoutPtr = render_execute_info.getVboDataLayout();
      _ssboQueryDataLayoutPtr = render_execute_info.getSsboDataLayout();
      _rowSetMemOwner = render_execute_info.row_set_mem_owner;
      if (render_execute_info.result_rows) {
        auto& table_info = render_execute_info.getReferencedTables();
        CHECK(table_info.size() > 0);
        CHECK(_allTableInfo);
        LOG_IF(WARNING,
               !_allTableInfo->empty() &&
                   (*_allTableInfo)[0].tableName != table_info[0].tableName)
            << "The primary table to render \"" << table_info[0].tableName
            << "\" does not match the dbTableName json attribute: "
            << (*_allTableInfo)[0].tableName
            << ". Using the table referenced in the query.";

        _allTableInfo.reset(new std::vector<DBTableInfo>(std::move(table_info)));

        _resultRows = render_execute_info.result_rows;

        if (!render_execute_info.in_situ_data) {
          // should only have results returned from the query execute callback when
          // it's a non-projection query.
          _addNonInSituResultsToHitTestCache(
              _resultRows,
              sqlQueryToUse,
              std::move(render_execute_info.getTargetMetaInfo()),
              _allTableInfo,
              render_execute_info.could_run_insitu);
        } else {
          _clearQueryCache();
        }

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
