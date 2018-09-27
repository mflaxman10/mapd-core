#ifndef QUERYRENDERER_QUERYDATATABLE_H_
#define QUERYRENDERER_QUERYDATATABLE_H_

#include <Rendering/DeviceContext.h>
#include <Rendering/Renderer/GL/Resources/GLVertexBuffer.h>
#include <Rendering/Renderer/GL/Resources/Types.h>

#include "../PerGpuData.h"
#include "../Utils/RapidJSONUtils.h"
#include "BaseQueryDataTable.h"
#include "Types.h"

#include <boost/lexical_cast.hpp>
#include <boost/multi_index/hashed_index.hpp>
#include <boost/multi_index/member.hpp>
#include <boost/multi_index/random_access_index.hpp>
#include <boost/multi_index_container.hpp>

#include <map>

#include "rapidjson/document.h"
#include "rapidjson/pointer.h"

namespace QueryRenderer {

class BaseQueryDataTableVBO : public BaseQueryDataTable {
 public:
  BaseQueryDataTableVBO(const RootCacheShPtr& qrmGpuCache, QueryDataTableType type)
      : BaseQueryDataTable(type, QueryDataTableBaseType::BASIC_VBO) {}

  virtual ~BaseQueryDataTableVBO() {}

  std::set<GpuId> getUsedGpuIds() const final;

 protected:
  struct PerGpuData : public BasePerGpuData {
    QueryVertexBufferShPtr vbo;

    PerGpuData() : BasePerGpuData(), vbo(nullptr) {}
    explicit PerGpuData(const RootPerGpuDataShPtr& rootData,
                        const QueryVertexBufferShPtr& vbo = nullptr)
        : BasePerGpuData(rootData), vbo(vbo) {}
    explicit PerGpuData(const BasePerGpuData& data,
                        const QueryVertexBufferShPtr& vbo = nullptr)
        : BasePerGpuData(data), vbo(vbo) {}
    explicit PerGpuData(const PerGpuData& data) : BasePerGpuData(data), vbo(data.vbo) {}
    explicit PerGpuData(PerGpuData&& data)
        : BasePerGpuData(std::move(data)), vbo(std::move(data.vbo)) {}

    ~PerGpuData() {
      // TODO(scb) yes this is slightly obnoxious for now, but need to get context binding
      // working through a single RAII class. More localized refactors to come later
      ::Rendering::DeviceContext::ContextGuard ctx_guard(getDeviceContextShPtr().get(),
                                                         false);
    }
  };
  typedef std::map<GpuId, PerGpuData> PerGpuDataMap;

  mutable PerGpuDataMap _perGpuData;

  std::string _printInfo() const;

  void _initGpuResourcesFromBuffers(const RootCacheShPtr& qrmGpuCache,
                                    const QueryDataLayoutShPtr& layoutPtr = nullptr);

 private:
  friend class QueryRendererContext;
};

class SqlQueryDataTableJSON : public BaseQueryDataTableVBO,
                              public BaseQueryDataTableSQLJSON {
 public:
  SqlQueryDataTableJSON(const QueryRendererContextShPtr& ctx,
                        const std::string& name,
                        const rapidjson::Value& obj,
                        const rapidjson::Pointer& objPath);
  ~SqlQueryDataTableJSON() {}

  bool hasData() const final;
  bool hasAttribute(const std::string& attrName) const final;
  std::set<std::string> getAllAttrNames() const final;
  QueryBufferWkPtr getAttributeDataBuffer(const GpuId& gpuId,
                                          const std::string& attrName) final;
  std::map<GpuId, QueryBufferWkPtr> getAttributeDataBuffers(
      const std::string& attrName) final;
  SQLTypeInfo getAttributeTypeInfo(const std::string& attrName) const final;
  QueryDataType getAttributeType(const std::string& attrName) const final;
  ::Rendering::GL::GLBufferAttrType getAttributeGLType(
      const std::string& attrName) const final;
  ::Rendering::GL::GLBufferLayoutShPtr getAttributeGLDataLayout(
      const std::string& attrName) final;

  int numRows(const GpuId& gpuId) final;
  bool hasLayoutChanged(const GpuId* gpuId = nullptr) const { return _layoutChanged; }
  bool hasLayoutOffsetChanged(const GpuId* gpuId = nullptr) const;

  QueryDataLayoutShPtr getVboQueryDataLayout() const final;

  operator std::string() const final;

 protected:
  std::string _printInfo(bool useClassSuffix = false) const;

 private:
  bool _justInitialized;
  std::map<GpuId, std::pair<size_t, bool>> _currBufOffsetBytes;
  bool _layoutOffsetChanged, _layoutChanged;

  bool _isInternalCacheUpToDate() final;
  void _updateFromJSONObj(const rapidjson::Value& obj,
                          const rapidjson::Pointer& objPath,
                          const bool force = false) final;
  bool _runQueryAndInitResources(const RootCacheShPtr& qrmPerGpuDataPtr,
                                 const bool isInitializing,
                                 const rapidjson::Value* dataObj = nullptr);
  bool _initGpuResources(const RootCacheShPtr& qrmPerGpuDataPtr) final;
};

struct TypelessColumnData {
  void* data;
  size_t numItems;
  size_t numBytesPerItem;
};

class DataColumn {
 public:
  enum class InitType { ROW_MAJOR = 0, COLUMN_MAJOR };

