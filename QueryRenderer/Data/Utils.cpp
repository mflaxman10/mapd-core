#include "Utils.h"
#include "../QueryRendererContext.h"
#include "../Utils/RapidJSONUtils.h"
#include "QueryDataTable.h"
#include "QueryLineDataTable.h"
#include "QueryPolyDataTable.h"
#include "QuerySourceDataTable.h"

namespace QueryRenderer {

std::string getDataTableNameFromJSONObj(const JSONLocation& json_loc) {
  RUNTIME_EX_ASSERT(
      json_loc.isObject(),
      RapidJSONUtils::getJsonParseErrorStr(
          json_loc.getValueRef(), "A data object in the JSON must be an object."));

  const auto name_loc = json_loc.getMember(JSONSchema_v1::Data::kNameProp);
  RUNTIME_EX_ASSERT(
      name_loc.isValid() && name_loc.isString(),
      RapidJSONUtils::getJsonParseErrorStr(
          name_loc.isValid() ? name_loc.getValueRef() : json_loc.getValueRef(),
          "A data object must contain a \"name\" property and it must be a string"));

  return name_loc.getString();
}

std::string getSourcedDataTableNameFromJSONObj(const JSONLocation& json_loc) {
  RUNTIME_EX_ASSERT(
      json_loc.isObject(),
      RapidJSONUtils::getJsonParseErrorStr(
          json_loc.getValueRef(), "A data object in the JSON must be an object."));

  const auto src_loc = json_loc.getMember(JSONSchema_v1::Data::kSourceProp);
  RUNTIME_EX_ASSERT(
      src_loc.isValid() && src_loc.isString(),
      RapidJSONUtils::getJsonParseErrorStr(
          (src_loc.isValid() ? src_loc.getValueRef() : json_loc.getValueRef()),
          "A sourced data table must contain a \"source\" property and it must be a "
          "string"));

  return src_loc.getString();
}

std::pair<QueryDataTableBaseType, QueryDataTableType> getDataTableTypesFromJSONObj(
    const JSONLocation& json_loc) {
  QueryDataTableBaseType baseType = QueryDataTableBaseType::BASIC_VBO;
  QueryDataTableType tableType = QueryDataTableType::UNSUPPORTED;

  RUNTIME_EX_ASSERT(
      json_loc.isObject(),
      RapidJSONUtils::getJsonParseErrorStr(
          json_loc.getValueRef(), "A data table in the JSON must be an object."));

  const auto format_loc = json_loc.getMember(JSONSchema_v1::Data::kFormatProp);
  if (format_loc.isValid()) {
    if (format_loc.isString()) {
      std::string format = format_loc.getString();
      if (format == "polys") {
        baseType = QueryDataTableBaseType::POLY;
      } else if (format == "lines") {
        baseType = QueryDataTableBaseType::LINE;
      } else {
        THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
            format_loc.getValueRef(),
            "Unsupported table format type \"" + format + "\""));
      }
    } else if (format_loc.isObject()) {
      auto format_type_loc = format_loc.getMember(JSONSchema_v1::Data::kTypeProp);
      if (format_type_loc.isValid()) {
        std::string type = format_type_loc.getString();
        if (type == "lines") {
          baseType = QueryDataTableBaseType::LINE;
        } else {
          THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
              format_type_loc.getValueRef(),
              "Unsupported table format type \"" + type + "\""));
        }
      }
    } else {
      RUNTIME_EX_ASSERT(format_loc.isString(),
                        RapidJSONUtils::getJsonParseErrorStr(
                            format_loc.getValueRef(),
                            "The format of a data table is declared as a wrong type. "
                            "It must be a string (polys) or an object (lines)."));
    }
  }

  auto data_type_loc = json_loc.getMember(JSONSchema_v1::Data::kSqlProp);
  if (data_type_loc.isValid()) {
    RUNTIME_EX_ASSERT(data_type_loc.isString(),
                      RapidJSONUtils::getJsonParseErrorStr(
                          data_type_loc.getValueRef(),
                          "Cannot get data table's type - the sql property for a data "
                          "table must be a string."));
    tableType = QueryDataTableType::SQLQUERY;
  } else if ((data_type_loc = json_loc.getMember(JSONSchema_v1::Data::kValuesProp))
                 .isValid()) {
    tableType = QueryDataTableType::EMBEDDED;
  } else if ((data_type_loc = json_loc.getMember(JSONSchema_v1::Data::kUrlProp))
                 .isValid()) {
    tableType = QueryDataTableType::URL;
  } else if ((data_type_loc = json_loc.getMember(JSONSchema_v1::Data::kSourceProp))
                 .isValid()) {
    tableType = QueryDataTableType::SOURCED;
  }

  RUNTIME_EX_ASSERT(
      tableType != QueryDataTableType::UNSUPPORTED,
      RapidJSONUtils::getJsonParseErrorStr(
          json_loc.getValueRef(),
          "Cannot get data table's type - the data table's type is not supported."));

  return std::make_pair(baseType, tableType);
}

