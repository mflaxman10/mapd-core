#pragma once

#include "QueryRenderer/Data/BaseQueryDataTable.h"

#include <map>

#include <rapidjson/document.h>
#include <rapidjson/pointer.h>

#include <boost/lexical_cast.hpp>
#include <boost/multi_index/hashed_index.hpp>
#include <boost/multi_index/member.hpp>
#include <boost/multi_index/random_access_index.hpp>
#include <boost/multi_index_container.hpp>

#include "GfxDriver/DeviceContext.h"
#include "GfxDriver/Resources/VertexBuffer.h"
#include "QueryRenderer/Data/Types.h"
#include "QueryRenderer/PerGpuData.h"
#include "QueryRenderer/Utils/RapidJSONUtils.h"

namespace QueryRenderer {

class BaseQueryDataTableVBO : public BaseQueryDataTable {
 public:
  BaseQueryDataTableVBO(DataInputFormat input_format)
      : BaseQueryDataTable(input_format, DataOutputFormat::kRows) {}

  ~BaseQueryDataTableVBO() override {}

  std::vector<GpuId> getUsedGpuIds() const final;

 protected:
  class PerGpuData : public BasePerGpuData {
   public:
    QueryVertexBufferShPtr vbo;

    explicit PerGpuData(RootPerGpuData& root_data, QueryVertexBufferShPtr vbo = nullptr)
        : BasePerGpuData(root_data), vbo(vbo) {}

    ~PerGpuData() override {
      // TODO(scb) explcit resource destruction
      gfx::DeviceContext::ContextGuard ctx_guard(&getDeviceContext(), false);
    }
  };

  // Using std::map ensures GpuIds are sorted when returning the vector from
  // getUsedGpuIds. If this changes to an unordered container, the vector should be sorted
  // to allow faster searches
  using PerGpuDataMap = std::map<GpuId, PerGpuData>;

  mutable PerGpuDataMap per_gpu_data_;

  void initGpuResourcesFromBuffers(const GlobalRenderContext& global_ctx,
                                   const QueryDataLayoutShPtr& layout = nullptr);

 private:
  friend class QueryRendererContext;
};

class SqlQueryDataTableJSON : public BaseQueryDataTableVBO,
                              public BaseQueryDataTableSQLJSON {
 public:
  SqlQueryDataTableJSON(QueryRendererContext& ctx,
                        const std::string& name,
                        const JSONLocation& json_loc);
  ~SqlQueryDataTableJSON() override {}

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

 private:
  bool just_initialized_;
  std::map<GpuId, size_t> curr_buf_offset_bytes_;

  bool isInternalCacheUpToDate() final;
  void updateFromJSONObjInternal(const JSONLocation& json_loc,
                                 const bool force_update = false) final;
  bool runQueryAndInitResources(const GlobalRenderContext& global_ctx,
                                const bool is_initializing,
                                const JSONLocation* json_loc = nullptr);
  bool initGpuResources(const GlobalRenderContext& global_ctx) final;
};

struct TypelessColumnData {
  void* data;
  size_t num_items;
  size_t num_bytes_per_item;
};

class DataColumn {
 public:
  enum class InitType { ROW_MAJOR = 0, COLUMN_MAJOR };

  std::string column_name;

  explicit DataColumn(const std::string& name) : column_name(name) {}
  virtual ~DataColumn() {}

  virtual int size() = 0;

  virtual QueryDataType getColumnType() = 0;
  virtual TypelessColumnData getTypelessColumnData() = 0;
  virtual void push_back(const std::string& val) = 0;

  // for multi_index_container tag
  struct ColumnName {};
};

using DataColumnUqPtr = std::unique_ptr<DataColumn>;
using DataColumnShPtr = std::shared_ptr<DataColumn>;

template <typename T>
class TDataColumn : public DataColumn {
 public:
  TDataColumn(const std::string& name, int size = 0)
      : DataColumn(name), column_data_(new std::vector<T>(size)) {}
  TDataColumn(const std::string& name, const JSONLocation& json_loc, InitType init_type)
      : DataColumn(name), column_data_(new std::vector<T>()) {
    if (init_type == DataColumn::InitType::ROW_MAJOR) {
      initFromRowMajorJSONObj(json_loc);
    } else {
      initFromColMajorJSONObj(json_loc);
    }
  }
  ~TDataColumn() override {}

  T& operator[](unsigned int i) { return (*column_data_)[i]; }

  void push_back(const std::string& val) override {
    // TODO(croot): this would throw a boost::bad_lexical_cast error
    // if the conversion can't be done.. I may need to throw
    // a MapD-compliant exception
    column_data_->push_back(boost::lexical_cast<T>(val));
  }

  QueryDataType getColumnType() override {
    return TypeToQueryDataTypeSelector<T>::getQueryDataType();
  }

  std::shared_ptr<std::vector<T>> getColumnData() { return column_data_; }
  TypelessColumnData getTypelessColumnData() override {
    return TypelessColumnData(
        {static_cast<void*>(&(*column_data_)[0]), column_data_->size(), sizeof(T)});
  };

  std::pair<T, T> getExtrema() {
    auto result = std::minmax_element(column_data_->begin(), column_data_->end());

    RUNTIME_EX_ASSERT(
        result.first != column_data_->end() && result.second != column_data_->end(),
        std::string(*this) + " getExtrema(): cannot find the extrema of the column.");

    return std::make_pair(*result.first, *result.second);
  }

