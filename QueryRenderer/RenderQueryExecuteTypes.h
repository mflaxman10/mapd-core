#ifndef QUERYRENDERER_RENDERQUERYEXECUTETYPES_H_
#define QUERYRENDERER_RENDERQUERYEXECUTETYPES_H_

#include <Analyzer/Analyzer.h>
#include <Catalog/TableDescriptor.h>
#include <QueryEngine/Descriptors/RowSetMemoryOwner.h>
#include <QueryEngine/TargetMetaInfo.h>
#include "Types.h"
#include "Utils/AnyDataType.h"
#include "Utils/RapidJSONUtils.h"

#include <Shared/Rendering/RenderQueryOptions.h>

#include <boost/multi_index/mem_fun.hpp>
#include <unordered_set>

class Executor;

namespace QueryRenderer {

enum class RenderQuerySpecialtyType { NONE = 0, POLYS, LINES };

using TableId = decltype(TableDescriptor::tableId);
using ColumnId = decltype(ColumnDescriptor::columnId);
using TargetEntries = std::vector<std::shared_ptr<Analyzer::TargetEntry>>;

/**
 * SelectedTableInfo: interface class for table info maintained by the renderer
 */
struct SelectedTableInfo {
  TableId table_id;
  std::string table_name;

  SelectedTableInfo(TableId table_id, const std::string& table_name)
      : table_id(table_id), table_name(table_name) {}
  virtual ~SelectedTableInfo() {}

  inline bool operator==(const SelectedTableInfo& other) const {
    return table_id == other.table_id && table_name == other.table_name;
  }

  inline bool operator==(const TableDescriptor& other_td) const {
    return table_id == other_td.tableId && table_name == other_td.tableName;
  }

  /**
   * Returns true if the selected from table has a column
   */
  virtual bool hasColumn(const Catalog_Namespace::Catalog& cat,
                         const std::string& col) const = 0;

  /**
   * Given the result_target (which should be a TargetEntry for a resulting column from a
   * query), if that result_target originates only from one column, and that column exists
   * in this table, then the original column name from the table is returned. Otherwise it
   * returns an undefined string.
   *
   * For example, using the query "SELECT orig_col as my_col FROM table", if the
   * TargetEntry for the "my_col" column of the result set is used as the result_target
   * argument, then returns "orig_col".
   *
   * If the query is "SELECT orig_col / 2 as my_col ..." or "SELECT CAST(orig_col AS
   * FLOAT) as my_col ...", then "orig_col" should be returned.
   *
   * If the query is "SELECT CASE WHEN other_col == 1 THEN orig_col ELSE orig_col / 2 END
   * as my_col FROM table", this would return an undefined string as the expression for
   * the "my_col" column references multiple columns.
   */
  virtual OptionalStr getOwningColName(
      const Catalog_Namespace::Catalog& cat,
      const Analyzer::TargetEntry& result_target) const = 0;

  struct IdTag;
  struct NameTag;
};

template <typename T>
using SelectedTableContainer = ::boost::multi_index_container<
    T,
    ::boost::multi_index::indexed_by<
        ::boost::multi_index::random_access<>,

        ::boost::multi_index::hashed_unique<
            ::boost::multi_index::tag<typename T::IdTag>,
            ::boost::multi_index::
                member<SelectedTableInfo, TableId, &SelectedTableInfo::table_id>>>>;

struct PhysicalTableInfo : public SelectedTableInfo {
  PhysicalTableInfo(const TableDescriptor& td);
  PhysicalTableInfo(TableId table_id,
                    const std::string& table_name,
                    const int64_t num_rows);

  bool hasColumn(const Catalog_Namespace::Catalog& cat,
                 const std::string& col) const override;
  OptionalStr getOwningColName(const Catalog_Namespace::Catalog& cat,
                               const Analyzer::TargetEntry& result_target) const override;

  int64_t num_rows;
};

using PhysicalTableInfoContainer = SelectedTableContainer<PhysicalTableInfo>;

struct ViewTableInfo : public SelectedTableInfo {
  ViewTableInfo(const TableDescriptor& td,
                std::unordered_set<std::string>&& target_tables,
                TargetEntries&& target_columns);

