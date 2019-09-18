#ifndef QUERYRENDERER_DATA_QUERYPOLYDATATABLE_H_
#define QUERYRENDERER_DATA_QUERYPOLYDATATABLE_H_

#include <GfxDriver/Drivers/GL/Resources/Types.h>
#include "QueryDataTable.h"

namespace QueryRenderer {

class BaseQueryPolyDataTable : public BaseQueryDataTable {
 public:
  static std::string xcoordName;
  static std::string ycoordName;

  BaseQueryPolyDataTable(QueryDataTableType type)
      : BaseQueryDataTable(type, QueryDataTableBaseType::POLY) {}
  ~BaseQueryPolyDataTable() override {}

  GfxDriver::GL::GLVertexBuffer* getGLVertexBuffer(const GpuId& gpuId) const;
  GfxDriver::GL::GLShaderStorageBuffer* getGLShaderStorageBuffer(
      const GpuId& gpuId) const;
  GfxDriver::GL::GLIndirectDrawVertexBuffer* getGLIndirectDrawVertexBuffer_lines(
      const GpuId& gpuId) const;
  GfxDriver::GL::GLIndirectDrawVertexBuffer* getGLIndirectDrawVertexBuffer_polys(
      const GpuId& gpuId) const;
  GfxDriver::GL::GLIndirectDrawVertexBuffer* getGLIndirectDrawVertexBuffer_bounds(
      const GpuId& gpuId) const;

  virtual void setRowsAndPolysPerRenderGroup(
      const GpuId& gpuId,
      RowsAndPolysPerRenderGroupUqPtr&& rowsAndPolysPerRenderGroup);
  virtual const RowsAndPolysPerRenderGroup& getRowsAndPolysPerRenderGroup(
      const GpuId& gpuId) const;

  bool isEmpty() const { return _perGpuData.empty(); }
  std::set<GpuId> getUsedGpuIds() const override;

  PolyTableByteData getPolyBufferByteData(const GpuId& gpuId) const;
  PolyTableDataInfo getPolyBufferData(const GpuId& gpuId) const;

  void _cleanupGpuResources();

 protected:
  class PerGpuData : public BasePerGpuData {
   public:
    QueryVertexBufferShPtr vbo;
    QueryShaderStorageBufferShPtr ssbo;
    QueryIndirectVboShPtr ivbo_lines;
    QueryIndirectVboShPtr ivbo_polys;
    QueryIndirectVboShPtr ivbo_bounds;
    RowsAndPolysPerRenderGroupUqPtr rows_and_polys_per_render_group;

    explicit PerGpuData(RootPerGpuData& rootData,
                        const QueryVertexBufferShPtr& vbo = nullptr,
                        const QueryShaderStorageBufferShPtr& ssbo = nullptr,
                        const QueryIndirectVboShPtr& ivbo_lines = nullptr,
                        const QueryIndirectVboShPtr& ivbo_polys = nullptr,
                        const QueryIndirectVboShPtr& ivbo_bounds = nullptr)
        : BasePerGpuData(rootData)
        , vbo(vbo)
        , ssbo(ssbo)
        , ivbo_lines(ivbo_lines)
        , ivbo_polys(ivbo_polys)
        , ivbo_bounds(ivbo_bounds) {}

    ~PerGpuData() override {
      // need to make active to properly delete gpu resources
      // TODO(croot): reset to previously active renderer?
      ::GfxDriver::DeviceContext::ContextGuard ctx_guard(&getDeviceContext(), false);
    }
  };
  typedef std::map<GpuId, PerGpuData> PerGpuDataMap;

  mutable PerGpuDataMap _perGpuData;

  void _initGpuResourcesFromBuffers(const GlobalRenderContext& globalContext,
                                    const std::string& vega_data_table_name = "");

 private:
  friend class QueryRendererContext;
  friend class SqlPolyQueryCacheMap;
};

class SqlQueryPolyDataTableJSON;

class SqlQueryPolyDataTableCache : public BaseQueryPolyDataTable {
 public:
  SqlQueryPolyDataTableCache(const GlobalRenderContext& globalContext,
                             const std::string& polyTableName,
                             const std::string& sqlQueryStr,
                             const std::shared_ptr<ResultSet>& resultPtr,
                             const std::shared_ptr<RowSetMemoryOwner>& rowSetMemOwnerPtr,
                             const bool couldRunInSitu)
      : BaseQueryPolyDataTable(QueryDataTableType::SQLQUERY)
      , global_context_(globalContext)
      , _polyTableName(polyTableName)
      , _sqlQueryStr(sqlQueryStr)
      , _resultRows(resultPtr)
      , _rowSetMemOwner(rowSetMemOwnerPtr)
      , _couldRunInSitu(couldRunInSitu) {}

  ~SqlQueryPolyDataTableCache() override {}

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

  const std::string& getPolyTableNameRef() const { return _polyTableName; }
  const std::string& getSqlQueryStrRef() const { return _sqlQueryStr; }
  PolyTableLayoutInfo getPolyBufferLayoutData() const {
    return PolyTableLayoutInfo(
        {_cachedVboQueryDataLayoutPtr, _cachedSsboQueryDataLayoutPtr});
  }
  const std::shared_ptr<ResultSet> getResultSet() const { return _resultRows; }
  const std::shared_ptr<RowSetMemoryOwner> getRowSetMemOwner() const {
    return _rowSetMemOwner;
  }
  bool couldRunInSitu() const { return _couldRunInSitu; }

  void unsetVboLayout() { _cachedVboQueryDataLayoutPtr = nullptr; }
  void unsetSsboLayout() { _cachedSsboQueryDataLayoutPtr = nullptr; }

