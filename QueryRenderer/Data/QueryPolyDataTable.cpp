#include "QueryRenderer/Data/QueryPolyDataTable.h"

#include <sstream>

#include <boost/algorithm/string.hpp>
#include <boost/dynamic_bitset.hpp>
#include <boost/filesystem.hpp>
#include <boost/geometry.hpp>

#include "DataMgr/DataMgr.h"
#include "GfxDriver/Colors/ColorRGBA.h"
#include "GfxDriver/Math/AABox.h"
#include "GfxDriver/RenderLogger.h"
#include "GfxDriver/Resources/BufferLayout.h"
#include "GfxDriver/Resources/ShaderBlockLayout.h"
#include "QueryEngine/Execute.h"
#include "QueryRenderer/Cache/ResultCache.h"
#include "QueryRenderer/Data/PolyData2d.h"
#include "QueryRenderer/Data/Utils.h"
#include "QueryRenderer/GlobalRenderContext.h"
#include "QueryRenderer/QueryDataLayout.h"
#include "QueryRenderer/QueryRendererContext.h"
#include "QueryRenderer/Utils/StringUtils.h"
#include "Shared/clean_boost_regex.hpp"
#include "Shared/enable_assign_render_groups.h"

namespace QueryRenderer {

using ::gfx::BufferAttrType;
using ::gfx::BufferLayoutShPtr;
using ::gfx::BufferType;
using ::gfx::ColorRGBA;
using ::gfx::IndirectDrawIndexData;
using ::gfx::IndirectDrawVertexData;
using ::gfx::InterleavedBufferLayout;
using ::gfx::SequentialBufferLayout;
using ::gfx::ShaderBlockLayout;
using ::gfx::ShaderBlockLayoutShPtr;

namespace {
std::string build_poly_render_query(const std::string& poly_table_name,
                                    const std::string& facts_table_name,
                                    const std::string& filter_expr,
                                    const std::string& agg_expr,
                                    const std::string& facts_key,
                                    const std::string& polys_key) {
  return "SELECT " + poly_table_name + ".rowid, " + agg_expr + " FROM " +
         facts_table_name + ", " + poly_table_name + " WHERE " + filter_expr +
         (filter_expr.empty() ? "" : " AND ") + facts_table_name + "." + facts_key +
         " = " + poly_table_name + "." + polys_key + " GROUP BY " + poly_table_name +
         ".rowid;";
}

std::string transform_to_poly_render_query(const std::string& query_str,
                                           const std::string& poly_table_name,
                                           const std::string& polys_key) {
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
    boost::ireplace_all(result, std::string(what[1]), poly_table_name + ".rowid");
  }
  CHECK(!groupby_expr.empty());
  const auto join_filter = groupby_expr + " = " + poly_table_name + "." + polys_key;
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
                     " FROM " + std::string(what_from[1]) + ", " + poly_table_name + " ");
    } else {
      CHECK(boost::regex_search(result, what_from, from_expr));
      result.replace(what_from.position(),
                     what_from.length(),
                     " FROM " + std::string(what_from[1]) + ", " + poly_table_name +
                         " WHERE " + join_filter + " ");
    }
  }
  return result;
}

std::pair<OptionalStr, bool> inject_poly_columns_for_render(
    Data_Namespace::DataMgr& data_mgr,
    const std::string& sql_str,
    const TargetEntries& output_target_entries,
    const bool use_ppll,
    const bool generate_bounds) {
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
  //        AND ( St_xmax(zipcodes_2017.geo_column) >= -91.61283200628863
  //              AND St_xmin(zipcodes_2017.geo_column) <= -90.65098959724764
  //              AND St_ymax(zipcodes_2017.geo_column) >= 47.14437950997379
  //              AND St_ymin(zipcodes_2017.geo_column) <= 47.817651039293935 );
  //
  // We now need to handle the WITH clause appropriately.
  //
  // This query can ultimately be run in-situ because the last query stage is just a
  // simple projection. However, hit-testing it will be an issue, so it will need to be
  // forced to run non-in-situ until we have some better mechanics in place to determine
  // whether or not this query will be hit-tested against.
  //
  bool force_non_insitu = !data_mgr.gpusPresent();

  // map used to store unvisited columns. Order shouldn't matter
  std::unordered_set<Analyzer::TargetEntry*> unvisited_polys;
  for (auto& target_entry : output_target_entries) {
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
      const auto target_expr = target_entry->get_expr();
      CHECK(target_expr);

      // with the target_expr of the poly column in hand, iterate through the expression
      // hierarchy to get at all the ColumnVar Expr objects. We need this to extract the
      // original column name from the table. For instance, we need to handle this
      // projection statement: 'SELECT geo_column as poly_column FROM ...' and need to be
      // able to get the geo_column column name from the table. This is easier to do
      // iterating through the Expr hierarchy rather than additional regexes.
      //
      // NOTE: for now we will not include columns in aggregate functions.
      // TODO(croot): support aggregate functions? i.e. SAMPLE(geo_column)
      const auto include_aggs{true};
      std::set<const Analyzer::ColumnVar*,
               bool (*)(const Analyzer::ColumnVar*, const Analyzer::ColumnVar*)>
          colvar_set(Analyzer::ColumnVar::colvar_comp);
      target_expr->collect_column_var(colvar_set, include_aggs);

      // only support projection statements with a single ColumnVar. Anything more complex
      // (i.e. CASE) will invalidate the query
      if (colvar_set.size() == 1) {
        auto col_expr_ptr = *colvar_set.begin();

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
        std::map<std::string, std::string> cols_to_check;
        if (!use_ppll) {
          cols_to_check.insert(
              {col_name + "_render_group", "HeavyDB_Geo_PolyRenderGroup"});
        }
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
              "Geo column \"" + col_name +
                  "\" is more than 1 level deep in an aggregate function in query \"" +
                  sql_str +
                  "\". This is not currently supported when injecting render-dependent "
                  "columns.");

          RUNTIME_EX_ASSERT(agg_expr->get_aggtype() == SQLAgg::kSAMPLE,
                            "Only SAMPLE() aggregates are currently supported when "
                            "injecting render-dependent columns. Geo column: \"" +
                                col_name + "\", query: \"" + sql_str + "\"");

          cols_to_check.insert({col_name + "_xmin", "ST_XMin"});
          cols_to_check.insert({col_name + "_xmax", "ST_XMax"});
          cols_to_check.insert({col_name + "_ymin", "ST_YMin"});
          cols_to_check.insert({col_name + "_ymax", "ST_YMax"});
          do_sample = true;
        } else if (with_match.matched || force_non_insitu) {
          cols_to_check.insert({col_name + "_xmin", "ST_XMin"});
          cols_to_check.insert({col_name + "_xmax", "ST_XMax"});
          cols_to_check.insert({col_name + "_ymin", "ST_YMin"});
          cols_to_check.insert({col_name + "_ymax", "ST_YMax"});
          force_non_insitu = true;
        } else if (generate_bounds || !use_ppll) {
          cols_to_check.insert({col_name + "_bounds", "HeavyDB_Geo_PolyBoundsPtr"});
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
                " SAMPLE(" + item.second + "(" + col_name + ")) AS " + item.first + ",";
          }
        } else {
          for (auto& item : cols_to_check) {
            inject_str += " " + item.second + "(" + col_name + ") AS " + item.first + ",";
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
}
}  // namespace

std::string BaseQueryPolyDataTable::x_coord_name = "x";
std::string BaseQueryPolyDataTable::y_coord_name = "y";

BaseQueryPolyDataTable::PerGpuData& BaseQueryPolyDataTable::getPerGpuData(
    const GpuId gpu_id) {
  auto itr = per_gpu_data_.find(gpu_id);
  RUNTIME_EX_ASSERT(
      itr != per_gpu_data_.end(),
      "Cannot find gpu id: " + std::to_string(gpu_id) +
          " in per-gpu resources. Used gpus: " + to_string(getUsedGpuIds()));
  return itr->second;
}

const BaseQueryPolyDataTable::PerGpuData& BaseQueryPolyDataTable::getPerGpuData(
    const GpuId gpu_id) const {
  auto itr = per_gpu_data_.find(gpu_id);
  RUNTIME_EX_ASSERT(
      itr != per_gpu_data_.end(),
      "Cannot find gpu id: " + std::to_string(gpu_id) +
          " in per-gpu resources. Used gpus: " + to_string(getUsedGpuIds()));
  return itr->second;
}

const gfx::IndirectDrawVertexBuffer*
BaseQueryPolyDataTable::getIndirectDrawVertexBuffer_lines(const GpuId gpu_id) const {
  auto const& gpu_data = getPerGpuData(gpu_id);
  return (gpu_data.ivbo_lines ? gpu_data.ivbo_lines->unmapForDraw() : nullptr);
}

const gfx::IndirectDrawVertexBuffer*
BaseQueryPolyDataTable::getIndirectDrawVertexBuffer_polys(const GpuId gpu_id) const {
  auto const& gpu_data = getPerGpuData(gpu_id);
  return (gpu_data.ivbo_polys ? gpu_data.ivbo_polys->unmapForDraw() : nullptr);
}