  bool hasColumn(const Catalog_Namespace::Catalog& cat,
                 const std::string& col) const override;
  OptionalStr getOwningColName(const Catalog_Namespace::Catalog& cat,
                               const Analyzer::TargetEntry& result_target) const override;

  /**
   * Returns the column name in a view if it aliases a specific physical column.
   * Otherwise it returns an undefined string.
   */
  OptionalStr getAliasedColumn(const TableId table_id, const ColumnId col_id) const;

  std::unordered_set<std::string> target_table_names;
  TargetEntries target_entries;
};

using ViewTableInfoContainer = SelectedTableContainer<ViewTableInfo>;

struct SQLSelectedTableContainer {
 public:
  PhysicalTableInfoContainer phys_tables;
  ViewTableInfoContainer views;

  void clear();
};

struct RenderQueryExecuteTimer {
  int64_t queue_time_ms;
  int64_t query_parse_time_ms;
  int64_t query_execution_time_ms;
  int64_t vega_parse_time_ms;
  int64_t render_time_ms;

  RenderQueryExecuteTimer()
      : queue_time_ms(0)
      , query_parse_time_ms(0)
      , query_execution_time_ms(0)
      , vega_parse_time_ms(0)
      , render_time_ms(0) {}

  inline int64_t getFullExecutionTime() const {
    return query_parse_time_ms + query_execution_time_ms;
  }
  inline int64_t getFullRenderTime() const { return vega_parse_time_ms + render_time_ms; }
};

struct RenderQueryParseData {
  TargetEntries target_entries;
  SQLSelectedTableContainer referenced_tables;
  QueryDataLayoutShPtr vbo_data_layout;
  QueryDataLayoutShPtr ssbo_data_layout;

  RenderQueryParseData() {}

  RenderQueryParseData(const TargetEntries& in_target_entries,
                       const SQLSelectedTableContainer& referenced_tables,
                       const QueryDataLayoutShPtr vbo_data_layout,
                       const QueryDataLayoutShPtr ssbo_data_layout)
      : target_entries(in_target_entries)
      , referenced_tables(referenced_tables)
      , vbo_data_layout(vbo_data_layout)
      , ssbo_data_layout(ssbo_data_layout) {}

  RenderQueryParseData(const TargetEntries& in_target_entries,
                       SQLSelectedTableContainer&& referenced_tables,
                       QueryDataLayoutShPtr vbo_data_layout,
                       QueryDataLayoutShPtr ssbo_data_layout)
      : target_entries(in_target_entries)
      , referenced_tables(std::move(referenced_tables))
      , vbo_data_layout(vbo_data_layout)
      , ssbo_data_layout(ssbo_data_layout) {}

  std::vector<TargetMetaInfo> getTargetMetaInfo() const {
    // TODO(croot): this only seems to get called for the hit-test cache, so we can pass
    // the target entries down to the cache instead which could be a reasonable way to
    // solve: https://jira.omnisci.com/browse/BE-2681
    std::vector<TargetMetaInfo> rtn;
    for (auto& target_entry : target_entries) {
      CHECK(target_entry);
      const auto expr = target_entry->get_expr();
      CHECK(expr);
      rtn.emplace_back(target_entry->get_resname(), expr->get_type_info());
    }
    return rtn;
  }
};

using QueryParseCB = std::function<RenderQueryParseData(RenderQueryExecuteTimer&,
                                                        Executor*,
                                                        const std::string&,
                                                        const JSONLocation*,
                                                        const RenderQueryOptions&,
                                                        const RenderQuerySpecialtyType)>;

struct RenderQueryExecuteData {
  RenderQueryParseData query_parse_data;
  std::shared_ptr<ResultSet> result_rows;
  bool in_situ_data;      // true if query results are written directly to gl buffers.
  bool could_run_insitu;  // true if the query could be run in-situ. It could be the
                          // case where in_situ_data = false but could_run_insitu =
                          // true if the render query was forced to run non-insitu
  const std::shared_ptr<RowSetMemoryOwner> row_set_mem_owner;

