#pragma once

#include <memory>

namespace QueryRenderer {

using RowIdVector = std::vector<uint32_t>;
using TableIdVector = std::vector<uint32_t>;
using AccumDataVector = std::vector<uint32_t>;
using IdBufferTuple = std::tuple<RowIdVector, RowIdVector, TableIdVector>;

}  // namespace QueryRenderer
