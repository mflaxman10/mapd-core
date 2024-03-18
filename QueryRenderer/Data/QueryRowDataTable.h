#pragma once

#include "QueryRenderer/Data/BaseDataTable.h"
#include "QueryRenderer/Data/BaseEmbeddedDataTable.h"
#include "QueryRenderer/Data/BaseQueryDataTable.h"

#include <map>

#include <rapidjson/document.h>
#include <rapidjson/pointer.h>

#include "QueryRenderer/Data/EmbeddedDataUtils.h"
#include "QueryRenderer/Data/RowDataTableGpuResources.h"
#include "QueryRenderer/Data/Types.h"
#include "QueryRenderer/Utils/RapidJSONUtils.h"

namespace QueryRenderer {

//
// class SqlQueryRowDataTableJSON
//
// Data table class for basic sql driven data tables
// Handles generic row based results (point type queries)
//
class SqlQueryRowDataTableJSON : public BaseDataTable, public BaseQueryDataTableSQLJSON {
 public:
  SqlQueryRowDataTableJSON(QueryRendererContext& ctx,
                           const std::string& name,
                           const JSONLocation& json_loc);
  ~SqlQueryRowDataTableJSON() override {}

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

  std::vector<GpuId> getUsedGpuIds() const final;

  // from BaseQueryDataTableSQLJSON
  QueryDataLayoutShPtr getVboQueryDataLayout() const final;

 private:
  bool just_initialized_;
  std::unique_ptr<RowDataTableGpuResources> gpu_resources_;

  // from BaseQueryDataTableSQLJSON
  bool isInternalCacheUpToDate() final;
  void updateFromJSONObjInternal(const JSONLocation& json_loc,
                                 const bool force_update = false) final;

  // from BaseDataTable
  bool initGpuResources(const GlobalRenderContext& global_ctx) final;

  // local
  bool runQueryAndInitResources(const GlobalRenderContext& global_ctx,
                                const bool is_initializing,
                                const JSONLocation* json_loc = nullptr);
};

//
// class EmbeddedRowDataTable
//
// Generic inline row based data table
//
class EmbeddedRowDataTable : public BaseDataTable, public BaseEmbeddedDataTable {
 public:
  EmbeddedRowDataTable(QueryRendererContext& ctx,
                       const std::string& name,
                       const JSONLocation& json_loc,
                       DataInputFormat input_format,
                       bool build_id_column = false,
                       EmbeddedDataVboType vbo_type = EmbeddedDataVboType::kSequential);
  ~EmbeddedRowDataTable() override {}

  // from BaseDataTable
  bool hasData() const final;
  int numRows(const GpuId gpu_id) final { return num_rows_; }

  bool hasAttribute(const std::string& attr_name) const final {
    auto const& name_lookup = columns_.get<DataColumn::ColumnName>();
    return (name_lookup.find(attr_name) != name_lookup.end());
  }

  std::set<std::string> getAllAttrNames() const final;
  SQLTypeInfo getAttributeTypeInfo(const std::string& attr_name) const final;
  QueryDataType getAttributeType(const std::string& attr_name) const final;
  gfx::BufferAttrType getAttributeBufferType(const std::string& attr_name) const final;
  gfx::BufferLayoutShPtr getAttributeBufferLayout(const std::string& attr_name) final;
  DataColumnShPtr getColumn(const std::string& column_name);

  QueryLayoutBufferWkPtr getAttributeDataBuffer(const GpuId gpu_id,
                                                const std::string& attr_name) final;
  std::map<GpuId, QueryLayoutBufferWkPtr> getAttributeDataBuffers(
      const std::string& attr_name) final;

  std::vector<GpuId> getUsedGpuIds() const final;

  // local methods
  template <typename C1, typename C2>
  std::pair<C1, C2> getExtrema(const std::string& column);

 private:
  EmbeddedDataVboType vbo_type_;
  int num_rows_;
  std::unique_ptr<RowDataTableGpuResources> gpu_resources_;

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

  // from BaseDataTable
  bool initGpuResources(const GlobalRenderContext& global_ctx) final;

  // local methods
  void buildColumnsFromJSONObj(const JSONLocation& json_loc, bool build_id_column);
  void populateColumnsFromJSONObj(const JSONLocation& json_loc);
  void readDataFromFile(const std::string& file_name);
  void readFromCsvFile(const std::string& file_name);

  void initBuffers(RowDataTablePerGpuData& per_gpu_data) const;
  std::pair<gfx::BufferLayoutShPtr, std::pair<std::unique_ptr<char[]>, size_t>>
  createVBOData() const;
};

using DataTableUqPtr = std::unique_ptr<EmbeddedRowDataTable>;
using DataTableShPtr = std::shared_ptr<EmbeddedRowDataTable>;

}  // namespace QueryRenderer
