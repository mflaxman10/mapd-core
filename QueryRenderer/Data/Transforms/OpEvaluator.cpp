#include "QueryRenderer/Data/Transforms/OpEvaluator.h"

#include "QueryRenderer/Data/Transforms/XformOp.h"

namespace QueryRenderer {

OpEvaluator::OpEvaluator(const XformOp* parent_xform_op)
    : parent_xform_op_{parent_xform_op} {}

}  // namespace QueryRenderer
