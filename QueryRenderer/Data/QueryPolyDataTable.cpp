#include "QueryRenderer/Data/QueryPolyDataTable.h"

#include <sstream>

#include <boost/algorithm/string.hpp>
#include <boost/dynamic_bitset.hpp>
#include <boost/filesystem.hpp>
#include <boost/geometry.hpp>

#include "Analyzer/Analyzer.h"
#include "DataMgr/DataMgr.h"
#include "GfxDriver/Colors/ColorRGBA.h"
#include "GfxDriver/RenderLogger.h"
#include "GfxDriver/Resources/BufferLayout.h"
#include "GfxDriver/Resources/ShaderBlockLayout.h"
#include "QueryRenderer/Data/PolyDataTableGpuResources.h"
#include "QueryRenderer/Data/Utils.h"
#include "QueryRenderer/GlobalRenderContext.h"
#include "QueryRenderer/QueryRendererContext.h"

namespace QueryRenderer {

using ::gfx::BufferAttrType;
using ::gfx::BufferLayoutShPtr;
using ::gfx::ColorRGBA;
using ::gfx::IndirectDrawIndexData;
using ::gfx::IndirectDrawVertexData;
using ::gfx::InterleavedBufferLayout;
using ::gfx::SequentialBufferLayout;
using ::gfx::ShaderBlockLayout;
using ::gfx::ShaderBlockLayoutShPtr;
using ::gfx::ShaderBlockType;

namespace {

std::string build_poly_render_query(const std::string& poly_table_name,
                                    const std::string& facts_table_name,
                                    const std::string& filter_expr,
                                    const std::string& agg_expr,
                                    const std::string& facts_key,
                                    const std::string& polys_key) {
  std::stringstream ss;
  ss << "SELECT " << poly_table_name << ".rowid, " << agg_expr << " FROM "
     << facts_table_name << ", " << poly_table_name << " WHERE " << filter_expr
     << (filter_expr.empty() ? "" : " AND ") << facts_table_name << "." << facts_key
     << " = " << poly_table_name << "." << polys_key << " GROUP BY " << poly_table_name
     << ".rowid;";
  return ss.str();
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

OptionalStr inject_poly_columns_for_render(Data_Namespace::DataMgr& data_mgr,
                                           const std::string& sql_str,
                                           const TargetEntries& output_target_entries,
                                           const heavyai::InSituFlags insitu_flags,
                                           const bool generate_bounds) {
  // iterating over all the projected columns from the query looking for any poly
  // columns. If a poly column is found, inject bounds/render group needed to make
  // it renderable. NOTE: injected columns follow a specific naming syntax:
  //   1) <poly column>_bounds
  //   2) <poly column>_render_group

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

    // validate that this is a WITH/SELECT query
    // The token between WITH and AS can be optionally quoted and then contain arbitrary
    // characters, so we must be able to match any of the following
    //   WITH temp_table AS (SELECT ...
    //   WITH "42temp%table" AS (SELECT ...
    // Use a non-capturing group, so as not to change the match indices
    std::regex_search(
        sql_str,
        select_match,
        std::regex(
            R"regex(^\s*(WITH\s+((?:[a-z_]\S*|"[^"]+")\s+AS\s+\((.*?)\)),{0,1}){0,1}(\s*SELECT\s+)(.*?)(\s+FROM\s*.*))regex",
            std::regex_constants::icase));

