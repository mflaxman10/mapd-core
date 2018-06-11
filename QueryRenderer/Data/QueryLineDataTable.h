#ifndef QUERYRENDERER_DATA_QUERYLINEDATATABLE_H_
#define QUERYRENDERER_DATA_QUERYLINEDATATABLE_H_

#include "QueryDataTable.h"
#include <Rendering/Renderer/GL/Resources/Types.h>

namespace QueryRenderer {
class BaseQueryLineDataTable : public BaseQueryDataTable {
 public:
  static const std::string xcoordName;
  static const std::string ycoordName;

  BaseQueryLineDataTable(const RootCacheShPtr& qrmGpuCache, QueryDataTableType type)
      : BaseQueryDataTable(type, QueryDataTableBaseType::LINE) {}
  virtual ~BaseQueryLineDataTable() {}

  ::Rendering::GL::Resources::GLVertexBufferWkPtr getGLVertexBuffer(const GpuId& gpuId) const;
  ::Rendering::GL::Resources::GLIndexBufferWkPtr getGLIndexBuffer(const GpuId& gpuId) const;
  ::Rendering::GL::Resources::GLShaderStorageBufferWkPtr getGLShaderStorageBuffer(const GpuId& gpuId) const;
  ::Rendering::GL::Resources::GLIndirectDrawVertexBufferWkPtr getGLIndirectDrawVertexBuffer(const GpuId& gpuId) const;
  ::Rendering::GL::Resources::GLIndirectDrawIndexBufferWkPtr getGLIndirectDrawIndexBuffer(const GpuId& gpuId) const;

  bool isEmpty() const { return _perGpuData.empty(); }
  bool usesGpu(const GpuId& gpuId) const { return (_perGpuData.find(gpuId) != _perGpuData.end()); }
  std::set<GpuId> getUsedGpuIds() const final;

  LineTableByteData getLineBufferByteData(const GpuId& gpuId) const;
  LineTableDataInfo getLineBufferData(const GpuId& gpuId) const;

  void _cleanupGpuResources();

  BaseQueryLineDataTable& operator=(const BaseQueryLineDataTable& rhs);

 protected:
  struct PerGpuData : public BasePerGpuData {
    QueryVertexBufferShPtr vbo;
    QueryIndexBufferShPtr ibo;
    QueryShaderStorageBufferShPtr ssbo;
    QueryIndirectVboShPtr indvbo;
    QueryIndirectIboShPtr indibo;

    PerGpuData() : BasePerGpuData(), vbo(nullptr), ibo(nullptr), ssbo(nullptr), indvbo(nullptr), indibo(nullptr) {}

    explicit PerGpuData(const RootPerGpuDataShPtr& rootData,
                        const QueryVertexBufferShPtr& vbo = nullptr,
                        const QueryIndexBufferShPtr& ibo = nullptr,
                        const QueryShaderStorageBufferShPtr& ssbo = nullptr,
                        const QueryIndirectVboShPtr& indvbo = nullptr,
                        const QueryIndirectIboShPtr& indibo = nullptr)
        : BasePerGpuData(rootData), vbo(vbo), ibo(ibo), ssbo(ssbo), indvbo(indvbo), indibo(indibo) {}

    explicit PerGpuData(const BasePerGpuData& data,
                        const QueryVertexBufferShPtr& vbo = nullptr,
                        const QueryIndexBufferShPtr& ibo = nullptr,
                        const QueryShaderStorageBufferShPtr& ssbo = nullptr,
                        const QueryIndirectVboShPtr& indvbo = nullptr,
                        const QueryIndirectIboShPtr& indibo = nullptr)
        : BasePerGpuData(data), vbo(vbo), ibo(ibo), ssbo(ssbo), indvbo(indvbo), indibo(indibo) {}

    PerGpuData(const PerGpuData& data)
        : BasePerGpuData(data),
          vbo(data.vbo),
          ibo(data.ibo),
          ssbo(data.ssbo),
          indvbo(data.indvbo),
          indibo(data.indibo) {}

    PerGpuData(PerGpuData&& data)
        : BasePerGpuData(std::move(data)),
          vbo(std::move(data.vbo)),
          ibo(std::move(data.ibo)),
          ssbo(std::move(data.ssbo)),
          indvbo(std::move(data.indvbo)),
          indibo(std::move(data.indibo)) {}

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

  void _initGpuResourcesFromBuffers(const RootCacheShPtr& qrmGpuCache,
                                    const QueryDataLayoutShPtr& layoutPtr = nullptr,
                                    bool use_index_buffer = false,
                                    const std::string& lineTableName = "");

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

  static ::QueryRenderer::QueryDataLayout::LayoutType SetVertexLayout(const rapidjson::Value& format_obj_value);

  struct LineVertexQueryTargetInfo {
    std::unordered_map<unsigned int, ::QueryRenderer::SqlQueryLineJSONParser::LineVertexColumnInfo> vertex_target_map;
    // Separate query targets by rendering buffer
    std::vector<unsigned int> primary_vertex_query_indices;
    std::vector<unsigned int> secondary_vertex_query_indices;
  };  // TODO(adb): pass this by ref?

