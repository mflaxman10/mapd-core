#ifndef QUERYRENDERER_DATA_QUERYLINEDATATABLE_H_
#define QUERYRENDERER_DATA_QUERYLINEDATATABLE_H_

#include <GfxDriver/Drivers/GL/Resources/Types.h>
#include "QueryDataTable.h"

namespace QueryRenderer {
class BaseQueryLineDataTable : public BaseQueryDataTable {
 public:
  static const std::string xcoordName;
  static const std::string ycoordName;

  BaseQueryLineDataTable(QueryDataTableType type)
      : BaseQueryDataTable(type, QueryDataTableBaseType::LINE) {}
  ~BaseQueryLineDataTable() override {}

  ::GfxDriver::GL::GLVertexBufferWkPtr getGLVertexBuffer(const GpuId& gpuId) const;
  ::GfxDriver::GL::GLIndexBufferWkPtr getGLIndexBuffer(const GpuId& gpuId) const;
  ::GfxDriver::GL::GLShaderStorageBufferWkPtr getGLShaderStorageBuffer(
      const GpuId& gpuId) const;
  ::GfxDriver::GL::GLIndirectDrawVertexBufferWkPtr getGLIndirectDrawVertexBuffer(
      const GpuId& gpuId) const;
  ::GfxDriver::GL::GLIndirectDrawIndexBufferWkPtr getGLIndirectDrawIndexBuffer(
      const GpuId& gpuId) const;

  bool isEmpty() const { return _perGpuData.empty(); }
  bool usesGpu(const GpuId& gpuId) const {
    return (_perGpuData.find(gpuId) != _perGpuData.end());
  }
  std::set<GpuId> getUsedGpuIds() const override;

  LineTableByteData getLineBufferByteData(const GpuId& gpuId) const;
  LineTableDataInfo getLineBufferData(const GpuId& gpuId) const;

  void _cleanupGpuResources();

  BaseQueryLineDataTable& operator=(const BaseQueryLineDataTable& rhs);

 protected:
  class PerGpuData : public BasePerGpuData {
   public:
    QueryVertexBufferShPtr vbo;
    QueryIndexBufferShPtr ibo;
    QueryShaderStorageBufferShPtr ssbo;
    QueryIndirectVboShPtr indvbo;
    QueryIndirectIboShPtr indibo;

    explicit PerGpuData(RootPerGpuData& rootData,
                        const QueryVertexBufferShPtr& vbo = nullptr,
                        const QueryIndexBufferShPtr& ibo = nullptr,
                        const QueryShaderStorageBufferShPtr& ssbo = nullptr,
                        const QueryIndirectVboShPtr& indvbo = nullptr,
                        const QueryIndirectIboShPtr& indibo = nullptr)
        : BasePerGpuData(rootData)
        , vbo(vbo)
        , ibo(ibo)
        , ssbo(ssbo)
        , indvbo(indvbo)
        , indibo(indibo) {}

    ~PerGpuData() override {
      // need to make active to properly delete gpu resources
      // TODO(croot): reset to previously active renderer?
      ::GfxDriver::DeviceContext::ContextGuard ctx_guard(&getDeviceContext(), false);
    }
  };
  typedef std::map<GpuId, PerGpuData> PerGpuDataMap;

  mutable PerGpuDataMap _perGpuData;