const gfx::IndirectDrawVertexBuffer*
BaseQueryPolyDataTable::getIndirectDrawVertexBuffer_bounds(const GpuId gpu_id) const {
  auto const& gpu_data = getPerGpuData(gpu_id);
  return (gpu_data.ivbo_bounds ? gpu_data.ivbo_bounds->unmapForDraw() : nullptr);
}

const gfx::ShaderStorageBuffer*
BaseQueryPolyDataTable::getShaderStorageBuffer_poly_rowids(const GpuId gpu_id) const {
  auto const& gpu_data = getPerGpuData(gpu_id);
  return (gpu_data.poly_rowids ? gpu_data.poly_rowids->unmapForDraw() : nullptr);
}

void BaseQueryPolyDataTable::setPolyDrawBatchInfo(
    const GpuId gpu_id,
    PolyDrawBatchInfoUqPtr&& rowsAndPolysPerRenderGroup) {
  auto& gpu_data = getPerGpuData(gpu_id);
  gpu_data.poly_draw_batch_info = std::move(rowsAndPolysPerRenderGroup);
}

const PolyDrawBatchInfo& BaseQueryPolyDataTable::getPolyDrawBatchInfo(
    const GpuId gpu_id) const {
  auto const& gpu_data = getPerGpuData(gpu_id);
  return *gpu_data.poly_draw_batch_info;
}

std::vector<GpuId> BaseQueryPolyDataTable::getUsedGpuIds() const {
  std::vector<GpuId> rtn;
  for (auto& itr : per_gpu_data_) {
    rtn.push_back(itr.first);
  }
  return rtn;
}

PolyTableDataInfo BaseQueryPolyDataTable::getPolyBufferData(const GpuId gpu_id) const {
  auto const& gpu_data = getPerGpuData(gpu_id);
  PolyTableDataInfo buffer_data;
  buffer_data.num_vertices = (gpu_data.vbo ? gpu_data.vbo->numVertices() : 0);
  buffer_data.num_lines = (gpu_data.ivbo_lines ? gpu_data.ivbo_lines->numItems() : 0);
  buffer_data.num_polys = (gpu_data.ivbo_polys ? gpu_data.ivbo_polys->numItems() : 0);
  buffer_data.num_bounds = (gpu_data.ivbo_bounds ? gpu_data.ivbo_bounds->numItems() : 0);
  buffer_data.num_ssbo_bytes = (gpu_data.ssbo ? gpu_data.ssbo->getNumUsedBytes() : 0);
  buffer_data.num_poly_rowids_bytes =
      (gpu_data.poly_rowids ? gpu_data.poly_rowids->getNumUsedBytes() : 0);
  return buffer_data;
}

void BaseQueryPolyDataTable::initGpuResourcesFromBuffers(
    const GlobalRenderContext& global_ctx,
    const std::string& vega_data_table_name) {
  RENDER_LOG_SCOPE() << "table name: " << vega_data_table_name;

  // TODO(croot/simon): collapse this function into BQDT

  std::vector<GpuId> unused_gpus;
  switch (getInputFormat()) {
    case DataInputFormat::kEmbedded:
    case DataInputFormat::kURL: {
      // forcing these tables to always be on the first gpu
      auto& qrm_per_gpu_data = global_ctx.getRootPerGpuData();
      auto itr = qrm_per_gpu_data.begin();
      if (per_gpu_data_.find((*itr)->getGpuId()) == per_gpu_data_.end()) {
        per_gpu_data_.try_emplace((*itr)->getGpuId(), **itr);
      }

      for (++itr; itr != qrm_per_gpu_data.end(); ++itr) {
        unused_gpus.push_back((*itr)->getGpuId());
      }

      break;
    }
    case DataInputFormat::kSQL: {
      RUNTIME_EX_ASSERT(vega_data_table_name.size() > 0,
                        "Unable to find name for poly data table when attempting to "
                        "initialize from buffers.");
      for (const auto& item : global_ctx.getRootPerGpuData()) {
        auto tmp_data_ptrs = item->getTmpPolyBuffersForDataTable(vega_data_table_name);
        if (tmp_data_ptrs) {
          auto rtn = per_gpu_data_.try_emplace(item->getGpuId(), *item);

          auto poly_vbo = tmp_data_ptrs->verts.lock();
          if (poly_vbo) {
            rtn.first->second.vbo = poly_vbo;
          }

          auto line_indirect_draw_vbo = tmp_data_ptrs->line_draw_struct.lock();
          if (line_indirect_draw_vbo) {
            rtn.first->second.ivbo_lines = line_indirect_draw_vbo;
          }

          auto poly_indirect_draw_vbo = tmp_data_ptrs->poly_draw_struct.lock();
          if (poly_indirect_draw_vbo) {
            rtn.first->second.ivbo_polys = poly_indirect_draw_vbo;
          }

          auto bounds_draw_indirect_vbo = tmp_data_ptrs->bounds_draw_struct.lock();
          if (bounds_draw_indirect_vbo) {
            rtn.first->second.ivbo_bounds = bounds_draw_indirect_vbo;
          }

          auto poly_ssbo = tmp_data_ptrs->per_row_data.lock();
          if (poly_ssbo) {
            rtn.first->second.ssbo = poly_ssbo;
          }

          auto poly_rowids_ssbo = tmp_data_ptrs->poly_rowids.lock();
          if (poly_rowids_ssbo) {
            rtn.first->second.poly_rowids = poly_rowids_ssbo;
          }

          // also find the matching temp PolyDrawBatchInfo for this data table
          if (item->hasPolyDrawBatchInfoForDataTable(vega_data_table_name)) {
            // and move it over (avoid copy)
            rtn.first->second.poly_draw_batch_info =
                item->extractPolyDrawBatchInfoForDataTable(vega_data_table_name);
          }
        } else {
          unused_gpus.push_back(item->getGpuId());
        }
      }
      break;
    }
    default:
      THROW_RUNTIME_EX("Unsupported data table type for multi-gpu configuration: " +
                       std::to_string(static_cast<int>(getInputFormat())));
  }

  for (auto gpu_id : unused_gpus) {
    per_gpu_data_.erase(gpu_id);
  }
}

void BaseQueryPolyDataTable::cleanupGpuResources() {
  for (auto& item : per_gpu_data_) {
    item.second.vbo = nullptr;
    item.second.ssbo = nullptr;
    item.second.ivbo_lines = nullptr;
    item.second.ivbo_polys = nullptr;
    item.second.ivbo_bounds = nullptr;
    item.second.poly_draw_batch_info = nullptr;
    item.second.poly_rowids = nullptr;
  }
}

SqlQueryPolyDataTableJSON::SqlQueryPolyDataTableJSON(QueryRendererContext& ctx,
                                                     const std::string& name,
                                                     const JSONLocation& json_loc)
    : BaseQueryPolyDataTable(DataInputFormat::kSQL)
    , BaseQueryDataTableSQLJSON(ctx, name, json_loc, RenderQuerySpecialtyType::POLYS)
    , just_initialized_{false}
    , query_type_changed_{true} {
  updateFromJSONObjInternal(json_loc);
}

bool SqlQueryPolyDataTableJSON::hasData() const {
  auto vbo_layout = getVboQueryDataLayout();
  CHECK(vbo_layout);
  for (auto& item : per_gpu_data_) {
    if (item.second.vbo && item.second.vbo->numVertices(vbo_layout)) {
      return true;
    }
  }
  return false;
}

bool SqlQueryPolyDataTableJSON::hasAttribute(const std::string& attr_name) const {
  const auto vbo_layout = getVboQueryDataLayout();
  if (vbo_layout && vbo_layout->hasAttribute(attr_name)) {
    return true;
  }
  const auto ssbo_layout = getSsboQueryDataLayout();
  return ssbo_layout && ssbo_layout->hasAttribute(attr_name);
}

std::set<std::string> SqlQueryPolyDataTableJSON::getAllAttrNames() const {
  std::set<std::string> rtn;
  const auto vbo_layout = getVboQueryDataLayout();
  if (vbo_layout) {
    auto attrs = vbo_layout->getAllAttrNames();
    std::copy(attrs.begin(), attrs.end(), std::inserter(rtn, rtn.end()));
  }
  const auto ssbo_layout = getSsboQueryDataLayout();
  if (ssbo_layout) {
    auto attrs = ssbo_layout->getAllAttrNames();
    std::copy(attrs.begin(), attrs.end(), std::inserter(rtn, rtn.end()));
  }
  return rtn;
}