  RenderQueryExecuteData(const TargetEntries& in_target_entries,
                         const SQLSelectedTableContainer& referenced_tables,
                         const QueryDataLayoutShPtr vbo_data_layout,
                         const QueryDataLayoutShPtr ssbo_data_layout,
                         const std::shared_ptr<ResultSet> result_rows,
                         const bool in_situ_data,
                         const bool could_run_insitu,
                         const std::shared_ptr<RowSetMemoryOwner> row_set_mem_owner)
      : query_parse_data(in_target_entries,
                         referenced_tables,
                         vbo_data_layout,
                         ssbo_data_layout)
      , result_rows(result_rows)
      , in_situ_data(in_situ_data)
      , could_run_insitu(could_run_insitu)
      , row_set_mem_owner(row_set_mem_owner) {}

  RenderQueryExecuteData(const TargetEntries& in_target_entries,
                         const SQLSelectedTableContainer&& referenced_tables,
                         const QueryDataLayoutShPtr vbo_data_layout,
                         const QueryDataLayoutShPtr ssbo_data_layout,
                         const std::shared_ptr<ResultSet> result_rows,
                         const bool in_situ_data,
                         const bool could_run_insitu,
                         const std::shared_ptr<RowSetMemoryOwner> row_set_mem_owner)
      : query_parse_data(in_target_entries,
                         std::move(referenced_tables),
                         vbo_data_layout,
                         ssbo_data_layout)
      , result_rows(result_rows)
      , in_situ_data(in_situ_data)
      , could_run_insitu(could_run_insitu)
      , row_set_mem_owner(row_set_mem_owner) {}

  QueryDataLayoutShPtr getVboDataLayout() const {
    return query_parse_data.vbo_data_layout;
  }
  QueryDataLayoutShPtr getSsboDataLayout() const {
    return query_parse_data.ssbo_data_layout;
  }
  std::vector<TargetMetaInfo> getTargetMetaInfo() const {
    return query_parse_data.getTargetMetaInfo();
  }

  const SQLSelectedTableContainer& getReferencedTables() const {
    return query_parse_data.referenced_tables;
  }
};

using QueryExecCB = std::function<RenderQueryExecuteData(RenderQueryExecuteTimer&,
                                                         Executor*,
                                                         const std::string&,
                                                         const JSONLocation*,
                                                         const RenderQueryOptions&,
                                                         const RenderQuerySpecialtyType,
                                                         bool)>;

struct RawPassData {
  int numPixelChannels;
  int numPixelSamples;
  std::vector<uint8_t> pixels;
  std::vector<uint8_t> accumData;
  std::vector<uint8_t> rowIdsA;
  std::vector<uint8_t> rowIdsB;
  std::vector<uint8_t> tableIds;

  RawPassData(const int width, const int height)
      : numPixelChannels(0), numPixelSamples(0) {}

  RawPassData(const int width,
              const int height,
              const int numPixelChannels,
              const int numPixelSamples,
              const std::shared_ptr<unsigned char>& inPixels,
              const std::shared_ptr<uint32_t>& inRowIdsA,
              const std::shared_ptr<uint32_t>& inRowIdsB,
              const std::shared_ptr<int32_t>& inTableIds);

  RawPassData(const int width,
              const int height,
              const int numPixelChannels,
              const int numPixelSamples,
              const std::vector<uint8_t>&& inPixels,
              const std::vector<uint8_t>&& inRowIdsA,
              const std::vector<uint8_t>&& inRowIdsB,
              const std::vector<uint8_t>&& inTableIds)
      : numPixelChannels(numPixelChannels)
      , numPixelSamples(numPixelSamples)
      , pixels(std::move(inPixels))
      , rowIdsA(std::move(inRowIdsA))
      , rowIdsB(std::move(inRowIdsB))
      , tableIds(std::move(inTableIds)) {}

  RawPassData(const int width,
              const int height,
              const int dataWidth,
              const int dataHeight,
              const int dataDepth,
              const std::vector<uint32_t>& inAccumData,
              const std::shared_ptr<uint32_t>& inRowIdsA,
              const std::shared_ptr<uint32_t>& inRowIdsB,
              const std::shared_ptr<int32_t>& inTableIds);

