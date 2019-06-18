#include "QueryPolyDataTable.h"
#include "QueryRenderer/Cache/PolyCache.h"
#include "QueryRenderer/Cache/ResultCache.h"
#include "QueryRenderer/GlobalRenderContext.h"
#include "QueryRenderer/QueryDataLayout.h"
#include "QueryRenderer/QueryRendererContext.h"
#include "QueryRenderer/Utils/StringUtils.h"
#include "Utils.h"

#include "PolyData2d.h"

#include <GfxDriver/Colors/ColorRGBA.h>
#include <GfxDriver/Drivers/GL/Resources/GLBufferLayout.h>
#include <GfxDriver/Drivers/GL/Resources/GLShaderBlockLayout.h>
#include <GfxDriver/Math/AABox.h>

#include <boost/algorithm/string.hpp>
#include <boost/dynamic_bitset.hpp>
#include <boost/filesystem.hpp>
#include <boost/regex.hpp>

#include <sstream>

#include <QueryEngine/Execute.h>

namespace QueryRenderer {

using ::GfxDriver::BufferAttrType;
using ::GfxDriver::BufferType;
using ::GfxDriver::ColorRGBA;
using ::GfxDriver::ShaderBlockLayoutType;
using ::GfxDriver::GL::GLBufferLayoutShPtr;
using ::GfxDriver::GL::GLIndexBufferShPtr;
using ::GfxDriver::GL::GLIndexBufferWkPtr;
using ::GfxDriver::GL::GLIndirectDrawIndexBufferShPtr;
using ::GfxDriver::GL::GLIndirectDrawIndexBufferWkPtr;
using ::GfxDriver::GL::GLIndirectDrawVertexBufferShPtr;
using ::GfxDriver::GL::GLIndirectDrawVertexBufferWkPtr;
using ::GfxDriver::GL::GLInterleavedBufferLayout;
using ::GfxDriver::GL::GLSequentialBufferLayout;
using ::GfxDriver::GL::GLShaderBlockLayout;
using ::GfxDriver::GL::GLShaderBlockLayoutShPtr;
using ::GfxDriver::GL::GLShaderStorageBufferShPtr;
using ::GfxDriver::GL::GLShaderStorageBufferWkPtr;
using ::GfxDriver::GL::GLUniformBufferShPtr;
using ::GfxDriver::GL::GLUniformBufferWkPtr;
using ::GfxDriver::GL::GLVertexBufferShPtr;
using ::GfxDriver::GL::GLVertexBufferWkPtr;
using ::GfxDriver::GL::IndirectDrawIndexData;
using ::GfxDriver::GL::IndirectDrawVertexData;

namespace {
std::string build_poly_render_query(const std::string& polyTableName,
                                    const std::string& factsTableName,
                                    const std::string& filterExpr,
                                    const std::string& aggExpr,
                                    const std::string& factsKey,
                                    const std::string& polysKey) {
  return "SELECT " + polyTableName + ".rowid, " + aggExpr + " FROM " + factsTableName +
         ", " + polyTableName + " WHERE " + filterExpr +
         (filterExpr.empty() ? "" : " AND ") + factsTableName + "." + factsKey + " = " +
         polyTableName + "." + polysKey + " GROUP BY " + polyTableName + ".rowid;";
}

std::string transform_to_poly_render_query(const std::string& query_str,
                                           const std::string& polyTableName,
                                           const std::string& polysKey) {
  auto result = query_str;
  {
    boost::regex aliased_group_expr{R"(\s+([^\s]+)\s+as\s+([^(\s|,)]+))",
                                    boost::regex::extended | boost::regex::icase};
    boost::smatch what;
    std::string what1, what2;
    if (boost::regex_search(result, what, aliased_group_expr)) {
      what1 = std::string(what[1]);
      what2 = std::string(what[2]);
      result.replace(what.position(), what.length(), " " + what1);
    } else {
      what1 = std::string(what[1]);
      what2 = std::string(what[2]);
    }
    boost::ireplace_all(result, what2, what1);
  }
  std::string groupby_expr;
  {
    boost::regex group_expr{R"(group\s+by\s+([^(\s|;|,)]+))",
                            boost::regex::extended | boost::regex::icase};
    boost::smatch what;
    CHECK(boost::regex_search(result, what, group_expr));
    groupby_expr = what[1];
    boost::ireplace_all(result, std::string(what[1]), polyTableName + ".rowid");
  }
  CHECK(!groupby_expr.empty());
  const auto join_filter = groupby_expr + " = " + polyTableName + "." + polysKey;
  {
    boost::regex where_expr(R"(\s+where\s+(.*)\s+group\s+by)",
                            boost::regex::extended | boost::regex::icase);
    boost::smatch what_where;
    boost::regex from_expr{R"(\s+from\s+([^\s]+)\s+)",
                           boost::regex::extended | boost::regex::icase};
    boost::smatch what_from;
    if (boost::regex_search(result, what_where, where_expr)) {
      result.replace(what_where.position(),
                     what_where.length(),
                     " WHERE " + what_where[1] + " AND " + join_filter + " GROUP BY");
      CHECK(boost::regex_search(result, what_from, from_expr));
      result.replace(what_from.position(),
                     what_from.length(),
                     " FROM " + std::string(what_from[1]) + ", " + polyTableName + " ");
    } else {
      CHECK(boost::regex_search(result, what_from, from_expr));
      result.replace(what_from.position(),
                     what_from.length(),
                     " FROM " + std::string(what_from[1]) + ", " + polyTableName +
                         " WHERE " + join_filter + " ");
    }
  }
  return result;
}

std::pair<OptionalStr, bool> inject_poly_columns_for_render(
    const Executor& executor,
    const std::string& sql_str,
    const std::vector<std::shared_ptr<Analyzer::TargetEntry>>& target_entries) {
  // iterating over all the projected columns from the query looking for any poly
  // columns. If a poly column is found, inject bounds/render group needed to make
  // it renderable. NOTE: injected columns follow a specific naming syntax:
  //   1) <poly column>_bounds
  //   2) <poly column>_render_group
  //
  // NOTE: as of release 4.7, the geo-join group by query generated from immerse is likely
  // going to look something like the following:
  //
  // WITH colors
  //      AS (SELECT contributions.contributor_zipcode AS key0,
  //                 Avg(amount)                       AS color_value
  //          FROM   contributions
  //          GROUP  BY key0)
  // SELECT zipcodes_2017.rowid AS rowid,
  //        colors.key0         AS key0
  // FROM   zipcodes_2017,
  //        colors
  // WHERE  ( zipcodes_2017.zcta5ce10 = colors.key0 )
  //        AND ( St_xmax(zipcodes_2017.omnisci_geo) >= -91.61283200628863
  //              AND St_xmin(zipcodes_2017.omnisci_geo) <= -90.65098959724764
  //              AND St_ymax(zipcodes_2017.omnisci_geo) >= 47.14437950997379
  //              AND St_ymin(zipcodes_2017.omnisci_geo) <= 47.817651039293935 );
  //
  // We now need to handle the WITH clause appropriately.
  //
  // This query can ultimately be run in-situ because the last query stage is just a
  // simple projection. However, hit-testing it will be an issue, so it will need to be
  // forced to run non-in-situ until we have some better mechanics in place to determine
  // whether or not this query will be hit-tested against.
  //
  bool force_non_insitu = false;

  // map used to store unvisited columns. Order shouldn't matter
  std::unordered_set<Analyzer::TargetEntry*> unvisited_polys;
  for (auto& target_entry : target_entries) {
    CHECK(target_entry);
    const auto& col_name = target_entry->get_resname();
    const auto expr = target_entry->get_expr();
    CHECK(expr);
    const auto& type_info = expr->get_type_info();
    if (IS_GEO_POLY(type_info.get_type())) {
      // may need to inject bounds/render group data
      RUNTIME_EX_ASSERT(unvisited_polys.find(target_entry.get()) == unvisited_polys.end(),
                        "Poly geo column \"" + col_name +
                            "\" seems to be referenced twice in the query \"" + sql_str +
                            "\". This is not currently supported when injecting "
                            "render-dependent columns.");
      unvisited_polys.insert(target_entry.get());
    }
  }

  if (unvisited_polys.size()) {
    std::smatch select_match;

    std::regex_search(
        sql_str,
        select_match,
        std::regex(
            R"regex(^\s*(With\s+(\w+\s+AS \((.*?)\)),{0,1}){0,1}(\s*select\s+)(.*?)(\s+from\s*.*))regex",
            std::regex_constants::icase));

    RUNTIME_EX_ASSERT(!select_match.empty(),
                      "Invalid sql \"" + sql_str +
                          "\". Only WITH/SELECT render queries are supported.");
    auto& proj_sub_match = select_match[5];
    auto& with_match = select_match[1];
    auto proj_str = std::string(proj_sub_match);
    bool injected_sql{false};
    for (auto target_entry : unvisited_polys) {
      const auto& col_name = target_entry->get_resname();
      std::string poly_col = col_name, poly_table;
      const auto target_expr = target_entry->get_expr();
      CHECK(target_expr);

      // with the target_expr of the poly column in hand, iterate through the expression
      // hierarchy to get at all the ColumnVar Expr objects. We need this to extract the
      // original column name from the table. For instance, we need to handle this
      // projection statement: 'SELECT omnisci_geo as poly_column FROM ...' and need to be
      // able to get the omnisci_geo column name from the table. This is easier to do
      // iterating through the Expr hierarchy rather than additional regexes.
      //
      // NOTE: for now we will not include columns in aggregate functions.
      // TODO(croot): support aggregate functions? i.e. SAMPLE(omnisci_geo)
      const auto include_aggs{true};
      std::set<const Analyzer::ColumnVar*,
               bool (*)(const Analyzer::ColumnVar*, const Analyzer::ColumnVar*)>
          colvar_set(Analyzer::ColumnVar::colvar_comp);
      target_expr->collect_column_var(colvar_set, include_aggs);

      // only support projection statements with a single ColumnVar. Anything more complex
      // (i.e. CASE) will invalidate the query
      if (colvar_set.size() == 1) {
        auto col_expr_ptr = *colvar_set.begin();
        const auto cd = executor.getColumnDescriptor(col_expr_ptr);
        if (cd) {
          poly_col = cd->columnName;
          const auto cat = executor.getCatalog();
          const auto td = (cat ? cat->getMetadataForTable(cd->tableId) : nullptr);
          if (td) {
            poly_table = td->tableName;
          }
        }

        // Now gather the aggregate expressions. The SAMPLE(<poly geo col>) is the only
        // other thing other than a simple projection currently supported. Again,
        // gathering via the Expr hierarchy is easier than complex regexes
        std::list<const Analyzer::Expr*> agg_list;
        target_expr->find_expr(
            [](const auto* expr) {
              if (dynamic_cast<const Analyzer::AggExpr*>(expr)) {
                return true;
              }
              return false;
            },
            agg_list);

        // TODO(croot): let's not hardcode the suffixes as they're used in
        // ExecuteRenderInterface.cpp as well
        std::map<std::string, std::string> cols_to_check = {
            {col_name + "_render_group", "OmniSci_Geo_PolyRenderGroup"}};
        bool do_sample = false;
        if (agg_list.size()) {
          RUNTIME_EX_ASSERT(agg_list.size() == 1,
                            "Cannot inject render-dependent columns for poly column \"" +
                                col_name +
                                "\". Injection currently does not support embedded "
                                "aggregates on geo columns. Query \"" +
                                sql_str + "\".");
          const auto agg_expr = dynamic_cast<const Analyzer::AggExpr*>(*agg_list.begin());
          CHECK(agg_expr);
          RUNTIME_EX_ASSERT(
              agg_expr->get_arg() == col_expr_ptr,
              "Geo column \"" + poly_col +
                  "\" is more than 1 level deep in an aggregate function in query \"" +
                  sql_str +
                  "\". This is not currently supported when injecting render-dependent "
                  "columns.");

          RUNTIME_EX_ASSERT(agg_expr->get_aggtype() == SQLAgg::kSAMPLE,
                            "Only SAMPLE() aggregates are currently supported when "
                            "injecting render-dependent columns. Geo column: \"" +
                                poly_col + "\", query: \"" + sql_str + "\"");

          cols_to_check.insert({col_name + "_xmin", "ST_XMin"});
          cols_to_check.insert({col_name + "_xmax", "ST_XMax"});
          cols_to_check.insert({col_name + "_ymin", "ST_YMin"});
          cols_to_check.insert({col_name + "_ymax", "ST_YMax"});
          do_sample = true;
        } else if (with_match.matched) {
          cols_to_check.insert({col_name + "_xmin", "ST_XMin"});
          cols_to_check.insert({col_name + "_xmax", "ST_XMax"});
          cols_to_check.insert({col_name + "_ymin", "ST_YMin"});
          cols_to_check.insert({col_name + "_ymax", "ST_YMax"});
          force_non_insitu = true;
        } else {
          cols_to_check.insert({col_name + "_bounds", "OmniSci_Geo_PolyBoundsPtr"});
        }

        for (auto& item : cols_to_check) {
          // this is a rare edge-case and should not be hit, but if it does, it'll require
          // more sophisticated regexes
          RUNTIME_EX_ASSERT(proj_str.find(item.first) == std::string::npos,
                            "Trying to inject render-dependent column with name \"" +
                                item.first +
                                "\" but the column already exists in query \"" + sql_str +
                                "\". This is not yet supported.");
        }

        // append the sql for the additional in-situ poly columns
        // build the inject projection string first

        // add the first comma, since we're appending this projected sql str to the
        // original projected sql NOTE: something like this: 'SELECT <projected col str>,
        // FROM <table>' should've resulted in a parser error, so it's safe to assume that
        // we can add the comma here without issue.
        std::string inject_str = ",";
        if (do_sample) {
          for (auto& item : cols_to_check) {
            inject_str +=
                " SAMPLE(" + item.second + "(" + poly_col + ")) AS " + item.first + ",";
          }
        } else {
          for (auto& item : cols_to_check) {
            inject_str += " " + item.second + "(" + poly_col + ") AS " + item.first + ",";
          }
        }
        inject_str.pop_back();  // remove the last ','

        // append to the projected column portion of the sql
        proj_str += inject_str;
        injected_sql = true;
      }
    }
    if (injected_sql) {
      auto sql_str_copy = sql_str;
      auto pos = proj_sub_match.first - sql_str.begin();
      return std::make_pair(sql_str_copy.replace(pos, proj_sub_match.length(), proj_str),
                            force_non_insitu);
    }
  }
  return std::make_pair(OptionalStr(), force_non_insitu);
}  // namespace
}  // namespace

std::string BaseQueryPolyDataTable::xcoordName = "x";
std::string BaseQueryPolyDataTable::ycoordName = "y";

GLVertexBufferWkPtr BaseQueryPolyDataTable::getGLVertexBuffer(const GpuId& gpuId) const {
  auto itr = _perGpuData.find(gpuId);
  RUNTIME_EX_ASSERT(
      itr != _perGpuData.end(),
      "Cannot find gpu id: " + std::to_string(gpuId) +
          " in per-gpu resources. Used gpus: " + to_string(getUsedGpuIds()));

  return (itr->second.vbo ? itr->second.vbo->getGLVertexBufferPtr() : nullptr);
}

GLShaderStorageBufferWkPtr BaseQueryPolyDataTable::getGLShaderStorageBuffer(
    const GpuId& gpuId) const {
  auto itr = _perGpuData.find(gpuId);
  RUNTIME_EX_ASSERT(
      itr != _perGpuData.end(),
      "Cannot find gpu id: " + std::to_string(gpuId) +
          " in per-gpu resources. Used gpus: " + to_string(getUsedGpuIds()));

  return (itr->second.ssbo ? itr->second.ssbo->getGLShaderStorageBufferPtr() : nullptr);
}

GLIndirectDrawVertexBufferWkPtr
BaseQueryPolyDataTable::getGLIndirectDrawVertexBuffer_lines(const GpuId& gpuId) const {
  auto itr = _perGpuData.find(gpuId);
  RUNTIME_EX_ASSERT(
      itr != _perGpuData.end(),
      "Cannot find gpu id: " + std::to_string(gpuId) +
          " in per-gpu resources. Used gpus: " + to_string(getUsedGpuIds()));

  return (itr->second.ivbo_lines ? itr->second.ivbo_lines->getGLIndirectVboPtr()
                                 : nullptr);
}

GLIndirectDrawVertexBufferWkPtr
BaseQueryPolyDataTable::getGLIndirectDrawVertexBuffer_polys(const GpuId& gpuId) const {
  auto itr = _perGpuData.find(gpuId);
  RUNTIME_EX_ASSERT(
      itr != _perGpuData.end(),
      "Cannot find gpu id: " + std::to_string(gpuId) +
          " in per-gpu resources. Used gpus: " + to_string(getUsedGpuIds()));

  return (itr->second.ivbo_polys ? itr->second.ivbo_polys->getGLIndirectVboPtr()
                                 : nullptr);
}

GLIndirectDrawVertexBufferWkPtr
BaseQueryPolyDataTable::getGLIndirectDrawVertexBuffer_bounds(const GpuId& gpuId) const {
  auto itr = _perGpuData.find(gpuId);
  RUNTIME_EX_ASSERT(
      itr != _perGpuData.end(),
      "Cannot find gpu id: " + std::to_string(gpuId) +
          " in per-gpu resources. Used gpus: " + to_string(getUsedGpuIds()));

  return (itr->second.ivbo_bounds ? itr->second.ivbo_bounds->getGLIndirectVboPtr()
                                  : nullptr);
}

void BaseQueryPolyDataTable::setRowsAndPolysPerRenderGroup(
    const GpuId& gpuId,
    RowsAndPolysPerRenderGroupUqPtr&& rowsAndPolysPerRenderGroup) {
  auto itr = _perGpuData.find(gpuId);
  RUNTIME_EX_ASSERT(
      itr != _perGpuData.end(),
      "Cannot find gpu id: " + std::to_string(gpuId) +
          " in per-gpu resources. Used gpus: " + to_string(getUsedGpuIds()));
  itr->second.rows_and_polys_per_render_group = std::move(rowsAndPolysPerRenderGroup);
}

const RowsAndPolysPerRenderGroup& BaseQueryPolyDataTable::getRowsAndPolysPerRenderGroup(
    const GpuId& gpuId) const {
  auto itr = _perGpuData.find(gpuId);
  RUNTIME_EX_ASSERT(
      itr != _perGpuData.end(),
      "Cannot find gpu id: " + std::to_string(gpuId) +
          " in per-gpu resources. Used gpus: " + to_string(getUsedGpuIds()));
  return *itr->second.rows_and_polys_per_render_group;
}

std::set<GpuId> BaseQueryPolyDataTable::getUsedGpuIds() const {
  std::set<GpuId> rtn;

  for (auto& itr : _perGpuData) {
    rtn.insert(itr.first);
  }

  return rtn;
}

PolyTableByteData BaseQueryPolyDataTable::getPolyBufferByteData(
    const GpuId& gpuId) const {
  auto itr = _perGpuData.find(gpuId);
  RUNTIME_EX_ASSERT(
      itr != _perGpuData.end(),
      "Cannot find gpu id: " + std::to_string(gpuId) +
          " in per-gpu resources. Used gpus: " + to_string(getUsedGpuIds()));

  return {
      (itr->second.vbo ? static_cast<int>(itr->second.vbo->getNumBytes()) : 0),
      (itr->second.ivbo_lines ? static_cast<int>(itr->second.ivbo_lines->getNumBytes())
                              : 0),
      (itr->second.ivbo_polys ? static_cast<int>(itr->second.ivbo_polys->getNumBytes())
                              : 0),
      (itr->second.ivbo_bounds ? static_cast<int>(itr->second.ivbo_bounds->getNumBytes())
                               : 0),
      (itr->second.ssbo ? static_cast<int>(itr->second.ssbo->getNumBytes()) : 0),
  };
}

PolyTableDataInfo BaseQueryPolyDataTable::getPolyBufferData(const GpuId& gpuId) const {
  auto itr = _perGpuData.find(gpuId);
  RUNTIME_EX_ASSERT(
      itr != _perGpuData.end(),
      "Cannot find gpu id: " + std::to_string(gpuId) +
          " in per-gpu resources. Used gpus: " + to_string(getUsedGpuIds()));

  PolyTableDataInfo bufferData;

  bufferData.numVerts = (itr->second.vbo ? itr->second.vbo->numVertices() : 0);
  bufferData.numLineLoops =
      (itr->second.ivbo_lines ? itr->second.ivbo_lines->numItems() : 0);
  bufferData.numPolys = (itr->second.ivbo_polys ? itr->second.ivbo_polys->numItems() : 0);
  bufferData.numBounds =
      (itr->second.ivbo_bounds ? itr->second.ivbo_bounds->numItems() : 0);
  bufferData.numDataBytes = (itr->second.ssbo ? itr->second.ssbo->getNumUsedBytes() : 0);

  return bufferData;
}

void BaseQueryPolyDataTable::_initGpuResourcesFromBuffers(
    const GlobalRenderContext& globalContext,
    const std::string& vega_data_table_name) {
  // TODO(croot/simon): collapse this function into BQDT

  std::vector<GpuId> unusedGpus;
  switch (getType()) {
    case QueryDataTableType::EMBEDDED:
    case QueryDataTableType::URL: {
      // forcing these tables to always be on the first gpu
      auto& qrm_per_gpu_data = globalContext.getRootPerGpuData();
      auto itr = qrm_per_gpu_data.begin();
      if (_perGpuData.find((*itr)->getGpuId()) == _perGpuData.end()) {
        _perGpuData.emplace(std::piecewise_construct,
                            std::forward_as_tuple((*itr)->getGpuId()),
                            std::forward_as_tuple(**itr));
      }

      for (++itr; itr != qrm_per_gpu_data.end(); ++itr) {
        unusedGpus.push_back((*itr)->getGpuId());
      }

      break;
    }
    case QueryDataTableType::SQLQUERY: {
      RUNTIME_EX_ASSERT(vega_data_table_name.size() > 0,
                        "Unable to find name for poly data table when attempting to "
                        "initialize from buffers.");
      for (const auto& item : globalContext.getRootPerGpuData()) {
        auto tmpDataPtrs = item->getTmpPolyBuffersForDataTable(vega_data_table_name);
        if (tmpDataPtrs) {
          auto rtn = _perGpuData.emplace(std::piecewise_construct,
                                         std::forward_as_tuple(item->getGpuId()),
                                         std::forward_as_tuple(*item));

          auto queryResultVertexBufferShPtr = tmpDataPtrs->verts.lock();
          if (queryResultVertexBufferShPtr) {
            rtn.first->second.vbo = queryResultVertexBufferShPtr;
          }

          auto queryResultLineDrawStructShPtr = tmpDataPtrs->lineDrawStruct.lock();
          if (queryResultLineDrawStructShPtr) {
            rtn.first->second.ivbo_lines = queryResultLineDrawStructShPtr;
          }

          auto queryResultPolyDrawStructShPtr = tmpDataPtrs->polyDrawStruct.lock();
          if (queryResultPolyDrawStructShPtr) {
            rtn.first->second.ivbo_polys = queryResultPolyDrawStructShPtr;
          }

          auto queryResultBoundsDrawStructShPtr = tmpDataPtrs->boundsDrawStruct.lock();
          if (queryResultBoundsDrawStructShPtr) {
            rtn.first->second.ivbo_bounds = queryResultBoundsDrawStructShPtr;
          }

          auto queryResultShaderStorageBufferShPtr = tmpDataPtrs->perRowData.lock();
          if (queryResultShaderStorageBufferShPtr) {
            rtn.first->second.ssbo = queryResultShaderStorageBufferShPtr;
          }

          // also find the matching temp RowsAndPolysPerRenderGroup for this data table
          if (item->hasRowsAndPolysPerRenderGroupForDataTable(vega_data_table_name)) {
            // and move it over (avoid copy)
            rtn.first->second.rows_and_polys_per_render_group =
                item->extractRowsAndPolysPerRenderGroupForDataTable(vega_data_table_name);
          }
        } else {
          unusedGpus.push_back(item->getGpuId());
        }
      }
      break;
    }
    default:
      THROW_RUNTIME_EX("Unsupported data table type for multi-gpu configuration: " +
                       std::to_string(static_cast<int>(getType())));
  }

  for (auto gpuId : unusedGpus) {
    _perGpuData.erase(gpuId);
  }
}

void BaseQueryPolyDataTable::_cleanupGpuResources() {
  for (auto& perGpuDataItem : _perGpuData) {
    perGpuDataItem.second.vbo = nullptr;
    perGpuDataItem.second.ssbo = nullptr;
    perGpuDataItem.second.ivbo_lines = nullptr;
    perGpuDataItem.second.ivbo_polys = nullptr;
    perGpuDataItem.second.ivbo_bounds = nullptr;
    perGpuDataItem.second.rows_and_polys_per_render_group = nullptr;
  }
}

std::set<GpuId> SqlQueryPolyDataTableCache::getUsedGpuIds() const {
  std::set<GpuId> rtn;

  CHECK(_cachedVboQueryDataLayoutPtr);
  CHECK(_cachedSsboQueryDataLayoutPtr);
  for (auto& itr : _perGpuData) {
    if (itr.second.vbo && itr.second.vbo->numVertices(_cachedVboQueryDataLayoutPtr) &&
        itr.second.ssbo &&
        itr.second.ssbo->getNumUsedBytes(_cachedSsboQueryDataLayoutPtr)) {
      rtn.insert(itr.first);
    }
  }

  return rtn;
}

bool SqlQueryPolyDataTableCache::hasData() const {
  CHECK(_cachedVboQueryDataLayoutPtr);
  CHECK(_cachedSsboQueryDataLayoutPtr);
  for (auto& item : _perGpuData) {
    if (item.second.vbo && item.second.vbo->numVertices(_cachedVboQueryDataLayoutPtr) &&
        item.second.ssbo &&
        item.second.ssbo->getNumUsedBytes(_cachedSsboQueryDataLayoutPtr)) {
      return true;
    }
  }
  return false;
}

bool SqlQueryPolyDataTableCache::hasAttribute(const std::string& attrName) const {
  return (_cachedVboQueryDataLayoutPtr &&
          _cachedVboQueryDataLayoutPtr->hasAttribute(attrName)) ||
         (_cachedSsboQueryDataLayoutPtr &&
          _cachedSsboQueryDataLayoutPtr->hasAttribute(attrName));
}

std::set<std::string> SqlQueryPolyDataTableCache::getAllAttrNames() const {
  std::set<std::string> rtn;
  auto itr = _perGpuData.begin();
  if (itr == _perGpuData.end()) {
    return rtn;
  }

  CHECK(_cachedVboQueryDataLayoutPtr);
  CHECK(_cachedSsboQueryDataLayoutPtr);
  CHECK(!itr->second.vbo ||
        itr->second.vbo->hasBufferLayout(_cachedVboQueryDataLayoutPtr));
  auto attrs = _cachedVboQueryDataLayoutPtr->getAllAttrNames();
  std::copy(attrs.begin(), attrs.end(), std::inserter(rtn, rtn.end()));

  CHECK(!itr->second.ssbo ||
        itr->second.ssbo->hasBufferLayout(_cachedSsboQueryDataLayoutPtr));
  attrs = _cachedSsboQueryDataLayoutPtr->getAllAttrNames();
  std::copy(attrs.begin(), attrs.end(), std::inserter(rtn, rtn.end()));

  return rtn;
}

QueryBufferWkPtr SqlQueryPolyDataTableCache::getAttributeDataBuffer(
    const GpuId& gpuId,
    const std::string& attrName) {
  auto itr = _perGpuData.find(gpuId);

  RUNTIME_EX_ASSERT(itr != _perGpuData.end(),
                    "Cannot get attribute data buffer for gpu: " + std::to_string(gpuId) +
                        ". Used gpus: " + to_string(getUsedGpuIds()));

  CHECK(_cachedVboQueryDataLayoutPtr);
  CHECK(_cachedSsboQueryDataLayoutPtr);
  if (itr->second.vbo &&
      itr->second.vbo->hasAttribute(attrName, _cachedVboQueryDataLayoutPtr)) {
    return itr->second.vbo;
  } else if (itr->second.ssbo &&
             itr->second.ssbo->hasAttribute(attrName, _cachedSsboQueryDataLayoutPtr)) {
    return itr->second.ssbo;
  } else {
    THROW_RUNTIME_EX("getAttributeDataBuffer(): attribute \"" + attrName +
                     "\" does not exist.");
  }

  return QueryBufferWkPtr();
}

std::map<GpuId, QueryBufferWkPtr> SqlQueryPolyDataTableCache::getAttributeDataBuffers(
    const std::string& attrName) {
  std::map<GpuId, QueryBufferWkPtr> rtn;
  std::map<GpuId, QueryBufferWkPtr>::iterator insertedItr;

  if (hasData()) {
    // Note: not checking that the data layout ptrs exist here because that would already
    // be done in hasData()
    for (auto& itr : _perGpuData) {
      if (itr.second.vbo &&
          itr.second.vbo->hasAttribute(attrName, _cachedVboQueryDataLayoutPtr)) {
        insertedItr = rtn.insert({itr.first, itr.second.vbo}).first;
      } else if (itr.second.ssbo &&
                 itr.second.ssbo->hasAttribute(attrName, _cachedSsboQueryDataLayoutPtr)) {
        insertedItr = rtn.insert({itr.first, itr.second.ssbo}).first;
      } else {
        RUNTIME_EX_ASSERT(!itr.second.ssbo,
                          "Cannot get data buffer for attribute \"" + attrName +
                              "\". The attribute does not exist in the poly data.");
        // if we reach here, the data is empty, or in other words possible empty query
        // Note: we're only checking for the existence of the uniform buffer above
        // because the vbo may be populated due to a cache.
        // If the ubo doesn't exist, that means the query returned 0 results.
        continue;
      }

      CHECK(!rtn.begin()->second.expired() && !insertedItr->second.expired() &&
            rtn.begin()->second.lock()->getResourceType() ==
                insertedItr->second.lock()->getResourceType());
    }
  }

  return rtn;
}

SQLTypeInfo SqlQueryPolyDataTableCache::getAttributeTypeInfo(
    const std::string& attrName) const {
  auto itr = _perGpuData.begin();
  // all buffers should have the same set of attributes, so only need to check the first
  // one.
  RUNTIME_EX_ASSERT(itr != _perGpuData.end(),
                    "Cannot get attribute type for \"" + attrName +
                        "\". There is no poly data defined.");

  CHECK(_cachedVboQueryDataLayoutPtr);
  CHECK(_cachedSsboQueryDataLayoutPtr);
  if (_cachedVboQueryDataLayoutPtr->hasAttribute(attrName)) {
    CHECK(!itr->second.vbo ||
          itr->second.vbo->hasBufferLayout(_cachedVboQueryDataLayoutPtr));
    return _cachedVboQueryDataLayoutPtr->getAttrSQLTypeInfoRef(attrName);
  }

  if (_cachedSsboQueryDataLayoutPtr->hasAttribute(attrName)) {
    CHECK(!itr->second.ssbo ||
          itr->second.ssbo->hasBufferLayout(_cachedSsboQueryDataLayoutPtr));
    return _cachedSsboQueryDataLayoutPtr->getAttrSQLTypeInfoRef(attrName);
  }

  THROW_RUNTIME_EX("Cannot get attribute type for \"" + attrName +
                   "\". The attribute does not exist in the poly data.");
  return SQLTypeInfo();
}

QueryDataType SqlQueryPolyDataTableCache::getAttributeType(
    const std::string& attrName) const {
  return convertToQueryDataType(getAttributeGLType(attrName));
}

BufferAttrType SqlQueryPolyDataTableCache::getAttributeGLType(
    const std::string& attrName) const {
  // all buffers should have the same set of attributes, so only need to check the first
  // one.
  auto itr = _perGpuData.begin();
  RUNTIME_EX_ASSERT(itr != _perGpuData.end(),
                    "Cannot get attribute type for \"" + attrName +
                        "\". There is no poly data defined.");

  bool invbo = false;
  CHECK(_cachedVboQueryDataLayoutPtr);
  CHECK(_cachedSsboQueryDataLayoutPtr);
  const auto gllayout = ((invbo = _cachedVboQueryDataLayoutPtr->hasAttribute(attrName))
                             ? _cachedVboQueryDataLayoutPtr->getBufferLayout()
                             : (_cachedSsboQueryDataLayoutPtr->hasAttribute(attrName)
                                    ? _cachedSsboQueryDataLayoutPtr->getBufferLayout()
                                    : nullptr));
  if (gllayout) {
    if (invbo) {
      CHECK(!itr->second.vbo ||
            itr->second.vbo->hasBufferLayout(_cachedVboQueryDataLayoutPtr));
    } else {
      CHECK(!itr->second.ssbo ||
            itr->second.ssbo->hasBufferLayout(_cachedSsboQueryDataLayoutPtr));
    }
    return gllayout->getAttributeType(attrName);
  }

  THROW_RUNTIME_EX("Cannot get attribute type for \"" + attrName +
                   "\". The attribute does not exist in the poly data.");
  return BufferAttrType::kInt;
}

GLBufferLayoutShPtr SqlQueryPolyDataTableCache::getAttributeGLDataLayout(
    const std::string& attrName) {
  // all buffers should have the same set of attributes, so only need to check the first
  // one.
  auto itr = _perGpuData.begin();
  RUNTIME_EX_ASSERT(
      itr != _perGpuData.end(),
      "Cannot get layout for \"" + attrName + "\". There is no poly data defined.");
  bool invbo = false;
  CHECK(_cachedVboQueryDataLayoutPtr);
  CHECK(_cachedSsboQueryDataLayoutPtr);
  const auto gllayout = ((invbo = _cachedVboQueryDataLayoutPtr->hasAttribute(attrName))
                             ? _cachedVboQueryDataLayoutPtr->getBufferLayout()
                             : (_cachedSsboQueryDataLayoutPtr->hasAttribute(attrName)
                                    ? _cachedSsboQueryDataLayoutPtr->getBufferLayout()
                                    : nullptr));
  if (gllayout) {
    if (invbo) {
      CHECK(!itr->second.vbo ||
            itr->second.vbo->hasBufferLayout(_cachedVboQueryDataLayoutPtr));
    } else {
      CHECK(!itr->second.ssbo ||
            itr->second.ssbo->hasBufferLayout(_cachedSsboQueryDataLayoutPtr));
    }
    return gllayout;
  }

  THROW_RUNTIME_EX("Cannot get layout for \"" + attrName +
                   "\". The attribute does not exist in the poly data.");
  return nullptr;
}

int SqlQueryPolyDataTableCache::numRows(const GpuId& gpuId) {
  auto itr = _perGpuData.find(gpuId);

  RUNTIME_EX_ASSERT(itr != _perGpuData.end(),
                    "Cannot find poly data on gpu " + std::to_string(gpuId) +
                        ". Used gpus: " + to_string(getUsedGpuIds()));

  return (itr->second.ivbo_polys
              ? itr->second.ivbo_polys->numItems()
              : 0);  // @TODO does this need to be numPolys or numBounds?
}

BaseQueryPolyDataTable::PerGpuData& SqlQueryPolyDataTableCache::getQueryBuffers(
    const GpuId& gpuId) {
  auto itr = _perGpuData.find(gpuId);
  RUNTIME_EX_ASSERT(itr != _perGpuData.end(),
                    "Cannot find poly data on gpu " + std::to_string(gpuId) +
                        ". Used gpus: " + to_string(getUsedGpuIds()));

  return itr->second;
}

BaseQueryPolyDataTable::PerGpuData& SqlQueryPolyDataTableCache::setUsedGpu(
    RootPerGpuData& rootData) {
  // NOTE: currently only supports rendering polys on a single gpu
  // TODO(croot): support multi-gpu poly rendering?
  auto itr = _perGpuData.find(rootData.getGpuId());
  if (itr != _perGpuData.end()) {
    return itr->second;
  }

  _perGpuData.clear();
  auto insertItr = _perGpuData.emplace(std::piecewise_construct,
                                       std::forward_as_tuple(rootData.getGpuId()),
                                       std::forward_as_tuple(rootData));
  CHECK(insertItr.second);
  return insertItr.first->second;
}

void SqlQueryPolyDataTableCache::clear() {
  _perGpuData.clear();
  _resultRows.reset();
  _rowSetMemOwner.reset();
  _cachedVboQueryDataLayoutPtr.reset();
  _cachedSsboQueryDataLayoutPtr.reset();
}

bool SqlQueryPolyDataTableCache::isCleared() const {
  return !_perGpuData.size() && !_resultRows && !_rowSetMemOwner &&
         !_cachedVboQueryDataLayoutPtr && !_cachedSsboQueryDataLayoutPtr;
}

#ifdef HAVE_CUDA
PolyCudaHandles SqlQueryPolyDataTableCache::getCudaHandlesPreQuery(const GpuId& gpuId) {
  auto itr = _perGpuData.find(gpuId);
  RUNTIME_EX_ASSERT(itr != _perGpuData.end(),
                    "Cannot find poly data on gpu " + std::to_string(gpuId) +
                        ". Used gpus: " + to_string(getUsedGpuIds()));

  PolyCudaHandles rtn;

  if (itr->second.vbo) {
    rtn.verts = itr->second.vbo->getCudaHandlePreQuery();
  }

  if (itr->second.ssbo) {
    rtn.perRowData = itr->second.ssbo->getCudaHandlePreQuery();
  }

  if (itr->second.ivbo_lines) {
    rtn.lineDrawStruct = itr->second.ivbo_lines->getCudaHandlePreQuery();
  }

  if (itr->second.ivbo_polys) {
    rtn.polyDrawStruct = itr->second.ivbo_polys->getCudaHandlePreQuery();
  }

  if (itr->second.ivbo_bounds) {
    rtn.boundsDrawStruct = itr->second.ivbo_bounds->getCudaHandlePreQuery();
  }

  return rtn;
}
#endif  // HAVE_CUDA

PolyBufferPtrs SqlQueryPolyDataTableCache::getBufferPtrsPreQuery(const GpuId& gpuId) {
  auto itr = _perGpuData.find(gpuId);
  RUNTIME_EX_ASSERT(itr != _perGpuData.end(),
                    "Cannot find poly data on gpu " + std::to_string(gpuId) +
                        ". Used gpus: " + to_string(getUsedGpuIds()));
  PolyBufferPtrs rtn;
  rtn.verts = itr->second.vbo;
  rtn.lineDrawStruct = itr->second.ivbo_lines;
  rtn.polyDrawStruct = itr->second.ivbo_polys;
  rtn.boundsDrawStruct = itr->second.ivbo_bounds;
  rtn.perRowData = itr->second.ssbo;
  return rtn;
}
void SqlQueryPolyDataTableCache::updatePostQuery(
    const GpuId& gpuId,
    const QueryDataLayoutShPtr& vertLayoutPtr,
    const QueryDataLayoutShPtr& ssboLayoutPtr) {
  auto itr = _perGpuData.find(gpuId);
  RUNTIME_EX_ASSERT(itr != _perGpuData.end(),
                    "Cannot find poly data on gpu " + std::to_string(gpuId) +
                        ". Used gpus: " + to_string(getUsedGpuIds()));

  // NOTE: it is assumed that all the bytes allocated are used
  if (itr->second.vbo) {
    auto usedBytes = itr->second.vbo->getNumBytes();
    itr->second.vbo->updatePostQuery(usedBytes);

    if (vertLayoutPtr) {
      itr->second.vbo->setBufferLayout(
          vertLayoutPtr->convertToBufferLayout(), usedBytes, 0);
    }
  }

  if (itr->second.ssbo) {
    auto usedBytes = itr->second.ssbo->getNumBytes();
    itr->second.ssbo->updatePostQuery(usedBytes);

    if (ssboLayoutPtr) {
      itr->second.ssbo->setBufferLayout(
          ssboLayoutPtr->convertToSSBOLayout(), usedBytes, 0);
    }
  }

  if (itr->second.ivbo_lines) {
    itr->second.ivbo_lines->updatePostQuery(itr->second.ivbo_lines->getNumBytes());
  }

  if (itr->second.ivbo_polys) {
    itr->second.ivbo_polys->updatePostQuery(itr->second.ivbo_polys->getNumBytes());
  }

  if (itr->second.ivbo_bounds) {
    itr->second.ivbo_bounds->updatePostQuery(itr->second.ivbo_bounds->getNumBytes());
  }
}

bool SqlQueryPolyDataTableCache::_initGpuResources(
    const GlobalRenderContext& globalContext) {
  // this does nothing as this class is used as a cache and is updated by the
  // manager of the cache where appropriate.
  return false;
}

void SqlQueryPolyDataTableCache::setVboLayout(const QueryDataLayoutShPtr& vboLayout) {
  CHECK(vboLayout);
  _cachedVboQueryDataLayoutPtr = vboLayout;
  if (!_cachedVboQueryDataLayoutPtr->hasBeenConverted()) {
    _cachedVboQueryDataLayoutPtr->convertToBufferLayout();
  }
}

void SqlQueryPolyDataTableCache::setSsboLayout(const QueryDataLayoutShPtr& ssboLayout) {
  CHECK(ssboLayout);
  _cachedSsboQueryDataLayoutPtr = ssboLayout;
  if (!_cachedSsboQueryDataLayoutPtr->hasBeenConverted()) {
    _cachedSsboQueryDataLayoutPtr->convertToSSBOLayout();
  }
}

SqlQueryPolyDataTableJSON::SqlQueryPolyDataTableJSON(QueryRendererContext& ctx,
                                                     const std::string& name,
                                                     const JSONLocation& json_loc)
    : BaseQueryPolyDataTable(QueryDataTableType::SQLQUERY)
    , BaseQueryDataTableSQLJSON(ctx, name, json_loc, RenderQuerySpecialtyType::POLYS)
    , _justInitialized(false)
    , _queryTypeChanged(true) {
  _updateFromJSONObj(json_loc);
}

SqlQueryPolyDataTableJSON::~SqlQueryPolyDataTableJSON() {
  if (_sqlCache) {
    _ctx.getGlobalContext().getPolyCacheMap().notifyCacheRelease(_sqlCache);
  }
}

bool SqlQueryPolyDataTableJSON::hasData() const {
  if (_usesTmpBuffers) {
    auto vbolayout = getVboQueryDataLayout();
    CHECK(vbolayout);
    for (auto& item : _perGpuData) {
      if (item.second.vbo && item.second.vbo->numVertices(vbolayout)) {
        return true;
      }
    }
    return false;
  }
  return (_sqlCache ? _sqlCache->hasData() : false);
}

bool SqlQueryPolyDataTableJSON::hasAttribute(const std::string& attrName) const {
  if (_usesTmpBuffers) {
    const auto vbolayout = getVboQueryDataLayout();
    if (vbolayout && vbolayout->hasAttribute(attrName)) {
      return true;
    }
    const auto ssbolayout = getSsboQueryDataLayout();
    return ssbolayout && ssbolayout->hasAttribute(attrName);
  }
  return (_sqlCache ? _sqlCache->hasAttribute(attrName) : false);
}

std::set<std::string> SqlQueryPolyDataTableJSON::getAllAttrNames() const {
  if (_usesTmpBuffers) {
    std::set<std::string> rtn;
    const auto vbolayout = getVboQueryDataLayout();
    if (vbolayout) {
      auto attrs = vbolayout->getAllAttrNames();
      std::copy(attrs.begin(), attrs.end(), std::inserter(rtn, rtn.end()));
    }
    const auto ssbolayout = getSsboQueryDataLayout();
    if (ssbolayout) {
      auto attrs = ssbolayout->getAllAttrNames();
      std::copy(attrs.begin(), attrs.end(), std::inserter(rtn, rtn.end()));
    }
    return rtn;
  }
  if (!_sqlCache) {
    return {};
  }
  return _sqlCache->getAllAttrNames();
}

QueryBufferWkPtr SqlQueryPolyDataTableJSON::getAttributeDataBuffer(
    const GpuId& gpuId,
    const std::string& attrName) {
  if (_usesTmpBuffers || _ctx.isLeafRender()) {
    auto itr = _perGpuData.find(gpuId);
    RUNTIME_EX_ASSERT(itr != _perGpuData.end(),
                      createJSONRefError("Cannot get attribute data buffer for gpu " +
                                         std::to_string(gpuId) +
                                         ". Used gpus: " + to_string(getUsedGpuIds())));
    const auto vbolayout = getVboQueryDataLayout();
    const auto ssbolayout = getSsboQueryDataLayout();
    CHECK(vbolayout);
    CHECK(ssbolayout);
    if (itr->second.vbo && itr->second.vbo->hasAttribute(attrName, vbolayout)) {
      return itr->second.vbo;
    } else if (itr->second.ssbo && itr->second.ssbo->hasAttribute(attrName, ssbolayout)) {
      return itr->second.ssbo;
    } else {
      THROW_RUNTIME_EX(
          createJSONRefError("Attribute \"" + attrName + "\" does not exist."));
    }
    return QueryBufferWkPtr();
  }
  RUNTIME_EX_ASSERT(_sqlCache,
                    "Cannot get attribute data buffer for attr \"" + attrName +
                        "\". The poly cache is undefined.");

  CHECK(!_vboQueryDataLayoutPtr ||
        _vboQueryDataLayoutPtr == _sqlCache->_cachedVboQueryDataLayoutPtr);
  CHECK(_ssboQueryDataLayoutPtr == _sqlCache->_cachedSsboQueryDataLayoutPtr);
  return _sqlCache->getAttributeDataBuffer(gpuId, attrName);
}

std::map<GpuId, QueryBufferWkPtr> SqlQueryPolyDataTableJSON::getAttributeDataBuffers(
    const std::string& attrName) {
  if (_usesTmpBuffers || _ctx.isLeafRender()) {
    std::map<GpuId, QueryBufferWkPtr> rtn;
    std::map<GpuId, QueryBufferWkPtr>::iterator insertedItr;
    if (hasData()) {
      // Note: not checking that the data layout ptrs exist here because that would
      // already be done in hasData()
      const auto vbolayout = getVboQueryDataLayout();
      const auto ssbolayout = getSsboQueryDataLayout();
      CHECK(vbolayout);
      CHECK(ssbolayout);
      for (auto& itr : _perGpuData) {
        if (itr.second.vbo && itr.second.vbo->hasAttribute(attrName, vbolayout)) {
          insertedItr = rtn.insert({itr.first, itr.second.vbo}).first;
        } else if (itr.second.ssbo &&
                   itr.second.ssbo->hasAttribute(attrName, ssbolayout)) {
          insertedItr = rtn.insert({itr.first, itr.second.ssbo}).first;
        } else {
          RUNTIME_EX_ASSERT(
              !itr.second.ssbo,
              createJSONRefError("Cannot get data buffer for \"" + attrName +
                                 "\". The attribute does not exist in the line data."));
          // if we reach here, the data is empty, or in other words possible empty query
          // Note: we're only checking for the existence of the uniform buffer above
          // because the vbo may be populated due to a cache.
          // If the ubo doesn't exist, that means the query returned 0 results.
          continue;
        }
        CHECK(!rtn.begin()->second.expired() && !insertedItr->second.expired() &&
              rtn.begin()->second.lock()->getResourceType() ==
                  insertedItr->second.lock()->getResourceType());
      }
    }
    return rtn;
  }
  RUNTIME_EX_ASSERT(_sqlCache,
                    "Cannot get attribute data buffers for attr \"" + attrName +
                        "\". The poly cache is undefined.");

  CHECK(!_vboQueryDataLayoutPtr ||
        _vboQueryDataLayoutPtr == _sqlCache->_cachedVboQueryDataLayoutPtr);
  CHECK(_ssboQueryDataLayoutPtr == _sqlCache->_cachedSsboQueryDataLayoutPtr);
  return _sqlCache->getAttributeDataBuffers(attrName);
}

SQLTypeInfo SqlQueryPolyDataTableJSON::getAttributeTypeInfo(
    const std::string& attrName) const {
  if (_usesTmpBuffers || _ctx.isLeafRender()) {
    const auto vbolayout = getVboQueryDataLayout();
    if (vbolayout && vbolayout->hasAttribute(attrName)) {
      return vbolayout->getAttrSQLTypeInfoRef(attrName);
    }

    const auto ssbolayout = getSsboQueryDataLayout();
    if (ssbolayout && ssbolayout->hasAttribute(attrName)) {
      return ssbolayout->getAttrSQLTypeInfoRef(attrName);
    }

    RUNTIME_EX_ASSERT(vbolayout || ssbolayout,
                      createJSONRefError("Cannot get type for \"" + attrName +
                                         "\". The poly vega data table has no data."));
    THROW_RUNTIME_EX(createJSONRefError("Cannot get type for \"" + attrName +
                                        "\". The attribute does not exist."));
  }
  RUNTIME_EX_ASSERT(_sqlCache,
                    createJSONRefError("Cannot get type info for \"" + attrName +
                                       "\". The poly cache is undefined."));
  CHECK(!_vboQueryDataLayoutPtr ||
        _vboQueryDataLayoutPtr == _sqlCache->_cachedVboQueryDataLayoutPtr);
  CHECK(_ssboQueryDataLayoutPtr == _sqlCache->_cachedSsboQueryDataLayoutPtr);
  return _sqlCache->getAttributeTypeInfo(attrName);
}

QueryDataType SqlQueryPolyDataTableJSON::getAttributeType(
    const std::string& attrName) const {
  if (_usesTmpBuffers || _ctx.isLeafRender()) {
    return convertToQueryDataType(getAttributeGLType(attrName));
  }
  RUNTIME_EX_ASSERT(_sqlCache,
                    createJSONRefError("Cannot get type for \"" + attrName +
                                       "\". The poly cache is undefined."));
  CHECK(!_vboQueryDataLayoutPtr ||
        _vboQueryDataLayoutPtr == _sqlCache->_cachedVboQueryDataLayoutPtr);
  CHECK(_ssboQueryDataLayoutPtr == _sqlCache->_cachedSsboQueryDataLayoutPtr);
  return _sqlCache->getAttributeType(attrName);
}

BufferAttrType SqlQueryPolyDataTableJSON::getAttributeGLType(
    const std::string& attrName) const {
  if (_usesTmpBuffers || _ctx.isLeafRender()) {
    const auto vbolayout = getVboQueryDataLayout();
    const auto ssbolayout = getSsboQueryDataLayout();
    const auto gllayout = (vbolayout && vbolayout->hasAttribute(attrName)
                               ? vbolayout->getBufferLayout()
                               : (ssbolayout && ssbolayout->hasAttribute(attrName)
                                      ? ssbolayout->getBufferLayout()
                                      : nullptr));
    if (gllayout) {
      return gllayout->getAttributeType(attrName);
    }

    RUNTIME_EX_ASSERT(
        vbolayout || ssbolayout,
        createJSONRefError("Cannot get type for \"" + attrName +
                           "\". The poly table has not been initialized with data yet."));
    THROW_RUNTIME_EX(
        createJSONRefError("Cannot get type for \"" + attrName +
                           "\". The attribute does not exist in the line data."));
  }
  RUNTIME_EX_ASSERT(_sqlCache,
                    createJSONRefError("Cannot get type for \"" + attrName +
                                       "\". The poly cache is undefined."));
  CHECK(!_vboQueryDataLayoutPtr ||
        _vboQueryDataLayoutPtr == _sqlCache->_cachedVboQueryDataLayoutPtr);
  CHECK(_ssboQueryDataLayoutPtr == _sqlCache->_cachedSsboQueryDataLayoutPtr);
  return _sqlCache->getAttributeGLType(attrName);
}

GLBufferLayoutShPtr SqlQueryPolyDataTableJSON::getAttributeGLDataLayout(
    const std::string& attrName) {
  if (_usesTmpBuffers || _ctx.isLeafRender()) {
    const auto vbolayout = getVboQueryDataLayout();
    const auto ssbolayout = getSsboQueryDataLayout();
    const auto gllayout = (vbolayout && vbolayout->hasAttribute(attrName)
                               ? vbolayout->getBufferLayout()
                               : (ssbolayout && ssbolayout->hasAttribute(attrName)
                                      ? ssbolayout->getBufferLayout()
                                      : nullptr));
    if (gllayout) {
      return gllayout;
    }

    RUNTIME_EX_ASSERT(vbolayout || ssbolayout,
                      createJSONRefError("Cannot get the layout for \"" + attrName +
                                         "\". The poly vega data table has no data."));

    THROW_RUNTIME_EX(createJSONRefError("Cannot get layout for \"" + attrName +
                                        "\". The attribute does not exist."));
  }
  RUNTIME_EX_ASSERT(_sqlCache,
                    createJSONRefError("Cannot get layout for \"" + attrName +
                                       "\". The poly cache is undefined."));
  CHECK(!_vboQueryDataLayoutPtr ||
        _vboQueryDataLayoutPtr == _sqlCache->_cachedVboQueryDataLayoutPtr);
  CHECK(_ssboQueryDataLayoutPtr == _sqlCache->_cachedSsboQueryDataLayoutPtr);
  return _sqlCache->getAttributeGLDataLayout(attrName);
}

int SqlQueryPolyDataTableJSON::numRows(const GpuId& gpuId) {
  if (_usesTmpBuffers) {
    auto itr = _perGpuData.find(gpuId);
    RUNTIME_EX_ASSERT(
        itr != _perGpuData.end(),
        createJSONRefError("Cannot find poly data on gpu " + std::to_string(gpuId) +
                           ". Used gpus: " + to_string(getUsedGpuIds())));
    return (itr->second.ivbo_bounds ? itr->second.ivbo_bounds->numItems() : 0);
  }
  if (!_sqlCache) {
    return 0;
  }
  return _sqlCache->numRows(gpuId);
}

std::set<GpuId> SqlQueryPolyDataTableJSON::getUsedGpuIds() const {
  if (_usesTmpBuffers || _ctx.isLeafRender()) {
    std::set<GpuId> rtn;
    for (auto& itr : _perGpuData) {
      rtn.insert(itr.first);
    }
    return rtn;
  }
  RUNTIME_EX_ASSERT(
      _sqlCache,
      createJSONRefError("Cannot get used gpus. The poly cache is undefined."));
  return _sqlCache->getUsedGpuIds();
}

void SqlQueryPolyDataTableJSON::setRowsAndPolysPerRenderGroup(
    const GpuId& gpuId,
    RowsAndPolysPerRenderGroupUqPtr&& rowsAndPolysPerRenderGroup) {
  if (_usesTmpBuffers || _ctx.isLeafRender()) {
    auto itr = _perGpuData.find(gpuId);
    RUNTIME_EX_ASSERT(
        itr != _perGpuData.end(),
        createJSONRefError("Cannot find poly data on gpu " + std::to_string(gpuId) +
                           ". Used gpus: " + to_string(getUsedGpuIds())));
    itr->second.rows_and_polys_per_render_group = std::move(rowsAndPolysPerRenderGroup);
    return;
  }
  CHECK(_sqlCache);
  _sqlCache->setRowsAndPolysPerRenderGroup(gpuId, std::move(rowsAndPolysPerRenderGroup));
}

const RowsAndPolysPerRenderGroup&
SqlQueryPolyDataTableJSON::getRowsAndPolysPerRenderGroup(const GpuId& gpuId) const {
  if (_usesTmpBuffers || _ctx.isLeafRender()) {
    auto itr = _perGpuData.find(gpuId);
    RUNTIME_EX_ASSERT(
        itr != _perGpuData.end(),
        createJSONRefError("Cannot find poly data on gpu " + std::to_string(gpuId) +
                           ". Used gpus: " + to_string(getUsedGpuIds())));
    return *itr->second.rows_and_polys_per_render_group;
  }
  CHECK(_sqlCache);
  return _sqlCache->getRowsAndPolysPerRenderGroup(gpuId);
}

bool SqlQueryPolyDataTableJSON::_isInternalCacheUpToDate() {
  if (_usesTmpBuffers) {
    return false;
  }
  const auto primaryTableName = getPrimaryTableName();
  const auto& sqlStrToUse = _getSqlStrToUseRef();
  auto rtn = _ctx.getGlobalContext().hasPolyTableGpuCache(primaryTableName, sqlStrToUse);
  if (rtn) {
    // Need to tell the poly cache manager that this cache will be used. This is necessary
    // in a scenario such as this:
    // There is a multi-layer render done with 2 poly layers. In between two renders,
    // 5 minutes passes (which is the cutoff time to consider a cache up-to-date or not).
    // The sql for the first layer doesn't change between renders, but the second does
    // and it references a different poly table which isn't cached yet. When the 2nd
    // layer's sql is executed, the cache for the first layer is considered unused and is
    // removed even tho it would be used here potentially.
    //
    // In the reverse scenario where the first layer changes, but the second layer doesn't
    // is ok because even tho the cache for the 2nd would be cleared when the 1st layer's
    // sql is executed, the 2nd layer would follow, realize it's cache doesn't exist,
    // and would re-run.
    //
    // TODO(croot): This could be improved by letting the cache manager know before any
    // data updates are performed of all the sql that will be used to render, and it would
    // hold on to those caches (or update all of them) before any queries are run. This is
    // a little tricky tho. This is the easiest fix for now and is generally a rare
    // instance.
    _ctx.getGlobalContext().getPolyCacheMap().notifyCacheToBeUsed(primaryTableName,
                                                                  sqlStrToUse);

    if (_sqlCache) {
      // now make sure we're pointing at a reasonable cache. If we have a scenario where
      // we're looking at overflow buffers that another layer is also using, the sqlCache
      // here could be cleared from the previous render, but rtn is true because the
      // overflow buffers exist from the other layer.
      rtn = rtn && !_sqlCache->isCleared();
    }
  }
  return rtn;
}

void SqlQueryPolyDataTableJSON::_updateFromJSONObj(const JSONLocation& json_loc,
                                                   const bool force) {
  auto currSql = _sqlQueryStr;
  auto currQueryOpts = _queryOpts;
  auto currTableInfo =
      _allTableInfo;  // copies the table info before they are changed in the following
                      // BaseQueryDataTableSQLJSON::_updateFromJSONObj()
                      // Used for extra validation.
                      // NOTE: this is copying a shared ptr. The original shared_ptr is
                      // being reset in the following
                      // BaseQueryDataTableSQLJSON::_updateFromJSONObj() so this should
                      // still be ok.
                      // TODO(croot): remove this if we parse/validate the sql in
                      // BaseQueryDataTableSQLJSON::_updateFromJSONObj()
  CHECK(currTableInfo);
  BaseQueryDataTableSQLJSON::_updateFromJSONObj(json_loc, force);
  CHECK(_allTableInfo);

  bool executeQuery = (currSql != _sqlQueryStr || currQueryOpts != _queryOpts);

  const auto key_loc = json_loc.getMember(JSONSchema_v1::Data::kPolysKeyProp);
  if (key_loc.isValid()) {
    RUNTIME_EX_ASSERT(
        key_loc.isString(),
        RapidJSONUtils::createJsonParseError(
            key_loc,
            "Poly data object \"" + _name + "\" has a \"" +
                std::string(JSONSchema_v1::Data::kPolysKeyProp) +
                "\" property, but it is not a string. It must be a string"));
    if (!executeQuery) {
      executeQuery = _polysKey != key_loc.getString();
    }
    _polysKey = key_loc.getString();

    RUNTIME_EX_ASSERT(
        !_allTableInfo->phys_tables.empty() &&
            !_allTableInfo->phys_tables[0].table_name.empty(),
        RapidJSONUtils::createJsonParseError(
            key_loc,
            "Poly data object \"" + _name + "\" has a \"" +
                std::string(JSONSchema_v1::Data::kPolysKeyProp) +
                "\" property and therefore requires a \"dbTableName\" string property."));

  } else {
    if (_polysKey.size()) {
      executeQuery = true;
    }
    _polysKey = "";
  }

  // A "factsKey" indicates options to build up your query in the json
  // TODO(croot): deperecate this?
  const auto facts_loc = json_loc.getMember(JSONSchema_v1::Data::kFactsKeyProp);
  if (facts_loc.isValid()) {
    RUNTIME_EX_ASSERT(
        !_polysKey.empty(),
        RapidJSONUtils::createJsonParseError(
            facts_loc,
            "Poly data object \"" + _name + "\" has a \"" +
                std::string(JSONSchema_v1::Data::kFactsKeyProp) +
                "\" property and therefore requires a \"polyKeys\" string property."));

    RUNTIME_EX_ASSERT(
        facts_loc.isString(),
        RapidJSONUtils::createJsonParseError(
            facts_loc,
            "Poly data object \"" + _name + "\" has a \"" +
                std::string(JSONSchema_v1::Data::kFactsKeyProp) +
                "\" property, but it is not a string. It must be a string"));
    if (!executeQuery) {
      executeQuery = _factsKey != facts_loc.getString();
    }
    _factsKey = facts_loc.getString();

    const auto facts_table_loc =
        json_loc.getMember(JSONSchema_v1::Data::kFactsTableNameProp);
    RUNTIME_EX_ASSERT(facts_table_loc.isValid() && facts_table_loc.isString(),
                      RapidJSONUtils::createJsonParseError(
                          facts_table_loc.isValid() ? facts_table_loc : json_loc,
                          "Poly data object \"" + _name + "\" has a \"" +
                              std::string(JSONSchema_v1::Data::kFactsKeyProp) +
                              "\" property and therefore requires a \"" +
                              std::string(JSONSchema_v1::Data::kFactsTableNameProp) +
                              "\" string property."));
    if (!executeQuery) {
      executeQuery = _factsTableName != facts_table_loc.getString();
    }
    _factsTableName = facts_table_loc.getString();

    const auto agg_loc = json_loc.getMember(JSONSchema_v1::Data::kAggExprProp);
    if (agg_loc.isValid()) {
      RUNTIME_EX_ASSERT(
          agg_loc.isString(),
          RapidJSONUtils::createJsonParseError(
              agg_loc,
              "Poly data object \"" + _name + "\" has a \"" +
                  std::string(JSONSchema_v1::Data::kAggExprProp) +
                  "\" property, but it is not a string. It must be a string."));
      if (!executeQuery) {
        executeQuery = _aggExpr != agg_loc.getString();
      }
      _aggExpr = agg_loc.getString();
    } else {
      if (_aggExpr.size()) {
        executeQuery = true;
      }
      _aggExpr = "";
    }

    const auto filter_loc = json_loc.getMember(JSONSchema_v1::Data::kFilterExprProp);
    if (filter_loc.isValid()) {
      RUNTIME_EX_ASSERT(
          filter_loc.isString(),
          RapidJSONUtils::createJsonParseError(
              filter_loc,
              "Poly data object \"" + _name + "\" has a \"" +
                  std::string(JSONSchema_v1::Data::kFilterExprProp) +
                  "\" property, but it is not a string. It must be a string."));
      if (!executeQuery) {
        executeQuery = _filterExpr != filter_loc.getString();
      }
      _filterExpr = filter_loc.getString();
    } else {
      if (_filterExpr.size()) {
        executeQuery = true;
      }
      _filterExpr = "";
    }

  } else {
    if (_factsKey.size()) {
      executeQuery = true;
    }
    _factsKey = "";
    _aggExpr = "";
    _filterExpr = "";
    _factsTableName = "";
  }

  if (executeQuery) {
    bool force_non_insitu = false;
    bool use_legacy_render = true;
    auto execute_poly_query = [&] {
      if (use_legacy_render && _ctx.isAggregatorRender()) {
        throw std::runtime_error(
            "Legacy poly rendering on distributed is not supported. Please use a "
            "query that uses the multi-polygon geo column.");
      }
      _runQueryAndInitResources(_ctx.getGlobalContext(),
                                true,
                                &json_loc,
                                use_legacy_render || force_non_insitu);
    };

    // TODO(croot): do we only need to build the override sql
    // when executeQuery is true, or do we need to build it when
    // (force || !_isInternalCacheUpToDate()) also?
    // I think it only needs to be built only when executeQuery is true
    if (_hasExecutableSql() && !_polysKey.empty()) {
      if (!_factsKey.empty()) {
        _sqlQueryStrOverride = build_poly_render_query(getPrimaryTableName(),
                                                       _factsTableName,
                                                       _filterExpr,
                                                       _aggExpr,
                                                       _factsKey,
                                                       _polysKey);
      } else {
        _sqlQueryStrOverride = transform_to_poly_render_query(
            _sqlQueryStr, getPrimaryTableName(), _polysKey);
      }
    } else {
      _sqlQueryStrOverride = OptionalStr();
    }

    // now parse the query to extract the table names. This is needed
    // before the _runQueryAndInitResources() call below to check that
    // the query and it's associated poly table is properly cached.

    // TODO(croot): eventually move this up into
    // BaseQueryDataTableSQLJSON::_updateFromJSONObj but polys are currently the only mark
    // that needs to do this in order to verify the cache.
    auto executor = _ctx.getExecutor();
    auto parseCB = _ctx.getQueryParseFunc();
    if (executor && parseCB) {
      auto renderTimerPtr = _ctx.getRenderTimer();
      const auto& sqlStrToUse = _getSqlStrToUseRef();
      auto renderParseInfo = parseCB(*renderTimerPtr,
                                     executor,
                                     sqlStrToUse,
                                     &json_loc,
                                     _queryOpts,
                                     _renderQueryType);

      auto& tableInfo = renderParseInfo.referenced_tables;
      CHECK(tableInfo.phys_tables.size() > 0);
      CHECK(_allTableInfo);
      LOG_IF(WARNING,
             !_allTableInfo->phys_tables.empty() &&
                 _allTableInfo->phys_tables[0].table_name !=
                     tableInfo.phys_tables[0].table_name)
          << "The primary table to render \"" << tableInfo.phys_tables[0].table_name
          << "\" does not match the dbTableName json attribute: "
          << _allTableInfo->phys_tables[0].table_name
          << ". Using the table referenced in the query.";

      _allTableInfo = std::make_shared<SQLSelectedTableContainer>(std::move(tableInfo));

      // Check columns for poly geo column, if it exists, inject the extra column info if
      // necessary (i.e. bounds/render_group info)
      const auto enable_insitu_loc =
          json_loc.getMember(JSONSchema_v1::Data::kEnableInSituPolysProp);
      use_legacy_render = !enable_insitu_loc.isValid();
      if (use_legacy_render && !_sqlQueryStrOverride) {
        std::tie(_sqlQueryStrOverride, force_non_insitu) = inject_poly_columns_for_render(
            *executor, _sqlQueryStr, renderParseInfo.target_entries);
        if (_sqlQueryStrOverride) {
          use_legacy_render = false;
        }
      }

      // do not attempt to look into the poly cache on leaves. That should only exist on
      // the aggregator.
      if (!force && _isInternalCacheUpToDate() && !_ctx.isLeafRender()) {
        // grab data from existing poly cache rather than re-running query
        const auto& sqlStrToUse = _getSqlStrToUseRef();
        _sqlCache = _ctx.getGlobalContext().getPolyCacheMap().getPolyTableCache(
            getPrimaryTableName(), sqlStrToUse);
        CHECK(_sqlCache);
        const auto layouts = _sqlCache->getPolyBufferLayoutData();
        _vboQueryDataLayoutPtr = layouts.vboLayout;
        _ssboQueryDataLayoutPtr = layouts.ssboLayout;

        // now make sure the non-in-situ result set cache is up to date and we're
        // pointing to the right one.
        _resultRows = _sqlCache->getResultSet();
        _rowSetMemOwner = _sqlCache->getRowSetMemOwner();
        if (_resultRows) {
          // non-in-situ data, update cache
          BaseQueryDataTableSQLJSON::_addNonInSituResultsToHitTestCache(
              _resultRows,
              sqlStrToUse,
              std::move(renderParseInfo.target_entries),
              _allTableInfo,
              _sqlCache->couldRunInSitu());
        } else {
          // no ResultRows so probably in-situ data
          // no cache
          _queryCachePtr = nullptr;
        }
      } else {
        execute_poly_query();
      }
    } else {
      execute_poly_query();
    }
  } else {
    LOG_IF(WARNING,
           _allTableInfo->phys_tables.size() &&
               _allTableInfo->phys_tables != currTableInfo->phys_tables)
        << "The primary poly table to render \""
        << currTableInfo->phys_tables[0].table_name
        << "\" does not match the \"dbTableName\" json attribute: "
        << _allTableInfo->phys_tables[0].table_name
        << ". Using the table referenced in the query.";
    _allTableInfo = currTableInfo;

    if (force || !_isInternalCacheUpToDate()) {
      // TODO(croot): validate the query here?
      // sql changed, re-run the query
      _runQueryAndInitResources(
          _ctx.getGlobalContext(), true, &json_loc, !_query_was_in_situ);
    }
  }
}

const std::string& SqlQueryPolyDataTableJSON::_getSqlStrToUseRef() const {
  return (_sqlQueryStrOverride ? *_sqlQueryStrOverride : _sqlQueryStr);
}

bool SqlQueryPolyDataTableJSON::_runQueryAndInitResources(
    const GlobalRenderContext& globalContext,
    bool isInitializing,
    const JSONLocation* json_loc,
    const bool force_non_insitu) {
  bool query_execd = false;
  if (!_justInitialized) {
    // first run the sql query, then initialize resources
    bool resetCache = false;
    const auto& sqlStrToUse = _getSqlStrToUseRef();
    std::string currPrimaryTableName = (_sqlCache ? getPrimaryTableName() : "");
    if ((!_sqlCache || _sqlCache->isCleared() ||
         (currPrimaryTableName.size() &&
          _sqlCache->getPolyTableNameRef() != currPrimaryTableName) ||
         (resetCache = _sqlCache->getSqlQueryStrRef() != sqlStrToUse) ||
         !_ctx.getGlobalContext().hasPolyTableGpuCache(_sqlCache->getPolyTableNameRef(),
                                                       sqlStrToUse)) &&
        !_ctx.isLeafRender()) {
      if (_sqlCache) {
        _ctx.getGlobalContext().getPolyCacheMap().notifyCacheRelease(
            _sqlCache, resetCache ? &sqlStrToUse : nullptr);
      }
      resetCache = true;
    }

    const auto prev_used_tmp_buffers = _usesTmpBuffers;
    query_execd = _executeQuery(json_loc, _sqlQueryStrOverride, force_non_insitu);

    auto primary_table = getPrimaryTableName();
    auto& poly_cache_map = _ctx.getGlobalContext().getPolyCacheMap();
    _usesTmpBuffers = _hasTmpTableBuffers() || _query_was_in_situ ||
                      !poly_cache_map.hasCache(primary_table, sqlStrToUse);

    _queryTypeChanged = _usesTmpBuffers != prev_used_tmp_buffers;

    if (_usesTmpBuffers) {
      BaseQueryPolyDataTable::_initGpuResourcesFromBuffers(globalContext, _name);
      // forget any cache from previous query
      _sqlCache = nullptr;
    } else if (resetCache) {
      _sqlCache = poly_cache_map.getPolyTableCache(primary_table, sqlStrToUse);
    }
  }

  _justInitialized = isInitializing;
  return query_execd;
}

bool SqlQueryPolyDataTableJSON::_initGpuResources(
    const GlobalRenderContext& globalContext) {
  // TODO(croot): only need to execute the query when
  // the query has changed -- which is currently handled in the _updateFromJSONObj
  // method but what if the tables themselves have changed? Should re-run query in that
  // case here.
  bool data_updated = false;
  if (!_isInternalCacheUpToDate()) {
    data_updated =
        _runQueryAndInitResources(globalContext, false, nullptr, !_query_was_in_situ);
  } else {
    _justInitialized = false;
  }
  return data_updated;
}

bool SqlQueryPolyDataTableJSON::_hasTmpTableBuffers() {
  for (const auto& item : _ctx.getGlobalContext().getRootPerGpuData()) {
    auto tmpDataPtrs = item->getTmpPolyBuffersForDataTable(_name);
    if (tmpDataPtrs) {
      return true;
    }
  }
  return false;
}

static JSONLocation validateCoordinate(const JSONLocation& json_loc,
                                       const std::string& coordName) {
  const auto coord_loc = json_loc.getMember(coordName);
  RUNTIME_EX_ASSERT(
      coord_loc.isValid(),
      RapidJSONUtils::createJsonParseError(
          json_loc, "Polygonal data is missing the \"" + coordName + "\" coordinate."));

  RUNTIME_EX_ASSERT(
      coord_loc.isArray(),
      RapidJSONUtils::createJsonParseError(
          coord_loc,
          "Polygonal data for coordinate \"" + coordName + "\" must be an array."));

  RUNTIME_EX_ASSERT(
      coord_loc.size() > 0,
      RapidJSONUtils::createJsonParseError(
          coord_loc, "Data for polygonal coordinate \"" + coordName + "\" is empty."));

  const auto first_item_loc = coord_loc[0];
  bool isArray;
  RUNTIME_EX_ASSERT((isArray = first_item_loc.isArray()) || first_item_loc.isNumber(),
                    RapidJSONUtils::createJsonParseError(
                        first_item_loc,
                        "Unsupported type for coordinate \"" + coordName +
                            "\". Coordinates must be arrays of numbers, or arrays of "
                            "arrays of numbers."));

  auto array_loc = (isArray ? &first_item_loc : &coord_loc);

  RUNTIME_EX_ASSERT(array_loc->size() >= 3,
                    RapidJSONUtils::createJsonParseError(
                        *array_loc,
                        "Coordinate \"" + coordName +
                            "\" needs to have at least 3 values to create a polygon."));

  const auto first_coord_loc = (*array_loc)[0];
  RUNTIME_EX_ASSERT(
      first_coord_loc.isNumber(),
      RapidJSONUtils::createJsonParseError(
          first_coord_loc, "Coordinate \"" + coordName + "\" must be a number."));

  return coord_loc;
}

namespace {
template <typename T>
void buildPolygonFromJSONObj(const JSONLocation& x_arr_loc,
                             const JSONLocation& y_arr_loc,
                             T& polyData) {
  typename T::datatype x, y;
  double x_d, y_d;

  polyData.beginRing();

  // NOTE: xarray & yarray have already been validated (both are arrays and are of the
  // same size)
  for (size_t i = 0; i < x_arr_loc.size(); i++) {
    const auto x_item_loc = x_arr_loc[i];
    RUNTIME_EX_ASSERT(
        x_item_loc.isNumber(),
        RapidJSONUtils::createJsonParseError(
            x_item_loc,
            "Found a non-number at index " + std::to_string(i) +
                " in the \"x\" coord of the polygon. All coords must be numbers."));

    const auto y_item_loc = y_arr_loc[i];
    RUNTIME_EX_ASSERT(
        y_item_loc.isNumber(),
        RapidJSONUtils::createJsonParseError(
            y_item_loc,
            "Found a non-number at index " + std::to_string(i) +
                " in the \"y\" coord of the polygon. All coords must be numbers."));

    x = RapidJSONUtils::getNumValFromJSONObj<typename T::datatype>(x_item_loc);
    y = RapidJSONUtils::getNumValFromJSONObj<typename T::datatype>(y_item_loc);

    // TODO(croot): provide some transform functions?
    // x_d = lon2x_d(x);
    // y_d = lat2y_d(y);

    x_d = static_cast<double>(x);
    y_d = static_cast<double>(y);

    polyData.addPoint(x_d, y_d);
  }

  polyData.endRing();
}

template <typename T, bool INTERLEAVED>
int populatePolyData(std::unique_ptr<char[]>& byteDataPtr,
                     RowsAndPolysPerRenderGroupUqPtr& rowsAndPolysPerRenderGroup,
                     TDataColumn<T>* polyDataCol) {
  // data size
  int dataSz = sizeof(typename T::datatype);

  // separator value
  const auto SEPARATOR_VAL = std::numeric_limits<typename T::datatype>::lowest();

  // the PolyData
  std::vector<T>* polyDataVec = polyDataCol->getColumnData().get();
  CHECK(polyDataVec);

  // first pass
  // count verts and determine expansion for repeats and separators
  int numTotalVerts = 0;
  for (const auto& pd : *polyDataVec) {
    // how many raw verts
    int numRawVerts = pd.numVerts();
    CHECK_GT(numRawVerts, 0);
    // how many rings
    int numRings = pd.ring_sizes.size();
    CHECK_GT(numRings, 0);
    // now we know how many repeats and separators will be inserted
    int numRepeatVerts = numRings * 3;
    int numSeparatorVerts = numRings - 1;
    // how many bounds verts
    int numBoundsVerts = 4;
    // total
    numTotalVerts += (numRawVerts + numRepeatVerts + numSeparatorVerts + numBoundsVerts);

    // now populate the render group data
    CHECK_GE(pd.renderGroup, 0u);
    auto it = rowsAndPolysPerRenderGroup->find(pd.renderGroup);
    if (it != rowsAndPolysPerRenderGroup->end()) {
      it->second.first++;
      it->second.second += numRings;
    } else {
      (*rowsAndPolysPerRenderGroup)[pd.renderGroup] = {1, numRings};
    }
  }

  // how many total bytes
  int numTotalBytes = numTotalVerts * dataSz * 2;

  // now we can make the output buffer
  byteDataPtr = std::make_unique<char[]>(numTotalBytes);
  char* byteData = byteDataPtr.get();
  CHECK(byteData);
  memset(byteData, 0x0, numTotalBytes);

  // second pass
  // copy in the verts, with repeats and separators
  if (INTERLEAVED) {
    // interleaved version
    int startBytes = 0;
    for (const auto& pd : *polyDataVec) {
      size_t numRings = pd.ring_sizes.size();
      CHECK_GE(numRings, 0u);
      size_t lastRing = numRings - 1;
      int startVert = 0;
      for (size_t ring = 0; ring < numRings; ring++) {
        int rs = pd.ring_sizes[ring];
        CHECK_GE(rs, 3);
        // copy raw verts
        for (int i = 0; i < rs; ++i) {
          CHECK_LT(startBytes, numTotalBytes);
          memcpy(byteData + startBytes, &pd.x_coords[startVert + i], dataSz);
          startBytes += dataSz;
          CHECK_LT(startBytes, numTotalBytes);
          memcpy(byteData + startBytes, &pd.y_coords[startVert + i], dataSz);
          startBytes += dataSz;
        }
        // repeat first three verts
        for (int i = 0; i < 3; ++i) {
          CHECK_LT(startBytes, numTotalBytes);
          memcpy(byteData + startBytes, &pd.x_coords[startVert + i], dataSz);
          startBytes += dataSz;
          CHECK_LT(startBytes, numTotalBytes);
          memcpy(byteData + startBytes, &pd.y_coords[startVert + i], dataSz);
          startBytes += dataSz;
        }
        // separator between rings only
        if (ring < lastRing) {
          // separator
          CHECK_LT(startBytes, numTotalBytes);
          memcpy(byteData + startBytes, &SEPARATOR_VAL, dataSz);
          startBytes += dataSz;
          CHECK_LT(startBytes, numTotalBytes);
          memcpy(byteData + startBytes, &SEPARATOR_VAL, dataSz);
          startBytes += dataSz;
        }
        // next ring
        startVert += rs;
      }
      // bounds
      typename T::datatype bounds[8] = {pd.bounds.getMinPoint()[0],  // LL
                                        pd.bounds.getMinPoint()[1],
                                        pd.bounds.getMinPoint()[0],  // UL
                                        pd.bounds.getMaxPoint()[1],
                                        pd.bounds.getMaxPoint()[0],  // UR
                                        pd.bounds.getMaxPoint()[1],
                                        pd.bounds.getMaxPoint()[0],  // LR
                                        pd.bounds.getMinPoint()[1]};
      CHECK_LT(startBytes, numTotalBytes);
      memcpy(byteData + startBytes, &bounds, dataSz * 8);
      startBytes += dataSz * 8;
    }
    CHECK_EQ(startBytes, numTotalBytes);
  } else {
    // sequential version
    int startBytesX = 0;
    int startBytesY = numTotalVerts * dataSz;
    const size_t numBytes3 = 3 * dataSz;
    for (const auto& pd : *polyDataVec) {
      // x and y must be the same size
      CHECK(pd.x_coords.size() == pd.y_coords.size());
      size_t numRings = pd.ring_sizes.size();
      size_t lastRing = numRings - 1;
      int startVert = 0;
      for (size_t ring = 0; ring < numRings; ring++) {
        int rs = pd.ring_sizes[ring];
        CHECK_GE(rs, 3);
        // copy x and y raw verts
        const size_t numBytesRaw = rs * dataSz;
        CHECK_LT(startBytesX, numTotalBytes);
        CHECK_LT(startBytesY, numTotalBytes);
        memcpy(byteData + startBytesX, &pd.x_coords[startVert], numBytesRaw);
        memcpy(byteData + startBytesY, &pd.y_coords[startVert], numBytesRaw);
        // step
        startBytesX += numBytesRaw;
        startBytesY += numBytesRaw;
        // repeat and and y first three verts
        CHECK_LT(startBytesX, numTotalBytes);
        CHECK_LT(startBytesY, numTotalBytes);
        memcpy(byteData + startBytesX, &pd.x_coords[startVert], numBytes3);
        memcpy(byteData + startBytesY, &pd.y_coords[startVert], numBytes3);
        // step
        startBytesX += numBytes3;
        startBytesY += numBytes3;
        // separator between rings only
        if (ring < lastRing) {
          // separator
          CHECK_LT(startBytesX, numTotalBytes);
          CHECK_LT(startBytesY, numTotalBytes);
          memcpy(byteData + startBytesX, &SEPARATOR_VAL, dataSz);
          memcpy(byteData + startBytesY, &SEPARATOR_VAL, dataSz);
          // step
          startBytesX += dataSz;
          startBytesY += dataSz;
        }
        // next ring
        startVert += rs;
      }
      // bounds
      typename T::datatype boundsX[4] = {pd.bounds.getMinPoint()[0],   // LLX
                                         pd.bounds.getMinPoint()[0],   // ULX
                                         pd.bounds.getMaxPoint()[0],   // URX
                                         pd.bounds.getMaxPoint()[0]};  // LRX
      typename T::datatype boundsY[4] = {pd.bounds.getMinPoint()[1],   // LLY
                                         pd.bounds.getMaxPoint()[1],   // ULY
                                         pd.bounds.getMaxPoint()[1],   // URY
                                         pd.bounds.getMinPoint()[1]};  // LRY
      CHECK_LT(startBytesX, numTotalBytes);
      CHECK_LT(startBytesY, numTotalBytes);
      memcpy(byteData + startBytesX, &boundsX, dataSz * 4);
      memcpy(byteData + startBytesY, &boundsY, dataSz * 4);
      startBytesX += dataSz * 4;
      startBytesY += dataSz * 4;
    }
    CHECK_EQ(startBytesX, numTotalVerts * dataSz);
    CHECK_EQ(startBytesY, numTotalBytes);
  }

  // done
  return numTotalBytes;
}

JSONLocation getCoordStartItem(const JSONLocation& coord_loc) {
  // NOTE: validation of mitr will have taken place before getting in here
  // via the validateCoordinate() function
  const auto first_item_loc = coord_loc[0];
  if (first_item_loc.isArray()) {
    return first_item_loc[0];
  }
  return first_item_loc;
}

DataColumnUqPtr createPolyDataColumnFromRowMajorObj(const std::string& columnName,
                                                    const JSONLocation& x_coord_loc,
                                                    const JSONLocation& y_coord_loc,
                                                    const JSONLocation& arr_loc) {
  const auto x_item_loc = getCoordStartItem(x_coord_loc);
  const auto y_item_loc = getCoordStartItem(y_coord_loc);
  DataColumnUqPtr polyDataColumnPtr;
  if (x_item_loc.isDouble()) {
    RUNTIME_EX_ASSERT(
        y_item_loc.isDouble(),
        RapidJSONUtils::createJsonParseError(
            arr_loc, "x and y coordinates of the array are different types."));
    // TODO(croot): How do we properly handle floats?
    polyDataColumnPtr = std::make_unique<TDataColumn<PolyData2dDS>>(
        columnName, arr_loc, DataColumn::InitType::ROW_MAJOR);
    auto polyDataColumn =
        dynamic_cast<TDataColumn<PolyData2dDS>*>(polyDataColumnPtr.get());
    CHECK(polyDataColumn != nullptr);
    return polyDataColumnPtr;
  } else {
    THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
        x_item_loc,
        "Cannot create poly data. The JSON data type for the coordinates is not "
        "supported."));
  }
  return nullptr;
}

