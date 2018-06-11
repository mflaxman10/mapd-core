#ifndef QUERYRENDERER_DATA_QUERYPOLYDATATABLE_H_
#define QUERYRENDERER_DATA_QUERYPOLYDATATABLE_H_

#include "QueryDataTable.h"
#include <Rendering/Renderer/GL/Resources/Types.h>

namespace QueryRenderer {

class BaseQueryPolyDataTable : public BaseQueryDataTable {
 public:
  static std::string xcoordName;
  static std::string ycoordName;

  BaseQueryPolyDataTable(const RootCacheShPtr& qrmGpuCache,
                         QueryDataTableType type,
                         const RowsAndPolysPerRenderGroup& rowsAndPolysPerRenderGroup)
      : BaseQueryDataTable(type, QueryDataTableBaseType::POLY),
        _rowsAndPolysPerRenderGroup(rowsAndPolysPerRenderGroup) {}
  virtual ~BaseQueryPolyDataTable() {}

  ::Rendering::GL::Resources::GLVertexBufferWkPtr getGLVertexBuffer(const GpuId& gpuId) const;
  ::Rendering::GL::Resources::GLShaderStorageBufferWkPtr getGLShaderStorageBuffer(const GpuId& gpuId) const;
  ::Rendering::GL::Resources::GLIndirectDrawVertexBufferWkPtr getGLIndirectDrawVertexBuffer_lines(
      const GpuId& gpuId) const;
  ::Rendering::GL::Resources::GLIndirectDrawVertexBufferWkPtr getGLIndirectDrawVertexBuffer_polys(
      const GpuId& gpuId) const;
  ::Rendering::GL::Resources::GLIndirectDrawVertexBufferWkPtr getGLIndirectDrawVertexBuffer_bounds(
      const GpuId& gpuId) const;

  const RowsAndPolysPerRenderGroup& getRowsAndPolysPerRenderGroup() const { return _rowsAndPolysPerRenderGroup; }

  bool isEmpty() const { return _perGpuData.empty(); }
  bool usesGpu(const GpuId& gpuId) const { return (_perGpuData.find(gpuId) != _perGpuData.end()); }
  std::set<GpuId> getUsedGpuIds() const final;

  PolyTableByteData getPolyBufferByteData(const GpuId& gpuId) const;
  PolyTableDataInfo getPolyBufferData(const GpuId& gpuId) const;

  BaseQueryPolyDataTable& operator=(const BaseQueryPolyDataTable& rhs);

 protected:
  struct PerGpuData : BasePerGpuData {
    QueryVertexBufferShPtr vbo;
    QueryShaderStorageBufferShPtr ssbo;
    QueryIndirectVboShPtr ivbo_lines;
    QueryIndirectVboShPtr ivbo_polys;
    QueryIndirectVboShPtr ivbo_bounds;

    PerGpuData()
        : BasePerGpuData(),
          vbo(nullptr),
          ssbo(nullptr),
          ivbo_lines(nullptr),
          ivbo_polys(nullptr),
          ivbo_bounds(nullptr) {}
    explicit PerGpuData(const RootPerGpuDataShPtr& rootData,
                        const QueryVertexBufferShPtr& vbo = nullptr,
                        const QueryShaderStorageBufferShPtr& ssbo = nullptr,
                        const QueryIndirectVboShPtr& ivbo_lines = nullptr,
                        const QueryIndirectVboShPtr& ivbo_polys = nullptr,
                        const QueryIndirectVboShPtr& ivbo_bounds = nullptr)
        : BasePerGpuData(rootData),
          vbo(vbo),
          ssbo(ssbo),
          ivbo_lines(ivbo_lines),
          ivbo_polys(ivbo_polys),
          ivbo_bounds(ivbo_bounds) {}
    explicit PerGpuData(const BasePerGpuData& data,
                        const QueryVertexBufferShPtr& vbo = nullptr,
                        const QueryShaderStorageBufferShPtr& ssbo = nullptr,
                        const QueryIndirectVboShPtr& ivbo_lines = nullptr,
                        const QueryIndirectVboShPtr& ivbo_polys = nullptr,
                        const QueryIndirectVboShPtr& ivbo_bounds = nullptr)
        : BasePerGpuData(data),
          vbo(vbo),
          ssbo(ssbo),
          ivbo_lines(ivbo_lines),
          ivbo_polys(ivbo_polys),
          ivbo_bounds(ivbo_bounds) {}
    PerGpuData(const PerGpuData& data)
        : BasePerGpuData(data),
          vbo(data.vbo),
          ssbo(data.ssbo),
          ivbo_lines(data.ivbo_lines),
          ivbo_polys(data.ivbo_polys),
          ivbo_bounds(data.ivbo_bounds) {}
    PerGpuData(PerGpuData&& data)
        : BasePerGpuData(std::move(data)),
          vbo(std::move(data.vbo)),
          ssbo(std::move(data.ssbo)),
          ivbo_lines(std::move(data.ivbo_lines)),
          ivbo_polys(std::move(data.ivbo_polys)),
          ivbo_bounds(std::move(data.ivbo_bounds)) {}

