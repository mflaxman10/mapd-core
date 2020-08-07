#include "QueryRenderer/Utils/TypeUtils.h"

namespace QueryRenderer {

SQLTypeInfo getFloatEquivalentType(const SQLTypeInfo& type) {
  switch (type.get_size()) {
    case 1:
    case 2:
    case 4:
      return SQLTypeInfo(kFLOAT, type.get_notnull());
    case 8:
      return SQLTypeInfo(kDOUBLE, type.get_notnull());
  }
  CHECK(false) << "Cannot determine floating-pt equivalent type for sql type "
               << type.get_type_name() << " of size: " << type.get_size();
  return SQLTypeInfo();
}

QueryDataType getFloatEquivalentType(const QueryDataType data_type) {
  switch (data_type) {
    case QueryDataType::INT:
    case QueryDataType::UINT:
    case QueryDataType::FLOAT:
      return QueryDataType::FLOAT;
    case QueryDataType::UINT64:
    case QueryDataType::INT64:
    case QueryDataType::DOUBLE:
      return QueryDataType::DOUBLE;
    default:
      throw std::runtime_error("Cannot convert " + to_string(data_type) +
                               " to floating-pt");
  }
}

}  // namespace QueryRenderer