// This class stolen from Importer.h
// TODO(croot): make this a shared class somehow and generalize it to be useful here and
// in importer. Not sure how useful such an effort would be since the intent is to lose
// render group at some point.
class RenderGroupAnalyzer {
 public:
  RenderGroupAnalyzer() : _rtree(std::make_unique<RTree>()), _numRenderGroups(0) {}
  int insertBoundsAndReturnRenderGroup(const PolyData2dDS::Bounds& bounds) {
    // get bounds
    BoundingBox bounding_box;
    boost::geometry::assign_inverse(bounding_box);
    boost::geometry::expand(bounding_box, Point(bounds[0], bounds[1]));
    boost::geometry::expand(bounding_box, Point(bounds[2], bounds[3]));

    // remainder under mutex to allow this to be multi-threaded
    std::lock_guard<std::mutex> guard(_rtreeMutex);

    // get the intersecting nodes
    std::vector<Node> intersects;
    _rtree->query(boost::geometry::index::intersects(bounding_box),
                  std::back_inserter(intersects));

    // build bitset of render groups of the intersecting rectangles
    // clear bit means available, allows use of find_first()
    boost::dynamic_bitset<> bits(_numRenderGroups);
    bits.set();
    for (const auto& intersection : intersects) {
      CHECK(intersection.second < _numRenderGroups);
      bits.reset(intersection.second);
    }

    // find first available group
    int firstAvailableRenderGroup = 0;
    size_t firstSetBit = bits.find_first();
    if (firstSetBit == boost::dynamic_bitset<>::npos) {
      // all known groups represented, add a new one
      firstAvailableRenderGroup = _numRenderGroups;
      _numRenderGroups++;
    } else {
      firstAvailableRenderGroup = (int)firstSetBit;
    }

    // insert new node
    _rtree->insert(std::make_pair(bounding_box, firstAvailableRenderGroup));

    // return it
    return firstAvailableRenderGroup;
  }