    ~PerGpuData() {
      // need to make active to properly delete gpu resources
      // TODO(croot): reset to previously active renderer?
      makeActiveOnCurrentThread();
    }
  };
  typedef std::map<GpuId, PerGpuData> PerGpuDataMap;

  RootCacheShPtr rootGpuCache;
  mutable PerGpuDataMap _perGpuData;

  std::string _printInfo(bool useClassSuffix = false) const;

 private:
  friend class QueryRendererContext;
  friend class SqlPolyQueryCacheMap;

  RowsAndPolysPerRenderGroup _rowsAndPolysPerRenderGroup;
};

class SqlQueryPolyDataTableCache : public BaseQueryPolyDataTable {
 public:
  SqlQueryPolyDataTableCache(const RootCacheShPtr& qrmGpuCache,
                             const std::string& polyTableName,
                             const std::string& sqlQueryStr,
                             const std::shared_ptr<ResultSet>& resultPtr,
                             const std::shared_ptr<RowSetMemoryOwner>& rowSetMemOwnerPtr,
                             const RowsAndPolysPerRenderGroup& rowsAndPolysPerRenderGroup)
      : BaseQueryPolyDataTable(qrmGpuCache, QueryDataTableType::SQLQUERY, rowsAndPolysPerRenderGroup),
        _qrmGpuCache(qrmGpuCache),
        _polyTableName(polyTableName),
        _sqlQueryStr(sqlQueryStr),
        _resultRows(resultPtr),
        _rowSetMemOwner(rowSetMemOwnerPtr) {}

  virtual ~SqlQueryPolyDataTableCache() {}

  bool hasData() const final;
  bool hasVboDataFromLayout(const QueryDataLayoutShPtr& vertLayout) const;
  bool hasSsboDataFromLayout(const QueryDataLayoutShPtr& ssboLayout) const;
  bool hasAttribute(const std::string& attrName) const final;
  bool hasAttributeFromLayout(const std::string& attrName,
                              const QueryDataLayoutShPtr& vboLayout = nullptr,
                              const QueryDataLayoutShPtr& ssboLayout = nullptr) const;
  std::set<std::string> getAllAttrNames() const final;
  std::set<std::string> getAllAttrNamesFromLayout(const QueryDataLayoutShPtr& vboLayout,
                                                  const QueryDataLayoutShPtr& ssboLayout) const;
  QueryBufferWkPtr getAttributeDataBuffer(const GpuId& gpuId, const std::string& attrName) final;
  QueryBufferWkPtr getAttributeDataBufferFromLayout(const GpuId& gpuId,
                                                    const std::string& attrName,
                                                    const QueryDataLayoutShPtr& vboLayout = nullptr,
                                                    const QueryDataLayoutShPtr& ssboLayout = nullptr);
  std::map<GpuId, QueryBufferWkPtr> getAttributeDataBuffers(const std::string& attrName) final;
  std::map<GpuId, QueryBufferWkPtr> getAttributeDataBuffersFromLayout(const std::string& attrName,
                                                                      const QueryDataLayoutShPtr& vboLayout = nullptr,
                                                                      const QueryDataLayoutShPtr& ssboLayout = nullptr);
  SQLTypeInfo getAttributeTypeInfo(const std::string& attrName) const final;
  QueryDataType getAttributeType(const std::string& attrName) const final;
  ::Rendering::GL::Resources::GLBufferAttrType getAttributeGLType(const std::string& attrName) const final;
  ::Rendering::GL::Resources::GLBufferLayoutShPtr getAttributeGLDataLayout(const std::string& attrName) final;
  SQLTypeInfo getAttributeTypeInfoFromLayout(const std::string& attrName,
                                             const QueryDataLayoutShPtr& vboLayout = nullptr,
                                             const QueryDataLayoutShPtr& ssboLayout = nullptr) const;
  QueryDataType getAttributeTypeFromLayout(const std::string& attrName,
                                           const QueryDataLayoutShPtr& vboLayout = nullptr,
                                           const QueryDataLayoutShPtr& ssboLayout = nullptr) const;
  ::Rendering::GL::Resources::GLBufferAttrType getAttributeGLTypeFromLayout(
      const std::string& attrName,
      const QueryDataLayoutShPtr& vboLayout = nullptr,
      const QueryDataLayoutShPtr& ssboLayout = nullptr) const;
  ::Rendering::GL::Resources::GLBufferLayoutShPtr getAttributeGLDataLayout(const std::string& attrName,
                                                                           const QueryDataLayoutShPtr& vboLayout,
                                                                           const QueryDataLayoutShPtr& ssboLayout);
  int numRows(const GpuId& gpuId) final;