QueryLayoutBufferWkPtr SqlQueryPolyDataTableJSON::getAttributeDataBuffer(
    const GpuId gpu_id,
    const std::string& attr_name) {
  auto const& gpu_data = getPerGpuData(gpu_id);
  const auto vbo_layout = getVboQueryDataLayout();
  const auto ssbo_layout = getSsboQueryDataLayout();
  CHECK(vbo_layout);
  CHECK(ssbo_layout);
  if (gpu_data.vbo && gpu_data.vbo->hasAttribute(attr_name, vbo_layout.get())) {
    return gpu_data.vbo;
  } else if (gpu_data.ssbo && gpu_data.ssbo->hasAttribute(attr_name, ssbo_layout.get())) {
    return gpu_data.ssbo;
  } else {
    THROW_RUNTIME_EX(
        createJSONRefError("Attribute \"" + attr_name + "\" does not exist."));
  }
  return QueryLayoutBufferWkPtr();
}

std::map<GpuId, QueryLayoutBufferWkPtr>
SqlQueryPolyDataTableJSON::getAttributeDataBuffers(const std::string& attr_name) {
  std::map<GpuId, QueryLayoutBufferWkPtr> rtn;
  std::map<GpuId, QueryLayoutBufferWkPtr>::iterator inserted_itr;
  if (hasData()) {
    // Note: not checking that the data layout ptrs exist here because that would
    // already be done in hasData()
    const auto vbo_layout = getVboQueryDataLayout();
    const auto ssbo_layout = getSsboQueryDataLayout();
    CHECK(vbo_layout);
    CHECK(ssbo_layout);
    for (auto& itr : per_gpu_data_) {
      if (itr.second.vbo && itr.second.vbo->hasAttribute(attr_name, vbo_layout.get())) {
        inserted_itr = rtn.insert({itr.first, itr.second.vbo}).first;
      } else if (itr.second.ssbo &&
                 itr.second.ssbo->hasAttribute(attr_name, ssbo_layout.get())) {
        inserted_itr = rtn.insert({itr.first, itr.second.ssbo}).first;
      } else {
        RUNTIME_EX_ASSERT(
            !itr.second.ssbo,
            createJSONRefError("Cannot get data buffer for \"" + attr_name +
                               "\". The attribute does not exist in the poly data."));
        // if we reach here, the data is empty, or in other words possible empty query
        // Note: we're only checking for the existence of the uniform buffer above
        // because the vbo may be populated due to a cache.
        // If the ubo doesn't exist, that means the query returned 0 results.
        continue;
      }
      CHECK(!rtn.begin()->second.expired() && !inserted_itr->second.expired() &&
            rtn.begin()->second.lock()->getResourceType() ==
                inserted_itr->second.lock()->getResourceType());
    }
  }
  return rtn;
}

SQLTypeInfo SqlQueryPolyDataTableJSON::getAttributeTypeInfo(
    const std::string& attr_name) const {
  const auto vbo_layout = getVboQueryDataLayout();
  if (vbo_layout && vbo_layout->hasAttribute(attr_name)) {
    return vbo_layout->getAttrSQLTypeInfoRef(attr_name);
  }

  const auto ssbo_layout = getSsboQueryDataLayout();
  if (ssbo_layout && ssbo_layout->hasAttribute(attr_name)) {
    return ssbo_layout->getAttrSQLTypeInfoRef(attr_name);
  }

  RUNTIME_EX_ASSERT(vbo_layout || ssbo_layout,
                    createJSONRefError("Cannot get type for \"" + attr_name +
                                       "\". The poly vega data table has no data."));
  THROW_RUNTIME_EX(createJSONRefError("Cannot get type for \"" + attr_name +
                                      "\". The attribute does not exist."));
}

QueryDataType SqlQueryPolyDataTableJSON::getAttributeType(
    const std::string& attr_name) const {
  return convertToQueryDataType(getAttributeBufferType(attr_name));
}

BufferAttrType SqlQueryPolyDataTableJSON::getAttributeBufferType(
    const std::string& attr_name) const {
  const auto vbo_layout = getVboQueryDataLayout();
  const auto ssbo_layout = getSsboQueryDataLayout();
  const auto attr_buffer_layout =
      (vbo_layout && vbo_layout->hasAttribute(attr_name)
           ? vbo_layout->getBufferLayout()
           : (ssbo_layout && ssbo_layout->hasAttribute(attr_name)
                  ? ssbo_layout->getBufferLayout()
                  : nullptr));
  if (attr_buffer_layout) {
    return attr_buffer_layout->getAttributeType(attr_name);
  }

  RUNTIME_EX_ASSERT(
      vbo_layout || ssbo_layout,
      createJSONRefError("Cannot get type for \"" + attr_name +
                         "\". The poly table has not been initialized with data yet."));
  THROW_RUNTIME_EX(
      createJSONRefError("Cannot get type for \"" + attr_name +
                         "\". The attribute does not exist in the line data."));
}

BufferLayoutShPtr SqlQueryPolyDataTableJSON::getAttributeBufferLayout(
    const std::string& attr_name) {
  const auto vbo_layout = getVboQueryDataLayout();
  const auto ssbo_layout = getSsboQueryDataLayout();
  const auto attr_buffer_layout =
      (vbo_layout && vbo_layout->hasAttribute(attr_name)
           ? vbo_layout->getBufferLayout()
           : (ssbo_layout && ssbo_layout->hasAttribute(attr_name)
                  ? ssbo_layout->getBufferLayout()
                  : nullptr));
  if (attr_buffer_layout) {
    return attr_buffer_layout;
  }

  RUNTIME_EX_ASSERT(vbo_layout || ssbo_layout,
                    createJSONRefError("Cannot get the layout for \"" + attr_name +
                                       "\". The poly vega data table has no data."));

  THROW_RUNTIME_EX(createJSONRefError("Cannot get layout for \"" + attr_name +
                                      "\". The attribute does not exist."));
}

int SqlQueryPolyDataTableJSON::numRows(const GpuId gpu_id) {
  auto const& gpu_data = getPerGpuData(gpu_id);
  return (gpu_data.ivbo_bounds ? gpu_data.ivbo_bounds->numItems() : 0);
}

std::vector<GpuId> SqlQueryPolyDataTableJSON::getUsedGpuIds() const {
  std::vector<GpuId> rtn;
  for (auto& itr : per_gpu_data_) {
    rtn.push_back(itr.first);
  }
  return rtn;
}

void SqlQueryPolyDataTableJSON::setPolyDrawBatchInfo(
    const GpuId gpu_id,
    PolyDrawBatchInfoUqPtr&& rowsAndPolysPerRenderGroup) {
  auto& gpu_data = getPerGpuData(gpu_id);
  gpu_data.poly_draw_batch_info = std::move(rowsAndPolysPerRenderGroup);
}

const PolyDrawBatchInfo& SqlQueryPolyDataTableJSON::getPolyDrawBatchInfo(
    const GpuId gpu_id) const {
  auto const& gpu_data = getPerGpuData(gpu_id);
  return *gpu_data.poly_draw_batch_info;
}

bool SqlQueryPolyDataTableJSON::isInternalCacheUpToDate() {
  return false;
}

