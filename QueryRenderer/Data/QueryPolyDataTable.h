#ifndef QUERYRENDERER_DATA_QUERYPOLYDATATABLE_H_
#define QUERYRENDERER_DATA_QUERYPOLYDATATABLE_H_

#include <Rendering/Renderer/GL/Resources/Types.h>
#include "QueryDataTable.h"

namespace QueryRenderer {

class BaseQueryPolyDataTable : public BaseQueryDataTable {
 public:
  static std::string xcoordName;
  static std::string ycoordName;

  BaseQueryPolyDataTable(QueryDataTableType type)
      : BaseQueryDataTable(type, QueryDataTableBaseType::POLY) {}
  virtual ~BaseQueryPolyDataTable() {}

  ::Rendering::GL::Resources::GLVertexBufferWkPtr getGLVertexBuffer(
      const GpuId& gpuId) const;
  ::Rendering::GL::Resources::GLShaderStorageBufferWkPtr getGLShaderStorageBuffer(
      const GpuId& gpuId) const;
  ::Rendering::GL::Resources::GLIndirectDrawVertexBufferWkPtr
  getGLIndirectDrawVertexBuffer_lines(const GpuId& gpuId) const;
  ::Rendering::GL::Resources::GLIndirectDrawVertexBufferWkPtr
  getGLIndirectDrawVertexBuffer_polys(const GpuId& gpuId) const;
  ::Rendering::GL::Resources::GLIndirectDrawVertexBufferWkPtr
  getGLIndirectDrawVertexBuffer_bounds(const GpuId& gpuId) const;

  virtual void setRowsAndPolysPerRenderGroup(
      const GpuId& gpuId,
      const RowsAndPolysPerRenderGroup& rowsAndPolysPerRenderGroup);
  virtual const RowsAndPolysPerRenderGroup& getRowsAndPolysPerRenderGroup(
      const GpuId& gpuId) const;

  bool isEmpty() const { return _perGpuData.empty(); }
  virtual std::set<GpuId> getUsedGpuIds() const;

  PolyTableByteData getPolyBufferByteData(const GpuId& gpuId) const;
  PolyTableDataInfo getPolyBufferData(const GpuId& gpuId) const;

  BaseQueryPolyDataTable& operator=(const BaseQueryPolyDataTable& rhs);

  void _cleanupGpuResources();

 protected:
  struct PerGpuData : BasePerGpuData {
    QueryVertexBufferShPtr vbo;
    QueryShaderStorageBufferShPtr ssbo;
    QueryIndirectVboShPtr ivbo_lines;
    QueryIndirectVboShPtr ivbo_polys;
    QueryIndirectVboShPtr ivbo_bounds;
    RowsAndPolysPerRenderGroup rows_and_polys_per_render_group;

    PerGpuData()
        : BasePerGpuData()
        , vbo(nullptr)
        , ssbo(nullptr)
        , ivbo_lines(nullptr)
        , ivbo_polys(nullptr)
        , ivbo_bounds(nullptr) {}
    explicit PerGpuData(const RootPerGpuDataShPtr& rootData,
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
    explicit PerGpuData(const BasePerGpuData& data,
                        const QueryVertexBufferShPtr& vbo = nullptr,
                        const QueryShaderStorageBufferShPtr& ssbo = nullptr,
                        const QueryIndirectVboShPtr& ivbo_lines = nullptr,
                        const QueryIndirectVboShPtr& ivbo_polys = nullptr,
                        const QueryIndirectVboShPtr& ivbo_bounds = nullptr)
        : BasePerGpuData(data)
        , vbo(vbo)
        , ssbo(ssbo)
        , ivbo_lines(ivbo_lines)
        , ivbo_polys(ivbo_polys)
        , ivbo_bounds(ivbo_bounds) {}
    PerGpuData(const PerGpuData& data)
        : BasePerGpuData(data)
        , vbo(data.vbo)
        , ssbo(data.ssbo)
        , ivbo_lines(data.ivbo_lines)
        , ivbo_polys(data.ivbo_polys)
        , ivbo_bounds(data.ivbo_bounds)
        , rows_and_polys_per_render_group(data.rows_and_polys_per_render_group) {}
    PerGpuData(PerGpuData&& data)
        : BasePerGpuData(std::move(data))
        , vbo(std::move(data.vbo))
        , ssbo(std::move(data.ssbo))
        , ivbo_lines(std::move(data.ivbo_lines))
        , ivbo_polys(std::move(data.ivbo_polys))
        , ivbo_bounds(std::move(data.ivbo_bounds))
        , rows_and_polys_per_render_group(
              std::move(data.rows_and_polys_per_render_group)) {}

    ~PerGpuData() {
      // need to make active to properly delete gpu resources
      // TODO(croot): reset to previously active renderer?
      ::Rendering::Renderer::ContextGuard ctx_guard(getRendererShPtr().get(), false);
    }
  };
  typedef std::map<GpuId, PerGpuData> PerGpuDataMap;