 private:
  using Point = boost::geometry::model::point<double, 2, boost::geometry::cs::cartesian>;
  using BoundingBox = boost::geometry::model::box<Point>;
  using Node = std::pair<BoundingBox, int>;
  using RTree =
      boost::geometry::index::rtree<Node, boost::geometry::index::quadratic<16>>;
  std::unique_ptr<RTree> _rtree;
  std::mutex _rtreeMutex;
  int _numRenderGroups;
};

}  // namespace

template <>
void TDataColumn<PolyData2dDS>::push_back(const std::string& val) {}

template <>
void TDataColumn<PolyData2dDS>::_initFromRowMajorJSONObj(const JSONLocation& json_loc) {
  RUNTIME_EX_ASSERT(json_loc.isArray(),
                    RapidJSONUtils::createJsonParseError(
                        json_loc, "Row-major data object is not an array."));

  RenderGroupAnalyzer renderGroupAnalyzer;

  for (size_t i = 0; i < json_loc.size(); ++i) {
    const auto item_loc = json_loc[i];
    RUNTIME_EX_ASSERT(
        item_loc.isObject(),
        RapidJSONUtils::createJsonParseError(
            item_loc,
            "Item " + std::to_string(i) +
                " in data array must be an object for row-major-defined data."));

    const auto x_loc = validateCoordinate(item_loc, PolyDataTable::xcoordName);
    const auto y_loc = validateCoordinate(item_loc, PolyDataTable::ycoordName);

    // We know after validation that the objects at mitrx & mitry are arrays > 0
    RUNTIME_EX_ASSERT(x_loc.size() == y_loc.size(),
                      RapidJSONUtils::createJsonParseError(
                          item_loc,
                          "Item " + std::to_string(i) +
                              " in data array has mismatched sizes in the \"x\" & \"y\" "
                              "coords. They must be the same length."));

    _columnDataPtr->emplace_back();
    if (x_loc[0].isArray()) {
      _columnDataPtr->back().beginPoly();
      for (size_t i = 0; i < x_loc.size(); i++) {
        const auto x_item_loc = x_loc[i];
        const auto y_item_loc = y_loc[i];
        RUNTIME_EX_ASSERT(
            x_item_loc.isArray() && y_item_loc.isArray() &&
                x_item_loc.size() == y_item_loc.size(),
            RapidJSONUtils::createJsonParseError(
                item_loc,
                "Item " + std::to_string(i) +
                    " in data array has mismatched types/sizes in the \"x\" & \"y\" "
                    "coords. They must be the same type & same length."));

        buildPolygonFromJSONObj<PolyData2dDS>(
            x_item_loc, y_item_loc, _columnDataPtr->back());
      }
      _columnDataPtr->back().endPoly();
    } else {
      _columnDataPtr->back().beginPoly();
      buildPolygonFromJSONObj<PolyData2dDS>(x_loc, y_loc, _columnDataPtr->back());
      _columnDataPtr->back().endPoly();
    }

    _columnDataPtr->back().renderGroup =
        renderGroupAnalyzer.insertBoundsAndReturnRenderGroup(
            _columnDataPtr->back().bounds);
  }
}

