#ifndef QUERYRENDERER_PROJECTIONS_PROJECTION_H_
#define QUERYRENDERER_PROJECTIONS_PROJECTION_H_

#include "../Marks/BaseMark.h"
#include "../QueryRendererContext.h"
#include "../Types.h"
#include "../Utils/ShaderUtils.h"
#include "ProjectionShader.h"
#include "Types.h"

#include <string>

#include "rapidjson/document.h"
#include "rapidjson/pointer.h"

namespace QueryRenderer {

using ::GfxDriver::GL::GLBufferLayoutShPtr;

class ProjectionShaderPolicy {
 public:
  virtual ~ProjectionShaderPolicy() {}

  virtual void updateShader(
      std::string& markShaderSrc,
      const ProjectionShaderShPtr& xProjectionShaderSrcPtr,
      const ProjectionShaderShPtr& yProjectionShaderSrcPtr) const = 0;
};

class Projection : public JSONRefObject {
 public:
  Projection(const rapidjson::Value& obj,
             const rapidjson::Pointer& objPath,
             const QueryRendererContextShPtr& ctx,
             const std::string& name = "",
             const ProjectionType type = ProjectionType::UNDEFINED)
      : JSONRefObject(RefType::PROJECTION, name, objPath), _type(type), _ctx(ctx) {}

  virtual ~Projection() {}

  virtual bool updateFromJSONObj(const rapidjson::Value& obj,
                                 const rapidjson::Pointer& objPath) = 0;

  virtual void bindUniformsToRenderer(::GfxDriver::GL::GLShader* activeShader) = 0;
  virtual ProjectionShaderShPtrPair getShaderSrc() = 0;

  virtual void applyProjectionTransformToData(
      const QueryDataTableShPtr dataPtr,
      const CudaMgr_Namespace::CudaMgr* cuda_mgr_ptr,
      const RootCache* root_cache_ptr,
      const std::vector<BaseMark::CoordAttrInfo2d>& coord_prop_info) const = 0;

  void updateShader(std::string& shaderSrc, const ProjectionShaderPolicy& mark_policy) {
    auto projectionShaderSrc = getShaderSrc();
    mark_policy.updateShader(shaderSrc, projectionShaderSrc.x, projectionShaderSrc.y);
  }

  ProjectionType type() const { return _type; }
  virtual operator std::string() const = 0;

  template <class PROJECTION_TRANSFORM_POLICY>
  static void applyProjectionTransform(
      int8_t* handle,
      const uint64_t num_bytes,
      const GLBufferLayoutShPtr& data_layout,
      const std::string& x_attr_name,
      const std::string& y_attr_name,
      const int64_t* const invalidkey,
      PROJECTION_TRANSFORM_POLICY const& TransformPolicy) {
    CHECK(handle);
    TransformPolicy.x(handle, num_bytes, data_layout, x_attr_name, invalidkey);
    TransformPolicy.y(handle, num_bytes, data_layout, y_attr_name, invalidkey);
  }

  static void updateShaderFunction(std::string& markShaderSrc,
                                   const std::string& funcName,
                                   const std::string& funcType,
                                   const ProjectionShaderShPtr& projectionShaderSrcPtr);

 protected:
  ProjectionType _type;

  QueryRendererContextShPtr _ctx;

  std::string _printInfo() const {
    return "VegaProjection(name: " + _name + ") " + std::string(_ctx->getRenderSession());
  }

  void _toJSONInternal(rapidjson::Value& obj,
                       rapidjson::Document::AllocatorType& allocator) const final {
    // TODO(adb)
    THROW_RUNTIME_EX(std::string(*this) +
                     ": Evaluate projection to JSON is not supported.");
  }

  friend class QueryRendererContext;
};

/**
 * The Mercator projection implements a transformation from WGS84 spherical longitude /
 * lattitude coordinates (EPSG 4326) to WebMercator cartesian coordinates (EPSG 3857 /
 * 900913). The projection accepts a bounds argument, also in latlon coordinates, that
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
    initShaderSource();
  }

  bool updateFromJSONObj(const rapidjson::Value& obj,
                         const rapidjson::Pointer& objPath) override;

  void applyProjectionTransformToData(
      const QueryDataTableShPtr dataPtr,
      const CudaMgr_Namespace::CudaMgr* cuda_mgr_ptr,
      const RootCache* root_cache_ptr,
      const std::vector<BaseMark::CoordAttrInfo2d>& coord_attr_info) const override;

  ProjectionShaderShPtrPair getShaderSrc() final;

  void bindUniformsToRenderer(::GfxDriver::GL::GLShader* activeShader) final;

  operator std::string() const override {
    return "MercatorProjection(name: " + _name + ")" +
           std::string(_ctx->getRenderSession());
  }

 protected:
  ProjectionShaderShPtr xProjectionShaderPtr;
  ProjectionShaderShPtr yProjectionShaderPtr;

  std::array<double, 2> _xbounds = {{-180., 180.}};
  std::array<double, 2> _ybounds = {{-85.06, 85.06}};

  void initShaderSource();
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_PROJECTIONS_PROJECTION_H
