#include "QueryRenderer/Data/Utils.h"

#include "QueryRenderer/Data/QueryDataTable.h"
#include "QueryRenderer/Data/QueryLineDataTable.h"
#include "QueryRenderer/Data/QueryPolyDataTable.h"
#include "QueryRenderer/Data/QuerySourceDataTable.h"
#include "QueryRenderer/QueryRendererContext.h"
#include "QueryRenderer/Utils/RapidJSONUtils.h"

namespace QueryRenderer {

std::string getDataTableNameFromJSONObj(const JSONLocation& json_loc) {
  RUNTIME_EX_ASSERT(json_loc.isObject(),
                    RapidJSONUtils::createJsonParseError(
                        json_loc, "A data object in the JSON must be an object."));

  auto const name_loc = json_loc.getMember(JSONSchema_v1::Data::kNameProp);
  RUNTIME_EX_ASSERT(name_loc.isValid() && name_loc.isString(),
                    RapidJSONUtils::createJsonParseError(
                        name_loc.isValid() ? name_loc : json_loc,
                        "A data object must contain a \"" +
                            std::string(JSONSchema_v1::Data::kNameProp) +
                            "\" property and it must be a string"));

  return name_loc.getString();
}

std::string getSourcedDataTableNameFromJSONObj(const JSONLocation& json_loc) {
  RUNTIME_EX_ASSERT(json_loc.isObject(),
                    RapidJSONUtils::createJsonParseError(
                        json_loc, "A data object in the JSON must be an object."));

  auto const src_loc = json_loc.getMember(JSONSchema_v1::Data::kSourceProp);
  RUNTIME_EX_ASSERT(src_loc.isValid() && src_loc.isString(),
                    RapidJSONUtils::createJsonParseError(
                        (src_loc.isValid() ? src_loc : json_loc),
                        "A sourced data table must contain a \"" +
                            std::string(JSONSchema_v1::Data::kSourceProp) +
                            "\" property and it must be a string"));

  return src_loc.getString();
}

std::pair<QueryDataTableBaseType, QueryDataTableType> getDataTableTypesFromJSONObj(
    const JSONLocation& json_loc) {
  QueryDataTableBaseType base_type = QueryDataTableBaseType::BASIC_VBO;
  QueryDataTableType table_type = QueryDataTableType::UNSUPPORTED;

  RUNTIME_EX_ASSERT(json_loc.isObject(),
                    RapidJSONUtils::createJsonParseError(
                        json_loc, "A data table in the JSON must be an object."));

  const auto format_loc = json_loc.getMember(JSONSchema_v1::Data::kFormatProp);
  if (format_loc.isValid()) {
    if (format_loc.isString()) {
      std::string format = format_loc.getString();
      if (format == "polys") {
        base_type = QueryDataTableBaseType::POLY;
      } else if (format == "lines") {
        base_type = QueryDataTableBaseType::LINE;
      } else {
        THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
            format_loc, "Unsupported table format type \"" + format + "\""));
      }
    } else if (format_loc.isObject()) {
      auto format_type_loc = format_loc.getMember(JSONSchema_v1::Data::kTypeProp);
      if (format_type_loc.isValid()) {
        std::string type = format_type_loc.getString();
        if (type == "lines") {
          base_type = QueryDataTableBaseType::LINE;
        } else {
          THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
              format_type_loc, "Unsupported table format type \"" + type + "\""));
        }
      }
    } else {
      RUNTIME_EX_ASSERT(format_loc.isString(),
                        RapidJSONUtils::createJsonParseError(
                            format_loc,
                            "The format of a data table is declared as a wrong type. "
                            "It must be a string (polys) or an object (lines)."));
    }
  }

  auto data_type_loc = json_loc.getMember(JSONSchema_v1::Data::kSqlProp);
  if (data_type_loc.isValid()) {
    RUNTIME_EX_ASSERT(data_type_loc.isString(),
                      RapidJSONUtils::createJsonParseError(
                          data_type_loc,
                          "Cannot get data table's type - the sql property for a data "
                          "table must be a string."));
    table_type = QueryDataTableType::SQLQUERY;
  } else if ((data_type_loc = json_loc.getMember(JSONSchema_v1::Data::kValuesProp))
                 .isValid()) {
    table_type = QueryDataTableType::EMBEDDED;
  } else if ((data_type_loc = json_loc.getMember(JSONSchema_v1::Data::kUrlProp))
                 .isValid()) {
    table_type = QueryDataTableType::URL;
  } else if ((data_type_loc = json_loc.getMember(JSONSchema_v1::Data::kSourceProp))
                 .isValid()) {
    table_type = QueryDataTableType::SOURCED;
  }

  RUNTIME_EX_ASSERT(
      table_type != QueryDataTableType::UNSUPPORTED,
      RapidJSONUtils::createJsonParseError(
          json_loc,
          "Cannot get data table's type - the data table's type is not supported."));

  return std::make_pair(base_type, table_type);
}