  std::string columnName;

  explicit DataColumn(const std::string& name) : columnName(name) {}
  virtual ~DataColumn() {}

  virtual int size() = 0;

  virtual QueryDataType getColumnType() = 0;
  virtual TypelessColumnData getTypelessColumnData() = 0;
  virtual void push_back(const std::string& val) = 0;

  // for multi_index_container tag
  struct ColumnName {};
};

typedef std::unique_ptr<DataColumn> DataColumnUqPtr;
typedef std::shared_ptr<DataColumn> DataColumnShPtr;

template <typename T>
class TDataColumn : public DataColumn {
 public:
  TDataColumn(const std::string& name, int size = 0)
      : DataColumn(name), _columnDataPtr(new std::vector<T>(size)) {}
  TDataColumn(const std::string& name,
              const rapidjson::Value& dataArrayObj,
              InitType initType)
      : DataColumn(name), _columnDataPtr(new std::vector<T>()) {
    if (initType == DataColumn::InitType::ROW_MAJOR) {
      _initFromRowMajorJSONObj(dataArrayObj);
    } else {
      _initFromColMajorJSONObj(dataArrayObj);
    }
  }
  ~TDataColumn() {}

  T& operator[](unsigned int i) { return (*_columnDataPtr)[i]; }

  void push_back(const std::string& val) {
    // TODO(croot): this would throw a boost::bad_lexical_cast error
    // if the conversion can't be done.. I may need to throw
    // a MapD-compliant exception
    _columnDataPtr->push_back(boost::lexical_cast<T>(val));
  }

  QueryDataType getColumnType() {
    return TypeToQueryDataTypeSelector<T>::getQueryDataType();
  }

  std::shared_ptr<std::vector<T>> getColumnData() { return _columnDataPtr; }
  TypelessColumnData getTypelessColumnData() {
    return TypelessColumnData(
        {static_cast<void*>(&(*_columnDataPtr)[0]), _columnDataPtr->size(), sizeof(T)});
  };

  std::pair<T, T> getExtrema() {
    auto result = std::minmax_element(_columnDataPtr->begin(), _columnDataPtr->end());

    RUNTIME_EX_ASSERT(
        result.first != _columnDataPtr->end() && result.second != _columnDataPtr->end(),
        std::string(*this) + " getExtrema(): cannot find the extrema of the column.");

    return std::make_pair(*result.first, *result.second);
  }

  int size() { return _columnDataPtr->size(); }

  operator std::string() const {
    return "TDataColumn<" + std::string(typeid(T).name()) +
           ">(column name: " + columnName + ")";
  }

 private:
  std::shared_ptr<std::vector<T>> _columnDataPtr;

  void _initFromRowMajorJSONObj(const rapidjson::Value& dataArrayObj) {
    RUNTIME_EX_ASSERT(dataArrayObj.IsArray(),
                      RapidJSONUtils::getJsonParseErrorStr(
                          dataArrayObj, "Row-major data object is not an array."));

    rapidjson::Value::ConstValueIterator vitr;
    rapidjson::Value::ConstMemberIterator mitr;

    for (vitr = dataArrayObj.Begin(); vitr != dataArrayObj.End(); ++vitr) {
      RUNTIME_EX_ASSERT(
          vitr->IsObject(),
          RapidJSONUtils::getJsonParseErrorStr(
              dataArrayObj,
              "Item " + std::to_string(vitr - dataArrayObj.Begin()) +
                  "in data array must be an object for row-major-defined data."));
      RUNTIME_EX_ASSERT(
          (mitr = vitr->FindMember(columnName.c_str())) != vitr->MemberEnd(),
          RapidJSONUtils::getJsonParseErrorStr(
              *vitr,
              "column \"" + columnName +
                  "\" does not exist in row-major-defined data item " +
                  std::to_string(vitr - dataArrayObj.Begin())));

      _columnDataPtr->push_back(RapidJSONUtils::getNumValFromJSONObj<T>(mitr->value));
    }
  }