  const std::string& getPolyTableNameRef() const { return _polyTableName; }
  const std::string& getSqlQueryStrRef() const { return _sqlQueryStr; }
  PolyTableLayoutInfo getPolyBufferLayoutData() const {
    return PolyTableLayoutInfo({_cachedVboQueryDataLayoutPtr, _cachedSsboQueryDataLayoutPtr});
  }
  const std::shared_ptr<ResultSet> getResultSet() const { return _resultRows; }
  const std::shared_ptr<RowSetMemoryOwner> getRowSetMemOwner() const { return _rowSetMemOwner; }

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

 private:
  std::weak_ptr<RootCache> _qrmGpuCache;
  std::string _polyTableName;
  std::string _sqlQueryStr;
  const std::shared_ptr<ResultSet> _resultRows;
  const std::shared_ptr<RowSetMemoryOwner> _rowSetMemOwner;

  bool _initGpuResources(const RootCacheShPtr& qrmGpuCache) final;

  BaseQueryPolyDataTable::PerGpuData& getQueryBuffers(const GpuId& gpuId);
  BaseQueryPolyDataTable::PerGpuDataMap& getAllQueryBuffers() { return _perGpuData; }
  void clear();
  BaseQueryPolyDataTable::PerGpuData& setUsedGpu(const RootPerGpuDataShPtr& rootData);

  void setVboLayout(const QueryDataLayoutShPtr& vboLayout) { _cachedVboQueryDataLayoutPtr = vboLayout; }
  void setSsboLayout(const QueryDataLayoutShPtr& ssboLayout) { _cachedSsboQueryDataLayoutPtr = ssboLayout; }

  QueryDataLayoutShPtr _cachedVboQueryDataLayoutPtr;
  QueryDataLayoutShPtr _cachedSsboQueryDataLayoutPtr;

#ifdef HAVE_CUDA
  PolyVboIboCudaHandles getVboIboCudaHandlesPreQuery(const GpuId& gpuId);
  PolyIndirectSsboCudaHandles getIndirectSsboCudaHandlesPreQuery(const GpuId& gpuId);
#endif

  PolyVboIboBufferPtrs getVboIboBufferPtrsPreQuery(const GpuId& gpuId);
  PolyIndirectSsboBufferPtrs getIndirectSsboBufferPtrsPreQuery(const GpuId& gpuId);

  void updatePostQuery(const GpuId& gpuId,
                       const QueryDataLayoutShPtr& vertLayoutPtr,
                       const QueryDataLayoutShPtr& ssboLayoutPtr);