  mutable PerGpuDataMap _perGpuData;

  std::string _printInfo(bool useClassSuffix = false) const;

  void _initGpuResourcesFromBuffers(const RootCacheShPtr& qrmGpuCache,
                                    const std::string& vega_data_table_name = "");

 private:
  friend class QueryRendererContext;
  friend class SqlPolyQueryCacheMap;
};

class SqlQueryPolyDataTableJSON;

class SqlQueryPolyDataTableCache : public BaseQueryPolyDataTable {
 public:
  SqlQueryPolyDataTableCache(const RootCacheShPtr& qrmGpuCache,
                             const std::string& polyTableName,
                             const std::string& sqlQueryStr,
                             const std::shared_ptr<ResultSet>& resultPtr,
                             const std::shared_ptr<RowSetMemoryOwner>& rowSetMemOwnerPtr,
                             const bool couldRunInSitu)
      : BaseQueryPolyDataTable(QueryDataTableType::SQLQUERY)
      , _qrmGpuCache(qrmGpuCache)
      , _polyTableName(polyTableName)
      , _sqlQueryStr(sqlQueryStr)
      , _resultRows(resultPtr)
      , _rowSetMemOwner(rowSetMemOwnerPtr)
      , _couldRunInSitu(couldRunInSitu) {}

  virtual ~SqlQueryPolyDataTableCache() {}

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
  ::Rendering::GL::Resources::GLBufferAttrType getAttributeGLType(
      const std::string& attrName) const final;
  ::Rendering::GL::Resources::GLBufferLayoutShPtr getAttributeGLDataLayout(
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

  std::string printInfo(bool useClassSuffix = false) const {
    std::string rtn = BaseQueryPolyDataTable::_printInfo();
    rtn += ", sql: \"" + _sqlQueryStr + "\", poly table name: \"" + _polyTableName + "\"";

    if (useClassSuffix) {
      rtn = "SqlQueryPolyDataTableCache(" + rtn + ")";
    }

    return rtn;
  }

  void unsetVboLayout() { _cachedVboQueryDataLayoutPtr = nullptr; }
  void unsetSsboLayout() { _cachedSsboQueryDataLayoutPtr = nullptr; }

  void _initGpuResourcesFromBuffers(const RootCacheShPtr& qrmGpuCache,
                                    const std::string& lineTableName = "");

 private:
  std::weak_ptr<RootCache> _qrmGpuCache;
  std::string _polyTableName;
  std::string _sqlQueryStr;
  std::shared_ptr<ResultSet> _resultRows;
  std::shared_ptr<RowSetMemoryOwner> _rowSetMemOwner;
  const bool _couldRunInSitu;

  bool _initGpuResources(const RootCacheShPtr& qrmGpuCache) final;

  BaseQueryPolyDataTable::PerGpuData& getQueryBuffers(const GpuId& gpuId);
  BaseQueryPolyDataTable::PerGpuDataMap& getAllQueryBuffers() { return _perGpuData; }
  void clear();
  BaseQueryPolyDataTable::PerGpuData& setUsedGpu(const RootPerGpuDataShPtr& rootData);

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
  SqlQueryPolyDataTableJSON(const QueryRendererContextShPtr& ctx,
                            const std::string& name,
                            const rapidjson::Value& obj,
                            const rapidjson::Pointer& objPath);
  ~SqlQueryPolyDataTableJSON();

  bool hasData() const final;
  bool hasAttribute(const std::string& attrName) const final;
  std::set<std::string> getAllAttrNames() const final;
  QueryBufferWkPtr getAttributeDataBuffer(const GpuId& gpuId,
                                          const std::string& attrName) final;
  std::map<GpuId, QueryBufferWkPtr> getAttributeDataBuffers(
      const std::string& attrName) final;
  SQLTypeInfo getAttributeTypeInfo(const std::string& attrName) const final;
  QueryDataType getAttributeType(const std::string& attrName) const final;
  ::Rendering::GL::Resources::GLBufferAttrType getAttributeGLType(
      const std::string& attrName) const final;
  ::Rendering::GL::Resources::GLBufferLayoutShPtr getAttributeGLDataLayout(
      const std::string& attrName) final;
  int numRows(const GpuId& gpuId) final;
  std::set<GpuId> getUsedGpuIds() const final;

  QueryPolyDataTableShPtr getPolyCacheTable() const {
    return std::dynamic_pointer_cast<BaseQueryPolyDataTable>(_sqlCache);
  }

  operator std::string() const final;

  void setRowsAndPolysPerRenderGroup(
      const GpuId& gpuId,
      const RowsAndPolysPerRenderGroup& rowsAndPolysPerRenderGroup);
  const RowsAndPolysPerRenderGroup& getRowsAndPolysPerRenderGroup(
      const GpuId& gpuId) const;

 private:
  bool _justInitialized;
  std::string _sqlQueryStrOverride;
  std::string _polysKey;
  std::string _factsKey;
  std::string _aggExpr;
  std::string _filterExpr;
  std::string _factsTableName;
  RootCacheShPtr _rootCachePtr;
  SqlQueryPolyDataTableCacheShPtr _sqlCache;

  const std::string* _getSqlStrToUse() const;
  std::string _printInfo(bool useClassSuffix = false) const;

  bool _isInternalCacheUpToDate() final;
  void _updateFromJSONObj(const rapidjson::Value& obj,
                          const rapidjson::Pointer& objPath,
                          const bool force = false) final;
  bool _runQueryAndInitResources(const RootCacheShPtr& qrmPerGpuDataPtr,
                                 bool isInitializing,
                                 const rapidjson::Value* dataObj = nullptr);
  bool _initGpuResources(const RootCacheShPtr& qrmPerGpuDataPtr) final;
};

// TODO(croot): create a base class for basic data tables (i.e. DataTable/PolyDataTable)
class PolyDataTable : public BaseQueryPolyDataTable, public BaseQueryDataTableJSON {
 public:
  static std::string defaultPolyDataColumnName;

