#ifndef QUERYRENDERER_QUERYDATATABLE_H_
#define QUERYRENDERER_QUERYDATATABLE_H_

#include <GfxDriver/DeviceContext.h>
#include <GfxDriver/Drivers/GL/Resources/GLVertexBuffer.h>
#include <GfxDriver/Drivers/GL/Resources/Types.h>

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
  BaseQueryDataTableVBO(QueryDataTableType type)
      : BaseQueryDataTable(type, QueryDataTableBaseType::BASIC_VBO) {}

  virtual ~BaseQueryDataTableVBO() {}

  std::set<GpuId> getUsedGpuIds() const final;

 protected:
  class PerGpuData : public BasePerGpuData {
   public:
    QueryVertexBufferShPtr vbo;

    explicit PerGpuData(RootPerGpuData& rootData, QueryVertexBufferShPtr vbo = nullptr)
        : BasePerGpuData(rootData), vbo(vbo) {}

    ~PerGpuData() {
      // TODO(scb) explcit resource destruction
      ::GfxDriver::DeviceContext::ContextGuard ctx_guard(&getDeviceContext(), false);
    }
  };
  typedef std::map<GpuId, PerGpuData> PerGpuDataMap;

  mutable PerGpuDataMap _perGpuData;

  void _initGpuResourcesFromBuffers(const RootCache& qrmGpuCache,
                                    const QueryDataLayoutShPtr& layoutPtr = nullptr);

 private:
  friend class QueryRendererContext;
};

