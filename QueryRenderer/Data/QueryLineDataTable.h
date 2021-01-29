#pragma once

#include "GfxDriver/Resources/Types.h"
#include "QueryRenderer/Data/QueryDataTable.h"

namespace QueryRenderer {
class BaseQueryLineDataTable : public BaseQueryDataTable {
 public:
  static const std::string x_coord_name;
  static const std::string y_coord_name;

  BaseQueryLineDataTable(DataInputFormat input_format)
      : BaseQueryDataTable(input_format, DataOutputFormat::kLines) {}
  ~BaseQueryLineDataTable() override {}

  const gfx::VertexBuffer* getVertexBuffer(const GpuId gpu_id) const;
  const gfx::IndexBuffer* getIndexBuffer(const GpuId gpu_id) const;
  const gfx::ShaderStorageBuffer* getShaderStorageBuffer(const GpuId gpu_id) const;
  const gfx::IndirectDrawVertexBuffer* getIndirectDrawVertexBuffer(
      const GpuId gpu_id) const;
  const gfx::IndirectDrawIndexBuffer* getIndirectDrawIndexBuffer(
      const GpuId gpu_id) const;

  bool isEmpty() const { return per_gpu_data_.empty(); }
  bool usesGpu(const GpuId gpu_id) const {
    return (per_gpu_data_.find(gpu_id) != per_gpu_data_.end());
  }
  std::set<GpuId> getUsedGpuIds() const override;

  LineTableByteData getLineBufferByteData(const GpuId gpu_id) const;
  LineTableDataInfo getLineBufferData(const GpuId gpu_id) const;

  void cleanupGpuResources();

  BaseQueryLineDataTable& operator=(const BaseQueryLineDataTable& rhs);

 protected:
  class PerGpuData : public BasePerGpuData {
   public:
    QueryVertexBufferShPtr vbo;
    QueryIndexBufferShPtr ibo;
    QueryShaderStorageBufferShPtr ssbo;
    QueryIndirectVboShPtr ind_vbo;
    QueryIndirectIboShPtr ind_ibo;

    explicit PerGpuData(RootPerGpuData& root_data,
                        const QueryVertexBufferShPtr& vbo = nullptr,
                        const QueryIndexBufferShPtr& ibo = nullptr,
                        const QueryShaderStorageBufferShPtr& ssbo = nullptr,
                        const QueryIndirectVboShPtr& ind_vbo = nullptr,
                        const QueryIndirectIboShPtr& ind_ibo = nullptr)
        : BasePerGpuData(root_data)
        , vbo{vbo}
        , ibo{ibo}
        , ssbo{ssbo}
        , ind_vbo{ind_vbo}
        , ind_ibo{ind_ibo} {}

    ~PerGpuData() override {
      // need to make active to properly delete gpu resources
      // TODO(croot): reset to previously active renderer?
      gfx::DeviceContext::ContextGuard ctx_guard(&getDeviceContext(), false);
    }
  };
  using PerGpuDataMap = std::map<GpuId, PerGpuData>;

  mutable PerGpuDataMap per_gpu_data_;

  void initGpuResourcesFromBuffers(const GlobalRenderContext& global_ctx,
                                   bool use_index_buffer = false,
                                   const std::string& vega_data_table_name = "");

 private:
  friend class QueryRendererContext;
};

struct SqlQueryLineJSONParser {
  struct LineDrawBufferData {
    std::shared_ptr<std::vector<double>> primary_vertices_ptr;
    std::shared_ptr<std::vector<double>> secondary_vertices_ptr;
    std::shared_ptr<std::vector<unsigned int>> indices_ptr;
  };

  struct LineVertexDataTemplate {
    const std::vector<unsigned int> target_column_indices;
    const size_t align_bytes;
  };

  struct LineVertexColumnInfo {
    std::string name;
    int target_column_index;
    bool is_reference;
  };

  static ::QueryRenderer::QueryDataLayout::LayoutType SetVertexLayout(
      const JSONLocation& data_loc);

  struct LineVertexQueryTargetInfo {
    std::unordered_map<unsigned int,
                       ::QueryRenderer::SqlQueryLineJSONParser::LineVertexColumnInfo>
        vertex_target_map;
    // Separate query targets by rendering buffer
    std::vector<unsigned int> primary_vertex_query_indices;
    std::vector<unsigned int> secondary_vertex_query_indices;
  };  // TODO(adb): pass this by ref?

  using QueryColumnInfoMap =
      std::unordered_map<std::string, std::pair<unsigned int, SQLTypes>>;

  static LineVertexQueryTargetInfo SetVertexQueryTargets(
      const JSONLocation& data_loc,
      const QueryColumnInfoMap& query_column_info_map,
      const QueryDataLayout::LayoutType vertex_layout);