void SqlQueryPolyDataTableJSON::updateFromJSONObjInternal(const JSONLocation& json_loc,
                                                          const bool force) {
  RENDER_LOG_SCOPE();
  auto curr_query_str = sql_query_str_;
  auto curr_query_opts = query_opts_;
  auto curr_table_info =
      all_table_info_;  // copies the table info before they are changed in the following
                        // BaseQueryDataTableSQLJSON::_updateFromJSONObj()
                        // Used for extra validation.
                        // NOTE: this is copying a shared ptr. The original shared_ptr is
                        // being reset in the following
                        // BaseQueryDataTableSQLJSON::_updateFromJSONObj() so this should
                        // still be ok.
                        // TODO(croot): remove this if we parse/validate the sql in
                        // BaseQueryDataTableSQLJSON::_updateFromJSONObj()
  CHECK(curr_table_info);
  BaseQueryDataTableSQLJSON::updateFromJSONObjInternal(json_loc, force);
  CHECK(all_table_info_);

  if (ctx_.getGlobalContext().usePPLLPolyRendering()) {
    query_opts_.setFlags(RenderQueryOptions::FlagBits::kInjectRowIdForPPLL);
  }

  bool execute_query =
      (curr_query_str != sql_query_str_ || curr_query_opts != query_opts_);

  const auto key_loc = json_loc.getMember(JSONSchema_v1::Data::kPolysKeyProp);
  if (key_loc.isValid()) {
    RUNTIME_EX_ASSERT(
        key_loc.isString(),
        RapidJSONUtils::createJsonParseError(
            key_loc,
            "Poly data object \"" + name_ + "\" has a \"" +
                std::string(JSONSchema_v1::Data::kPolysKeyProp) +
                "\" property, but it is not a string. It must be a string"));
    if (!execute_query) {
      execute_query = polys_key_ != key_loc.getString();
    }
    polys_key_ = key_loc.getString();

    RUNTIME_EX_ASSERT(
        !all_table_info_->phys_tables.empty() &&
            !all_table_info_->phys_tables[0].table_name.empty(),
        RapidJSONUtils::createJsonParseError(
            key_loc,
            "Poly data object \"" + name_ + "\" has a \"" +
                std::string(JSONSchema_v1::Data::kPolysKeyProp) +
                "\" property and therefore requires a \"dbTableName\" string property."));

  } else {
    if (polys_key_.size()) {
      execute_query = true;
    }
    polys_key_ = "";
  }

  // A "factsKey" indicates options to build up your query in the json
  // TODO(croot): deperecate this?
  const auto facts_loc = json_loc.getMember(JSONSchema_v1::Data::kFactsKeyProp);
  if (facts_loc.isValid()) {
    RUNTIME_EX_ASSERT(
        !polys_key_.empty(),
        RapidJSONUtils::createJsonParseError(
            facts_loc,
            "Poly data object \"" + name_ + "\" has a \"" +
                std::string(JSONSchema_v1::Data::kFactsKeyProp) +
                "\" property and therefore requires a \"polyKeys\" string property."));

    RUNTIME_EX_ASSERT(
        facts_loc.isString(),
        RapidJSONUtils::createJsonParseError(
            facts_loc,
            "Poly data object \"" + name_ + "\" has a \"" +
                std::string(JSONSchema_v1::Data::kFactsKeyProp) +
                "\" property, but it is not a string. It must be a string"));
    if (!execute_query) {
      execute_query = facts_key_ != facts_loc.getString();
    }
    facts_key_ = facts_loc.getString();

    const auto facts_table_loc =
        json_loc.getMember(JSONSchema_v1::Data::kFactsTableNameProp);
    RUNTIME_EX_ASSERT(facts_table_loc.isValid() && facts_table_loc.isString(),
                      RapidJSONUtils::createJsonParseError(
                          facts_table_loc.isValid() ? facts_table_loc : json_loc,
                          "Poly data object \"" + name_ + "\" has a \"" +
                              std::string(JSONSchema_v1::Data::kFactsKeyProp) +
                              "\" property and therefore requires a \"" +
                              std::string(JSONSchema_v1::Data::kFactsTableNameProp) +
                              "\" string property."));
    if (!execute_query) {
      execute_query = facts_table_name_ != facts_table_loc.getString();
    }
    facts_table_name_ = facts_table_loc.getString();

    const auto agg_loc = json_loc.getMember(JSONSchema_v1::Data::kAggExprProp);
    if (agg_loc.isValid()) {
      RUNTIME_EX_ASSERT(
          agg_loc.isString(),
          RapidJSONUtils::createJsonParseError(
              agg_loc,
              "Poly data object \"" + name_ + "\" has a \"" +
                  std::string(JSONSchema_v1::Data::kAggExprProp) +
                  "\" property, but it is not a string. It must be a string."));
      if (!execute_query) {
        execute_query = agg_expr_ != agg_loc.getString();
      }
      agg_expr_ = agg_loc.getString();
    } else {
      if (agg_expr_.size()) {
        execute_query = true;
      }
      agg_expr_ = "";
    }

    const auto filter_loc = json_loc.getMember(JSONSchema_v1::Data::kFilterExprProp);
    if (filter_loc.isValid()) {
      RUNTIME_EX_ASSERT(
          filter_loc.isString(),
          RapidJSONUtils::createJsonParseError(
              filter_loc,
              "Poly data object \"" + name_ + "\" has a \"" +
                  std::string(JSONSchema_v1::Data::kFilterExprProp) +
                  "\" property, but it is not a string. It must be a string."));
      if (!execute_query) {
        execute_query = filter_expr_ != filter_loc.getString();
      }
      filter_expr_ = filter_loc.getString();
    } else {
      if (filter_expr_.size()) {
        execute_query = true;
      }
      filter_expr_ = "";
    }

  } else {
    if (facts_key_.size()) {
      execute_query = true;
    }
    facts_key_ = "";
    agg_expr_ = "";
    filter_expr_ = "";
    facts_table_name_ = "";
  }

  if (execute_query) {
    bool force_non_insitu = false;

    // TODO(croot): do we only need to build the override sql
    // when executeQuery is true, or do we need to build it when
    // (force || !_isInternalCacheUpToDate()) also?
    // I think it only needs to be built only when executeQuery is true
    if (hasExecutableSql() && !polys_key_.empty()) {
      if (!facts_key_.empty()) {
        sql_query_str_override_ = build_poly_render_query(getPrimaryTableName(),
                                                          facts_table_name_,
                                                          filter_expr_,
                                                          agg_expr_,
                                                          facts_key_,
                                                          polys_key_);
      } else {
        sql_query_str_override_ = transform_to_poly_render_query(
            sql_query_str_, getPrimaryTableName(), polys_key_);
      }
    } else {
      sql_query_str_override_ = OptionalStr();
    }

    // now parse the query to extract the table names. This is needed
    // before the _runQueryAndInitResources() call below to check that
    // the query and it's associated poly table is properly cached.

    // TODO(croot): eventually move this up into
    // BaseQueryDataTableSQLJSON::_updateFromJSONObj but polys are currently the only mark
    // that needs to do this in order to verify the cache.
    auto render_query_runner = ctx_.getRenderQueryRunner();
    if (render_query_runner) {
      auto render_timer = ctx_.getRenderTimer();
      const auto& sql_str_to_use = getSqlStrToUseRef();
      auto render_parse_info = render_query_runner->executeQueryParse(
          *render_timer, sql_str_to_use, &json_loc, query_opts_, render_query_type_);

      auto const& sql_selected_tables = render_parse_info.getSqlSelectedTables();
      RUNTIME_EX_ASSERT(!sql_selected_tables.phys_tables.empty(),
                        "Physical table references are required to render polys. Logical "
                        "poly tables are not supported.");

      CHECK(all_table_info_);
      LOG_IF(WARNING,
             !all_table_info_->phys_tables.empty() &&
                 all_table_info_->phys_tables[0].table_name !=
                     sql_selected_tables.phys_tables[0].table_name)
          << "The primary table to render \""
          << sql_selected_tables.phys_tables[0].table_name
          << "\" does not match the dbTableName json attribute: "
          << all_table_info_->phys_tables[0].table_name
          << ". Using the table referenced in the query.";

      all_table_info_ =
          std::make_shared<SQLSelectedTableContainer>(std::move(sql_selected_tables));

      // Check columns for poly geo column, if it exists, inject the extra column info if
      // necessary (i.e. bounds/render_group info)
      const auto enable_insitu_loc =
          json_loc.getMember(JSONSchema_v1::Data::kEnableInSituPolysProp);
      if (!enable_insitu_loc.isValid() && !sql_query_str_override_) {
        std::tie(sql_query_str_override_, force_non_insitu) =
            inject_poly_columns_for_render(
                *ctx_.getDataMgr(),
                sql_query_str_,
                render_parse_info.getOutputTargetEntries(),
                ctx_.getGlobalContext().usePPLLPolyRendering(),
                ctx_.getGlobalContext().alwaysGenerateBoundsForPolyRendering());
      }
    }
    runQueryAndInitResources(ctx_.getGlobalContext(), true, &json_loc, force_non_insitu);
  } else {
    LOG_IF(WARNING,
           !all_table_info_->phys_tables.empty() &&
               all_table_info_->phys_tables != curr_table_info->phys_tables)
        << "The primary poly table to render \""
        << curr_table_info->phys_tables[0].table_name
        << "\" does not match the \"dbTableName\" json attribute: "
        << all_table_info_->phys_tables[0].table_name
        << ". Using the table referenced in the query.";
    all_table_info_ = curr_table_info;

    if (force || !isInternalCacheUpToDate()) {
      // TODO(croot): validate the query here?
      // sql changed, re-run the query
      runQueryAndInitResources(
          ctx_.getGlobalContext(),
          true,
          &json_loc,
          // TODO(croot): should this argument just be false?, it's probably going to go
          // away soon anyway as a result of moving all the poly column injection logic to
          // the ExecuteRenderInterface layer
          !render_query_result_.has_insitu_results);
    }
  }
}

const std::string& SqlQueryPolyDataTableJSON::getSqlStrToUseRef() const {
  return (sql_query_str_override_ ? *sql_query_str_override_ : sql_query_str_);
}

bool SqlQueryPolyDataTableJSON::runQueryAndInitResources(
    const GlobalRenderContext& global_ctx,
    bool is_initializing,
    const JSONLocation* json_loc,
    const bool force_non_insitu) {
  RENDER_LOG_SCOPE();
  bool query_execd = false;
  if (!just_initialized_) {
    // first run the sql query, then initialize resources
    query_execd = executeQuery(json_loc, sql_query_str_override_, force_non_insitu);

    BaseQueryPolyDataTable::initGpuResourcesFromBuffers(global_ctx, name_);
  }

  just_initialized_ = is_initializing;
  return query_execd;
}

bool SqlQueryPolyDataTableJSON::initGpuResources(const GlobalRenderContext& global_ctx) {
  // TODO(croot): only need to execute the query when
  // the query has changed -- which is currently handled in the _updateFromJSONObj
  // method but what if the tables themselves have changed? Should re-run query in that
  // case here.
  bool data_updated = false;
  if (!isInternalCacheUpToDate()) {
    data_updated = runQueryAndInitResources(
        global_ctx,
        false,
        nullptr,
        // TODO(croot): should this argument just be false?, it's probably going to go
        // away soon anyway as a result of moving all the poly column injection logic to
        // the ExecuteRenderInterface layer
        !render_query_result_.has_insitu_results);
  } else {
    just_initialized_ = false;
  }
  return data_updated;
}

