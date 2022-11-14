#pragma once

#include "QueryRenderer/Data/BaseQueryDataTable.h"
#include "QueryRenderer/PerGpuData.h"

namespace QueryRenderer {

class BaseQueryMeshDataTable : public BaseQueryDataTable {
 public:
  BaseQueryMeshDataTable()
      : BaseQueryDataTable(DataInputFormat::kSQL, DataOutputFormat::kMesh2d) {}
  ~BaseQueryMeshDataTable() override = default;

  const gfx::IndexBuffer* getIndexBuffer(const GpuId gpu_id) const;

  std::vector<GpuId> getUsedGpuIds() const override;

 protected:
  class PerGpuData : public BasePerGpuData {
   public:
    QueryVertexBufferShPtr vbo;
    QueryIndexBufferShPtr ibo;

    explicit PerGpuData(RootPerGpuData& root_data,
                        QueryVertexBufferShPtr in_vbo = nullptr,
                        QueryIndexBufferShPtr in_ibo = nullptr);

    ~PerGpuData() override;

    void clear();
  };

  using PerGpuDataMap = std::map<GpuId, PerGpuData>;

  mutable PerGpuDataMap per_gpu_data_;

  PerGpuData& getPerGpuData(const GpuId gpu_id);
  const PerGpuData& getPerGpuData(const GpuId gpu_id) const;

  void initGpuResourcesFromBuffers(const GlobalRenderContext& global_ctx,
                                   const std::string& vega_data_table_name = "");

 private:
  friend class QueryRendererContext;
};

class SqlQueryMeshDataTableJSON : public BaseQueryMeshDataTable,
                                  public BaseQueryDataTableSQLJSON {
 public:
  SqlQueryMeshDataTableJSON(QueryRendererContext& ctx,
                            const std::string& name,
                            const JSONLocation& json_loc);
  ~SqlQueryMeshDataTableJSON() override = default;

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

 private:
  enum class MeshFormatType { kRasterMesh2d, kUnknown };
  static std::string to_string(const MeshFormatType mesh_format_type);

  MeshFormatType mesh_format_type_;

  void updateFromJSONObjInternal(const JSONLocation& json_loc,
                                 const bool force_update = false) final;
  bool runQueryAndInitResources(const GlobalRenderContext& global_ctx,
                                const bool is_initializing,
                                const JSONLocation& json_loc);
  bool initGpuResources(const GlobalRenderContext& global_ctx) final;
};

}  // namespace QueryRenderer