  friend class SqlPolyQueryCacheMap;
};

class SqlQueryPolyDataTableJSON : public BaseQueryDataTable, public BaseQueryDataTableSQLJSON {
 public:
  SqlQueryPolyDataTableJSON(const QueryRendererContextShPtr& ctx,
                            const std::string& name,
                            const rapidjson::Value& obj,
                            const rapidjson::Pointer& objPath);
  ~SqlQueryPolyDataTableJSON();

  bool hasData() const final;
  bool hasAttribute(const std::string& attrName) const final;
  std::set<std::string> getAllAttrNames() const final;
  QueryBufferWkPtr getAttributeDataBuffer(const GpuId& gpuId, const std::string& attrName) final;
  std::map<GpuId, QueryBufferWkPtr> getAttributeDataBuffers(const std::string& attrName) final;
  SQLTypeInfo getAttributeTypeInfo(const std::string& attrName) const final;
  QueryDataType getAttributeType(const std::string& attrName) const final;
  ::Rendering::GL::Resources::GLBufferAttrType getAttributeGLType(const std::string& attrName) const final;
  ::Rendering::GL::Resources::GLBufferLayoutShPtr getAttributeGLDataLayout(const std::string& attrName) final;
  int numRows(const GpuId& gpuId) final;
  std::set<GpuId> getUsedGpuIds() const final;

  QueryPolyDataTableShPtr getPolyCacheTable() const {
    return std::dynamic_pointer_cast<BaseQueryPolyDataTable>(_sqlCache);
  }

  operator std::string() const final;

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
  bool _runQueryAndInitResources(bool isInitializing, const rapidjson::Value* dataObj = nullptr);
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
  QueryBufferWkPtr getAttributeDataBuffer(const GpuId& gpuId, const std::string& attrName) final;
  std::map<GpuId, QueryBufferWkPtr> getAttributeDataBuffers(const std::string& attrName) final;
  SQLTypeInfo getAttributeTypeInfo(const std::string& attrName) const final;
  QueryDataType getAttributeType(const std::string& attrName) const final;
  ::Rendering::GL::Resources::GLBufferAttrType getAttributeGLType(const std::string& attrName) const final;
  ::Rendering::GL::Resources::GLBufferLayoutShPtr getAttributeGLDataLayout(const std::string& attrName) final;
  DataColumnShPtr getColumn(const std::string& columnName);

  operator std::string() const final;

 private:
  DataTable::VboType _vboType;
  int _numRows;

  typedef boost::multi_index_container<
      DataColumnShPtr,
      boost::multi_index::indexed_by<boost::multi_index::random_access<>,

                                     // hashed on name
                                     boost::multi_index::hashed_unique<
                                         boost::multi_index::tag<DataColumn::ColumnName>,
                                         boost::multi_index::member<DataColumn, std::string, &DataColumn::columnName>>>>
      ColumnMap;

  typedef ColumnMap::index<DataColumn::ColumnName>::type ColumnMap_by_name;

  ColumnMap _columns;

  void _updateFromJSONObj(const rapidjson::Value& obj,
                          const rapidjson::Pointer& objPath,
                          const bool force = false) final;

  void _buildPolyRowsFromJSONObj(const rapidjson::Value& obj);
  void _buildPolyDataFromJSONObj(const rapidjson::Value& obj, const rapidjson::Pointer& objPath, bool buildIdColumn);

  void _readDataFromFile(const std::string& filename);

  DataColumnShPtr _getPolyDataColumn() const;

  void _initBuffers(BaseQueryPolyDataTable::PerGpuData& perGpuData) const;
  std::tuple<::Rendering::GL::Resources::GLBufferLayoutShPtr, std::unique_ptr<char[]>, size_t> _createVBOData() const;
  std::tuple<::Rendering::GL::Resources::GLShaderBlockLayoutShPtr, std::unique_ptr<char[]>, size_t> _createSSBOData()
      const;
  std::vector<::Rendering::GL::Resources::IndirectDrawVertexData> _createLineDrawData() const;
  std::vector<::Rendering::GL::Resources::IndirectDrawVertexData> _createPolyDrawData() const;
  std::vector<::Rendering::GL::Resources::IndirectDrawVertexData> _createBoundsDrawData() const;

  bool _initGpuResources(const RootCacheShPtr& qrmGpuCache) final;
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_DATA_QUERYPOLYDATATABLE_H_