  void _initGpuResourcesFromBuffers(const GlobalRenderContext& globalContext,
                                    const std::string& lineTableName = "");

  bool isCleared() const;

 private:
  const GlobalRenderContext& global_context_;
  std::string _polyTableName;
  std::string _sqlQueryStr;
  std::shared_ptr<ResultSet> _resultRows;
  std::shared_ptr<RowSetMemoryOwner> _rowSetMemOwner;
  const bool _couldRunInSitu;

  bool _initGpuResources(const GlobalRenderContext& globalContext) final;

  BaseQueryPolyDataTable::PerGpuData& getQueryBuffers(const GpuId& gpuId);
  void clear();
  BaseQueryPolyDataTable::PerGpuData& setUsedGpu(RootPerGpuData& rootData);

  void setVboLayout(const QueryDataLayoutShPtr& vboLayout);
  void setSsboLayout(const QueryDataLayoutShPtr& ssboLayout);

  QueryDataLayoutShPtr _cachedVboQueryDataLayoutPtr;
  QueryDataLayoutShPtr _cachedSsboQueryDataLayoutPtr;

#ifdef HAVE_CUDA
  PolyCudaHandles getCudaHandlesPreQuery(const GpuId& gpuId);
#endif
  PolyBufferPtrs getBufferPtrsPreQuery(const GpuId& gpuId);

  void updatePostQuery(const GpuId& gpuId,
                       const QueryDataLayoutShPtr& vertLayoutPtr,
                       const QueryDataLayoutShPtr& ssboLayoutPtr);

  friend class SqlQueryPolyDataTableJSON;
  friend class SqlPolyQueryCacheMap;
};

class SqlQueryPolyDataTableJSON : public BaseQueryPolyDataTable,
                                  public BaseQueryDataTableSQLJSON {
 public:
  SqlQueryPolyDataTableJSON(QueryRendererContext& ctx,
                            const std::string& name,
                            const JSONLocation& json_loc);
  ~SqlQueryPolyDataTableJSON() override;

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
  std::set<GpuId> getUsedGpuIds() const final;

  QueryPolyDataTableShPtr getPolyCacheTable() const {
    return std::dynamic_pointer_cast<BaseQueryPolyDataTable>(_sqlCache);
  }

  bool jsonNeedsUpdating() const final { return _usesTmpBuffers; }

  void setRowsAndPolysPerRenderGroup(
      const GpuId& gpuId,
      RowsAndPolysPerRenderGroupUqPtr&& rowsAndPolysPerRenderGroup) override;
  const RowsAndPolysPerRenderGroup& getRowsAndPolysPerRenderGroup(
      const GpuId& gpuId) const override;

  bool hasQueryTypeChanged() const { return _queryTypeChanged; }

 private:
  bool _justInitialized;
  OptionalStr _sqlQueryStrOverride;
  std::string _polysKey;
  std::string _factsKey;
  std::string _aggExpr;
  std::string _filterExpr;
  std::string _factsTableName;
  SqlQueryPolyDataTableCacheShPtr _sqlCache;
  bool _queryTypeChanged;
  bool _usesTmpBuffers;

  const std::string& _getSqlStrToUseRef() const;

  bool _isInternalCacheUpToDate() final;
  void _updateFromJSONObj(const JSONLocation& json_loc, const bool force = false) final;
  bool _runQueryAndInitResources(const GlobalRenderContext& globalContext,
                                 bool isInitializing,
                                 const JSONLocation* json_loc,
                                 const bool force_noninsitu_render);
  bool _initGpuResources(const GlobalRenderContext& globalContext) final;
  bool _hasTmpTableBuffers();
  void _postSceneGraphUpdate() final;
};

// TODO(croot): create a base class for basic data tables (i.e. DataTable/PolyDataTable)
class PolyDataTable : public BaseQueryPolyDataTable, public BaseQueryDataTableJSON {
 public:
  static std::string defaultPolyDataColumnName;

  PolyDataTable(QueryRendererContext& ctx,
                const std::string& name,
                const JSONLocation& json_loc,
                QueryDataTableType type,
                bool buildIdColumn = false,
                DataTable::VboType vboType = DataTable::VboType::SEQUENTIAL);
  ~PolyDataTable() override;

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

  void _buildPolyRowsFromJSONObj(const JSONLocation& json_loc);
  void _buildPolyDataFromJSONObj(const JSONLocation& json_loc, bool buildIdColumn);

  void _readDataFromFile(const JSONLocation& data_loc);

  DataColumnShPtr _getPolyDataColumn() const;

  void _initBuffers(BaseQueryPolyDataTable::PerGpuData& perGpuData) const;
  std::tuple<::GfxDriver::GL::GLBufferLayoutShPtr, std::unique_ptr<char[]>, size_t>
  _createVBOData(RowsAndPolysPerRenderGroupUqPtr& rowsAndPolysPerRenderGroup) const;
  std::tuple<::GfxDriver::GL::GLShaderBlockLayoutShPtr, std::unique_ptr<char[]>, size_t>
  _createSSBOData() const;
  std::vector<::GfxDriver::GL::IndirectDrawVertexData> _createLineDrawData() const;
  std::vector<::GfxDriver::GL::IndirectDrawVertexData> _createPolyDrawData() const;
  std::vector<::GfxDriver::GL::IndirectDrawVertexData> _createBoundsDrawData() const;

  bool _initGpuResources(const GlobalRenderContext& globalContext) final;
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_DATA_QUERYPOLYDATATABLE_H_
