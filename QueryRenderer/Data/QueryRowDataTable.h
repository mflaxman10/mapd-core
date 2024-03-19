#pragma once

#include "QueryRenderer/Data/BaseDataTable.h"
#include "QueryRenderer/Data/BaseQueryDataTable.h"

#include <map>

#include <rapidjson/document.h>
#include <rapidjson/pointer.h>

#include "QueryRenderer/Data/RowDataTableGpuResources.h"
#include "QueryRenderer/Data/Types.h"
#include "QueryRenderer/Utils/RapidJSONUtils.h"

namespace QueryRenderer {

//
// class SqlQueryRowDataTableJSON
//
// Data table class for basic sql driven data tables
// Handles generic row based results (point type queries)
//
class SqlQueryRowDataTableJSON : public BaseDataTable, public BaseQueryDataTableSQLJSON {
 public:
  SqlQueryRowDataTableJSON(QueryRendererContext& ctx,
                           const std::string& name,
                           const JSONLocation& json_loc);
  ~SqlQueryRowDataTableJSON() override {}

  // from BaseQueryDataTable
  bool hasData() const final;
  bool hasAttribute(const std::string& attr_name) const final;
  std::set<std::string> getAllAttrNames() const final;
  QueryLayoutBufferWkPtr getAttributeDataBuffer(const GpuId gpu_id,
                                                const std::string& attr_name) final;
  std::map<GpuId, QueryLayoutBufferWkPtr> getAttributeDataBuffers(
      const std::string& attr_name) final;
  SQLTypeInfo getAttributeTypeInfo(const std::string& attr_name) const final;
  QueryDataType getAttributeType(const std::string& attr_name) const final;
  gfx::BufferAttrType getAttributeBufferType(const std::string& attr_name) const final;
  gfx::BufferLayoutShPtr getAttributeBufferLayout(const std::string& attr_name) final;

  int numRows(const GpuId gpu_id) final;

  std::vector<GpuId> getUsedGpuIds() const final;

  // from BaseQueryDataTableSQLJSON
  QueryDataLayoutShPtr getVboQueryDataLayout() const final;

 private:
  bool just_initialized_;
  std::unique_ptr<RowDataTableGpuResources> gpu_resources_;

  // from BaseQueryDataTableSQLJSON
  bool isInternalCacheUpToDate() final;
  void updateFromJSONObjInternal(const JSONLocation& json_loc,
                                 const bool force_update = false) final;

  // from BaseDataTable
  bool initGpuResources(const GlobalRenderContext& global_ctx) final;

  // local
  bool runQueryAndInitResources(const GlobalRenderContext& global_ctx,
                                const bool is_initializing,
                                const JSONLocation* json_loc = nullptr);
};

}  // namespace QueryRenderer