    RUNTIME_EX_ASSERT(!select_match.empty(),
                      "Invalid SQL \"" + sql_str +
                          "\" for non-in-situ poly render query. Only WITH/SELECT syntax "
                          "is supported.");
    auto& proj_sub_match = select_match[5];
    auto proj_str = std::string(proj_sub_match);
    bool injected_sql{false};
    for (auto target_entry : unvisited_polys) {
      const auto& col_name = target_entry->get_resname();
      const auto target_expr = target_entry->get_expr();
      CHECK(target_expr);

      // with the target_expr of the poly column in hand, iterate through the expression
      // hierarchy to get at all the ColumnVar Expr objects. We need this to extract the
      // original column name from the table. For instance, we need to handle this
      // projection statement: 'SELECT geo_column as poly_column FROM ...' and need to
      // be able to get the geo_column column name from the table. This is easier to do
      // iterating through the Expr hierarchy rather than additional regexes.
      //
      // NOTE: for now we will not include columns in aggregate functions.
      // TODO(croot): support aggregate functions? i.e. SAMPLE(geo_column)
      const auto include_aggs{true};
      std::set<const Analyzer::ColumnVar*,
               bool (*)(const Analyzer::ColumnVar*, const Analyzer::ColumnVar*)>
          colvar_set(Analyzer::ColumnVar::colvar_comp);
      target_expr->collect_column_var(colvar_set, include_aggs);

      // only support projection statements with a single ColumnVar. Anything more
      // complex (i.e. CASE) will invalidate the query
      if (colvar_set.size() == 1) {
        auto col_expr_ptr = *colvar_set.begin();

        // TODO(croot): let's not hardcode the suffixes as they're used in
        // ExecuteRenderInterface.cpp as well
        std::map<std::string, std::string> cols_to_check;
        bool do_sample = false;

        if (insitu_flags == heavyai::InSituFlags::kNonInSitu) {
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

          if (agg_list.size()) {
            RUNTIME_EX_ASSERT(
                agg_list.size() == 1,
                "Cannot inject render-dependent columns for poly column \"" + col_name +
                    "\". Injection currently does not support embedded "
                    "aggregates on geo columns. Query \"" +
                    sql_str + "\".");
            const auto agg_expr =
                dynamic_cast<const Analyzer::AggExpr*>(*agg_list.begin());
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

            do_sample = true;
          }
        }

        // add bounds, if necessary
        if (generate_bounds) {
          if (any_bits_set(insitu_flags & heavyai::InSituFlags::kNonInSitu)) {
            cols_to_check.insert({col_name + "_xmin", "ST_XMin"});
            cols_to_check.insert({col_name + "_xmax", "ST_XMax"});
            cols_to_check.insert({col_name + "_ymin", "ST_YMin"});
            cols_to_check.insert({col_name + "_ymax", "ST_YMax"});
          } else {
            cols_to_check.insert({col_name + "_bounds", "HeavyDB_Geo_PolyBoundsPtr"});
          }
        }

        for (auto& item : cols_to_check) {
          // this is a rare edge-case and should not be hit, but if it does, it'll
          // require more sophisticated regexes
          RUNTIME_EX_ASSERT(proj_str.find(item.first) == std::string::npos,
                            "Trying to inject render-dependent column with name \"" +
                                item.first +
                                "\" but the column already exists in query \"" + sql_str +
                                "\". This is not yet supported.");
        }

        // append the sql for the additional in-situ poly columns
        // build the inject projection string first

        // add the first comma, since we're appending this projected sql str to the
        // original projected sql NOTE: something like this: 'SELECT <projected col
        // str>, FROM <table>' should've resulted in a parser error, so it's safe to
        // assume that we can add the comma here without issue.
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
      return sql_str_copy.replace(pos, proj_sub_match.length(), proj_str);
    }
  }
  return OptionalStr();
}
}  // namespace

SqlQueryPolyDataTableJSON::SqlQueryPolyDataTableJSON(QueryRendererContext& ctx,
                                                     const std::string& name,
                                                     const JSONLocation& json_loc)
    : BasePolyDataTable(DataInputFormat::kSQL)
    , BaseQueryDataTableSQLJSON(ctx, name, json_loc, RenderQuerySpecialtyType::kPolys)
    , just_initialized_{false}
    , query_type_changed_{true} {
  RENDER_LOG_SCOPE();
  updateFromJSONObjInternal(json_loc);
}

