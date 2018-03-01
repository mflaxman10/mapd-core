#ifndef QUERYRENDERER_PROJECTIONS_PROJECTION_H_
#define QUERYRENDERER_PROJECTIONS_PROJECTION_H_

#include "Types.h"
#include "ProjectionShader.h"
#include "../Types.h"
#include "../QueryRendererContext.h"
#include "../Utils/ShaderUtils.h"

#include <string>

#include "rapidjson/document.h"
#include "rapidjson/pointer.h"

namespace QueryRenderer {

class Projection : public JSONRefObject {
 public:
  Projection(const rapidjson::Value& obj,
             const rapidjson::Pointer& objPath,
             const QueryRendererContextShPtr& ctx,
             const std::string& name = "",
             const ProjectionType type = ProjectionType::UNDEFINED)
      : JSONRefObject(RefType::PROJECTION, name, objPath), _type(type), _ctx(ctx) {}

  virtual ~Projection() {}

  virtual bool updateFromJSONObj(const rapidjson::Value& obj, const rapidjson::Pointer& objPath) = 0;

  virtual void bindUniformsToRenderer(::Rendering::GL::Resources::GLShader* activeShader) = 0;
  virtual ProjectionShaderShPtrPair getShaderSrc() = 0;

  template <class MARK_PROJECTION_POLICY>
  void updateShader(std::string& shaderSrc, MARK_PROJECTION_POLICY const& MarkPolicy) {
    auto projectionShaderSrc = getShaderSrc();
    MARK_PROJECTION_POLICY::UpdateShader(shaderSrc, projectionShaderSrc.x, projectionShaderSrc.y);
  }

  ProjectionType type() const { return _type; }
  virtual operator std::string() const = 0;

  static void UpdateShaderFunction(std::string& markShaderSrc,
                                   const std::string& funcName,
                                   const std::string& funcType,
                                   const ProjectionShaderShPtr& projectionShaderSrcPtr);

 protected:
  ProjectionType _type;

  QueryRendererContextShPtr _ctx;

  std::string _printInfo() const {
    return "VegaProjection(name: " + _name + ") " + to_string(_ctx->getUserWidgetIds());
  }

  virtual void _evalToJSONInternal(rapidjson::Writer<rapidjson::StringBuffer>& writer) const {
    // TODO(adb)
    THROW_RUNTIME_EX(std::string(*this) + ": Evaluate projection to JSON is not supported.");
  }

  friend class QueryRendererContext;
};

/**
 * The Mercator projection implements a transformation from WGS84 spherical longitude / lattitude coordinates to
 * WebMercator cartesian coordinates. The projection accepts a bounds argument, also in WGS84 coordinates, that
 * determines both the translation and scaling of the resulting cartesian coordinates.
 */
class MercatorProjection : public Projection {
 public:
  MercatorProjection(const rapidjson::Value& obj,
                     const rapidjson::Pointer& objPath,
                     const QueryRendererContextShPtr& ctx,
                     const std::string& name,
                     const ProjectionType type)
      : Projection(obj, objPath, ctx, name, type) {
    updateFromJSONObj(obj, objPath);
    _initShaderSource();
  }

  bool updateFromJSONObj(const rapidjson::Value& obj, const rapidjson::Pointer& objPath);

  ProjectionShaderShPtrPair getShaderSrc() final;

  void bindUniformsToRenderer(::Rendering::GL::Resources::GLShader* activeShader) final;

  operator std::string() const {
    return "MercatorProjection(name: " + _name + ")" + to_string(_ctx->getUserWidgetIds());
  }

 protected:
  ProjectionShaderShPtr xProjectionShaderPtr;
  ProjectionShaderShPtr yProjectionShaderPtr;

  std::array<double, 2> _xbounds = {{-180., 180.}};
  std::array<double, 2> _ybounds = {{-85., 85.}};

  float _projectx(const double in) const;
  float _projecty(const double in) const;

  void _initShaderSource();
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_PROJECTIONS_PROJECTION_H