class SqlQueryDataTableJSON : public BaseQueryDataTableVBO,
                              public BaseQueryDataTableSQLJSON {
 public:
  SqlQueryDataTableJSON(const QueryRendererContextShPtr& ctx,
                        const std::string& name,
                        const JSONLocation& json_loc);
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
  ::GfxDriver::GL::GLBufferAttrType getAttributeGLType(
      const std::string& attrName) const final;
  ::GfxDriver::GL::GLBufferLayoutShPtr getAttributeGLDataLayout(
      const std::string& attrName) final;

  int numRows(const GpuId& gpuId) final;
  bool hasLayoutChanged(const GpuId* gpuId = nullptr) const { return _layoutChanged; }
  bool hasLayoutOffsetChanged(const GpuId* gpuId = nullptr) const;

  QueryDataLayoutShPtr getVboQueryDataLayout() const final;

 private:
  bool _justInitialized;
  std::map<GpuId, std::pair<size_t, bool>> _currBufOffsetBytes;
  bool _layoutOffsetChanged, _layoutChanged;

  bool _isInternalCacheUpToDate() final;
  void _updateFromJSONObj(const JSONLocation& json_loc, const bool force = false) final;
  bool _runQueryAndInitResources(const RootCache& qrmGpuCache,
                                 const bool isInitializing,
                                 const JSONLocation* json_loc = nullptr);
  bool _initGpuResources(const RootCache& qrmGpuCache) final;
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
  TDataColumn(const std::string& name, const JSONLocation& json_loc, InitType initType)
      : DataColumn(name), _columnDataPtr(new std::vector<T>()) {
    if (initType == DataColumn::InitType::ROW_MAJOR) {
      _initFromRowMajorJSONObj(json_loc);
    } else {
      _initFromColMajorJSONObj(json_loc);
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

  void _initFromRowMajorJSONObj(const JSONLocation& json_loc) {
    RUNTIME_EX_ASSERT(
        json_loc.isArray(),
        RapidJSONUtils::getJsonParseErrorStr(json_loc.getValueRef(),
                                             "Row-major data object is not an array."));

    for (size_t i = 0; i < json_loc.size(); ++i) {
      const auto array_item_loc = json_loc[i];
      RUNTIME_EX_ASSERT(
          array_item_loc.isObject(),
          RapidJSONUtils::getJsonParseErrorStr(
              array_item_loc.getValueRef(),
              "Item " + std::to_string(i) +
                  "in data array must be an object for row-major-defined data."));
      const auto column_loc = array_item_loc.getMember(columnName);
      RUNTIME_EX_ASSERT(column_loc.isValid(),
                        RapidJSONUtils::getJsonParseErrorStr(
                            array_item_loc.getValueRef(),
                            "column \"" + columnName +
                                "\" does not exist in row-major-defined data item " +
                                std::to_string(i)));

      _columnDataPtr->push_back(
          RapidJSONUtils::getNumValFromJSONObj<T>(column_loc.getValueRef()));
    }
  }

  void _initFromColMajorJSONObj(const JSONLocation& json_loc) {
    THROW_RUNTIME_EX("Column-major data is not yet supported.");
  }
};

template <>
void TDataColumn<::GfxDriver::Colors::ColorRGBA>::push_back(const std::string& val);

template <>
void TDataColumn<::GfxDriver::Colors::ColorRGBA>::_initFromRowMajorJSONObj(
    const JSONLocation& json_loc);

template <>
void TDataColumn<::GfxDriver::Colors::ColorHSL>::push_back(const std::string& val);

template <>
void TDataColumn<::GfxDriver::Colors::ColorHSL>::_initFromRowMajorJSONObj(
    const JSONLocation& json_loc);

template <>
void TDataColumn<::GfxDriver::Colors::ColorLAB>::push_back(const std::string& val);

template <>
void TDataColumn<::GfxDriver::Colors::ColorLAB>::_initFromRowMajorJSONObj(
    const JSONLocation& json_loc);

template <>
void TDataColumn<::GfxDriver::Colors::ColorHCL>::push_back(const std::string& val);

template <>
void TDataColumn<::GfxDriver::Colors::ColorHCL>::_initFromRowMajorJSONObj(
    const JSONLocation& json_loc);

class DataTable : public BaseQueryDataTableVBO, public BaseQueryDataTableJSON {
 public:
  enum class VboType { SEQUENTIAL = 0, INTERLEAVED, INDIVIDUAL };
  static const std::string defaultIdColumnName;

  static DataColumnUqPtr createDataColumnFromRowMajorObj(const std::string& columnName,
                                                         const JSONLocation& row_item_loc,
                                                         const JSONLocation& array_loc);

  static DataColumnUqPtr createColorDataColumnFromRowMajorObj(
      const std::string& columnName,
      const JSONLocation& row_item_loc,
      const JSONLocation& array_loc);

  DataTable(const QueryRendererContextShPtr& ctx,
            const std::string& name,
            const JSONLocation& json_loc,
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
  ::GfxDriver::GL::GLBufferAttrType getAttributeGLType(
      const std::string& attrName) const final;
  ::GfxDriver::GL::GLBufferLayoutShPtr getAttributeGLDataLayout(
      const std::string& attrName) final;
  DataColumnShPtr getColumn(const std::string& columnName);

  QueryBufferWkPtr getAttributeDataBuffer(const GpuId& gpuId,
                                          const std::string& attrName) final;
  std::map<GpuId, QueryBufferWkPtr> getAttributeDataBuffers(
      const std::string& attrName) final;

  int numRows(const GpuId& gpuId) final { return _numRows; }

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

  void _updateFromJSONObj(const JSONLocation& json_loc, const bool force = false) final;
  void _buildColumnsFromJSONObj(const JSONLocation& json_loc, bool buildIdColumn);
  void _populateColumnsFromJSONObj(const JSONLocation& json_loc);
  void _readDataFromFile(const std::string& filename);
  void _readFromCsvFile(const std::string& filename);

  void _initBuffers(BaseQueryDataTableVBO::PerGpuData& perGpuData) const;
  std::pair<::GfxDriver::GL::GLBufferLayoutShPtr,
            std::pair<std::unique_ptr<char[]>, size_t>>
  _createVBOData() const;

  bool _initGpuResources(const RootCache& qrmGpuCache) final;
};

typedef std::unique_ptr<DataTable> DataTableUqPtr;
typedef std::shared_ptr<DataTable> DataTableShPtr;

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_QUERYDATATABLE_H_