  void _initGpuResourcesFromBuffers(const GlobalRenderContext& globalContext,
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
  bool hasAttribute(const std::string& attrName) const final;
  std::set<std::string> getAllAttrNames() const final;
  QueryBufferWkPtr getAttributeDataBuffer(const GpuId& gpuId,
                                          const std::string& attrName) final;
  std::map<GpuId, QueryBufferWkPtr> getAttributeDataBuffers(
      const std::string& attrName) final;
  SQLTypeInfo getAttributeTypeInfo(const std::string& attrName) const final;
  QueryDataType getAttributeType(const std::string& attrName) const final;
  ::GfxDriver::BufferAttrType getAttributeGLType(const std::string& attrName) const final;
  ::GfxDriver::GL::GLBufferLayoutShPtr getAttributeGLDataLayout(
      const std::string& attrName) final;
  int numRows(const GpuId& gpuId) final;
  QueryDataLayoutShPtr getVboQueryDataLayout() const final;
  QueryDataLayoutShPtr getSsboQueryDataLayout() const final;

  bool jsonNeedsUpdating() const final { return true; }

 private:
  bool _justInitialized;

  bool _isInternalCacheUpToDate() final;
  void _updateFromJSONObj(const JSONLocation& json_loc, const bool force = false) final;
  bool _runQueryAndInitResources(const GlobalRenderContext& globalContext,
                                 bool isInitializing,
                                 const JSONLocation& json_loc);
  bool _initGpuResources(const GlobalRenderContext& globalContext) final;
};

class LineDataTable : public BaseQueryLineDataTable, public BaseQueryDataTableJSON {
 public:
  static std::string defaultLineDataColumnName;

  LineDataTable(QueryRendererContext& ctx,
                const std::string& name,
                const JSONLocation& json_loc,
                QueryDataTableType type,
                bool buildIdColumn = false,
                DataTable::VboType vboType = DataTable::VboType::SEQUENTIAL);
  ~LineDataTable() override;

  int numRows(const GpuId& gpuId) override { return _numRows; }

  bool hasData() const final;
  bool hasAttribute(const std::string& attrName) const final;
  std::set<std::string> getAllAttrNames() const final;
  QueryBufferWkPtr getAttributeDataBuffer(const GpuId& gpuId,
                                          const std::string& attrName) final;
  std::map<GpuId, QueryBufferWkPtr> getAttributeDataBuffers(
      const std::string& attrName) final;
  SQLTypeInfo getAttributeTypeInfo(const std::string& attrName) const final;
  QueryDataType getAttributeType(const std::string& attrName) const final;
  ::GfxDriver::BufferAttrType getAttributeGLType(const std::string& attrName) const final;
  ::GfxDriver::GL::GLBufferLayoutShPtr getAttributeGLDataLayout(
      const std::string& attrName) final;
  DataColumnShPtr getColumn(const std::string& columnName);

 private:
  DataTable::VboType _vboType;
  int _numRows;
  int _numVerts;
  int _numLineSegments;

  typedef boost::multi_index_container<
      DataColumnShPtr,
      boost::multi_index::indexed_by<
          boost::multi_index::random_access<>,

          // hashed on name
          boost::multi_index::hashed_unique<
              boost::multi_index::tag<DataColumn::ColumnName>,
              boost::multi_index::
                  member<DataColumn, std::string, &DataColumn::columnName>>>>
      ColumnMap;

  using ColumnMap_by_name = ColumnMap::index<DataColumn::ColumnName>::type;

  ColumnMap _columns;

  void _updateFromJSONObj(const JSONLocation& json_loc, const bool force = false) final;
  void _buildLineRowsFromJSONObj(const JSONLocation& json_loc);
  void _buildLineDataFromJSONObj(const JSONLocation& json_loc, bool buildIdColumn);

  DataColumnShPtr _getLineDataColumn() const;

  void _initBuffers(BaseQueryLineDataTable::PerGpuData& perGpuData) const;
  std::tuple<::GfxDriver::GL::GLBufferLayoutShPtr, std::unique_ptr<char[]>, size_t>
  _createVBOData() const;
  std::tuple<::GfxDriver::GL::GLShaderBlockLayoutShPtr, std::unique_ptr<char[]>, size_t>
  _createSSBOData() const;
  std::vector<unsigned int> _createIBOData() const;
  std::vector<::GfxDriver::GL::IndirectDrawVertexData> _createLineVertexData() const;
  std::vector<::GfxDriver::GL::IndirectDrawIndexData> _createLineIndexData() const;

  bool _initGpuResources(const GlobalRenderContext& globalContext) final;
};

};  // namespace QueryRenderer

#endif  // QUERYRENDERER_DATA_QUERYLINEDATATABLE_H_