QueryDataTableShPtr createDataTable(const JSONLocation& json_loc,
                                    QueryRendererContext& ctx,
                                    const std::string& name) {
  std::string table_name{name};
  if (!table_name.length()) {
    table_name = getDataTableNameFromJSONObj(json_loc);
  } else {
    RUNTIME_EX_ASSERT(
        json_loc.isObject(),
        RapidJSONUtils::createJsonParseError(
            json_loc,
            "Cannot create data table - A data object in the JSON must be an object."));
  }

  RUNTIME_EX_ASSERT(
      table_name.length(),
      RapidJSONUtils::createJsonParseError(json_loc,
                                           "Cannot create data table - The data table "
                                           "has an empty name. It must have a name."));

  auto table_types = getDataTableTypesFromJSONObj(json_loc);
  switch (table_types.second) {
    case QueryDataTableType::SQLQUERY:
      switch (table_types.first) {
        case QueryDataTableBaseType::BASIC_VBO:
          return std::make_shared<SqlQueryDataTableJSON>(ctx, table_name, json_loc);
        case QueryDataTableBaseType::POLY:
          return std::make_shared<SqlQueryPolyDataTableJSON>(ctx, table_name, json_loc);
        case QueryDataTableBaseType::LINE:
          return std::make_shared<SqlQueryLineDataTableJSON>(ctx, table_name, json_loc);
        default:
          THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
              json_loc,
              "Cannot create data table \"" + table_name + "\". " +
                  to_string(table_types.first) + " is not a supported table."));
      }
    case QueryDataTableType::EMBEDDED:
    case QueryDataTableType::URL:
      switch (table_types.first) {
        case QueryDataTableBaseType::BASIC_VBO:
          return std::make_shared<DataTable>(ctx,
                                             table_name,
                                             json_loc,
                                             table_types.second,
                                             ctx.doHitTest(),
                                             DataTable::VboType::INTERLEAVED);

        case QueryDataTableBaseType::POLY:
          return std::make_shared<PolyDataTable>(ctx,
                                                 table_name,
                                                 json_loc,
                                                 table_types.second,
                                                 ctx.doHitTest(),
                                                 DataTable::VboType::INTERLEAVED);

        case QueryDataTableBaseType::LINE:
          return std::make_shared<LineDataTable>(ctx,
                                                 table_name,
                                                 json_loc,
                                                 table_types.second,
                                                 ctx.doHitTest(),
                                                 DataTable::VboType::INTERLEAVED);

        default:
          THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
              json_loc,
              "Cannot create data table \"" + table_name + "\". " +
                  to_string(table_types.first) + " is not a supported table."));
      }
    case QueryDataTableType::SOURCED:
      switch (table_types.first) {
        case QueryDataTableBaseType::BASIC_VBO:
          return std::make_shared<QuerySourceDataTable>(ctx, table_name, json_loc);
        default:
          THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
              json_loc,
              "Cannot create data table \"" + table_name + "\". " +
                  to_string(table_types.first) + " is not a supported table."));
      }
    default:
      THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
          json_loc,
          "Cannot create data table \"" + table_name +
              "\". It is not a supported table. Supported tables "
              "must have an \"sql\", \"values\" or \"url\" "
              "property."));
  }

  return nullptr;
}

QueryDataLayoutShPtr getDataLayoutForAttribute(const QueryDataTableShPtr& in_data,
                                               const std::string& attr_name) {
  QueryDataLayoutShPtr rtn_layout;
  auto data = std::dynamic_pointer_cast<BaseQueryDataTableSQLJSON>(in_data);
  if (data) {
    rtn_layout = data->getVboQueryDataLayout();
    if (!rtn_layout || !rtn_layout->hasAttribute(attr_name)) {
      rtn_layout = data->getSsboQueryDataLayout();
      if (rtn_layout && !rtn_layout->hasAttribute(attr_name)) {
        rtn_layout = nullptr;
      }
    }
  }
  return rtn_layout;
}

}  // namespace QueryRenderer