  RawPassData(const int width,
              const int height,
              const std::vector<uint8_t>&& inAccumData,
              const std::vector<uint8_t>&& inRowIdsA,
              const std::vector<uint8_t>&& inRowIdsB,
              const std::vector<uint8_t>&& inTableIds)
      : numPixelChannels(0)
      , numPixelSamples(0)
      , accumData(std::move(inAccumData))
      , rowIdsA(std::move(inRowIdsA))
      , rowIdsB(std::move(inRowIdsB))
      , tableIds(std::move(inTableIds)) {}

  bool isEmpty() const { return pixels.size() == 0 && accumData.size() == 0; }
  bool isAccumulationLayer() const { return accumData.size() > 0; }

  std::unique_ptr<unsigned char[]> getUncompressedPixels(const int width,
                                                         const int height) const;
  std::unique_ptr<uint32_t[]> getUncompressedRowIdsA(const int width,
                                                     const int height) const;
  std::unique_ptr<uint32_t[]> getUncompressedRowIdsB(const int width,
                                                     const int height) const;
  std::unique_ptr<int32_t[]> getUncompressedTableIds(const int width,
                                                     const int height) const;
  std::vector<uint32_t> getUncompressedAccumData(const int width, const int height) const;

  size_t getCompressedBytes() const {
    return (pixels.size() + rowIdsA.size() + rowIdsB.size() + tableIds.size() +
            accumData.size()) *
           sizeof(uint8_t);
  }

 private:
  void _initIdData(const int width,
                   const int height,
                   const std::shared_ptr<uint32_t>& inRowIdsA,
                   const std::shared_ptr<uint32_t>& inRowIdsB,
                   const std::shared_ptr<int32_t>& inTableIds);
};

struct RawRenderData {
  int width;
  int height;
  std::map<int, RawPassData> passData;

  RawRenderData() : width(0), height(0) {}
  RawRenderData(const int width, const int height) : width(width), height(height) {}

  bool isEmpty() const;

  void addEmptyRenderPass(const int passIdx, const int passWidth, const int passHeight);

  void addColorRenderPass(const int passIdx,
                          const int passWidth,
                          const int passHeight,
                          const int numPixelChannels,
                          const int numPixelSamples,
                          const std::shared_ptr<unsigned char>& inPixels,
                          const std::shared_ptr<uint32_t>& inRowIdsA = nullptr,
                          const std::shared_ptr<uint32_t>& inRowIdsB = nullptr,
                          const std::shared_ptr<int32_t>& inTableIds = nullptr);

  void addCompressedColorRenderPass(const int passIdx,
                                    const int passWidth,
                                    const int passHeight,
                                    const int numPixelChannels,
                                    const int numPixelSamples,
                                    std::vector<uint8_t>&& pixels,
                                    std::vector<uint8_t>&& rowIdsA,
                                    std::vector<uint8_t>&& rowIdsB,
                                    std::vector<uint8_t>&& tableIds);

  void addAccumulationRenderPass(const int passIdx,
                                 const int passWidth,
                                 const int passHeight,
                                 const int dataWidth,
                                 const int dataHeight,
                                 const int dataDepth,
                                 const std::vector<uint32_t>& inAccumData,
                                 const std::shared_ptr<uint32_t>& inRowIdsA = nullptr,
                                 const std::shared_ptr<uint32_t>& inRowIdsB = nullptr,
                                 const std::shared_ptr<int32_t>& inTableIds = nullptr);

  void addCompressedAccumulationRenderPass(const int passIdx,
                                           const int passWidth,
                                           const int passHeight,
                                           std::vector<uint8_t>&& accumData,
                                           std::vector<uint8_t>&& rowIdsA,
                                           std::vector<uint8_t>&& rowIdsB,
                                           std::vector<uint8_t>&& tableIds);

  size_t getTotalCompressedBytes() const {
    size_t numBytes = 0;
    for (auto& itr : passData) {
      numBytes += itr.second.getCompressedBytes();
    }
    return numBytes;
  }
};

struct HitInfo {
  TableId tableId;
  uint64_t rowId;
  uint8_t vegaDataId;
  int16_t nodeIdx;  // stores the node index in a distributed server setup