bool SqlQueryPolyDataTableJSON::hasTmpTableBuffers() {
  for (const auto& item : ctx_.getGlobalContext().getRootPerGpuData()) {
    auto tmp_data_ptrs = item->getTmpPolyBuffersForDataTable(name_);
    if (tmp_data_ptrs) {
      return true;
    }
  }
  return false;
}

void SqlQueryPolyDataTableJSON::postSceneGraphUpdate() {
  BaseQueryDataTableSQLJSON::postSceneGraphUpdate();
  query_type_changed_ = false;
}

static JSONLocation validateCoordinate(const JSONLocation& json_loc,
                                       const std::string& coord_name) {
  const auto coord_loc = json_loc.getMember(coord_name);
  RUNTIME_EX_ASSERT(
      coord_loc.isValid(),
      RapidJSONUtils::createJsonParseError(
          json_loc, "Polygonal data is missing the \"" + coord_name + "\" coordinate."));

  RUNTIME_EX_ASSERT(
      coord_loc.isArray(),
      RapidJSONUtils::createJsonParseError(
          coord_loc,
          "Polygonal data for coordinate \"" + coord_name + "\" must be an array."));

  RUNTIME_EX_ASSERT(
      coord_loc.size() > 0,
      RapidJSONUtils::createJsonParseError(
          coord_loc, "Data for polygonal coordinate \"" + coord_name + "\" is empty."));

  const auto first_item_loc = coord_loc[0];
  bool is_array{false};
  RUNTIME_EX_ASSERT((is_array = first_item_loc.isArray()) || first_item_loc.isNumber(),
                    RapidJSONUtils::createJsonParseError(
                        first_item_loc,
                        "Unsupported type for coordinate \"" + coord_name +
                            "\". Coordinates must be arrays of numbers, or arrays of "
                            "arrays of numbers."));

  auto array_loc = (is_array ? &first_item_loc : &coord_loc);

  RUNTIME_EX_ASSERT(array_loc->size() >= 3,
                    RapidJSONUtils::createJsonParseError(
                        *array_loc,
                        "Coordinate \"" + coord_name +
                            "\" needs to have at least 3 values to create a polygon."));

  const auto first_coord_loc = (*array_loc)[0];
  RUNTIME_EX_ASSERT(
      first_coord_loc.isNumber(),
      RapidJSONUtils::createJsonParseError(
          first_coord_loc, "Coordinate \"" + coord_name + "\" must be a number."));

  return coord_loc;
}

namespace {
template <typename T>
void buildPolygonFromJSONObj(const JSONLocation& x_arr_loc,
                             const JSONLocation& y_arr_loc,
                             T& poly_data) {
  typename T::datatype x, y;
  double x_d, y_d;

  poly_data.beginRing();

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

    poly_data.addPoint(x_d, y_d);
  }

  poly_data.endRing();
}

