#pragma once

#include <ostream>
#include <string>

namespace QueryRenderer {

enum class QueryBufferType { kVertex, kIndex, kStorage, kIndirectVertex, kIndirectIndex };

std::string to_string(QueryBufferType type);

std::ostream& operator<<(std::ostream& os, const QueryBufferType& usage);

}  // namespace QueryRenderer
