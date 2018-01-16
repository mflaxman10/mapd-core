#ifndef QUERYRENDERER_DATA_TRANSFORM_TYPES_H_
#define QUERYRENDERER_DATA_TRANSFORM_TYPES_H_

#include <memory>

namespace QueryRenderer {

class BaseXform;
typedef std::shared_ptr<BaseXform> XformShPtr;

class AggXform;
typedef std::shared_ptr<AggXform> AggXformShPtr;

class XformOp;
typedef std::weak_ptr<XformOp> XformOpWkPtr;
typedef std::shared_ptr<XformOp> XformOpShPtr;

class AggOp;
typedef std::shared_ptr<AggOp> AggOpShPtr;

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_DATA_TRANSFORM_TYPES_H_