template <typename T, bool INTERLEAVED>
int populatePolyData(std::unique_ptr<char[]>& byte_data,
                     PolyDrawBatchInfoUqPtr& poly_draw_batch_info,
                     TDataColumn<T>* poly_data_col) {
  // data size
  int data_size = sizeof(typename T::datatype);

  // separator value
  const auto SEPARATOR_VAL = std::numeric_limits<typename T::datatype>::lowest();

  // the PolyData
  std::vector<T>* poly_data_vec = poly_data_col->getColumnData().get();
  CHECK(poly_data_vec);

  // first pass
  // count verts and determine expansion for repeats and separators
  int num_total_verts = 0;
  std::set<int> active_render_groups;
  for (const auto& pd : *poly_data_vec) {
    // how many raw verts
    int num_raw_verts = pd.numVerts();
    CHECK_GT(num_raw_verts, 0);
    // how many rings
    int num_rings = pd.ring_sizes.size();
    CHECK_GT(num_rings, 0);
    // now we know how many repeats and separators will be inserted
    int num_repeat_verts = num_rings * 3;
    int num_separator_verts = num_rings - 1;
    // how many bounds verts
    int num_bounds_verts = 4;
    // total
    num_total_verts +=
        (num_raw_verts + num_repeat_verts + num_separator_verts + num_bounds_verts);
    // capture active render groups
    if (pd.render_group >= 0) {
      active_render_groups.insert(pd.render_group);
    }
  }

  // now create the render group data
  auto const num_active_render_groups = active_render_groups.size();
  std::vector<uint32_t> num_rows_per_active_render_group(num_active_render_groups, 0u);
  std::vector<uint32_t> num_polys_per_active_render_group(num_active_render_groups, 0u);
  for (auto const& pd : *poly_data_vec) {
    if (pd.render_group >= 0) {
      auto itr = active_render_groups.find(pd.render_group);
      CHECK(itr != active_render_groups.end());
      // this could be slow, but this code path never sees a lot of render groups
      auto const index = std::distance(active_render_groups.begin(), itr);
      num_rows_per_active_render_group[index]++;
      num_polys_per_active_render_group[index] += pd.ring_sizes.size();
    }
  }
  poly_draw_batch_info =
      std::make_unique<PolyDrawBatchInfo>(std::move(num_rows_per_active_render_group),
                                          std::move(num_polys_per_active_render_group),
                                          0u);

  // how many total bytes
  int num_total_bytes = num_total_verts * data_size * 2;

  // now we can make the output buffer
  byte_data = std::make_unique<char[]>(num_total_bytes);
  CHECK(byte_data.get());
  memset(byte_data.get(), 0x0, num_total_bytes);

  // second pass
  // copy in the verts, with repeats and separators
  if (INTERLEAVED) {
    // interleaved version
    int start_bytes = 0;
    for (const auto& pd : *poly_data_vec) {
      size_t num_rings = pd.ring_sizes.size();
      CHECK_GE(num_rings, 0u);
      size_t last_ring = num_rings - 1;
      int start_vert = 0;
      for (size_t ring = 0; ring < num_rings; ring++) {
        int rs = pd.ring_sizes[ring];
        CHECK_GE(rs, 3);
        // copy raw verts
        for (int i = 0; i < rs; ++i) {
          CHECK_LT(start_bytes, num_total_bytes);
          memcpy(byte_data.get() + start_bytes, &pd.x_coords[start_vert + i], data_size);
          start_bytes += data_size;
          CHECK_LT(start_bytes, num_total_bytes);
          memcpy(byte_data.get() + start_bytes, &pd.y_coords[start_vert + i], data_size);
          start_bytes += data_size;
        }
        // repeat first three verts
        for (int i = 0; i < 3; ++i) {
          CHECK_LT(start_bytes, num_total_bytes);
          memcpy(byte_data.get() + start_bytes, &pd.x_coords[start_vert + i], data_size);
          start_bytes += data_size;
          CHECK_LT(start_bytes, num_total_bytes);
          memcpy(byte_data.get() + start_bytes, &pd.y_coords[start_vert + i], data_size);
          start_bytes += data_size;
        }
        // separator between rings only
        if (ring < last_ring) {
          // separator
          CHECK_LT(start_bytes, num_total_bytes);
          memcpy(byte_data.get() + start_bytes, &SEPARATOR_VAL, data_size);
          start_bytes += data_size;
          CHECK_LT(start_bytes, num_total_bytes);
          memcpy(byte_data.get() + start_bytes, &SEPARATOR_VAL, data_size);
          start_bytes += data_size;
        }
        // next ring
        start_vert += rs;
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
      CHECK_LT(start_bytes, num_total_bytes);
      memcpy(byte_data.get() + start_bytes, &bounds, data_size * 8);
      start_bytes += data_size * 8;
    }
    CHECK_EQ(start_bytes, num_total_bytes);
  } else {
    // sequential version
    int start_bytes_x = 0;
    int start_bytes_y = num_total_verts * data_size;
    const size_t num_bytes3 = 3 * data_size;
    for (const auto& pd : *poly_data_vec) {
      // x and y must be the same size
      CHECK(pd.x_coords.size() == pd.y_coords.size());
      size_t num_rings = pd.ring_sizes.size();
      size_t last_ring = num_rings - 1;
      int start_vert = 0;
      for (size_t ring = 0; ring < num_rings; ring++) {
        int rs = pd.ring_sizes[ring];
        CHECK_GE(rs, 3);
        // copy x and y raw verts
        const size_t numBytesRaw = rs * data_size;
        CHECK_LT(start_bytes_x, num_total_bytes);
        CHECK_LT(start_bytes_y, num_total_bytes);
        memcpy(byte_data.get() + start_bytes_x, &pd.x_coords[start_vert], numBytesRaw);
        memcpy(byte_data.get() + start_bytes_y, &pd.y_coords[start_vert], numBytesRaw);
        // step
        start_bytes_x += numBytesRaw;
        start_bytes_y += numBytesRaw;
        // repeat and and y first three verts
        CHECK_LT(start_bytes_x, num_total_bytes);
        CHECK_LT(start_bytes_y, num_total_bytes);
        memcpy(byte_data.get() + start_bytes_x, &pd.x_coords[start_vert], num_bytes3);
        memcpy(byte_data.get() + start_bytes_y, &pd.y_coords[start_vert], num_bytes3);
        // step
        start_bytes_x += num_bytes3;
        start_bytes_y += num_bytes3;
        // separator between rings only
        if (ring < last_ring) {
          // separator
          CHECK_LT(start_bytes_x, num_total_bytes);
          CHECK_LT(start_bytes_y, num_total_bytes);
          memcpy(byte_data.get() + start_bytes_x, &SEPARATOR_VAL, data_size);
          memcpy(byte_data.get() + start_bytes_y, &SEPARATOR_VAL, data_size);
          // step
          start_bytes_x += data_size;
          start_bytes_y += data_size;
        }
        // next ring
        start_vert += rs;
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
      CHECK_LT(start_bytes_x, num_total_bytes);
      CHECK_LT(start_bytes_y, num_total_bytes);
      memcpy(byte_data.get() + start_bytes_x, &boundsX, data_size * 4);
      memcpy(byte_data.get() + start_bytes_y, &boundsY, data_size * 4);
      start_bytes_x += data_size * 4;
      start_bytes_y += data_size * 4;
    }
    CHECK_EQ(start_bytes_x, num_total_verts * data_size);
    CHECK_EQ(start_bytes_y, num_total_bytes);
  }

  // done
  return num_total_bytes;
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

DataColumnUqPtr createPolyDataColumnFromRowMajorObj(const std::string& column_name,
                                                    const JSONLocation& x_coord_loc,
                                                    const JSONLocation& y_coord_loc,
                                                    const JSONLocation& arr_loc) {
  const auto x_item_loc = getCoordStartItem(x_coord_loc);
  const auto y_item_loc = getCoordStartItem(y_coord_loc);
  DataColumnUqPtr poly_data_column_ptr;
  if (x_item_loc.isNumber()) {
    RUNTIME_EX_ASSERT(
        y_item_loc.isNumber(),
        RapidJSONUtils::createJsonParseError(
            arr_loc, "x and y coordinates of the array are different types."));
    // TODO(croot): How do we properly handle floats?
    poly_data_column_ptr = std::make_unique<TDataColumn<PolyData2dDS>>(
        column_name, arr_loc, DataColumn::InitType::ROW_MAJOR);
    auto poly_data_column =
        dynamic_cast<TDataColumn<PolyData2dDS>*>(poly_data_column_ptr.get());
    CHECK(poly_data_column != nullptr);
    return poly_data_column_ptr;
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
void TDataColumn<PolyData2dDS>::initFromRowMajorJSONObj(const JSONLocation& json_loc) {
  RUNTIME_EX_ASSERT(json_loc.isArray(),
                    RapidJSONUtils::createJsonParseError(
                        json_loc, "Row-major data object is not an array."));

  std::unique_ptr<RenderGroupAnalyzer> render_group_analyzer;
  if (g_enable_assign_render_groups) {
    render_group_analyzer = std::make_unique<RenderGroupAnalyzer>();
  }

  for (size_t i = 0; i < json_loc.size(); ++i) {
    const auto item_loc = json_loc[i];
    RUNTIME_EX_ASSERT(
        item_loc.isObject(),
        RapidJSONUtils::createJsonParseError(
            item_loc,
            "Item " + std::to_string(i) +
                " in data array must be an object for row-major-defined data."));

    const auto x_loc = validateCoordinate(item_loc, PolyDataTable::x_coord_name);
    const auto y_loc = validateCoordinate(item_loc, PolyDataTable::y_coord_name);

    // We know after validation that the objects at mitrx & mitry are arrays > 0
    RUNTIME_EX_ASSERT(x_loc.size() == y_loc.size(),
                      RapidJSONUtils::createJsonParseError(
                          item_loc,
                          "Item " + std::to_string(i) +
                              " in data array has mismatched sizes in the \"x\" & \"y\" "
                              "coords. They must be the same length."));

    column_data_->emplace_back();
    if (x_loc[0].isArray()) {
      column_data_->back().beginPoly();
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
            x_item_loc, y_item_loc, column_data_->back());
      }
      column_data_->back().endPoly();
    } else {
      column_data_->back().beginPoly();
      buildPolygonFromJSONObj<PolyData2dDS>(x_loc, y_loc, column_data_->back());
      column_data_->back().endPoly();
    }

    if (column_data_->back().numRings()) {
      if (render_group_analyzer) {
        column_data_->back().render_group =
            render_group_analyzer->insertBoundsAndReturnRenderGroup(
                column_data_->back().bounds);
      } else {
        column_data_->back().render_group = 0;
      }
    }
  }
}

template <>
QueryDataType TDataColumn<PolyData2dDS>::getColumnType() {
  return QueryDataType::POLYGON_DOUBLE;
}

std::string PolyDataTable::kDefaultPolyDataColumnName = "__polydata__";

PolyDataTable::PolyDataTable(QueryRendererContext& ctx,
                             const std::string& name,
                             const JSONLocation& json_loc,
                             DataInputFormat input_format,
                             bool build_id_column,
                             DataTable::VboType vbo_type)
    : BaseQueryPolyDataTable(input_format)
    , BaseQueryDataTableJSON(ctx, name, json_loc)
    , vbo_type_{vbo_type}
    , num_rows_{0} {
  buildPolyDataFromJSONObj(json_loc, build_id_column);
  initGpuResources(ctx.getGlobalContext());
}

PolyDataTable::~PolyDataTable() {}

bool PolyDataTable::hasData() const {
  // only need to check for vbo data here. If that doesn't exist, there would be no
  // geom to render
  for (auto& item : per_gpu_data_) {
    if (item.second.vbo && item.second.vbo->numVertices()) {
      return true;
    }
  }
  return false;
}

bool PolyDataTable::hasAttribute(const std::string& attr_name) const {
  if (attr_name == x_coord_name || attr_name == y_coord_name) {
    return true;
  } else {
    const auto& nameLookup = columns_.get<DataColumn::ColumnName>();
    return (nameLookup.find(attr_name) != nameLookup.end());
  }
}

std::set<std::string> PolyDataTable::getAllAttrNames() const {
  std::set<std::string> rtn = {x_coord_name, y_coord_name};
  for (auto& column : columns_) {
    rtn.insert(column->column_name);
  }
  return rtn;
}

QueryLayoutBufferWkPtr PolyDataTable::getAttributeDataBuffer(
    const GpuId gpu_id,
    const std::string& attr_name) {
  auto& gpu_data = getPerGpuData(gpu_id);

  initBuffers(gpu_data);

  if (gpu_data.vbo->hasAttribute(attr_name)) {
    return gpu_data.vbo;
  } else if (gpu_data.ssbo->hasAttribute(attr_name)) {
    return gpu_data.ssbo;
  } else {
    THROW_RUNTIME_EX(createJSONRefError("Cannot get buffer for \"" + attr_name +
                                        "\". Attribute does not exist."));
  }

  return QueryLayoutBufferWkPtr();
}

std::map<GpuId, QueryLayoutBufferWkPtr> PolyDataTable::getAttributeDataBuffers(
    const std::string& attr_name) {
  std::map<GpuId, QueryLayoutBufferWkPtr> rtn;
  std::map<GpuId, QueryLayoutBufferWkPtr>::iterator inserted_itr;
  std::pair<BufferLayoutShPtr, std::pair<std::unique_ptr<char[]>, size_t>> vbo_data;

  for (auto& itr : per_gpu_data_) {
    initBuffers(itr.second);

    if (itr.second.vbo->hasAttribute(attr_name)) {
      inserted_itr = rtn.insert({itr.first, itr.second.vbo}).first;
    } else if (itr.second.ssbo->hasAttribute(attr_name)) {
      inserted_itr = rtn.insert({itr.first, itr.second.ssbo}).first;
    } else {
      THROW_RUNTIME_EX(createJSONRefError("Cannot get buffers for \"" + attr_name +
                                          "\". Attribute does not exist."));
    }

    CHECK(!rtn.begin()->second.expired() && !inserted_itr->second.expired() &&
          rtn.begin()->second.lock()->getResourceType() ==
              inserted_itr->second.lock()->getResourceType());
  }

  return rtn;
}

SQLTypeInfo PolyDataTable::getAttributeTypeInfo(const std::string& attr_name) const {
  return QueryDataLayout::render_type_to_sql_type(getAttributeBufferType(attr_name));
}

QueryDataType PolyDataTable::getAttributeType(const std::string& attr_name) const {
  return convertToQueryDataType(getAttributeBufferType(attr_name));
}

BufferAttrType PolyDataTable::getAttributeBufferType(const std::string& attr_name) const {
  // all buffers should have the same set of attributes, so only need to check the first
  // one.
  auto itr = per_gpu_data_.begin();
  CHECK(itr != per_gpu_data_.end());

  initBuffers(itr->second);

  BufferAttrType attr_type;
  if (itr->second.vbo->hasAttribute(attr_name)) {
    attr_type = itr->second.vbo->getAttributeType(attr_name);
  } else if (itr->second.ssbo->hasAttribute(attr_name)) {
    attr_type = itr->second.ssbo->getAttributeType(attr_name);
  } else {
    THROW_RUNTIME_EX(createJSONRefError("Cannot get type for \"" + attr_name +
                                        "\". Attribute does not exist."));
  }

  return attr_type;
}

BufferLayoutShPtr PolyDataTable::getAttributeBufferLayout(const std::string& attr_name) {
  // all buffers should have the same set of attributes, so only need to check the first
  // one.
  auto itr = per_gpu_data_.begin();
  CHECK(itr != per_gpu_data_.end());

  initBuffers(itr->second);

  BufferLayoutShPtr rtn_layout;
  if (itr->second.vbo->hasAttribute(attr_name)) {
    rtn_layout = itr->second.vbo->getLayoutManager().getBufferLayoutAtIndex(0);
  } else if (itr->second.ssbo->hasAttribute(attr_name)) {
    rtn_layout = itr->second.ssbo->getLayoutManager().getBufferLayoutAtIndex(0);
  } else {
    THROW_RUNTIME_EX(createJSONRefError("Cannot get layout for \"" + attr_name +
                                        "\". Attribute does not exist."));
  }

  return rtn_layout;
}

DataColumnShPtr PolyDataTable::getColumn(const std::string& column_name) {
  RUNTIME_EX_ASSERT(
      column_name != x_coord_name && column_name != y_coord_name,
      createJSONRefError("\"" + column_name +
                         "\" is embedded in a special column specific to the polygon "
                         "and is not supported for external use yet."));

  ColumnMap_by_name& name_lookup = columns_.get<DataColumn::ColumnName>();

  ColumnMap_by_name::iterator itr;
  RUNTIME_EX_ASSERT((itr = name_lookup.find(column_name)) != name_lookup.end(),
                    createJSONRefError("Cannot get data for \"" + column_name +
                                       "\". The column does not exist."));

  return *itr;
}

void PolyDataTable::updateFromJSONObjInternal(const JSONLocation& json_loc,
                                              const bool force) {
  CHECK(false) << "PolyDataTable::_updateFromJSONObj() has yet to be implemented.";
}

void PolyDataTable::readDataFromFile(const JSONLocation& data_loc) {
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

void PolyDataTable::buildPolyRowsFromJSONObj(const JSONLocation& json_loc) {
  // NOTE: obj has already been verified to be an array and have at least 1 item
  const auto item_loc = json_loc[0];
  RUNTIME_EX_ASSERT(
      item_loc.isObject(),
      RapidJSONUtils::createJsonParseError(
          item_loc, "Every row of JSON polygon data must be defined as an object."));

  const auto x_loc = validateCoordinate(item_loc, x_coord_name);
  const auto y_loc = validateCoordinate(item_loc, y_coord_name);

  columns_.push_back(createPolyDataColumnFromRowMajorObj(
      kDefaultPolyDataColumnName, x_loc, y_loc, json_loc));

  // init all non-coord columns
  for (const auto& col_name : item_loc.getMemberNames()) {
    if (col_name == x_coord_name || col_name == y_coord_name) {
      continue;
    }

    const auto col_loc = item_loc[col_name];
    // TODO: Support strings? bools? Anything else?
    if (col_loc.isNumber()) {
      columns_.push_back(
          DataTable::createDataColumnFromRowMajorObj(col_name, col_loc, json_loc));
    } else if (col_loc.isString()) {
      RUNTIME_EX_ASSERT(ColorRGBA::isColorString(col_loc.getString()),
                        RapidJSONUtils::createJsonParseError(
                            col_loc,
                            "Unsupported string for polygonal data column \"" + col_name +
                                "\". Only color strings are currently supported."));
      columns_.push_back(
          DataTable::createColorDataColumnFromRowMajorObj(col_name, col_loc, json_loc));
    } else {
      THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
          col_loc,
          "Unsupported type for polygonal data column \"" + std::string(col_name) +
              "\""));
    }
  }
}

void PolyDataTable::buildPolyDataFromJSONObj(const JSONLocation& json_loc,
                                             bool build_id_column) {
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

    buildPolyRowsFromJSONObj(data_loc);
  } else if ((data_loc = json_loc.getMember(JSONSchema_v1::Data::kUrlProp)).isValid()) {
    RUNTIME_EX_ASSERT(data_loc.isString(),
                      RapidJSONUtils::createJsonParseError(
                          data_loc,
                          "\"" + std::string(JSONSchema_v1::Data::kUrlProp) +
                              "\" property must be a string."));

    readDataFromFile(data_loc);
  } else {
    THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
        json_loc,
        "JSON data object must contain either a \"" +
            std::string(JSONSchema_v1::Data::kValuesProp) + "\" or \"" +
            std::string(JSONSchema_v1::Data::kUrlProp) + "\" property."));
  }

  // TODO(croot) - throw a warning instead if no data?
  RUNTIME_EX_ASSERT(columns_.size(),
                    RapidJSONUtils::createJsonParseError(
                        json_loc, "There are no columns in the poly data table."));
  num_rows_ = (*columns_.begin())->size();

  if (build_id_column) {
    TDataColumn<unsigned int>* id_column = new TDataColumn<unsigned int>(
        std::string(DataTable::kDefaultIdColumnName), num_rows_);

    for (int i = 0; i < num_rows_; ++i) {
      (*id_column)[i] = i;
    }

    columns_.push_back(DataColumnUqPtr(id_column));
  }
}