  void _initFromColMajorJSONObj(const rapidjson::Value& dataArrayObj) {
    THROW_RUNTIME_EX("Column-major data is not yet supported.");
  }
};

template <>
void TDataColumn<::Rendering::Colors::ColorRGBA>::push_back(const std::string& val);

template <>
void TDataColumn<::Rendering::Colors::ColorRGBA>::_initFromRowMajorJSONObj(
    const rapidjson::Value& dataArrayObj);

template <>
void TDataColumn<::Rendering::Colors::ColorHSL>::push_back(const std::string& val);

template <>
void TDataColumn<::Rendering::Colors::ColorHSL>::_initFromRowMajorJSONObj(
    const rapidjson::Value& dataArrayObj);

template <>
void TDataColumn<::Rendering::Colors::ColorLAB>::push_back(const std::string& val);

template <>
void TDataColumn<::Rendering::Colors::ColorLAB>::_initFromRowMajorJSONObj(
    const rapidjson::Value& dataArrayObj);

template <>
void TDataColumn<::Rendering::Colors::ColorHCL>::push_back(const std::string& val);

template <>
void TDataColumn<::Rendering::Colors::ColorHCL>::_initFromRowMajorJSONObj(
    const rapidjson::Value& dataArrayObj);

class DataTable : public BaseQueryDataTableVBO, public BaseQueryDataTableJSON {
 public:
  enum class VboType { SEQUENTIAL = 0, INTERLEAVED, INDIVIDUAL };
  static const std::string defaultIdColumnName;

  static DataColumnUqPtr createDataColumnFromRowMajorObj(
      const std::string& columnName,
      const rapidjson::Value& rowItem,
      const rapidjson::Value& dataArray);

  static DataColumnUqPtr createColorDataColumnFromRowMajorObj(
      const std::string& columnName,
      const rapidjson::Value& rowItem,
      const rapidjson::Value& dataArray);

  DataTable(const QueryRendererContextShPtr& ctx,
            const std::string& name,
            const rapidjson::Value& obj,
            const rapidjson::Pointer& objPath,
            QueryDataTableType type,
            bool buildIdColumn = false,
            VboType vboType = VboType::SEQUENTIAL);
  ~DataTable() {}

  template <typename C1, typename C2>
  std::pair<C1, C2> getExtrema(const std::string& column);

  bool hasData() const final;
  bool hasAttribute(const std::string& attrName) const final {
    const auto& nameLookup = _columns.get<DataColumn::ColumnName>();
    return (nameLookup.find(attrName) != nameLookup.end());
  }

  std::set<std::string> getAllAttrNames() const final;
  SQLTypeInfo getAttributeTypeInfo(const std::string& attrName) const final;
  QueryDataType getAttributeType(const std::string& attrName) const final;
  ::Rendering::GL::GLBufferAttrType getAttributeGLType(
      const std::string& attrName) const final;
  ::Rendering::GL::GLBufferLayoutShPtr getAttributeGLDataLayout(
      const std::string& attrName) final;
  DataColumnShPtr getColumn(const std::string& columnName);

  QueryBufferWkPtr getAttributeDataBuffer(const GpuId& gpuId,
                                          const std::string& attrName) final;
  std::map<GpuId, QueryBufferWkPtr> getAttributeDataBuffers(
      const std::string& attrName) final;

  int numRows(const GpuId& gpuId) final { return _numRows; }

  operator std::string() const final;

 private:
  VboType _vboType;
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
  void _buildColumnsFromJSONObj(const rapidjson::Value& obj,
                                const rapidjson::Pointer& objPath,
                                bool buildIdColumn);
  void _populateColumnsFromJSONObj(const rapidjson::Value& obj);
  void _readDataFromFile(const std::string& filename);
  void _readFromCsvFile(const std::string& filename);

  void _initBuffers(BaseQueryDataTableVBO::PerGpuData& perGpuData) const;
  std::pair<::Rendering::GL::GLBufferLayoutShPtr,
            std::pair<std::unique_ptr<char[]>, size_t>>
  _createVBOData() const;

  bool _initGpuResources(const RootCacheShPtr& qrmPerGpuDataPtr) final;
};

typedef std::unique_ptr<DataTable> DataTableUqPtr;
typedef std::shared_ptr<DataTable> DataTableShPtr;

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_QUERYDATATABLE_H_
