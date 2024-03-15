#pragma once

#include <map>
#include <memory>
#include <set>
#include <vector>

#include <rapidjson/document.h>
#include <rapidjson/pointer.h>

#include "GfxDriver/Resources/Types.h"
#include "QueryRenderer/Data/QueryDataTableSQL.h"
#include "QueryRenderer/Data/Types.h"
#include "QueryRenderer/Interface/RenderQueryRunnerInterface.h"
#include "QueryRenderer/Interop/Types.h"
#include "QueryRenderer/JSONRefObject.h"
#include "QueryRenderer/Types.h"
#include "QueryRenderer/Utils/RapidJSONUtils.h"

namespace QueryRenderer {

//
// class BaseQueryDataTable
//
// Base class for all DataTable types
// Stores gpu data for the table and provides access to attributes
// and associated buffers
// Both Sql and embedded DataTables must derive from this class
//
class BaseQueryDataTable {
 public:
  BaseQueryDataTable(DataInputFormat input_format, DataOutputFormat output_format)
      : input_format_(input_format), output_format_(output_format) {}
  virtual ~BaseQueryDataTable() = default;

  // Data
  virtual bool hasData() const = 0;
  virtual int numRows(const GpuId gpu_id) = 0;

  // Attributes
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

  // Data format
  DataInputFormat getInputFormat() const { return input_format_; }
  DataOutputFormat getOutputFormat() const { return output_format_; }

  // GpuIds of gpus with valid data in the GpuDataMap
  virtual std::vector<GpuId> getUsedGpuIds() const = 0;

 protected:
  DataInputFormat input_format_;
  DataOutputFormat output_format_;

 private:
  // initGpuResources()
  // SQLJSON data tables (e.g. SqlQueryPolyDataTableJSON)
  //  - Runs query if out-of-date
  //  - Creates and populates PerGpuData elements in GpuDataMap (buffer pointers)
  // Embedded data tables (e.g. PolyDataTable)
  //  - Creates PerGpuData elements in GpuDataMap
  //  - Derived class is expected to populate the buffers
  //
  // In the SQLJSON class implementations, initGpuResources calls a local class
  // function runQueryAndInitResources if data is out of date
  // initGpuResources is called by QueryRendererContext::updateConfigGpuResources
  // The SQLJSON class implementations also call runQueryAndInitResources
  // in their constructor during vega parsing, so the first time a vega is rendered
  // we need protect against double query execution
  //
  // TODO(scb): Rename and reconcile with runQueryAndInitResources
  // to simplify extracting query execution
  virtual bool initGpuResources(const GlobalRenderContext& global_ctx) = 0;
  virtual void markForDeletion() {}

  friend class QueryRendererContext;
  friend class VegaParser;
};

//
// class BaseQueryDataTableSQLJSON
//
// Mix-in base class for DataTables that are driven by Sql
// Also provides the Json interface for VegaParser
//
class BaseQueryDataTableSQLJSON : public JSONRefObject {
 public:
  BaseQueryDataTableSQLJSON(QueryRendererContext& ctx,
                            const std::string& name,
                            const JSONLocation& json_loc,
                            const RenderQuerySpecialtyType render_query_type);

  ~BaseQueryDataTableSQLJSON() override;

  QueryDataTableSQL& getQuerySQL() { return query_sql_; }

  // Layouts
  virtual QueryDataLayoutShPtr getVboQueryDataLayout() const {
    return buffer_layouts_.vbo_layout;
  }
  virtual QueryDataLayoutShPtr getSsboQueryDataLayout() const {
    return buffer_layouts_.ssbo_layout;
  }
  gfx::BufferLayoutShPtr getVboBufferLayout() const;
  gfx::BufferLayoutShPtr getSsboBufferLayout() const;

  inline bool hasLayoutChanged(const QDTLayoutChangedFlags layout_change_type) const {
    return (layout_changed_flags_ & layout_change_type) != QDTLayoutChangedFlags::kNone;
  }

  // Results
  const ResultSet* getResultSet() const { return render_query_result_.result_set.get(); }

  inline bool isNonInSitu() const { return render_query_result_.isNonInSitu(); }

  // Json parsing
  virtual bool jsonNeedsUpdating() const { return false; }
  bool updateFromJSONObj(const JSONLocation& json_loc, const bool force_update = false);

 protected:
  void addNonInSituResultsToHitTestCache(const std::string& sql_query,
                                         RenderQueryOutput render_query_output);
  bool executeQuery(
      const JSONLocation* json_loc,
      const OptionalStr& sql_query_override = OptionalStr(),
      const heavyai::InSituFlags insitu_flags = heavyai::InSituFlags::kInSitu);

  // Json serialization
  void toJSONInternal(rapidjson::Value& obj,
                      rapidjson::Document::AllocatorType& allocator) const final {
    THROW_RUNTIME_EX(
        createJSONRefError("Evaluating data table to JSON is not currently supported."));
  }

  // Scene graph and Json parsing
  virtual void updateFromJSONObjInternal(const JSONLocation& json_loc,
                                         const bool force_update = false);
  virtual void postJSONUpdate() {}
  virtual void postSceneGraphUpdate();

  QueryDataTableSQL query_sql_;
  RenderQuerySpecialtyType render_query_type_;
  RenderQueryBufferLayouts buffer_layouts_;
  RenderQueryResult render_query_result_;

  QDTLayoutChangedFlags layout_changed_flags_;

 private:
  virtual bool isInternalCacheUpToDate() { return true; }

  void clear();
  void clearQueryCache();
  void compareLayoutsAndUpdateChangedFlags(const QDTLayoutChangedFlags layout_change_type,
                                           const QueryDataLayout* orig_layout,
                                           const QueryDataLayout* curr_layout);

  friend class QueryRendererContext;
};

}  // namespace QueryRenderer