QueryDataTableShPtr createDataTable(const JSONLocation& json_loc,
                                    const QueryRendererContextShPtr& ctx,
                                    const std::string& name) {
  std::string tableName(name);
  if (!tableName.length()) {
    tableName = getDataTableNameFromJSONObj(json_loc);
  } else {
    RUNTIME_EX_ASSERT(
        json_loc.isObject(),
        RapidJSONUtils::getJsonParseErrorStr(
            json_loc.getValueRef(),
            "Cannot create data table - A data object in the JSON must be an object."));
  }

  RUNTIME_EX_ASSERT(
      tableName.length(),
      RapidJSONUtils::getJsonParseErrorStr(json_loc.getValueRef(),
                                           "Cannot create data table - The data table "
                                           "has an empty name. It must have a name."));

  auto tableTypes = getDataTableTypesFromJSONObj(json_loc);
  switch (tableTypes.second) {
    case QueryDataTableType::SQLQUERY:
      switch (tableTypes.first) {
        case QueryDataTableBaseType::BASIC_VBO:
          return std::make_shared<SqlQueryDataTableJSON>(
              ctx, tableName, json_loc.getValueRef(), json_loc.getPathRef());
        case QueryDataTableBaseType::POLY:
          return std::make_shared<SqlQueryPolyDataTableJSON>(
              ctx, tableName, json_loc.getValueRef(), json_loc.getPathRef());
        case QueryDataTableBaseType::LINE:
          return std::make_shared<SqlQueryLineDataTableJSON>(
              ctx, tableName, json_loc.getValueRef(), json_loc.getPathRef());
        default:
          THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
              json_loc.getValueRef(),
              "Cannot create data table \"" + tableName + "\". " +
                  to_string(tableTypes.first) + " is not a supported table."));
      }
    case QueryDataTableType::EMBEDDED:
    case QueryDataTableType::URL:
      switch (tableTypes.first) {
        case QueryDataTableBaseType::BASIC_VBO:
          return std::make_shared<DataTable>(ctx,
                                             tableName,
                                             json_loc.getValueRef(),
                                             json_loc.getPathRef(),
                                             tableTypes.second,
                                             ctx->doHitTest(),
                                             DataTable::VboType::INTERLEAVED);

        case QueryDataTableBaseType::POLY:
          return std::make_shared<PolyDataTable>(ctx,
                                                 tableName,
                                                 json_loc.getValueRef(),
                                                 json_loc.getPathRef(),
                                                 tableTypes.second,
                                                 ctx->doHitTest(),
                                                 DataTable::VboType::INTERLEAVED);

        case QueryDataTableBaseType::LINE:
          return std::make_shared<LineDataTable>(ctx,
                                                 tableName,
                                                 json_loc.getValueRef(),
                                                 json_loc.getPathRef(),
                                                 tableTypes.second,
                                                 ctx->doHitTest(),
                                                 DataTable::VboType::INTERLEAVED);

        default:
          THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
              json_loc.getValueRef(),
              "Cannot create data table \"" + tableName + "\". " +
                  to_string(tableTypes.first) + " is not a supported table."));
      }
    case QueryDataTableType::SOURCED:
      switch (tableTypes.first) {
        case QueryDataTableBaseType::BASIC_VBO:
          return std::make_shared<QuerySourceDataTable>(
              ctx, tableName, json_loc.getValueRef(), json_loc.getPathRef());
        default:
          THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
              json_loc.getValueRef(),
              "Cannot create data table \"" + tableName + "\". " +
                  to_string(tableTypes.first) + " is not a supported table."));
      }
    default:
      THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
          json_loc.getValueRef(),
          "Cannot create data table \"" + tableName +
              "\". It is not a supported table. Supported tables "
              "must have an \"sql\", \"values\" or \"url\" "
              "property."));
  }

  return nullptr;
}

QueryDataLayoutShPtr getDataLayoutForAttribute(const QueryDataTableShPtr& inDataPtr,
                                               const std::string& attrName) {
  QueryDataLayoutShPtr rtnLayout;
  auto dataPtr = std::dynamic_pointer_cast<BaseQueryDataTableSQLJSON>(inDataPtr);
  if (dataPtr) {
    rtnLayout = dataPtr->getVboQueryDataLayout();
    if (!rtnLayout || !rtnLayout->hasAttribute(attrName)) {
      rtnLayout = dataPtr->getSsboQueryDataLayout();
      if (rtnLayout && !rtnLayout->hasAttribute(attrName)) {
        rtnLayout = nullptr;
      }
    }
  }
  return rtnLayout;
}

}  // namespace QueryRenderer