  PolyDataTable(const QueryRendererContextShPtr& ctx,
                const std::string& name,
                const rapidjson::Value& obj,
                const rapidjson::Pointer& objPath,
                QueryDataTableType type,
                bool buildIdColumn = false,
                DataTable::VboType vboType = DataTable::VboType::SEQUENTIAL);
  ~PolyDataTable();

  int numRows(const GpuId& gpuId) { return _numRows; }

  bool hasData() const final;
  bool hasAttribute(const std::string& attrName) const final;
  std::set<std::string> getAllAttrNames() const final;
  QueryBufferWkPtr getAttributeDataBuffer(const GpuId& gpuId,
                                          const std::string& attrName) final;
  std::map<GpuId, QueryBufferWkPtr> getAttributeDataBuffers(
      const std::string& attrName) final;
  SQLTypeInfo getAttributeTypeInfo(const std::string& attrName) const final;
  QueryDataType getAttributeType(const std::string& attrName) const final;
  ::Rendering::GL::Resources::GLBufferAttrType getAttributeGLType(
      const std::string& attrName) const final;
  ::Rendering::GL::Resources::GLBufferLayoutShPtr getAttributeGLDataLayout(
      const std::string& attrName) final;
  DataColumnShPtr getColumn(const std::string& columnName);

  operator std::string() const final;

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

  typedef ColumnMap::index<DataColumn::ColumnName>::type ColumnMap_by_name;

  ColumnMap _columns;

  void _updateFromJSONObj(const rapidjson::Value& obj,
                          const rapidjson::Pointer& objPath,
                          const bool force = false) final;

  void _buildPolyRowsFromJSONObj(const rapidjson::Value& obj);
  void _buildPolyDataFromJSONObj(const rapidjson::Value& obj,
                                 const rapidjson::Pointer& objPath,
                                 bool buildIdColumn);

  void _readDataFromFile(const std::string& filename);

  DataColumnShPtr _getPolyDataColumn() const;

  void _initBuffers(BaseQueryPolyDataTable::PerGpuData& perGpuData) const;
  std::tuple<::Rendering::GL::Resources::GLBufferLayoutShPtr,
             std::unique_ptr<char[]>,
             size_t>
  _createVBOData() const;
  std::tuple<::Rendering::GL::Resources::GLShaderBlockLayoutShPtr,
             std::unique_ptr<char[]>,
             size_t>
  _createSSBOData() const;
  std::vector<::Rendering::GL::Resources::IndirectDrawVertexData> _createLineDrawData()
      const;
  std::vector<::Rendering::GL::Resources::IndirectDrawVertexData> _createPolyDrawData()
      const;
  std::vector<::Rendering::GL::Resources::IndirectDrawVertexData> _createBoundsDrawData()
      const;

  bool _initGpuResources(const RootCacheShPtr& qrmGpuCache) final;
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_DATA_QUERYPOLYDATATABLE_H_