  static LineVertexQueryTargetInfo SetVertexQueryTargets(
      const rapidjson::Value& format_obj_value,
      const std::unordered_map<std::string, unsigned int>& query_column_indices,
      const ::QueryRenderer::QueryDataLayout::LayoutType vertex_layout);
};

class SqlQueryLineDataTableJSON : public BaseQueryLineDataTable, public BaseQueryDataTableSQLJSON {
 public:
  SqlQueryLineDataTableJSON(const QueryRendererContextShPtr& ctx,
                            const std::string& name,
                            const rapidjson::Value& obj,
                            const rapidjson::Pointer& objPath);
  ~SqlQueryLineDataTableJSON();

  bool hasData() const final;
  bool hasAttribute(const std::string& attrName) const final;
  bool hasAttributeFromLayout(const std::string& attrName,
                              const QueryDataLayoutShPtr& vertLayout = nullptr,
                              const QueryDataLayoutShPtr& ssboLayout = nullptr) const;
  std::set<std::string> getAllAttrNames() const final;
  std::set<std::string> getAllAttrNamesFromLayout(const QueryDataLayoutShPtr& vboLayout,
                                                  const QueryDataLayoutShPtr& ssboLayout) const;
  QueryBufferWkPtr getAttributeDataBuffer(const GpuId& gpuId, const std::string& attrName) final;
  QueryBufferWkPtr getAttributeDataBufferFromLayout(const GpuId& gpuId,
                                                    const std::string& attrName,
                                                    const QueryDataLayoutShPtr& vboLayout,
                                                    const QueryDataLayoutShPtr& ssboLayout);
  std::map<GpuId, QueryBufferWkPtr> getAttributeDataBuffers(const std::string& attrName) final;
  std::map<GpuId, QueryBufferWkPtr> getAttributeDataBuffersFromLayout(const std::string& attrName,
                                                                      const QueryDataLayoutShPtr& vboLayout,
                                                                      const QueryDataLayoutShPtr& ssboLayout);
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
  ::Rendering::GL::Resources::GLBufferAttrType getAttributeTypeGLFromLayout(
      const std::string& attrName,
      const QueryDataLayoutShPtr& vboLayout = nullptr,
      const QueryDataLayoutShPtr& ssboLayout = nullptr) const;
  int numRows(const GpuId& gpuId) final;
  QueryDataLayoutShPtr getVboQueryDataLayout() const final;
  QueryDataLayoutShPtr getSsboQueryDataLayout() const final;

  operator std::string() const final;

 protected:
  std::string _printInfo(bool useClassSuffix = false) const;

 private:
  bool _justInitialized;
  bool _layoutChanged;

  bool _isInternalCacheUpToDate() final;
  void _updateFromJSONObj(const rapidjson::Value& obj,
                          const rapidjson::Pointer& objPath,
                          const bool force = false) final;
  bool _runQueryAndInitResources(const RootCacheShPtr& qrmPerGpuDataPtr,
                                 bool isInitializing,
                                 const rapidjson::Value* dataObj = nullptr);
  bool _initGpuResources(const RootCacheShPtr& qrmPerGpuDataPtr) final;
};

class LineDataTable : public BaseQueryLineDataTable, public BaseQueryDataTableJSON {
 public:
  static std::string defaultLineDataColumnName;

  LineDataTable(const QueryRendererContextShPtr& ctx,
                const std::string& name,
                const rapidjson::Value& obj,
                const rapidjson::Pointer& objPath,
                QueryDataTableType type,
                bool buildIdColumn = false,
                DataTable::VboType vboType = DataTable::VboType::SEQUENTIAL);
  ~LineDataTable();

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
  int _numVerts;
  int _numLineSegments;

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
  void _buildLineRowsFromJSONObj(const rapidjson::Value& obj);
  void _buildLineDataFromJSONObj(const rapidjson::Value& obj, const rapidjson::Pointer& objPath, bool buildIdColumn);

  DataColumnShPtr _getLineDataColumn() const;

  void _initBuffers(BaseQueryLineDataTable::PerGpuData& perGpuData) const;
  std::tuple<::Rendering::GL::Resources::GLBufferLayoutShPtr, std::unique_ptr<char[]>, size_t> _createVBOData() const;
  std::tuple<::Rendering::GL::Resources::GLShaderBlockLayoutShPtr, std::unique_ptr<char[]>, size_t> _createSSBOData()
      const;
  std::vector<unsigned int> _createIBOData() const;
  std::vector<::Rendering::GL::Resources::IndirectDrawVertexData> _createLineVertexData() const;
  std::vector<::Rendering::GL::Resources::IndirectDrawIndexData> _createLineIndexData() const;

  bool _initGpuResources(const RootCacheShPtr& qrmGpuCache) final;
};

};  // namespace QueryRenderer

#endif  // QUERYRENDERER_DATA_QUERYLINEDATATABLE_H_
