#ifndef QUERYRENDERER_PROJECTIONS_TYPES_H_
#define QUERYRENDERER_PROJECTIONS_TYPES_H_

#include <memory>

namespace QueryRenderer {

enum class ProjectionType { MERCATOR = 0, UNDEFINED };

class Projection;
using ProjectionShPtr = std::shared_ptr<Projection>;
using ProjectionWkPtr = std::weak_ptr<Projection>;

class ProjectionShader;
using ProjectionShaderShPtr = std::shared_ptr<ProjectionShader>;
struct ProjectionShaderShPtrPair {
  ProjectionShaderShPtr x;
  ProjectionShaderShPtr y;
};
}  // namespace QueryRenderer

#endif
