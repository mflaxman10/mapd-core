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
constexpr char kEnableHitTestingProp[] = "enableHitTesting";
constexpr char kValuesProp[] = "values";
constexpr char kUrlProp[] = "url";
constexpr char kSourceProp[] = "source";
constexpr char kDbNameProp[] = "dbTableName";

// "line" format type
constexpr char kCoordsProp[] = "coords";
constexpr char kXProp[] = "x";
constexpr char kYProp[] = "y";
constexpr char kLayoutProp[] = "layout";
constexpr char kFromProp[] = "from";

// "polys" format type
constexpr char kPolysKeyProp[] = "polysKey";
constexpr char kFactsKeyProp[] = "factsKey";
constexpr char kFactsTableNameProp[] = "factsTableName";
constexpr char kAggExprProp[] = "aggExpr";
constexpr char kFilterExprProp[] = "filterExpr";
constexpr char kEnableInSituPolysProp[] = "enableInSituPolys";
constexpr char kGeoColumnProp[] = "geocolumn";

// "source" format type
constexpr char kTransformProp[] = "transform";
}  // namespace Data
}  // namespace JSONSchema_v1

std::string getDataTableNameFromJSONObj(const JSONLocation& json_loc);
std::string getSourcedDataTableNameFromJSONObj(const JSONLocation& json_loc);
std::pair<QueryDataTableBaseType, QueryDataTableType> getDataTableTypesFromJSONObj(
    const JSONLocation& json_loc);
QueryDataTableShPtr createDataTable(const JSONLocation& json_loc,
                                    QueryRendererContext& ctx,
                                    const std::string& name = "");

QueryDataLayoutShPtr getDataLayoutForAttribute(const QueryDataTableShPtr& inDataPtr,
                                               const std::string& attrName);

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_DATA_UTILS_H_