template <>
QueryDataType TDataColumn<PolyData2dDS>::getColumnType() {
  return QueryDataType::POLYGON_DOUBLE;
}

std::string PolyDataTable::defaultPolyDataColumnName = "__polydata__";

PolyDataTable::PolyDataTable(QueryRendererContext& ctx,
                             const std::string& name,
                             const JSONLocation& json_loc,
                             QueryDataTableType type,
                             bool buildIdColumn,
                             DataTable::VboType vboType)
    : BaseQueryPolyDataTable(type)
    , BaseQueryDataTableJSON(ctx, name, json_loc)
    , _vboType(vboType)
    , _numRows(0) {
  _buildPolyDataFromJSONObj(json_loc, buildIdColumn);
  _initGpuResources(ctx.getGlobalContext());
}

PolyDataTable::~PolyDataTable() {}

bool PolyDataTable::hasData() const {
  // only need to check for vbo data here. If that doesn't exist, there would be no
  // geom to render
  for (auto& item : _perGpuData) {
    if (item.second.vbo && item.second.vbo->numVertices()) {
      return true;
    }
  }
  return false;
}

bool PolyDataTable::hasAttribute(const std::string& attrName) const {
  if (attrName == xcoordName || attrName == ycoordName) {
    return true;
  } else {
    const auto& nameLookup = _columns.get<DataColumn::ColumnName>();
    return (nameLookup.find(attrName) != nameLookup.end());
  }
}