DataColumnShPtr PolyDataTable::getPolyDataColumn() const {
  const auto& nameLookup = columns_.get<DataColumn::ColumnName>();
  auto polyitr = nameLookup.find(kDefaultPolyDataColumnName);
  CHECK(polyitr != nameLookup.end());
  return *polyitr;
}

void PolyDataTable::initBuffers(BaseQueryPolyDataTable::PerGpuData& gpu_data) const {
  if (gpu_data.vbo == nullptr) {
    const auto& qrm_gpu_data = gpu_data.getRootPerGpuData();
    auto& interop_buffer_mgr = qrm_gpu_data.getInteropBufferMgr();

    auto vbo_data = createVBOData(gpu_data.poly_draw_batch_info);
    gpu_data.vbo = std::make_shared<QueryVertexBuffer>(interop_buffer_mgr,
                                                       std::get<1>(vbo_data).get(),
                                                       std::get<2>(vbo_data),
                                                       std::get<0>(vbo_data));

    auto ssbo_data = createSSBOData();
    gpu_data.ssbo =
        std::make_shared<QueryShaderStorageBuffer>(interop_buffer_mgr,
                                                   std::get<1>(ssbo_data).get(),
                                                   std::get<2>(ssbo_data),
                                                   std::get<0>(ssbo_data));

    auto line_data = createLineDrawData();
    gpu_data.ivbo_lines =
        std::make_shared<QueryIndirectVbo>(interop_buffer_mgr, line_data);

    auto poly_data = createPolyDrawData();
    gpu_data.ivbo_polys =
        std::make_shared<QueryIndirectVbo>(interop_buffer_mgr, poly_data);

    auto bounds_data = createBoundsDrawData();
    gpu_data.ivbo_bounds =
        std::make_shared<QueryIndirectVbo>(interop_buffer_mgr, bounds_data);

    auto poly_rowids_data = createPolyRowIDsData();
    gpu_data.poly_rowids = std::make_shared<QueryShaderStorageBuffer>(
        interop_buffer_mgr,
        poly_rowids_data.second.data(),
        poly_rowids_data.second.size() * sizeof(uint32_t),
        poly_rowids_data.first);
  }
}

