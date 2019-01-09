#ifndef QUERYRENDERER_DATA_UTILS_H_
#define QUERYRENDERER_DATA_UTILS_H_

#include "../Types.h"
#include "../Utils/RapidJSONUtils.h"
#include "Types.h"

namespace QueryRenderer {

namespace JSONSchema_v1 {
namespace Data {
constexpr char kNameProp[] = "name";
constexpr char kFormatProp[] = "format";
constexpr char kTypeProp[] = "type";
constexpr char kSqlProp[] = "sql";
constexpr char kValuesProp[] = "values";
constexpr char kUrlProp[] = "url";
constexpr char kSourceProp[] = "source";
}  // namespace Data
}  // namespace JSONSchema_v1

std::string getDataTableNameFromJSONObj(const JSONLocation& json_loc);
std::string getSourcedDataTableNameFromJSONObj(const JSONLocation& json_loc);
std::pair<QueryDataTableBaseType, QueryDataTableType> getDataTableTypesFromJSONObj(
    const JSONLocation& json_loc);
QueryDataTableShPtr createDataTable(const JSONLocation& json_loc,
                                    const QueryRendererContextShPtr& ctx,
                                    const std::string& name = "");

QueryDataLayoutShPtr getDataLayoutForAttribute(const QueryDataTableShPtr& inDataPtr,
                                               const std::string& attrName);

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_DATA_UTILS_H_