std::set<std::string> PolyDataTable::getAllAttrNames() const {
  std::set<std::string> rtn = {xcoordName, ycoordName};
  for (auto& column : _columns) {
    rtn.insert(column->columnName);
  }
  return rtn;
}

QueryBufferWkPtr PolyDataTable::getAttributeDataBuffer(const GpuId& gpuId,
                                                       const std::string& attrName) {
  auto itr = _perGpuData.find(gpuId);

  RUNTIME_EX_ASSERT(
      itr != _perGpuData.end(),
      createJSONRefError("Cannot get buffer for gpu " + std::to_string(gpuId) +
                         ". Used gpus: " + to_string(getUsedGpuIds())));

  _initBuffers(itr->second);

  if (itr->second.vbo->hasAttribute(attrName)) {
    return itr->second.vbo;
  } else if (itr->second.ssbo->hasAttribute(attrName)) {
    return itr->second.ssbo;
  } else {
    THROW_RUNTIME_EX(createJSONRefError("Cannot get buffer for \"" + attrName +
                                        "\". Attribute does not exist."));
  }

  return QueryBufferWkPtr();
}

std::map<GpuId, QueryBufferWkPtr> PolyDataTable::getAttributeDataBuffers(
    const std::string& attrName) {
  std::map<GpuId, QueryBufferWkPtr> rtn;
  std::map<GpuId, QueryBufferWkPtr>::iterator insertedItr;
  std::pair<GLBufferLayoutShPtr, std::pair<std::unique_ptr<char[]>, size_t>> vboData;

  for (auto& itr : _perGpuData) {
    _initBuffers(itr.second);

    if (itr.second.vbo->hasAttribute(attrName)) {
      insertedItr = rtn.insert({itr.first, itr.second.vbo}).first;
    } else if (itr.second.ssbo->hasAttribute(attrName)) {
      insertedItr = rtn.insert({itr.first, itr.second.ssbo}).first;
    } else {
      THROW_RUNTIME_EX(createJSONRefError("Cannot get buffers for \"" + attrName +
                                          "\". Attribute does not exist."));
    }

    CHECK(!rtn.begin()->second.expired() && !insertedItr->second.expired() &&
          rtn.begin()->second.lock()->getResourceType() ==
              insertedItr->second.lock()->getResourceType());
  }

  return rtn;
}

