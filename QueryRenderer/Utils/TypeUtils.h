#pragma once

#include "QueryRenderer/Data/Types.h"
#include "Shared/sqltypes.h"

namespace QueryRenderer {
SQLTypeInfo getFloatEquivalentType(const SQLTypeInfo& type);
QueryDataType getFloatEquivalentType(const QueryDataType data_type);
}  // namespace QueryRenderer
