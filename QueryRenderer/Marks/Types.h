#pragma once

#include <memory>

namespace QueryRenderer {

class BaseMark;
using BaseMarkUqPtr = std::unique_ptr<BaseMark>;

class BaseRenderProperty;

}  // namespace QueryRenderer