SQLTypeInfo PolyDataTable::getAttributeTypeInfo(const std::string& attrName) const {
  return QueryDataLayout::render_type_to_sql_type(getAttributeGLType(attrName));
}

QueryDataType PolyDataTable::getAttributeType(const std::string& attrName) const {
  return convertToQueryDataType(getAttributeGLType(attrName));
}

BufferAttrType PolyDataTable::getAttributeGLType(const std::string& attrName) const {
  // all buffers should have the same set of attributes, so only need to check the first
  // one.
  auto itr = _perGpuData.begin();
  CHECK(itr != _perGpuData.end());

  _initBuffers(itr->second);

  BufferAttrType attrType;
  if (itr->second.vbo->hasAttribute(attrName)) {
    attrType = itr->second.vbo->getAttributeType(attrName);
  } else if (itr->second.ssbo->hasAttribute(attrName)) {
    attrType = itr->second.ssbo->getAttributeType(attrName);
  } else {
    THROW_RUNTIME_EX(createJSONRefError("Cannot get type for \"" + attrName +
                                        "\". Attribute does not exist."));
  }

  return attrType;
}

GLBufferLayoutShPtr PolyDataTable::getAttributeGLDataLayout(const std::string& attrName) {
  // all buffers should have the same set of attributes, so only need to check the first
  // one.
  auto itr = _perGpuData.begin();
  CHECK(itr != _perGpuData.end());

  _initBuffers(itr->second);

  GLBufferLayoutShPtr rtnlayout;
  if (itr->second.vbo->hasAttribute(attrName)) {
    auto glbuffer = itr->second.vbo->getGLVertexBufferPtr();
    rtnlayout = glbuffer->getBufferLayoutAtIndex(0);
  } else if (itr->second.ssbo->hasAttribute(attrName)) {
    auto glbuffer = itr->second.ssbo->getGLShaderStorageBufferPtr();
    rtnlayout = glbuffer->getBufferLayoutAtIndex(0);
  } else {
    THROW_RUNTIME_EX(createJSONRefError("Cannot get layout for \"" + attrName +
                                        "\". Attribute does not exist."));
  }

  return rtnlayout;
}

