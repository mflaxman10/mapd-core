#pragma once

#include "QueryRenderer/Data/BaseQueryDataTable.h"

#include "GfxDriver/Resources/Types.h"
#include "QueryRenderer/Data/EmbeddedDataUtils.h"
#include "QueryRenderer/Data/LineDataTableGpuResources.h"

namespace QueryRenderer {

//
// class BaseQueryLineDataTable
//
// Base class for SqlLineDataTableJSON (query based) and
// LineDataTable (inline data)
//
class BaseQueryLineDataTable : public BaseQueryDataTable {
 public:
  static const std::string x_coord_name;
  static const std::string y_coord_name;

  BaseQueryLineDataTable(DataInputFormat input_format);
  ~BaseQueryLineDataTable() override = default;

  LineDataTableGpuResources& getGpuResources() const;

 protected:
  std::unique_ptr<LineDataTableGpuResources> gpu_resources_;
};

//
// class SqlQueryLineDataTableJSON
//
// Data table class for sql driven line data tables
//
class SqlQueryLineDataTableJSON : public BaseQueryLineDataTable,
                                  public BaseQueryDataTableSQLJSON {
 public:
  SqlQueryLineDataTableJSON(QueryRendererContext& ctx,
                            const std::string& name,
                            const JSONLocation& json_loc);
  ~SqlQueryLineDataTableJSON() override = default;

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
  // from BaseQueryDataTable
  bool initGpuResources(const GlobalRenderContext& global_ctx) final;
  // local
  bool runQueryAndInitResources(const GlobalRenderContext& global_ctx,
                                bool is_initializing,
                                const JSONLocation& json_loc);
};

//
// class LineDataTable
//
// Data table class for inline line data
//
class LineDataTable : public BaseQueryLineDataTable, public BaseQueryDataTableSQLJSON {
 public:
  static std::string kDefaultLineDataColumnName;

  LineDataTable(QueryRendererContext& ctx,
                const std::string& name,
                const JSONLocation& json_loc,
                DataInputFormat input_format,
                bool build_id_column = false,
                EmbeddedDataVboType vbo_type = EmbeddedDataVboType::kSequential);
  ~LineDataTable() override;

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
  DataColumnShPtr getColumn(const std::string& column_name);

  int numRows(const GpuId gpu_id) override { return num_rows_; }

  std::vector<GpuId> getUsedGpuIds() const override;

 private:
  EmbeddedDataVboType vbo_type_;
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

  // from BaseQueryDataTableSQLJSON
  void updateFromJSONObjInternal(const JSONLocation& json_loc,
                                 const bool force_update = false) final;
  // from BaseQueryDataTable
  bool initGpuResources(const GlobalRenderContext& global_ctx) final;

  // local
  void buildLineRowsFromJSONObj(const JSONLocation& json_loc);
  void buildLineDataFromJSONObj(const JSONLocation& json_loc, bool build_id_column);

  DataColumnShPtr getLineDataColumn() const;

  void initBuffers(LineDataTablePerGpuData& per_gpu_data) const;
  std::tuple<gfx::BufferLayoutShPtr, std::unique_ptr<char[]>, size_t> createVBOData()
      const;
  std::tuple<gfx::ShaderBlockLayoutShPtr, std::unique_ptr<char[]>, size_t>
  createSSBOData() const;
  std::vector<unsigned int> createIBOData() const;
  std::vector<gfx::IndirectDrawVertexData> createLineVertexData() const;
  std::vector<gfx::IndirectDrawIndexData> createLineIndexData() const;
};

}  // namespace QueryRenderer