  int size() override { return column_data_->size(); }

  operator std::string() const {
    return "TDataColumn<" + std::string(typeid(T).name()) +
           ">(column name: " + column_name + ")";
  }

 private:
  std::shared_ptr<std::vector<T>> column_data_;

  void initFromRowMajorJSONObj(const JSONLocation& json_loc) {
    RUNTIME_EX_ASSERT(json_loc.isArray(),
                      RapidJSONUtils::createJsonParseError(
                          json_loc, "Row-major data object is not an array."));

    for (size_t i = 0; i < json_loc.size(); ++i) {
      const auto array_item_loc = json_loc[i];
      RUNTIME_EX_ASSERT(
          array_item_loc.isObject(),
          RapidJSONUtils::createJsonParseError(
              array_item_loc,
              "Item " + std::to_string(i) +
                  "in data array must be an object for row-major-defined data."));
      const auto column_loc = array_item_loc.getMember(column_name);
      RUNTIME_EX_ASSERT(column_loc.isValid(),
                        RapidJSONUtils::createJsonParseError(
                            array_item_loc,
                            "column \"" + column_name +
                                "\" does not exist in row-major-defined data item " +
                                std::to_string(i)));

      column_data_->push_back(RapidJSONUtils::getNumValFromJSONObj<T>(column_loc));
    }
  }

  void initFromColMajorJSONObj(const JSONLocation& json_loc) {
    THROW_RUNTIME_EX("Column-major data is not yet supported.");
  }
};

template <>
void TDataColumn<gfx::ColorRGBA>::push_back(const std::string& val);

template <>
void TDataColumn<gfx::ColorRGBA>::initFromRowMajorJSONObj(const JSONLocation& json_loc);

template <>
void TDataColumn<gfx::ColorHSL>::push_back(const std::string& val);

template <>
void TDataColumn<gfx::ColorHSL>::initFromRowMajorJSONObj(const JSONLocation& json_loc);

template <>
void TDataColumn<gfx::ColorLAB>::push_back(const std::string& val);

template <>
void TDataColumn<gfx::ColorLAB>::initFromRowMajorJSONObj(const JSONLocation& json_loc);

template <>
void TDataColumn<gfx::ColorHCL>::push_back(const std::string& val);

template <>
void TDataColumn<gfx::ColorHCL>::initFromRowMajorJSONObj(const JSONLocation& json_loc);

class DataTable : public BaseQueryDataTableVBO, public BaseQueryDataTableJSON {
 public:
  enum class VboType { SEQUENTIAL = 0, INTERLEAVED, INDIVIDUAL };
  static const std::string kDefaultIdColumnName;

  static DataColumnUqPtr createDataColumnFromRowMajorObj(const std::string& column_name,
                                                         const JSONLocation& row_item_loc,
                                                         const JSONLocation& array_loc);

  static DataColumnUqPtr createColorDataColumnFromRowMajorObj(
      const std::string& column_name,
      const JSONLocation& row_item_loc,
      const JSONLocation& array_loc);

  DataTable(QueryRendererContext& ctx,
            const std::string& name,
            const JSONLocation& json_loc,
            DataInputFormat input_format,
            bool build_id_column = false,
            VboType vbo_type = VboType::SEQUENTIAL);
  ~DataTable() override {}

  template <typename C1, typename C2>
  std::pair<C1, C2> getExtrema(const std::string& column);

  bool hasData() const final;
  bool hasAttribute(const std::string& attr_name) const final {
    auto const& name_lookup = columns_.get<DataColumn::ColumnName>();
    return (name_lookup.find(attr_name) != name_lookup.end());
  }

  std::set<std::string> getAllAttrNames() const final;
  SQLTypeInfo getAttributeTypeInfo(const std::string& attr_name) const final;
  QueryDataType getAttributeType(const std::string& attr_name) const final;
  gfx::BufferAttrType getAttributeGLType(const std::string& attr_name) const final;
  gfx::BufferLayoutShPtr getAttributeGLDataLayout(const std::string& attr_name) final;
  DataColumnShPtr getColumn(const std::string& column_name);

  QueryLayoutBufferWkPtr getAttributeDataBuffer(const GpuId gpu_id,
                                                const std::string& attr_name) final;
  std::map<GpuId, QueryLayoutBufferWkPtr> getAttributeDataBuffers(
      const std::string& attr_name) final;

  int numRows(const GpuId gpu_id) final { return num_rows_; }

 private:
  VboType vbo_type_;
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
  void buildColumnsFromJSONObj(const JSONLocation& json_loc, bool build_id_column);
  void populateColumnsFromJSONObj(const JSONLocation& json_loc);
  void readDataFromFile(const std::string& file_name);
  void readFromCsvFile(const std::string& file_name);

  void initBuffers(BaseQueryDataTableVBO::PerGpuData& per_gpu_data) const;
  std::pair<gfx::BufferLayoutShPtr, std::pair<std::unique_ptr<char[]>, size_t>>
  createVBOData() const;

  bool initGpuResources(const GlobalRenderContext& global_ctx) final;
};

using DataTableUqPtr = std::unique_ptr<DataTable>;
using DataTableShPtr = std::shared_ptr<DataTable>;

}  // namespace QueryRenderer