DataColumnShPtr PolyDataTable::getColumn(const std::string& columnName) {
  RUNTIME_EX_ASSERT(
      columnName != xcoordName && columnName != ycoordName,
      createJSONRefError("\"" + columnName +
                         "\" is embedded in a special column specific to the polygon "
                         "and is not supported for external use yet."));

  ColumnMap_by_name& nameLookup = _columns.get<DataColumn::ColumnName>();

  ColumnMap_by_name::iterator itr;
  RUNTIME_EX_ASSERT((itr = nameLookup.find(columnName)) != nameLookup.end(),
                    createJSONRefError("Cannot get data for \"" + columnName +
                                       "\". The column does not exist."));

  return *itr;
}

void PolyDataTable::_updateFromJSONObj(const JSONLocation& json_loc, const bool force) {
  CHECK(false) << "PolyDataTable::_updateFromJSONObj() has yet to be implemented.";
}

void PolyDataTable::_readDataFromFile(const JSONLocation& data_loc) {
  CHECK(data_loc.isString());
  const auto filename = data_loc.getString();
  boost::filesystem::path p(filename);  // avoid repeated path construction below

  RUNTIME_EX_ASSERT(boost::filesystem::exists(p),
                    RapidJSONUtils::createJsonParseError(
                        data_loc, ": File " + filename + " does not exist."));

  RUNTIME_EX_ASSERT(boost::filesystem::is_regular_file(p),
                    RapidJSONUtils::createJsonParseError(
                        data_loc,
                        "File " + filename +
                            " is not a regular file. Cannot read contents "
                            "to build a poly data table."));

  RUNTIME_EX_ASSERT(
      p.has_extension(),
      RapidJSONUtils::createJsonParseError(data_loc,
                                           "File " + filename +
                                               " does not have an extension. Cannot read "
                                               "contents to build a poly data table."));

  std::string ext = p.extension().string();
  boost::to_lower(ext);

  // TODO(croot): import from shapefile/geojson here

  THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
      data_loc,
      "File " + filename + " with extension \"" + ext +
          "\" is not a supported poly data file."));
}

void PolyDataTable::_buildPolyRowsFromJSONObj(const JSONLocation& json_loc) {
  // NOTE: obj has already been verified to be an array and have at least 1 item
  const auto item_loc = json_loc[0];
  RUNTIME_EX_ASSERT(
      item_loc.isObject(),
      RapidJSONUtils::createJsonParseError(
          item_loc, "Every row of JSON polygon data must be defined as an object."));

  const auto x_loc = validateCoordinate(item_loc, xcoordName);
  const auto y_loc = validateCoordinate(item_loc, ycoordName);

  _columns.push_back(createPolyDataColumnFromRowMajorObj(
      defaultPolyDataColumnName, x_loc, y_loc, json_loc));

  // init all non-coord columns
  for (const auto& colName : item_loc.getMemberNames()) {
    if (colName == xcoordName || colName == ycoordName) {
      continue;
    }

    const auto col_loc = item_loc[colName];
    // TODO: Support strings? bools? Anything else?
    if (col_loc.isNumber()) {
      _columns.push_back(
          DataTable::createDataColumnFromRowMajorObj(colName, col_loc, json_loc));
    } else if (col_loc.isString()) {
      RUNTIME_EX_ASSERT(ColorRGBA::isColorString(col_loc.getString()),
                        RapidJSONUtils::createJsonParseError(
                            col_loc,
                            "Unsupported string for polygonal data column \"" + colName +
                                "\". Only color strings are currently supported."));
      _columns.push_back(
          DataTable::createColorDataColumnFromRowMajorObj(colName, col_loc, json_loc));
    } else {
      THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
          col_loc,
          "Unsupported type for polygonal data column \"" + std::string(colName) + "\""));
    }
  }
}

