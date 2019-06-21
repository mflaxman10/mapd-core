#ifndef QUERYRENDERER_TYPEUTILS_H_
#define QUERYRENDERER_TYPEUTILS_H_

#include <Shared/sqltypes.h>
#include "../Data/Types.h"

namespace QueryRenderer {
SQLTypeInfo getFltEquivType(const SQLTypeInfo& type);
QueryDataType getFltEquivType(const QueryDataType dataType);
}  // namespace QueryRenderer

#endif  // QUERYRENDERER_TYPEUTILS_H_
