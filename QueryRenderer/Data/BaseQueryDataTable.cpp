#include "BaseQueryDataTable.h"
#include "../QueryRendererContext.h"

namespace QueryRenderer {

BaseQueryDataTableJSON::BaseQueryDataTableJSON(const QueryRendererContextShPtr& ctx,
                                               const std::string& name,
                                               const rapidjson::Value& obj,
                                               const rapidjson::Pointer& objPath)
    : JSONRefObject(RefType::DATA, name, objPath), _ctx(ctx) {}

bool BaseQueryDataTableJSON::updateFromJSONObj(const rapidjson::Value& obj,
                                               const rapidjson::Pointer& objPath) {
  bool cacheUpToDate = true;
  if (_ctx->isJSONCacheUpToDate(_jsonPath, obj) &&
      (cacheUpToDate = _isInternalCacheUpToDate())) {
    _jsonPath = objPath;
    return false;
  }
  _updateFromJSONObj(obj, objPath, !cacheUpToDate);
  _jsonPath = objPath;

  return true;
}

std::string BaseQueryDataTableJSON::_printInfo() const {
  return "{" + std::string(_ctx->getRenderSession()) + ", name: " + _name +
         ", json path: " + RapidJSONUtils::getPointerPath(_jsonPath) + "}";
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
    const rapidjson::Value& obj,
    const rapidjson::Pointer& objPath,
    const RenderQuerySpecialtyType renderQueryType)
    : BaseQueryDataTableJSON(ctx, name, obj, objPath)
    , BaseQueryDataTableSQL()
    , _renderQueryType(renderQueryType)
    , _query_was_in_situ(false) {}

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

void BaseQueryDataTableSQLJSON::_updateFromJSONObj(const rapidjson::Value& obj,
                                                   const rapidjson::Pointer& objPath,
                                                   const bool force) {
  rapidjson::Value::ConstMemberIterator itr;

  RUNTIME_EX_ASSERT(
      (itr = obj.FindMember("sql")) != obj.MemberEnd() && itr->value.IsString(),
      RapidJSONUtils::getJsonParseErrorStr(
          obj,
          "SQL data object \"" + _name +
              "\" must contain an \"sql\" property and it must be a string"));

  _sqlQueryStr = itr->value.GetString();

  // TODO(croot) -- should we validate the sql?

  // TODO(croot) - for backwards compatibility, the dbTableName doesn't have to be present
  // but should it be required? Or can we somehow extract it from the sql?
  _allTableInfo.reset(new std::vector<DBTableInfo>());
  if ((itr = obj.FindMember("dbTableName")) != obj.MemberEnd()) {
    RUNTIME_EX_ASSERT(itr->value.IsString(),
                      RapidJSONUtils::getJsonParseErrorStr(
                          itr->value,
                          "SQL data object \"" + _name +
                              "\" \"dbTableName\" property must be a string"));

    _allTableInfo->push_back(
        {NonProjectionRenderQueryCacheMap::emptyTableId, itr->value.GetString()});
  }
  // TODO(croot): call the query parse cb to get at all the tables used in the query here?

  _jsonPath = objPath;
}

bool BaseQueryDataTableSQLJSON::_hasExecutableSql() const {
  return (_sqlQueryStr.length() && _sqlQueryStr != "select x, y from tweets;");
}

void BaseQueryDataTableSQLJSON::_clear(const bool clear_row_set_mem_owner) {
  CHECK(_allTableInfo);
  _allTableInfo->clear();
  _queryCachePtr = nullptr;
  _resultRows = nullptr;
  if (clear_row_set_mem_owner) {
    _rowSetMemOwner = nullptr;
  }
  _query_was_in_situ = false;
}

NPRQueryCacheShPtr BaseQueryDataTableSQLJSON::_addNonInSituResultsToHitTestCache(
    RootCacheShPtr&& rootCache,
    const std::shared_ptr<ResultSet>& results,
    const std::string& sqlQuery,
    const std::vector<TargetMetaInfo>&& targetMetaInfo,
    const std::shared_ptr<std::vector<DBTableInfo>>& allTableInfo,
    const bool couldRunInSitu) {
  CHECK(results);
  CHECK(rootCache);
  auto& queryCacheMap = rootCache->renderQueryCacheMap;

  // cache query results if it took more than a max time
  // and there's enough memory to store the cache
  if (!queryCacheMap.hasQueryCache(sqlQuery)) {
    if (queryCacheMap.canFitResults(results)) {
      return queryCacheMap.addQueryResultToCache(
          sqlQuery, results, std::move(targetMetaInfo), allTableInfo, couldRunInSitu);
    } else {
      LOG(WARNING) << "Cannot cache the query \"" << sqlQuery
                   << "\" for hit-testing. The query requires "
                   << results->getQueryMemDesc().getBufferSizeBytes(
                          results->getDeviceType())
                   << " bytes but the cache only has "
                   << queryCacheMap.getAvailableBytes() << " bytes available.";
      return queryCacheMap.addQueryOnlyToCache(sqlQuery, allTableInfo, couldRunInSitu);
    }
  } else if (queryCacheMap.canFitUpdatedResults(sqlQuery, results)) {
    return queryCacheMap.updateQueryResultsInCache(
        sqlQuery, results, std::move(targetMetaInfo));
  } else {
    // cannot store the results in the cache, so we need to force
    // the query to run on hit-testing. That means removing the cached results
    LOG(WARNING) << "Cannot cache the query \"" << sqlQuery
                 << "\" for hit-testing. The query requires "
                 << results->getQueryMemDesc().getBufferSizeBytes(
                        results->getDeviceType())
                 << " bytes but the cache only has " << queryCacheMap.getAvailableBytes()
                 << " bytes available.";
    return queryCacheMap.removeQueryResultsFromCache(sqlQuery);
  }
  return nullptr;
}

bool BaseQueryDataTableSQLJSON::_executeQuery(const rapidjson::Value* dataObj,
                                              const std::string& sqlQueryOverride) {
  // now execute the query
  // TODO(croot): should this be a lazy load? The only time executing here could
  // be wasteful to do here is if this data is not referenced at all when
  // performing a render In that case, it's probably better to throw a warning
  // or something instead to notify the user that there is unused data.

  // NOTE: "select x, y from tweets;" was a placeholder sql in the vega
  // Need to check for that for backwards compatibility.
  if (_hasExecutableSql()) {
    auto executor = _ctx->getExecutor();
    const std::string& sqlQueryToUse(sqlQueryOverride.empty() ? _sqlQueryStr
                                                              : sqlQueryOverride);
    auto executeCB = _ctx->getQueryExecutionFunc();

    if (executeCB) {
      auto renderTimerPtr = _ctx->getRenderTimer();
      const rapidjson::Value* obj = dataObj;
      if (!obj) {
        obj = _ctx->getJSONObj(_jsonPath);
      }
      CHECK(obj);
      auto render_execute_info =
          executeCB(*renderTimerPtr, executor, sqlQueryToUse, obj, _renderQueryType);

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
          auto baseTablePtr = dynamic_cast<BaseQueryDataTable*>(this);
          CHECK(baseTablePtr);

          _queryCachePtr = _addNonInSituResultsToHitTestCache(
              _ctx->getRootGpuCache(),
              _resultRows,
              sqlQueryToUse,
              std::move(render_execute_info.getTargetMetaInfo()),
              _allTableInfo,
              render_execute_info.could_run_insitu);
        } else {
          _queryCachePtr = nullptr;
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
