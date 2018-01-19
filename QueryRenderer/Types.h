#ifndef QUERYRENDERER_TYPES_H_
#define QUERYRENDERER_TYPES_H_

#include <Catalog/TableDescriptor.h>
#include <QueryEngine/ResultRows.h>
#include <QueryEngine/TargetMetaInfo.h>
#include "rapidjson/document.h"
#include "rapidjson/pointer.h"
#include "rapidjson/writer.h"
#include <memory>
#include <vector>
#include <Rendering/Objects/Array2d.h>

class Executor;

namespace QueryRenderer {

class AnyDataType;

enum class RenderQuerySpecialtyType { NONE = 0, POLYS, LINES };

struct RenderQueryExecuteTimer {
  int64_t queue_time_ms;
  int64_t query_parse_time_ms;
  int64_t query_execution_time_ms;
  int64_t vega_parse_time_ms;
  int64_t render_time_ms;

  RenderQueryExecuteTimer()
      : queue_time_ms(0),
        query_parse_time_ms(0),
        query_execution_time_ms(0),
        vega_parse_time_ms(0),
        render_time_ms(0) {}

  inline int64_t getFullExecutionTime() const { return query_parse_time_ms + query_execution_time_ms; }
  inline int64_t getFullRenderTime() const { return vega_parse_time_ms + render_time_ms; }
};

enum class RefType { DATA = 0, PROJECTION, SCALE };
class JSONRefObject {
 public:
  virtual ~JSONRefObject() {}

  RefType getRefType() const { return _refType; }
  std::string getName() const { return _name; }
  const std::string& getNameRef() const { return _name; }
  void evalToJSON(rapidjson::Writer<rapidjson::StringBuffer>& writer) const {
    writer.StartObject();
    writer.Key("name");
    writer.String(_name.c_str());
    _evalToJSONInternal(writer);
    writer.EndObject();
  }

 protected:
  JSONRefObject(const RefType refType, const std::string& name, const rapidjson::Pointer& jsonPath)
      : _name(name), _jsonPath(jsonPath), _refType(refType) {}

  std::string _name;
  rapidjson::Pointer _jsonPath;

 private:
  RefType _refType;

  virtual void _evalToJSONInternal(rapidjson::Writer<rapidjson::StringBuffer>& writer) const = 0;
};
typedef std::shared_ptr<JSONRefObject> RefObjWkPtr;
typedef std::shared_ptr<JSONRefObject> RefObjShPtr;
enum class RefEventType { UPDATE = 0, REMOVE, REPLACE, ALL };
typedef std::function<void(RefEventType, const RefObjShPtr&)> RefEventCallback;
typedef uint32_t RefCallbackId, PropUpdateCallbackId;

typedef size_t GpuId;
typedef decltype(TableDescriptor::tableId) TableId;

struct PngData;

struct UserWidgetIdPair {
  const std::string userId;
  const int widgetId;

  UserWidgetIdPair(const std::string& userId, int widgetId) : userId(userId), widgetId(widgetId) {}
};

struct RootPerGpuData;
typedef std::weak_ptr<RootPerGpuData> RootPerGpuDataWkPtr;
typedef std::shared_ptr<RootPerGpuData> RootPerGpuDataShPtr;

class QueryRenderManager;

struct QueryDataLayout;
typedef std::shared_ptr<QueryDataLayout> QueryDataLayoutShPtr;

class QueryRenderer;
typedef std::unique_ptr<QueryRenderer> QueryRendererUqPtr;

class QueryRendererContext;
typedef std::shared_ptr<QueryRendererContext> QueryRendererContextShPtr;

struct RootCache;
typedef std::shared_ptr<RootCache> RootCacheShPtr;

struct NonProjectionRenderQueryCache;
typedef std::shared_ptr<NonProjectionRenderQueryCache> NPRQueryCacheShPtr;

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
      : numChannels(numChannels),
        pixels(std::move(inPixels)),
        rowIdsA(std::move(inRowIdsA)),
        rowIdsB(std::move(inRowIdsB)),
        tableIds(std::move(inTableIds)) {}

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
      : numChannels(0),
        accumData(std::move(inAccumData)),
        rowIdsA(std::move(inRowIdsA)),
        rowIdsB(std::move(inRowIdsB)),
        tableIds(std::move(inTableIds)) {}

