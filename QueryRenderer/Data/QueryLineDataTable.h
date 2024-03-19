#pragma once

#include "QueryRenderer/Data/BaseLineDataTable.h"
#include "QueryRenderer/Data/BaseQueryDataTable.h"

#include "GfxDriver/Resources/Types.h"

namespace QueryRenderer {

//
// class SqlQueryLineDataTableJSON
//
// Data table class for sql driven line data tables
//
class SqlQueryLineDataTableJSON : public BaseLineDataTable,
                                  public BaseQueryDataTableSQLJSON {
 public:
  SqlQueryLineDataTableJSON(QueryRendererContext& ctx,
                            const std::string& name,
                            const JSONLocation& json_loc);
  ~SqlQueryLineDataTableJSON() override = default;

  // from BaseDataTable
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

  std::vector<GpuId> getUsedGpuIds() const override;

  // from BaseQueryDataTableSQLJSON
  QueryDataLayoutShPtr getVboQueryDataLayout() const final;
  QueryDataLayoutShPtr getSsboQueryDataLayout() const final;

  bool jsonNeedsUpdating() const final { return true; }

 private:
  bool just_initialized_;

  // from BaseQueryDataTableSQLJSON
  bool isInternalCacheUpToDate() final;
  void updateFromJSONObjInternal(const JSONLocation& json_loc,
                                 const bool force_update = false) final;
  // from BaseDataTable
  bool initGpuResources(const GlobalRenderContext& global_ctx) final;

  // local methods
  bool runQueryAndInitResources(const GlobalRenderContext& global_ctx,
                                bool is_initializing,
                                const JSONLocation& json_loc);
};

}  // namespace QueryRenderer
