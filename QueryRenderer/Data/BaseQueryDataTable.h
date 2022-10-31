#pragma once

#include <map>
#include <set>
#include <vector>

#include <rapidjson/document.h>
#include <rapidjson/pointer.h>

#include "GfxDriver/Resources/Types.h"
#include "QueryRenderer/Data/Types.h"
#include "QueryRenderer/Interface/RenderQueryRunnerInterface.h"
#include "QueryRenderer/Interface/ResultCacheTypes.h"
#include "QueryRenderer/Interface/SqlSelectedTableInfo.h"
#include "QueryRenderer/Interop/Types.h"
#include "QueryRenderer/JSONRefObject.h"
#include "QueryRenderer/Types.h"
#include "QueryRenderer/Utils/RapidJSONUtils.h"
#include "Shared/Rendering/RenderQueryOptions.h"

namespace QueryRenderer {

class BaseQueryDataTable {
 public:
  BaseQueryDataTable(DataInputFormat input_format, DataOutputFormat output_format)
      : input_format_(input_format), output_format_(output_format) {}
  virtual ~BaseQueryDataTable() {}

  virtual bool hasData() const = 0;
  virtual int numRows(const GpuId gpu_id) = 0;
  virtual bool hasAttribute(const std::string& attr_name) const = 0;
  virtual std::set<std::string> getAllAttrNames() const = 0;
  virtual QueryLayoutBufferWkPtr getAttributeDataBuffer(const GpuId gpu_id,
                                                        const std::string& attr_name) = 0;
  virtual std::map<GpuId, QueryLayoutBufferWkPtr> getAttributeDataBuffers(
      const std::string& attr_name) = 0;
  virtual SQLTypeInfo getAttributeTypeInfo(const std::string& attr_name) const = 0;
  virtual QueryDataType getAttributeType(const std::string& attr_name) const = 0;
  virtual gfx::BufferAttrType getAttributeBufferType(
      const std::string& attr_name) const = 0;
  virtual gfx::BufferLayoutShPtr getAttributeBufferLayout(
      const std::string& attr_name) = 0;

  DataInputFormat getInputFormat() const { return input_format_; }
  DataOutputFormat getOutputFormat() const { return output_format_; }

  virtual std::vector<GpuId> getUsedGpuIds() const = 0;

 protected:
  DataInputFormat input_format_;
  DataOutputFormat output_format_;

 private:
  virtual bool initGpuResources(const GlobalRenderContext& global_ctx) = 0;
  virtual void markForDeletion() {}

  friend class QueryRendererContext;
  friend class VegaParser;
};

class BaseQueryDataTableJSON : public JSONRefObject {
 public:
  BaseQueryDataTableJSON(QueryRendererContext& ctx,
                         const std::string& name,
                         const JSONLocation& json_loc);
  ~BaseQueryDataTableJSON() override {}

  bool updateFromJSONObj(const JSONLocation& json_loc, const bool force_update = false);

  virtual bool jsonNeedsUpdating() const { return false; }

 protected:
  void toJSONInternal(rapidjson::Value& obj,
                      rapidjson::Document::AllocatorType& allocator) const final {
    THROW_RUNTIME_EX(
        createJSONRefError("Evaluating data table to JSON is not currently supported."));
  }

  virtual void postJSONUpdate() {}
  virtual void postSceneGraphUpdate() {}

 private:
  virtual bool isInternalCacheUpToDate() { return true; }
  virtual void updateFromJSONObjInternal(const JSONLocation& json_loc,
                                         const bool force_update = false) = 0;

  friend class QueryRendererContext;
};

class BaseQueryDataTableSQL {
 public:
  BaseQueryDataTableSQL()
      : all_table_info_(std::make_shared<SQLSelectedTableContainer>()) {}

  virtual ~BaseQueryDataTableSQL() {}

  ResultCacheId getResultCacheId() const;

  std::string getPrimaryTableName() const {
    CHECK(all_table_info_);
    return (all_table_info_->phys_tables.empty()
                ? ""
                : (*all_table_info_).phys_tables[0].table_name.getSqlReference());
  }
  const SQLSelectedTableContainer& getAllTableInfoRef() const {
    CHECK(all_table_info_);
    return *all_table_info_;
  }
  const std::string& getSqlQueryStr() const { return sql_query_str_; }

  const RowIdHitTestOffsetData* getRowIdOffsetData() const;
  const RenderQueryOptions& getRenderQueryOptions() const { return query_opts_; }

 protected:
  QueryResultCacheItemShPtr query_cache_;
  std::shared_ptr<SQLSelectedTableContainer> all_table_info_;
  std::string sql_query_str_;
  RenderQueryOptions query_opts_;
};

class BaseQueryDataTableSQLJSON : public BaseQueryDataTableJSON,
                                  public BaseQueryDataTableSQL {
 public:
  BaseQueryDataTableSQLJSON(QueryRendererContext& ctx,
                            const std::string& name,
                            const JSONLocation& json_loc,
                            const RenderQuerySpecialtyType render_query_type);

  ~BaseQueryDataTableSQLJSON() override;

  virtual QueryDataLayoutShPtr getVboQueryDataLayout() const {
    return buffer_layouts_.vbo_layout;
  }
  virtual QueryDataLayoutShPtr getSsboQueryDataLayout() const {
    return buffer_layouts_.ssbo_layout;
  }
  gfx::BufferLayoutShPtr getVboBufferLayout() const;
  gfx::BufferLayoutShPtr getSsboBufferLayout() const;
  const ResultSet* getResultSet() const { return render_query_result_.result_set.get(); }

  inline bool isNonInSitu() const { return render_query_result_.isNonInSitu(); }

  inline bool hasLayoutChanged(const QDTLayoutChangedFlags layout_change_type) const {
    return (layout_changed_flags_ & layout_change_type) != QDTLayoutChangedFlags::kNone;
  }

 protected:
  bool hasExecutableSql() const;
  void addNonInSituResultsToHitTestCache(const std::string& sql_query,
                                         RenderQueryOutput render_query_output);
  bool executeQuery(
      const JSONLocation* json_loc,
      const OptionalStr& sql_query_override = OptionalStr(),
      const heavyai::InSituFlags insitu_flags = heavyai::InSituFlags::kInSitu);
  void updateFromJSONObjInternal(const JSONLocation& json_loc,
                                 const bool force_update = false) override;
  void postSceneGraphUpdate() override;

  RenderQuerySpecialtyType render_query_type_;
  RenderQueryBufferLayouts buffer_layouts_;
  RenderQueryResult render_query_result_;

  QDTLayoutChangedFlags layout_changed_flags_;

 private:
  void clear();
  void clearQueryCache();
  void compareLayoutsAndUpdateChangedFlags(const QDTLayoutChangedFlags layout_change_type,
                                           const QueryDataLayout* orig_layout,
                                           const QueryDataLayout* curr_layout);
};

}  // namespace QueryRenderer