std::tuple<BufferLayoutShPtr, std::unique_ptr<char[]>, size_t>
PolyDataTable::createVBOData(PolyDrawBatchInfoUqPtr& poly_draw_batch_info) const {
  BufferLayoutShPtr rtn_layout;
  QueryVertexBufferShPtr vbo;

  auto poly_data_column = getPolyDataColumn();

  switch (vbo_type_) {
    case DataTable::VboType::SEQUENTIAL: {
      rtn_layout = std::make_shared<SequentialBufferLayout>();
      auto vbo_layout = dynamic_cast<SequentialBufferLayout*>(rtn_layout.get());

      // build up the layout of the vertex buffer

      // TODO(croot): We need to add per-vertex attributes here if we
      // support them ever, like fill/stroke color defined per vertex,
      // or varying stroke widths

      int num_bytes = 0;

      std::unique_ptr<char[]> byte_data;

      switch (poly_data_column->getColumnType()) {
        case QueryDataType::POLYGON_DOUBLE: {
          vbo_layout->addAttribute(x_coord_name, BufferAttrType::kDouble);
          vbo_layout->addAttribute(y_coord_name, BufferAttrType::kDouble);

          auto t_poly_data_column =
              dynamic_cast<TDataColumn<PolyData2dDS>*>(poly_data_column.get());

          num_bytes = populatePolyData<PolyData2dDS, false>(
              byte_data, poly_draw_batch_info, t_poly_data_column);

          break;
        }
        default:
          THROW_RUNTIME_EX(
              createJSONRefError("Column type for polygonal data is not supported. "
                                 "Cannot build vertex buffer."));
          break;
      }

      return std::make_tuple(rtn_layout, std::move(byte_data), num_bytes);

      break;
    }

    case DataTable::VboType::INTERLEAVED: {
      rtn_layout = std::make_shared<InterleavedBufferLayout>();
      auto vbo_layout = dynamic_cast<InterleavedBufferLayout*>(rtn_layout.get());

      // build up the layout of the vertex buffer

      // TODO(croot): We need to add per-vertex attributes here if we
      // support them ever, like fill/stroke color defined per vertex,
      // or varying stroke widths

      int num_bytes = 0;

      std::unique_ptr<char[]> byte_data;

      switch (poly_data_column->getColumnType()) {
        case QueryDataType::POLYGON_DOUBLE: {
          vbo_layout->addAttribute(x_coord_name, BufferAttrType::kDouble);
          vbo_layout->addAttribute(y_coord_name, BufferAttrType::kDouble);

          auto t_poly_data_column =
              dynamic_cast<TDataColumn<PolyData2dDS>*>(poly_data_column.get());
          num_bytes = populatePolyData<PolyData2dDS, true>(
              byte_data, poly_draw_batch_info, t_poly_data_column);

          break;
        }
        default:
          THROW_RUNTIME_EX(
              createJSONRefError("Column type for polygonal data is not supported. "
                                 "Cannot build vertex buffer."));
          break;
      }

      return std::make_tuple(rtn_layout, std::move(byte_data), num_bytes);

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

std::tuple<ShaderBlockLayoutShPtr, std::unique_ptr<char[]>, size_t>
PolyDataTable::createSSBOData() const {
  ShaderBlockLayoutShPtr block_layout =
      std::make_shared<ShaderBlockLayout>(BufferType::kShaderStorageBuffer);

  ColumnMap::iterator itr;

  // don't include the polydata column
  std::vector<std::pair<TypelessColumnData, int>> column_data(columns_.size() - 1);

  int idx = 0;
  block_layout->beginAddingAttrs();
  for (itr = columns_.begin(); itr != columns_.end(); ++itr) {
    if ((*itr)->column_name == kDefaultPolyDataColumnName) {
      continue;
    }

    switch ((*itr)->getColumnType()) {
      case QueryDataType::UINT:
        block_layout->addAttribute<unsigned int>((*itr)->column_name);
        break;
      case QueryDataType::INT:
        block_layout->addAttribute<int>((*itr)->column_name);
        break;
      case QueryDataType::FLOAT:
        block_layout->addAttribute<float>((*itr)->column_name);
        break;
      case QueryDataType::DOUBLE:
        block_layout->addAttribute<double>((*itr)->column_name);
        break;
      case QueryDataType::COLOR:
        block_layout->addAttribute<float, 4>((*itr)->column_name);
        break;
      default:
        THROW_RUNTIME_EX(createJSONRefError(
            "Column type for column \"" + (*itr)->column_name + "\" in data table \"" +
            name_ + "\" is not supported. Cannot build vertex buffer."));
        break;
    }

    column_data[idx] =
        std::make_pair((*itr)->getTypelessColumnData(),
                       block_layout->getAttributeByteOffset((*itr)->column_name));

    idx++;
  }
  block_layout->endAddingAttrs();

  // now cpy the column data into one big buffer, interleaving the data, and
  // buffer it all to the gpu via the VBO.
  // char byteData[numBytes];
  size_t bytes_in_block = block_layout->getNumBytesInBlock();
  size_t num_bytes = bytes_in_block * num_rows_;

  auto byte_data = std::make_unique<char[]>(num_bytes);
  memset(byte_data.get(), 0x0, num_bytes);

  int start_idx = 0;
  int offset = 0;
  int bytes_per_item;
  for (int i = 0; i < num_rows_; ++i) {
    for (size_t j = 0; j < column_data.size(); ++j) {
      bytes_per_item = column_data[j].first.num_bytes_per_item;
      offset = column_data[j].second;
      memcpy(&byte_data[start_idx + offset],
             static_cast<char*>(column_data[j].first.data) + (i * bytes_per_item),
             bytes_per_item);
    }
    start_idx += bytes_in_block;
  }

  return std::make_tuple(block_layout, std::move(byte_data), num_bytes);
}

std::vector<IndirectDrawVertexData> PolyDataTable::createLineDrawData() const {
  std::vector<IndirectDrawVertexData> data;
  auto poly_data_column = getPolyDataColumn();

  switch (poly_data_column->getColumnType()) {
    case QueryDataType::POLYGON_DOUBLE: {
      auto t_poly_data_column =
          dynamic_cast<TDataColumn<PolyData2dDS>*>(poly_data_column.get());
      auto* poly_data_vec = t_poly_data_column->getColumnData().get();

      unsigned int first_index = 0U;
      for (const auto& pd : *poly_data_vec) {
        // all lines for row together
        unsigned int count = 0U;
        for (auto rs : pd.ring_sizes) {
          // ring plus three repeated points plus separator
          count += rs + 4;
        }
        // no separator after last ring of row
        count--;
        // store
        data.emplace_back(count, first_index);
        // next row
        first_index += count;
        // skip bounds
        first_index += 4;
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

std::vector<IndirectDrawVertexData> PolyDataTable::createPolyDrawData() const {
  std::vector<IndirectDrawVertexData> data;
  auto poly_data_column = getPolyDataColumn();

  switch (poly_data_column->getColumnType()) {
    case QueryDataType::POLYGON_DOUBLE: {
      auto t_poly_data_column =
          dynamic_cast<TDataColumn<PolyData2dDS>*>(poly_data_column.get());
      auto* poly_data_vec = t_poly_data_column->getColumnData().get();

      unsigned int first_index = 0U;
      for (const auto& pd : *poly_data_vec) {
        // all polys for row individually
        size_t num_rings = pd.ring_sizes.size();
        size_t last_ring = num_rings - 1;
        for (size_t ring = 0; ring < num_rings; ring++) {
          // ring only
          unsigned int count = pd.ring_sizes[ring];
          data.emplace_back(count, first_index);
          // skip repeated points
          first_index += count + 3;
          // skip separator?
          if (ring < last_ring) {
            first_index++;
          }
        }
        // skip bounds
        first_index += 4;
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

std::vector<IndirectDrawVertexData> PolyDataTable::createBoundsDrawData() const {
  std::vector<IndirectDrawVertexData> data;
  auto poly_data_column = getPolyDataColumn();

  switch (poly_data_column->getColumnType()) {
    case QueryDataType::POLYGON_DOUBLE: {
      auto t_poly_data_column =
          dynamic_cast<TDataColumn<PolyData2dDS>*>(poly_data_column.get());
      auto* poly_data_vec = t_poly_data_column->getColumnData().get();

      unsigned int first_index = 0U;
      for (const auto& pd : *poly_data_vec) {
        // all lines for row together
        unsigned int count = 0U;
        for (auto rs : pd.ring_sizes) {
          // ring plus three repeated points plus separator
          count += rs + 4;
        }
        // no separator after last ring of row
        count--;
        // next four are the bounds
        data.emplace_back(4, first_index + count);
        // next row
        first_index += count;
        // skip bounds
        first_index += 4;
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

std::pair<ShaderBlockLayoutShPtr, std::vector<uint32_t>>
PolyDataTable::createPolyRowIDsData() const {
  // layout with a single uint32_t
  ShaderBlockLayoutShPtr layout =
      std::make_shared<ShaderBlockLayout>(BufferType::kShaderStorageBuffer);
  layout->beginAddingAttrs();
  layout->addAttribute<unsigned int>("rowid");
  layout->endAddingAttrs();

  // map from poly index to rowid (output index)
  std::vector<uint32_t> data;
  auto poly_data_column = getPolyDataColumn();
  switch (poly_data_column->getColumnType()) {
    case QueryDataType::POLYGON_DOUBLE: {
      auto t_poly_data_column =
          dynamic_cast<TDataColumn<PolyData2dDS>*>(poly_data_column.get());
      auto* poly_data_vec = t_poly_data_column->getColumnData().get();
      uint32_t index = 0u;
      for (const auto& pd : *poly_data_vec) {
        for (uint32_t i = 0; i < pd.ring_sizes.size(); i++) {
          data.push_back(index);
        }
        index++;
      }
      break;
    }
    default:
      THROW_RUNTIME_EX(
          createJSONRefError("Column type for polygonal data is not "
                             "supported. Cannot build vertex buffer."));
      break;
  }

  return {layout, std::move(data)};
}

bool PolyDataTable::initGpuResources(const GlobalRenderContext& global_ctx) {
  BaseQueryPolyDataTable::initGpuResourcesFromBuffers(global_ctx);
  return false;  // the actual data was not updated here, so returning false
}

}  // namespace QueryRenderer