  static bool ShouldAttemptInSituRender(const JSONLocation& data_loc);
};

class SqlQueryLineDataTableJSON : public BaseQueryLineDataTable,
                                  public BaseQueryDataTableSQLJSON {
 public:
  SqlQueryLineDataTableJSON(QueryRendererContext& ctx,
                            const std::string& name,
                            const JSONLocation& json_loc);
  ~SqlQueryLineDataTableJSON() override;

  std::set<GpuId> getUsedGpuIds() const final;

  bool hasData() const final;
  bool hasAttribute(const std::string& attr_name) const final;
  std::set<std::string> getAllAttrNames() const final;
  QueryLayoutBufferWkPtr getAttributeDataBuffer(const GpuId gpu_id,
                                                const std::string& attr_name) final;
  std::map<GpuId, QueryLayoutBufferWkPtr> getAttributeDataBuffers(
      const std::string& attr_name) final;
  SQLTypeInfo getAttributeTypeInfo(const std::string& attr_name) const final;
  QueryDataType getAttributeType(const std::string& attr_name) const final;
  gfx::BufferAttrType getAttributeGLType(const std::string& attr_name) const final;
  gfx::BufferLayoutShPtr getAttributeGLDataLayout(const std::string& attr_name) final;
  int numRows(const GpuId gpu_id) final;
  QueryDataLayoutShPtr getVboQueryDataLayout() const final;
  QueryDataLayoutShPtr getSsboQueryDataLayout() const final;

  bool jsonNeedsUpdating() const final { return true; }

 private:
  bool just_initialized_;

  bool isInternalCacheUpToDate() final;
  void updateFromJSONObjInternal(const JSONLocation& json_loc,
                                 const bool force_update = false) final;
  bool runQueryAndInitResources(const GlobalRenderContext& global_ctx,
                                bool is_initializing,
                                const JSONLocation& json_loc);
  bool initGpuResources(const GlobalRenderContext& global_ctx) final;
};

class LineDataTable : public BaseQueryLineDataTable, public BaseQueryDataTableJSON {
 public:
  static std::string kDefaultLineDataColumnName;

  LineDataTable(QueryRendererContext& ctx,
                const std::string& name,
                const JSONLocation& json_loc,
                DataInputFormat input_format,
                bool build_id_column = false,
                DataTable::VboType vbo_type = DataTable::VboType::SEQUENTIAL);
  ~LineDataTable() override;

  int numRows(const GpuId gpu_id) override { return num_rows_; }

  bool hasData() const final;
  bool hasAttribute(const std::string& attr_name) const final;
  std::set<std::string> getAllAttrNames() const final;
  QueryLayoutBufferWkPtr getAttributeDataBuffer(const GpuId gpu_id,
                                                const std::string& attr_name) final;
  std::map<GpuId, QueryLayoutBufferWkPtr> getAttributeDataBuffers(
      const std::string& attr_name) final;
  SQLTypeInfo getAttributeTypeInfo(const std::string& attr_name) const final;
  QueryDataType getAttributeType(const std::string& attr_name) const final;
  gfx::BufferAttrType getAttributeGLType(const std::string& attr_name) const final;
  gfx::BufferLayoutShPtr getAttributeGLDataLayout(const std::string& attr_name) final;
  DataColumnShPtr getColumn(const std::string& column_name);

 private:
  DataTable::VboType vbo_type_;
  int num_rows_;
  int num_verts_;
  int num_line_segments_;

  using ColumnMap = boost::multi_index_container<
      DataColumnShPtr,
      boost::multi_index::indexed_by<
          boost::multi_index::random_access<>,

          // hashed on name
          boost::multi_index::hashed_unique<
              boost::multi_index::tag<DataColumn::ColumnName>,
              boost::multi_index::
                  member<DataColumn, std::string, &DataColumn::column_name>>>>;

  using ColumnMap_by_name = ColumnMap::index<DataColumn::ColumnName>::type;

  ColumnMap columns_;

  void updateFromJSONObjInternal(const JSONLocation& json_loc,
                                 const bool force_update = false) final;
  void buildLineRowsFromJSONObj(const JSONLocation& json_loc);
  void buildLineDataFromJSONObj(const JSONLocation& json_loc, bool build_id_column);

  DataColumnShPtr getLineDataColumn() const;

  void initBuffers(BaseQueryLineDataTable::PerGpuData& per_gpu_data) const;
  std::tuple<gfx::BufferLayoutShPtr, std::unique_ptr<char[]>, size_t> createVBOData()
      const;
  std::tuple<gfx::ShaderBlockLayoutShPtr, std::unique_ptr<char[]>, size_t>
  createSSBOData() const;
  std::vector<unsigned int> createIBOData() const;
  std::vector<gfx::IndirectDrawVertexData> createLineVertexData() const;
  std::vector<gfx::IndirectDrawIndexData> createLineIndexData() const;

  bool initGpuResources(const GlobalRenderContext& global_ctx) final;
};

}  // namespace QueryRenderer