bool SqlQueryPolyDataTableJSON::hasData() const {
  return gpu_resources_->hasVerticesForLayout(getVboQueryDataLayout());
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
  auto const& gpu_data = gpu_resources_->getGpuDataMap().getData(gpu_id);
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
    gpu_resources_->getGpuDataMap().visitData(
        [&](GpuId gpu_id, PolyDataTablePerGpuData& gpu_data) {
          if (gpu_data.vbo && gpu_data.vbo->hasAttribute(attr_name, vbo_layout.get())) {
            inserted_itr = rtn.emplace(gpu_id, gpu_data.vbo).first;
          } else if (gpu_data.ssbo &&
                     gpu_data.ssbo->hasAttribute(attr_name, ssbo_layout.get())) {
            inserted_itr = rtn.emplace(gpu_id, gpu_data.ssbo).first;
          } else {
            RUNTIME_EX_ASSERT(
                !gpu_data.ssbo,
                createJSONRefError("Cannot get data buffer for \"" + attr_name +
                                   "\". The attribute does not exist in the poly data."));
            // if we reach here, the data is empty, or in other words possible empty query
            // Note: we're only checking for the existence of the uniform buffer above
            // because the vbo may be populated due to a cache.
            // If the ubo doesn't exist, that means the query returned 0 results.
            return false;
          }
          CHECK(!rtn.begin()->second.expired() && !inserted_itr->second.expired() &&
                rtn.begin()->second.lock()->getQueryBufferType() ==
                    inserted_itr->second.lock()->getQueryBufferType());
          return true;
        });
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
  auto const& gpu_data = gpu_resources_->getGpuDataMap().getData(gpu_id);
  return (gpu_data.ivbo_bounds ? gpu_data.ivbo_bounds->numItems() : 0);
}

bool SqlQueryPolyDataTableJSON::isInternalCacheUpToDate() {
  return false;
}

