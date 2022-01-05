#pragma once

#include "GfxDriver/Resources/Types.h"
#include "QueryRenderer/Data/QueryDataTable.h"

namespace QueryRenderer {

class BaseQueryPolyDataTable : public BaseQueryDataTable {
 public:
  static std::string x_coord_name;
  static std::string y_coord_name;

  BaseQueryPolyDataTable(DataInputFormat input_format)
      : BaseQueryDataTable(input_format, DataOutputFormat::kPolys) {}
  ~BaseQueryPolyDataTable() override {}

  const gfx::IndirectDrawVertexBuffer* getIndirectDrawVertexBuffer_lines(
      const GpuId gpu_id) const;
  const gfx::IndirectDrawVertexBuffer* getIndirectDrawVertexBuffer_polys(
      const GpuId gpu_id) const;
  const gfx::IndirectDrawVertexBuffer* getIndirectDrawVertexBuffer_bounds(
      const GpuId gpu_id) const;
  const gfx::ShaderStorageBuffer* getShaderStorageBuffer_poly_rowids(
      const GpuId gpu_id) const;

  virtual void setRowsAndPolysPerRenderGroup(
      const GpuId gpu_id,
      RowsAndPolysPerRenderGroupUqPtr&& rows_and_polys_per_render_group);
  virtual const RowsAndPolysPerRenderGroup& getRowsAndPolysPerRenderGroup(
      const GpuId gpu_id) const;

  bool isEmpty() const { return per_gpu_data_.empty(); }
  std::vector<GpuId> getUsedGpuIds() const override;

  PolyTableDataInfo getPolyBufferData(const GpuId gpu_id) const;

  void cleanupGpuResources();

 protected:
  class PerGpuData : public BasePerGpuData {
   public:
    QueryVertexBufferShPtr vbo;
    QueryShaderStorageBufferShPtr ssbo;
    QueryIndirectVboShPtr ivbo_lines;
    QueryIndirectVboShPtr ivbo_polys;
    QueryIndirectVboShPtr ivbo_bounds;
    RowsAndPolysPerRenderGroupUqPtr rows_and_polys_per_render_group;
    QueryShaderStorageBufferShPtr poly_rowids;

    explicit PerGpuData(RootPerGpuData& rootData,
                        const QueryVertexBufferShPtr& vbo = nullptr,
                        const QueryShaderStorageBufferShPtr& ssbo = nullptr,
                        const QueryIndirectVboShPtr& ivbo_lines = nullptr,
                        const QueryIndirectVboShPtr& ivbo_polys = nullptr,
                        const QueryIndirectVboShPtr& ivbo_bounds = nullptr,
                        const QueryShaderStorageBufferShPtr& poly_rowids = nullptr)
        : BasePerGpuData{rootData}
        , vbo{vbo}
        , ssbo{ssbo}
        , ivbo_lines{ivbo_lines}
        , ivbo_polys{ivbo_polys}
        , ivbo_bounds{ivbo_bounds}
        , poly_rowids{poly_rowids} {}

    ~PerGpuData() override {
      // need to make active to properly delete gpu resources
      // TODO(croot): reset to previously active renderer?
      gfx::DeviceContext::ContextGuard ctx_guard(&getDeviceContext(), false);
    }
  };
  using PerGpuDataMap = std::map<GpuId, PerGpuData>;

  mutable PerGpuDataMap per_gpu_data_;

  void initGpuResourcesFromBuffers(const GlobalRenderContext& global_ctx,
                                   const std::string& vega_data_table_name = "");

  PerGpuData& getPerGpuData(const GpuId gpu_id);
  const PerGpuData& getPerGpuData(const GpuId gpu_id) const;

 private:
  friend class QueryRendererContext;
};

class SqlQueryPolyDataTableJSON : public BaseQueryPolyDataTable,
                                  public BaseQueryDataTableSQLJSON {
 public:
  SqlQueryPolyDataTableJSON(QueryRendererContext& ctx,
                            const std::string& name,
                            const JSONLocation& json_loc);
  ~SqlQueryPolyDataTableJSON() override = default;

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
  std::vector<GpuId> getUsedGpuIds() const final;

  bool jsonNeedsUpdating() const final { return true; }

  void setRowsAndPolysPerRenderGroup(
      const GpuId gpu_id,
      RowsAndPolysPerRenderGroupUqPtr&& rows_and_polys_per_render_group) override;
  const RowsAndPolysPerRenderGroup& getRowsAndPolysPerRenderGroup(
      const GpuId gpu_id) const override;

  bool hasQueryTypeChanged() const { return query_type_changed_; }

 private:
  bool just_initialized_;
  OptionalStr sql_query_str_override_;
  std::string polys_key_;
  std::string facts_key_;
  std::string agg_expr_;
  std::string filter_expr_;
  std::string facts_table_name_;
  bool query_type_changed_;

  const std::string& getSqlStrToUseRef() const;

  bool isInternalCacheUpToDate() final;
  void updateFromJSONObjInternal(const JSONLocation& json_loc,
                                 const bool force_update = false) final;
  bool runQueryAndInitResources(const GlobalRenderContext& global_ctx,
                                bool is_initializing,
                                const JSONLocation* json_loc,
                                const bool force_non_in_situ_render);
  bool initGpuResources(const GlobalRenderContext& global_ctx) final;
  bool hasTmpTableBuffers();
  void postSceneGraphUpdate() final;
};

// TODO(croot): create a base class for basic data tables (i.e. DataTable/PolyDataTable)
class PolyDataTable : public BaseQueryPolyDataTable, public BaseQueryDataTableJSON {
 public:
  static std::string kDefaultPolyDataColumnName;

  PolyDataTable(QueryRendererContext& ctx,
                const std::string& name,
                const JSONLocation& json_loc,
                DataInputFormat input_format,
                bool build_id_column = false,
                DataTable::VboType vbo_type = DataTable::VboType::SEQUENTIAL);
  ~PolyDataTable() override;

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

  void buildPolyRowsFromJSONObj(const JSONLocation& json_loc);
  void buildPolyDataFromJSONObj(const JSONLocation& json_loc, bool build_id_column);

  void readDataFromFile(const JSONLocation& data_loc);

  DataColumnShPtr getPolyDataColumn() const;

  void initBuffers(BaseQueryPolyDataTable::PerGpuData& per_gpu_data) const;
  std::tuple<gfx::BufferLayoutShPtr, std::unique_ptr<char[]>, size_t> createVBOData(
      RowsAndPolysPerRenderGroupUqPtr& rows_and_polys_per_render_group) const;
  std::tuple<gfx::ShaderBlockLayoutShPtr, std::unique_ptr<char[]>, size_t>
  createSSBOData() const;
  std::vector<gfx::IndirectDrawVertexData> createLineDrawData() const;
  std::vector<gfx::IndirectDrawVertexData> createPolyDrawData() const;
  std::vector<gfx::IndirectDrawVertexData> createBoundsDrawData() const;
  std::pair<gfx::ShaderBlockLayoutShPtr, std::vector<uint32_t>> createPolyRowIDsData()
      const;

  bool initGpuResources(const GlobalRenderContext& global_ctx) final;
};

}  // namespace QueryRenderer