void PolyDataTable::_buildPolyDataFromJSONObj(const JSONLocation& json_loc,
                                              bool buildIdColumn) {
  RUNTIME_EX_ASSERT(
      json_loc.isObject(),
      RapidJSONUtils::createJsonParseError(
          json_loc, "Data must be an object. Cannot build data table from JSON."));

  const auto format_loc = json_loc.getMember(JSONSchema_v1::Data::kFormatProp);
  RUNTIME_EX_ASSERT(
      format_loc.isValid() && format_loc.isString() &&
          std::string(format_loc.getString()) == "polys",
      RapidJSONUtils::createJsonParseError(
          format_loc.isValid() ? format_loc : json_loc,
          "Polygon data must have a \"" + std::string(JSONSchema_v1::Data::kFormatProp) +
              "\" string property that is set to \"polys\""));

  auto data_loc = json_loc.getMember(JSONSchema_v1::Data::kValuesProp);
  if (data_loc.isValid()) {
    RUNTIME_EX_ASSERT(data_loc.isArray(),
                      RapidJSONUtils::createJsonParseError(
                          data_loc,
                          "\"" + std::string(JSONSchema_v1::Data::kValuesProp) +
                              "\" property in the json must be an array."));

    // row format in an array

    // TODO(croot) - should we just log a warning if no data is supplied instead?
    RUNTIME_EX_ASSERT(data_loc.size() > 0,
                      RapidJSONUtils::createJsonParseError(
                          data_loc, "There is no polygon data defined."));

    _buildPolyRowsFromJSONObj(data_loc);
  } else if ((data_loc = json_loc.getMember(JSONSchema_v1::Data::kUrlProp)).isValid()) {
    RUNTIME_EX_ASSERT(data_loc.isString(),
                      RapidJSONUtils::createJsonParseError(
                          data_loc,
                          "\"" + std::string(JSONSchema_v1::Data::kUrlProp) +
                              "\" property must be a string."));

    _readDataFromFile(data_loc);
  } else {
    THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
        json_loc,
        "JSON data object must contain either a \"" +
            std::string(JSONSchema_v1::Data::kValuesProp) + "\" or \"" +
            std::string(JSONSchema_v1::Data::kUrlProp) + "\" property."));
  }

  // TODO(croot) - throw a warning instead if no data?
  RUNTIME_EX_ASSERT(_columns.size(),
                    RapidJSONUtils::createJsonParseError(
                        json_loc, "There are no columns in the poly data table."));
  _numRows = (*_columns.begin())->size();

  if (buildIdColumn) {
    TDataColumn<unsigned int>* idColumn =
        new TDataColumn<unsigned int>(DataTable::defaultIdColumnName, _numRows);

    for (int i = 0; i < _numRows; ++i) {
      (*idColumn)[i] = i;
    }

    _columns.push_back(DataColumnUqPtr(idColumn));
  }
}

DataColumnShPtr PolyDataTable::_getPolyDataColumn() const {
  const auto& nameLookup = _columns.get<DataColumn::ColumnName>();
  auto polyitr = nameLookup.find(defaultPolyDataColumnName);
  CHECK(polyitr != nameLookup.end());

  return *polyitr;
}

void PolyDataTable::_initBuffers(BaseQueryPolyDataTable::PerGpuData& gpuData) const {
  if (gpuData.vbo == nullptr) {
    const auto& qrmGpuData = gpuData.getRootPerGpuData();
    ::GfxDriver::DeviceContext::ContextGuard ctx_guard(&qrmGpuData.getDeviceContext(),
                                                       false);
    auto& rsrcMgr = qrmGpuData.getResourceManager();

    gpuData.rows_and_polys_per_render_group =
        std::make_unique<RowsAndPolysPerRenderGroup>();
    auto vboData = _createVBOData(gpuData.rows_and_polys_per_render_group);
    gpuData.vbo = std::make_shared<QueryVertexBuffer>(rsrcMgr);
    gpuData.vbo->create(
        std::get<1>(vboData).get(), std::get<2>(vboData), std::get<0>(vboData));

    auto ssboData = _createSSBOData();
    gpuData.ssbo = std::make_shared<QueryShaderStorageBuffer>(rsrcMgr);
    gpuData.ssbo->create(
        std::get<1>(ssboData).get(), std::get<2>(ssboData), std::get<0>(ssboData));

    auto lineData = _createLineDrawData();
    gpuData.ivbo_lines = std::make_shared<QueryIndirectVbo>(rsrcMgr, lineData);

    auto polyData = _createPolyDrawData();
    gpuData.ivbo_polys = std::make_shared<QueryIndirectVbo>(rsrcMgr, polyData);

    auto boundsData = _createBoundsDrawData();
    gpuData.ivbo_bounds = std::make_shared<QueryIndirectVbo>(rsrcMgr, boundsData);
  }
}

std::tuple<GLBufferLayoutShPtr, std::unique_ptr<char[]>, size_t>
PolyDataTable::_createVBOData(
    RowsAndPolysPerRenderGroupUqPtr& rowsAndPolysPerRenderGroup) const {
  GLBufferLayoutShPtr vboLayoutPtr;
  QueryVertexBufferShPtr vbo;

  auto polyDataColumn = _getPolyDataColumn();

  switch (_vboType) {
    case DataTable::VboType::SEQUENTIAL: {
      vboLayoutPtr = std::make_shared<GLSequentialBufferLayout>();
      auto vboLayout = dynamic_cast<GLSequentialBufferLayout*>(vboLayoutPtr.get());

      // build up the layout of the vertex buffer

      // TODO(croot): We need to add per-vertex attributes here if we
      // support them ever, like fill/stroke color defined per vertex,
      // or varying stroke widths

      int numBytes = 0;

      std::unique_ptr<char[]> byteDataPtr;

      switch (polyDataColumn->getColumnType()) {
        case QueryDataType::POLYGON_DOUBLE: {
          vboLayout->addAttribute(xcoordName, BufferAttrType::kDouble);
          vboLayout->addAttribute(ycoordName, BufferAttrType::kDouble);

          auto tPolyDataColumn =
              dynamic_cast<TDataColumn<PolyData2dDS>*>(polyDataColumn.get());

          numBytes = populatePolyData<PolyData2dDS, false>(
              byteDataPtr, rowsAndPolysPerRenderGroup, tPolyDataColumn);

          break;
        }
        default:
          THROW_RUNTIME_EX(
              createJSONRefError("Column type for polygonal data is not supported. "
                                 "Cannot build vertex buffer."));
          break;
      }

      return std::make_tuple(vboLayoutPtr, std::move(byteDataPtr), numBytes);

      break;
    }

    case DataTable::VboType::INTERLEAVED: {
      vboLayoutPtr = std::make_shared<GLInterleavedBufferLayout>();
      auto vboLayout = dynamic_cast<GLInterleavedBufferLayout*>(vboLayoutPtr.get());

      // build up the layout of the vertex buffer

      // TODO(croot): We need to add per-vertex attributes here if we
      // support them ever, like fill/stroke color defined per vertex,
      // or varying stroke widths

      int numBytes = 0;

      std::unique_ptr<char[]> byteDataPtr;

      switch (polyDataColumn->getColumnType()) {
        case QueryDataType::POLYGON_DOUBLE: {
          vboLayout->addAttribute(xcoordName, BufferAttrType::kDouble);
          vboLayout->addAttribute(ycoordName, BufferAttrType::kDouble);

          auto tPolyDataColumn =
              dynamic_cast<TDataColumn<PolyData2dDS>*>(polyDataColumn.get());
          numBytes = populatePolyData<PolyData2dDS, true>(
              byteDataPtr, rowsAndPolysPerRenderGroup, tPolyDataColumn);

          break;
        }
        default:
          THROW_RUNTIME_EX(
              createJSONRefError("Column type for polygonal data is not supported. "
                                 "Cannot build vertex buffer."));
          break;
      }

      return std::make_tuple(vboLayoutPtr, std::move(byteDataPtr), numBytes);

      break;
    }
    case DataTable::VboType::INDIVIDUAL:
      // TODO: What kind of data structure should we do in this case? Should we do
      // one big unordered map, but there's only one item in the SEQUENTIAL &
      // INTERLEAVED case?
      THROW_RUNTIME_EX(createJSONRefError(
          "Individual buffers for poly data has yet to be implemented."));
      break;
  }

  return std::make_tuple(nullptr, nullptr, 0);
}

std::tuple<GLShaderBlockLayoutShPtr, std::unique_ptr<char[]>, size_t>
PolyDataTable::_createSSBOData() const {
  GLShaderBlockLayoutShPtr blockLayoutPtr = std::make_shared<GLShaderBlockLayout>(
      BufferType::kShaderStorageBuffer, ShaderBlockLayoutType::kStd430);

  ColumnMap::iterator itr;

  // don't include the polydata column
  std::vector<std::pair<TypelessColumnData, int>> columnData(_columns.size() - 1);

  int idx = 0;
  blockLayoutPtr->beginAddingAttrs();
  for (itr = _columns.begin(); itr != _columns.end(); ++itr) {
    if ((*itr)->columnName == defaultPolyDataColumnName) {
      continue;
    }

    switch ((*itr)->getColumnType()) {
      case QueryDataType::UINT:
        blockLayoutPtr->addAttribute<unsigned int>((*itr)->columnName);
        break;
      case QueryDataType::INT:
        blockLayoutPtr->addAttribute<int>((*itr)->columnName);
        break;
      case QueryDataType::FLOAT:
        blockLayoutPtr->addAttribute<float>((*itr)->columnName);
        break;
      case QueryDataType::DOUBLE:
        blockLayoutPtr->addAttribute<double>((*itr)->columnName);
        break;
      case QueryDataType::COLOR:
        blockLayoutPtr->addAttribute<float, 4>((*itr)->columnName);
        break;
      default:
        THROW_RUNTIME_EX(createJSONRefError(
            "Column type for column \"" + (*itr)->columnName + "\" in data table \"" +
            _name + "\" is not supported. Cannot build vertex buffer."));
        break;
    }

    columnData[idx] =
        std::make_pair((*itr)->getTypelessColumnData(),
                       blockLayoutPtr->getAttributeByteOffset((*itr)->columnName));

    idx++;
  }
  blockLayoutPtr->endAddingAttrs();

  // now cpy the column data into one big buffer, interleaving the data, and
  // buffer it all to the gpu via the VBO.
  // char byteData[numBytes];
  size_t bytesInBlock = blockLayoutPtr->getNumBytesInBlock();
  size_t numBytes = bytesInBlock * _numRows;

  std::unique_ptr<char[]> byteDataPtr = std::make_unique<char[]>(numBytes);
  char* byteData = byteDataPtr.get();
  memset(byteData, 0x0, numBytes);

  int startIdx = 0;
  int offset = 0;
  int bytesPerItem;
  for (int i = 0; i < _numRows; ++i) {
    for (size_t j = 0; j < columnData.size(); ++j) {
      bytesPerItem = columnData[j].first.numBytesPerItem;
      offset = columnData[j].second;
      memcpy(&byteData[startIdx + offset],
             static_cast<char*>(columnData[j].first.data) + (i * bytesPerItem),
             bytesPerItem);
    }
    startIdx += bytesInBlock;
  }

  return std::make_tuple(blockLayoutPtr, std::move(byteDataPtr), numBytes);
}

std::vector<IndirectDrawVertexData> PolyDataTable::_createLineDrawData() const {
  std::vector<IndirectDrawVertexData> data;
  auto polyDataColumn = _getPolyDataColumn();

  switch (polyDataColumn->getColumnType()) {
    case QueryDataType::POLYGON_DOUBLE: {
      auto tPolyDataColumn =
          dynamic_cast<TDataColumn<PolyData2dDS>*>(polyDataColumn.get());
      std::vector<PolyData2dDS>* polyDataVec = tPolyDataColumn->getColumnData().get();

      unsigned int firstIndex = 0U;
      for (const auto& pd : *polyDataVec) {
        // all lines for row together
        unsigned int count = 0U;
        for (auto rs : pd.ring_sizes) {
          // ring plus three repeated points plus separator
          count += rs + 4;
        }
        // no separator after last ring of row
        count--;
        // store
        data.emplace_back(count, firstIndex);
        // next row
        firstIndex += count;
        // skip bounds
        firstIndex += 4;
      }

      break;
    }
    default:
      THROW_RUNTIME_EX(
          createJSONRefError("Column type for polygonal data is not "
                             "supported. Cannot build vertex buffer."));
      break;
  }

  return data;
}

std::vector<IndirectDrawVertexData> PolyDataTable::_createPolyDrawData() const {
  std::vector<IndirectDrawVertexData> data;
  auto polyDataColumn = _getPolyDataColumn();

  switch (polyDataColumn->getColumnType()) {
    case QueryDataType::POLYGON_DOUBLE: {
      auto tPolyDataColumn =
          dynamic_cast<TDataColumn<PolyData2dDS>*>(polyDataColumn.get());
      std::vector<PolyData2dDS>* polyDataVec = tPolyDataColumn->getColumnData().get();

      unsigned int firstIndex = 0U;
      for (const auto& pd : *polyDataVec) {
        // all polys for row individually
        size_t numRings = pd.ring_sizes.size();
        size_t lastRing = numRings - 1;
        for (size_t ring = 0; ring < numRings; ring++) {
          // ring only
          unsigned int count = pd.ring_sizes[ring];
          data.emplace_back(count, firstIndex);
          // skip repeated points
          firstIndex += count + 3;
          // skip separator?
          if (ring < lastRing) {
            firstIndex++;
          }
        }
        // skip bounds
        firstIndex += 4;
      }

      break;
    }
    default:
      THROW_RUNTIME_EX(
          createJSONRefError("Column type for polygonal data is not "
                             "supported. Cannot build vertex buffer."));
      break;
  }

  return data;
}

std::vector<IndirectDrawVertexData> PolyDataTable::_createBoundsDrawData() const {
  std::vector<IndirectDrawVertexData> data;
  auto polyDataColumn = _getPolyDataColumn();

  switch (polyDataColumn->getColumnType()) {
    case QueryDataType::POLYGON_DOUBLE: {
      auto tPolyDataColumn =
          dynamic_cast<TDataColumn<PolyData2dDS>*>(polyDataColumn.get());
      std::vector<PolyData2dDS>* polyDataVec = tPolyDataColumn->getColumnData().get();

      unsigned int firstIndex = 0U;
      for (const auto& pd : *polyDataVec) {
        // all lines for row together
        unsigned int count = 0U;
        for (auto rs : pd.ring_sizes) {
          // ring plus three repeated points plus separator
          count += rs + 4;
        }
        // no separator after last ring of row
        count--;
        // next four are the bounds
        data.emplace_back(4, firstIndex + count);
        // next row
        firstIndex += count;
        // skip bounds
        firstIndex += 4;
      }

      break;
    }
    default:
      THROW_RUNTIME_EX(
          createJSONRefError("Column type for polygonal data is not "
                             "supported. Cannot build vertex buffer."));
      break;
  }

  return data;
}

bool PolyDataTable::_initGpuResources(const GlobalRenderContext& globalContext) {
  BaseQueryPolyDataTable::_initGpuResourcesFromBuffers(globalContext);
  return false;  // the actual data was not updated here, so returning false
}

}  // namespace QueryRenderer
