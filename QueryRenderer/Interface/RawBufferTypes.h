#pragma once

#include <memory>

namespace QueryRenderer {

using RowIdPtr = std::shared_ptr<uint32_t>;
using TableIdPtr = std::shared_ptr<int32_t>;
using IdBufferTuple = std::tuple<RowIdPtr, RowIdPtr, TableIdPtr>;

}  // namespace QueryRenderer