  bool isEmpty() const { return pixels.size() == 0 && accumData.size() == 0; }
  bool isAccumulationLayer() const { return accumData.size() > 0; }

  std::shared_ptr<unsigned char> getUncompressedPixels(const int width, const int height) const;
  std::shared_ptr<uint32_t> getUncompressedRowIdsA(const int width, const int height) const;
  std::shared_ptr<uint32_t> getUncompressedRowIdsB(const int width, const int height) const;
  std::shared_ptr<int32_t> getUncompressedTableIds(const int width, const int height) const;
  std::vector<uint32_t> getUncompressedAccumData(const int width, const int height) const;

  size_t getCompressedBytes() const {
    return (pixels.size() + rowIdsA.size() + rowIdsB.size() + tableIds.size() + accumData.size()) * sizeof(uint8_t);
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
  HitInfo(const TableId tableId, const uint64_t rowId, const uint8_t vegaDataId, const int16_t nodeIdx = -1)
      : tableId(tableId), rowId(rowId), vegaDataId(vegaDataId), nodeIdx(nodeIdx) {}
};

struct DBTableInfo {
  TableId tableId;
  std::string tableName;

  inline bool operator==(const DBTableInfo& other) const {
    return tableId == other.tableId && tableName == other.tableName;
  }
};

struct RenderRequestInfo {
  typedef boost::variant<std::string, RawRenderData> RenderOutput;

  RenderOutput renderData;
  int64_t total_execution_time_ms;
  int64_t total_render_time_ms;

  RenderRequestInfo() : renderData(""), total_execution_time_ms(0), total_render_time_ms(0) {}

  RenderRequestInfo(const std::string& png_str, const int64_t exec_time, const int64_t render_time)
      : renderData(png_str), total_execution_time_ms(exec_time), total_render_time_ms(render_time) {}

  RenderRequestInfo(RenderOutput&& data, const int64_t exec_time, const int64_t render_time)
      : renderData(std::move(data)), total_execution_time_ms(exec_time), total_render_time_ms(render_time) {}

  RenderRequestInfo(RenderRequestInfo&& other)
      : renderData(std::move(other.renderData)),
        total_execution_time_ms(std::move(other.total_execution_time_ms)),
        total_render_time_ms(std::move(other.total_render_time_ms)) {}

  RenderRequestInfo& operator=(RenderRequestInfo&& other) {
    renderData = std::move(other.renderData);
    total_execution_time_ms = std::move(other.total_execution_time_ms);
    total_render_time_ms = std::move(other.total_render_time_ms);
    return *this;
  }
};

struct RenderQueryParseData {
  const std::vector<TargetMetaInfo> target_meta_info;
  const std::vector<DBTableInfo> referenced_tables;
  const QueryDataLayoutShPtr vbo_data_layout;
  const QueryDataLayoutShPtr ssbo_data_layout;

  RenderQueryParseData() {}

  RenderQueryParseData(const std::vector<TargetMetaInfo>& target_meta_info,
                       const std::vector<DBTableInfo>& referenced_tables,
                       const QueryDataLayoutShPtr vbo_data_layout,
                       const QueryDataLayoutShPtr ssbo_data_layout)
      : target_meta_info(target_meta_info),
        referenced_tables(referenced_tables),
        vbo_data_layout(vbo_data_layout),
        ssbo_data_layout(ssbo_data_layout) {}

