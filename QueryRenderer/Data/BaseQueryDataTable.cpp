#include "BaseQueryDataTable.h"
#include "../QueryRendererContext.h"

namespace QueryRenderer {

BaseQueryDataTableJSON::BaseQueryDataTableJSON(const QueryRendererContextShPtr& ctx,
                                               const std::string& name,
                                               const rapidjson::Value& obj,
                                               const rapidjson::Pointer& objPath)
    : JSONRefObject(RefType::DATA, name, objPath), _ctx(ctx) {}

bool BaseQueryDataTableJSON::updateFromJSONObj(const rapidjson::Value& obj, const rapidjson::Pointer& objPath) {
  bool cacheUpToDate = true;
  if (_ctx->isJSONCacheUpToDate(_jsonPath, obj) && (cacheUpToDate = _isInternalCacheUpToDate())) {
    _jsonPath = objPath;
    return false;
  }
  _updateFromJSONObj(obj, objPath, !cacheUpToDate);
  _jsonPath = objPath;

  return true;
}

std::string BaseQueryDataTableJSON::_printInfo() const {
  return "{" + to_string(_ctx->getUserWidgetIds()) + ", name: " + _name + ", json path: " +
         RapidJSONUtils::getPointerPath(_jsonPath) + "}";
}

BaseQueryDataTableSQL::BaseQueryDataTableSQL(const std::string& tableName, const std::string& sqlQueryStr)
    : _tableIds({NonProjectionRenderQueryCacheMap::emptyTableId}),
      _tableNames({tableName}),
      _sqlQueryStr(sqlQueryStr) {}

int32_t BaseQueryDataTableSQL::getPrimaryTableId() const {
  return (_queryCachePtr ? _queryCachePtr->tableId
                         : (_tableIds.size() ? _tableIds[0] : NonProjectionRenderQueryCacheMap::emptyTableId));
}

BaseQueryDataTableSQLJSON::BaseQueryDataTableSQLJSON(const QueryRendererContextShPtr& ctx,
                                                     const std::string& name,
                                                     const rapidjson::Value& obj,
                                                     const rapidjson::Pointer& objPath,
                                                     const RenderQuerySpecialtyType renderQueryType)
    : BaseQueryDataTableJSON(ctx, name, obj, objPath), BaseQueryDataTableSQL(), _renderQueryType(renderQueryType) {}

::Rendering::GL::Resources::GLBufferLayoutShPtr BaseQueryDataTableSQLJSON::getVboGLBufferLayout() const {
  auto qlayout = getVboQueryDataLayout();
  if (qlayout) {
    return qlayout->getBufferLayout();
  }
  return nullptr;
}

::Rendering::GL::Resources::GLBufferLayoutShPtr BaseQueryDataTableSQLJSON::getSsboGLBufferLayout() const {
  auto qlayout = getSsboQueryDataLayout();
  if (qlayout) {
    return qlayout->getBufferLayout();
  }
  return nullptr;
}

void BaseQueryDataTableSQLJSON::_updateFromJSONObj(const rapidjson::Value& obj,
                                                   const rapidjson::Pointer& objPath,
                                                   const bool force) {
  rapidjson::Value::ConstMemberIterator itr;

  RUNTIME_EX_ASSERT(
      (itr = obj.FindMember("sql")) != obj.MemberEnd() && itr->value.IsString(),
      RapidJSONUtils::getJsonParseErrorStr(
          obj, "SQL data object \"" + _name + "\" must contain an \"sql\" property and it must be a string"));

  _sqlQueryStr = itr->value.GetString();

  // TODO(croot) -- should we validate the sql?

  // TODO(croot) - for backwards compatibility, the dbTableName doesn't have to be present
  // but should it be required? Or can we somehow extract it from the sql?
  if ((itr = obj.FindMember("dbTableName")) != obj.MemberEnd()) {
    RUNTIME_EX_ASSERT(itr->value.IsString(),
                      RapidJSONUtils::getJsonParseErrorStr(
                          itr->value, "SQL data object \"" + _name + "\" \"dbTableName\" property must be a string"));

    _tableNames = {itr->value.GetString()};
  } else {
    _tableNames.clear();
  }

  _jsonPath = objPath;
}

bool BaseQueryDataTableSQLJSON::_hasExecutableSql() const {
  return (_sqlQueryStr.length() && _sqlQueryStr != "select x, y from tweets;");
}

void BaseQueryDataTableSQLJSON::_clear() {
  _tableIds = {NonProjectionRenderQueryCacheMap::emptyTableId};
  _queryCachePtr = nullptr;
  _resultRows = nullptr;
  _rowSetMemOwner = nullptr;
}

bool BaseQueryDataTableSQLJSON::_executeQuery(const rapidjson::Value* dataObj, const std::string& sqlQueryOverride) {
  // now execute the query
  // TODO(croot): should this be a lazy load? The only time executing here could
  // be wasteful to do here is if this data is not referenced at all when
  // performing a render In that case, it's probably better to throw a warning
  // or something instead to notify the user that there is unused data.

  // NOTE: "select x, y from tweets;" was a placeholder sql in the vega
  // Need to check for that for backwards compatibility.
  if (_hasExecutableSql()) {
    auto executor = _ctx->getExecutor();
    const std::string& sqlQueryToUse(sqlQueryOverride.empty() ? _sqlQueryStr : sqlQueryOverride);
    auto executeCB = _ctx->getQueryExecutionFunc();

    if (executeCB) {
      auto renderTimerPtr = _ctx->getRenderTimer();
      const rapidjson::Value* obj = dataObj;
      if (!obj) {
        obj = _ctx->getJSONObj(_jsonPath);
      }
      CHECK(obj);
      auto render_execute_info = executeCB(*renderTimerPtr, executor, sqlQueryToUse, obj, _renderQueryType);

      _vboQueryDataLayoutPtr = render_execute_info.vbo_data_layout;
      _ssboQueryDataLayoutPtr = render_execute_info.ssbo_data_layout;
      if (render_execute_info.result_rows) {
        auto& tables = render_execute_info.referenced_tables;
        CHECK(tables.size() > 0);

        LOG_IF(WARNING, !_tableNames.empty() && _tableNames[0] != tables[0].second)
            << "The primary table to render \"" << tables[0].second
            << "\" does not match the dbTableName json attribute: " << _tableNames[0]
            << ". Using the table referenced in the query.";

        _tableNames.clear();
        _tableIds.clear();

        for (auto& tableItr : tables) {
          _tableNames.push_back(tableItr.second);
          _tableIds.push_back(tableItr.first);
        }

        _resultRows = render_execute_info.result_rows;
        _rowSetMemOwner = render_execute_info.row_set_mem_owner;

        if (!render_execute_info.in_situ_data) {
          // should only have results returned from the query execute callback when
          // it's a non-projection query.
          auto baseTablePtr = dynamic_cast<BaseQueryDataTable*>(this);
          CHECK(baseTablePtr);

          auto rootCache = _ctx->getRootGpuCache();
          CHECK(rootCache);
          auto& queryCacheMap = rootCache->renderQueryCacheMap;

          // cache query results if it took more than a max time
          // and there's enough memory to store the cache
          if (!queryCacheMap.hasQueryCache(sqlQueryToUse)) {
            _queryCachePtr = nullptr;
            if (queryCacheMap.canFitResults(_resultRows)) {
              _queryCachePtr = queryCacheMap.addQueryResultToCache(
                  sqlQueryToUse, _resultRows, std::move(render_execute_info.target_meta_info), std::move(tables));
            } else {
              LOG(WARNING) << "Cannot cache the query \"" << sqlQueryToUse << "\" for hit-testing. The query requires "
                           << _resultRows->getQueryMemDesc().getBufferSizeBytes(_resultRows->getDeviceType())
                           << " bytes but the cache only has " << queryCacheMap.getAvailableBytes()
                           << " bytes available.";
              _queryCachePtr = queryCacheMap.addQueryOnlyToCache(sqlQueryToUse, std::move(tables));
            }
          } else if (queryCacheMap.canFitUpdatedResults(sqlQueryToUse, _resultRows)) {
            _queryCachePtr = queryCacheMap.updateQueryResultsInCache(
                sqlQueryToUse, _resultRows, std::move(render_execute_info.target_meta_info));
          } else {
            // cannot store the results in the cache, so we need to force
            // the query to run on hit-testing. That means removing the cached results
            LOG(WARNING) << "Cannot cache the query \"" << sqlQueryToUse << "\" for hit-testing. The query requires "
                         << _resultRows->getQueryMemDesc().getBufferSizeBytes(_resultRows->getDeviceType())
                         << " bytes but the cache only has " << queryCacheMap.getAvailableBytes()
                         << " bytes available.";
            _queryCachePtr = queryCacheMap.removeQueryResultsFromCache(sqlQueryToUse);
          }
        } else {
          _queryCachePtr = nullptr;
        }

        return true;
      } else {
        _clear();
      }
    }
  } else {
    _clear();
    _vboQueryDataLayoutPtr.reset();
    _ssboQueryDataLayoutPtr.reset();
  }

  return false;
}

}  // namespace QueryRenderer
