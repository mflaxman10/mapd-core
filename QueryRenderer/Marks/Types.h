#ifndef QUERYRENDERER_MARKS_TYPES_H_
#define QUERYRENDERER_MARKS_TYPES_H_

#include <memory>

namespace QueryRenderer {

class BaseMark;
using BaseMarkUqPtr = std::unique_ptr<BaseMark>;

class BaseRenderProperty;

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_MARKS_TYPES_H_