void SqlQueryPolyDataTableJSON::updateFromJSONObjInternal(const JSONLocation& json_loc,
                                                          const bool force) {
  RENDER_LOG_SCOPE();
  auto curr_query_str = query_sql_.getSqlQueryStr();
  auto curr_query_opts = query_sql_.getRenderQueryOptions();
  auto curr_table_info =
      query_sql_
          .getAllTableInfoPtr();  // copies the table info before they are changed in the
                                  // following
                                  // BaseQueryDataTableSQLJSON::_updateFromJSONObj()
                                  // Used for extra validation.
                                  // NOTE: this is copying a shared ptr. The original
                                  // shared_ptr is being reset in the following
                                  // BaseQueryDataTableSQLJSON::_updateFromJSONObj() so
                                  // this should still be ok.
                                  // TODO(croot): remove this if we parse/validate the sql
                                  // in BaseQueryDataTableSQLJSON::_updateFromJSONObj()
  CHECK(curr_table_info);
  BaseQueryDataTableSQLJSON::updateFromJSONObjInternal(json_loc, force);
  CHECK(query_sql_.getAllTableInfoPtr());

  query_sql_.getRenderQueryOptions().setFlags(
      RenderQueryOptions::FlagBits::kInjectRowIdForPPLL);

  bool execute_query = (curr_query_str != query_sql_.getSqlQueryStr() ||
                        curr_query_opts != query_sql_.getRenderQueryOptions());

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

    auto const& all_table_info = query_sql_.getAllTableInfoRef();
    RUNTIME_EX_ASSERT(
        !all_table_info.phys_tables.empty() &&
            all_table_info.phys_tables[0].table_name.table_name.empty(),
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
    auto insitu_flags = heavyai::InSituFlags::kInSitu;

    // TODO(croot): do we only need to build the override sql
    // when executeQuery is true, or do we need to build it when
    // (force || !_isInternalCacheUpToDate()) also?
    // I think it only needs to be built only when executeQuery is true
    if (query_sql_.hasExecutableSql() && !polys_key_.empty()) {
      if (!facts_key_.empty()) {
        sql_query_str_override_ =
            build_poly_render_query(query_sql_.getPrimaryTableName(),
                                    facts_table_name_,
                                    filter_expr_,
                                    agg_expr_,
                                    facts_key_,
                                    polys_key_);
      } else {
        sql_query_str_override_ = transform_to_poly_render_query(
            query_sql_.getSqlQueryStr(), query_sql_.getPrimaryTableName(), polys_key_);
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
      auto render_parse_info =
          render_query_runner->executeQueryParse(*render_timer,
                                                 sql_str_to_use,
                                                 &json_loc,
                                                 query_sql_.getRenderQueryOptions(),
                                                 render_query_type_);

      insitu_flags = render_parse_info.render_query_structure.getInSituFlags();

      auto const& sql_selected_tables = render_parse_info.getSqlSelectedTables();
      RUNTIME_EX_ASSERT(!sql_selected_tables.phys_tables.empty(),
                        "Physical table references are required to render polys. Logical "
                        "poly tables are not supported.");

      auto all_table_info_ptr = query_sql_.getAllTableInfoPtr();
      CHECK(all_table_info_ptr);
      auto const& phys_tables = all_table_info_ptr->phys_tables;
      LOG_IF(WARNING,
             !phys_tables.empty() && phys_tables[0].table_name !=
                                         sql_selected_tables.phys_tables[0].table_name)
          << "The primary table to render \""
          << sql_selected_tables.phys_tables[0].table_name
          << "\" does not match the dbTableName json attribute: "
          << phys_tables[0].table_name << ". Using the table referenced in the query.";

      query_sql_.setAllTableInfo(
          std::make_shared<SQLSelectedTableContainer>(std::move(sql_selected_tables)));

      // Check columns for poly geo column, if it exists, inject the extra column info if
      // necessary (i.e. bounds/render_group info)
      const auto enable_insitu_loc =
          json_loc.getMember(JSONSchema_v1::Data::kEnableInSituPolysProp);
      if (!enable_insitu_loc.isValid() && !sql_query_str_override_) {
        sql_query_str_override_ = inject_poly_columns_for_render(
            *ctx_.getDataMgr(),
            query_sql_.getSqlQueryStr(),
            render_parse_info.getOutputTargetEntries(),
            insitu_flags,
            ctx_.getGlobalContext().alwaysGenerateBoundsForPolyRendering());
      }
    }
    runQueryAndInitResources(ctx_.getGlobalContext(), true, &json_loc, insitu_flags);
  } else {
    auto phys_tables = query_sql_.getAllTableInfoRef().phys_tables;
    LOG_IF(WARNING, !phys_tables.empty() && phys_tables != curr_table_info->phys_tables)
        << "The primary poly table to render \""
        << curr_table_info->phys_tables[0].table_name
        << "\" does not match the \"dbTableName\" json attribute: "
        << phys_tables[0].table_name << ". Using the table referenced in the query.";
    query_sql_.setAllTableInfo(curr_table_info);

    if (force || !isInternalCacheUpToDate()) {
      // TODO(croot): validate the query here?
      // sql changed, re-run the query
      runQueryAndInitResources(ctx_.getGlobalContext(),
                               true,
                               &json_loc,
                               render_query_result_.getInSituFlags());
    }
  }
}

const std::string& SqlQueryPolyDataTableJSON::getSqlStrToUseRef() const {
  return (sql_query_str_override_ ? *sql_query_str_override_
                                  : query_sql_.getSqlQueryStr());
}

bool SqlQueryPolyDataTableJSON::runQueryAndInitResources(
    const GlobalRenderContext& global_ctx,
    bool is_initializing,
    const JSONLocation* json_loc,
    const heavyai::InSituFlags insitu_flags) {
  RENDER_LOG_SCOPE();
  bool query_execd = false;
  if (!just_initialized_) {
    // first run the sql query, then initialize resources
    query_execd = executeQuery(json_loc, sql_query_str_override_, insitu_flags);

    gpu_resources_->initGpuResourcesFromBuffers(global_ctx, name_);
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
        // TODO(croot): this argument is probably going to go away sometime soon as a
        // result of moving all the poly column injection logic to the
        // ExecuteRenderInterface layer
        render_query_result_.getInSituFlags());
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

}  // namespace QueryRenderer