  RenderQueryParseData(const std::vector<TargetMetaInfo>&& target_meta_info,
                       const std::vector<DBTableInfo>&& referenced_tables,
                       const QueryDataLayoutShPtr vbo_data_layout,
                       const QueryDataLayoutShPtr ssbo_data_layout)
      : target_meta_info(std::move(target_meta_info)),
        referenced_tables(std::move(referenced_tables)),
        vbo_data_layout(vbo_data_layout),
        ssbo_data_layout(ssbo_data_layout) {}
};

struct RenderQueryExecuteData {
  const RenderQueryParseData query_parse_data;
  const std::shared_ptr<ResultSet> result_rows;
  const bool in_situ_data;  // true if query results are written directly to gl buffers.
  const std::shared_ptr<RowSetMemoryOwner> row_set_mem_owner;

  RenderQueryExecuteData(const std::vector<TargetMetaInfo>& target_meta_info,
                         const std::vector<DBTableInfo>& referenced_tables,
                         const QueryDataLayoutShPtr vbo_data_layout,
                         const QueryDataLayoutShPtr ssbo_data_layout,
                         const std::shared_ptr<ResultSet> result_rows,
                         const bool in_situ_data,
                         const std::shared_ptr<RowSetMemoryOwner> row_set_mem_owner)
      : query_parse_data(target_meta_info, referenced_tables, vbo_data_layout, ssbo_data_layout),
        result_rows(result_rows),
        in_situ_data(in_situ_data),
        row_set_mem_owner(row_set_mem_owner) {}

  RenderQueryExecuteData(const std::vector<TargetMetaInfo>&& target_meta_info,
                         const std::vector<DBTableInfo>&& referenced_tables,
                         const QueryDataLayoutShPtr vbo_data_layout,
                         const QueryDataLayoutShPtr ssbo_data_layout,
                         const std::shared_ptr<ResultSet> result_rows,
                         const bool in_situ_data,
                         const std::shared_ptr<RowSetMemoryOwner> row_set_mem_owner)
      : query_parse_data(target_meta_info, referenced_tables, vbo_data_layout, ssbo_data_layout),
        result_rows(result_rows),
        in_situ_data(in_situ_data),
        row_set_mem_owner(row_set_mem_owner) {}

  QueryDataLayoutShPtr getVboDataLayout() const { return query_parse_data.vbo_data_layout; }
  QueryDataLayoutShPtr getSsboDataLayout() const { return query_parse_data.ssbo_data_layout; }
  const std::vector<TargetMetaInfo>& getTargetMetaInfo() const { return query_parse_data.target_meta_info; }
  const std::vector<DBTableInfo>& getReferencedTables() const { return query_parse_data.referenced_tables; }
};

typedef std::function<RenderQueryParseData(RenderQueryExecuteTimer&,
                                           Executor*,
                                           const std::string&,
                                           const rapidjson::Value*,
                                           const RenderQuerySpecialtyType)>
    QueryParseCB;

typedef std::function<RenderQueryExecuteData(RenderQueryExecuteTimer&,
                                             Executor*,
                                             const std::string&,
                                             const rapidjson::Value*,
                                             const RenderQuerySpecialtyType)>
    QueryExecCB;

typedef std::function<RenderRequestInfo::RenderOutput(const QueryRendererUqPtr&)> QueryRenderCB;
typedef std::unordered_map<
    std::string,
    std::unordered_map<std::string,
                       std::unordered_map<std::string, std::unordered_map<int, std::shared_ptr<AnyDataType>>>>>
    AggDataMap;

std::string to_string(const RefEventType eventType);
std::string to_string(const UserWidgetIdPair& value);
std::string to_string(const RefType refType);
std::string to_string(const RefEventType refEventType);

}  // namespace QueryRenderer

std::ostream& operator<<(std::ostream& os, const QueryRenderer::RefEventType eventType);
std::ostream& operator<<(std::ostream& os, const QueryRenderer::UserWidgetIdPair& value);
std::ostream& operator<<(std::ostream& os, const QueryRenderer::RefType refType);
std::ostream& operator<<(std::ostream& os, const QueryRenderer::RefEventType refType);

#endif  // QUERYRENDERER_TYPES_H_
