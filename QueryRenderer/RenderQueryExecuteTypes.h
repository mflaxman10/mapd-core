#ifndef QUERYRENDERER_RENDERQUERYEXECUTETYPES_H_
#define QUERYRENDERER_RENDERQUERYEXECUTETYPES_H_

#include <Catalog/TableDescriptor.h>
#include <QueryEngine/ResultRows.h>
#include <QueryEngine/TargetMetaInfo.h>
#include "Types.h"
#include "Utils/AnyDataType.h"
#include "Utils/RapidJSONUtils.h"

class Executor;

namespace QueryRenderer {

enum class RenderQuerySpecialtyType { NONE = 0, POLYS, LINES };

using TableId = decltype(TableDescriptor::tableId);

struct DBTableInfo {
  TableId tableId;
  std::string tableName;
  int64_t num_rows;

  inline bool operator==(const DBTableInfo& other) const {
    return tableId == other.tableId && tableName == other.tableName;
  }

  struct IdTag;
  struct NameTag;
};

using DBTableContainer = ::boost::multi_index_container<
    DBTableInfo,
    ::boost::multi_index::indexed_by<
        ::boost::multi_index::random_access<>,

        ::boost::multi_index::hashed_unique<
            ::boost::multi_index::tag<DBTableInfo::IdTag>,
            ::boost::multi_index::member<DBTableInfo, TableId, &DBTableInfo::tableId>>,

        ::boost::multi_index::hashed_unique<
            ::boost::multi_index::tag<DBTableInfo::NameTag>,
            ::boost::multi_index::
                member<DBTableInfo, std::string, &DBTableInfo::tableName>>>>;

using DBTableContainer_by_TableId = DBTableContainer::index<DBTableInfo::IdTag>::type;
using DBTableContainer_by_TableName = DBTableContainer::index<DBTableInfo::NameTag>::type;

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

using TargetEntries = std::vector<std::shared_ptr<Analyzer::TargetEntry>>;
struct RenderQueryParseData {
  TargetEntries target_entries;
  DBTableContainer referenced_tables;
  QueryDataLayoutShPtr vbo_data_layout;
  QueryDataLayoutShPtr ssbo_data_layout;

  RenderQueryParseData() {}

  RenderQueryParseData(const TargetEntries& in_target_entries,
                       const DBTableContainer& referenced_tables,
                       const QueryDataLayoutShPtr vbo_data_layout,
                       const QueryDataLayoutShPtr ssbo_data_layout)
      : target_entries(in_target_entries)
      , referenced_tables(referenced_tables)
      , vbo_data_layout(vbo_data_layout)
      , ssbo_data_layout(ssbo_data_layout) {}

  RenderQueryParseData(const TargetEntries& in_target_entries,
                       DBTableContainer&& referenced_tables,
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
                         const DBTableContainer& referenced_tables,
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
                         const DBTableContainer&& referenced_tables,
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

  const DBTableContainer& getReferencedTables() const {
    return query_parse_data.referenced_tables;
  }
};

using QueryExecCB = std::function<RenderQueryExecuteData(RenderQueryExecuteTimer&,
                                                         Executor*,
                                                         const std::string&,
                                                         const JSONLocation*,
                                                         const RenderQuerySpecialtyType,
                                                         bool)>;

struct RawPassData {
  int numChannels;
  std::vector<uint8_t> pixels;
  std::vector<uint8_t> accumData;
  std::vector<uint8_t> rowIdsA;
  std::vector<uint8_t> rowIdsB;
  std::vector<uint8_t> tableIds;

  RawPassData(const int width, const int height) : numChannels(0) {}

  RawPassData(const int width,
              const int height,
              const int numChannels,
              const std::shared_ptr<unsigned char>& inPixels,
              const std::shared_ptr<uint32_t>& inRowIdsA,
              const std::shared_ptr<uint32_t>& inRowIdsB,
              const std::shared_ptr<int32_t>& inTableIds);

  RawPassData(const int width,
              const int height,
              const int numChannels,
              const std::vector<uint8_t>&& inPixels,
              const std::vector<uint8_t>&& inRowIdsA,
              const std::vector<uint8_t>&& inRowIdsB,
              const std::vector<uint8_t>&& inTableIds)
      : numChannels(numChannels)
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
      : numChannels(0)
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
                          const int numChannels,
                          const std::shared_ptr<unsigned char>& inPixels,
                          const std::shared_ptr<uint32_t>& inRowIdsA = nullptr,
                          const std::shared_ptr<uint32_t>& inRowIdsB = nullptr,
                          const std::shared_ptr<int32_t>& inTableIds = nullptr);

  void addCompressedColorRenderPass(const int passIdx,
                                    const int passWidth,
                                    const int passHeight,
                                    const int numChannels,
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

struct HitTestCacheResults {
  std::string query_str;
  ResultSet* result_set_ptr;
  TargetEntries* result_targets;
  std::vector<const DBTableInfo*> query_table_info;
  std::vector<int64_t> row_ids;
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