  HitInfo() : tableId(0), rowId(0), vegaDataId(0), nodeIdx(0) {}
  HitInfo(const TableId tableId,
          const uint64_t rowId,
          const uint8_t vegaDataId,
          const int16_t nodeIdx = -1)
      : tableId(tableId), rowId(rowId), vegaDataId(vegaDataId), nodeIdx(nodeIdx) {}
};

struct HitTestTableInfo {
  const SelectedTableInfo& table_info;
  std::unordered_map<std::string, int64_t> col_rowid_map;

  TableId getTableId() const { return table_info.table_id; }
  const std::string& getTableNameRef() const { return table_info.table_name; }
  bool hasColumn(const Catalog_Namespace::Catalog& cat, const std::string& col) const {
    return table_info.hasColumn(cat, col);
  }

  struct IdTag;
  struct NameTag;
};

using HitTestTableContainer = ::boost::multi_index_container<
    HitTestTableInfo,
    ::boost::multi_index::indexed_by<
        ::boost::multi_index::random_access<>,

        ::boost::multi_index::hashed_unique<
            ::boost::multi_index::tag<HitTestTableInfo::IdTag>,
            ::boost::multi_index::
                const_mem_fun<HitTestTableInfo, TableId, &HitTestTableInfo::getTableId>>,

        ::boost::multi_index::hashed_unique<
            ::boost::multi_index::tag<HitTestTableInfo::NameTag>,
            ::boost::multi_index::const_mem_fun<HitTestTableInfo,
                                                const std::string&,
                                                &HitTestTableInfo::getTableNameRef>>>>;

struct OffsetAllRowIds {
  OffsetAllRowIds(const int64_t rowid_offset) : _rowid_offset(rowid_offset) {}
  void operator()(HitTestTableInfo& table_info) {
    std::for_each(table_info.col_rowid_map.begin(),
                  table_info.col_rowid_map.end(),
                  [&](auto& rowid_item) { rowid_item.second += _rowid_offset; });
  }

 private:
  const int64_t _rowid_offset;
};

struct HitTestCacheResults {
  std::string query_str;
  ResultSet* result_set_ptr;
  const TargetEntries& result_targets;

  HitTestTableContainer hittest_table_info;
  bool is_projection_query;
};

struct RenderRequestInfo {
  using RenderOutput = boost::variant<std::string, RawRenderData>;

  RenderOutput renderData;
  int64_t total_execution_time_ms;
  int64_t total_render_time_ms;

  RenderRequestInfo()
      : renderData(""), total_execution_time_ms(0), total_render_time_ms(0) {}

  RenderRequestInfo(const std::string& png_str,
                    const int64_t exec_time,
                    const int64_t render_time)
      : renderData(png_str)
      , total_execution_time_ms(exec_time)
      , total_render_time_ms(render_time) {}

  RenderRequestInfo(RenderOutput&& data,
                    const int64_t exec_time,
                    const int64_t render_time)
      : renderData(std::move(data))
      , total_execution_time_ms(exec_time)
      , total_render_time_ms(render_time) {}

  RenderRequestInfo(RenderRequestInfo&& other)
      : renderData(std::move(other.renderData))
      , total_execution_time_ms(std::move(other.total_execution_time_ms))
      , total_render_time_ms(std::move(other.total_render_time_ms)) {}

  RenderRequestInfo& operator=(RenderRequestInfo&& other) {
    renderData = std::move(other.renderData);
    total_execution_time_ms = std::move(other.total_execution_time_ms);
    total_render_time_ms = std::move(other.total_render_time_ms);
    return *this;
  }
};

using QueryRenderCB =
    std::function<RenderRequestInfo::RenderOutput(const QueryRendererUqPtr&)>;

using AggDataMap = std::unordered_map<
    std::string,
    std::unordered_map<
        std::string,
        std::unordered_map<std::string, std::unordered_map<std::string, AggDataList>>>>;

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_RENDERQUERYEXECUTETYPES_H_
