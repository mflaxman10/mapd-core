#pragma once

#include <string>

#include <rapidjson/document.h>
#include <rapidjson/pointer.h>

#include "GfxDriver/ShaderCompiler/ShaderManager.h"
#include "QueryRenderer/Marks/BaseMark.h"
#include "QueryRenderer/Projections/ProjectionShader.h"
#include "QueryRenderer/Projections/Types.h"
#include "QueryRenderer/QueryRendererContext.h"
#include "QueryRenderer/Types.h"

namespace QueryRenderer {

using ::gfx::BufferLayoutShPtr;

class ProjectionShaderPolicy {
 public:
  virtual ~ProjectionShaderPolicy() {}

  virtual void updateShader(
      gfx::ShaderManager::Builder& builder,
      const ProjectionShaderShPtr& x_projection_shader_src,
      const ProjectionShaderShPtr& y_projection_shader_src) const = 0;
};

class Projection : public JSONRefObject {
 public:
  Projection(const JSONLocation& json_loc,
             QueryRendererContext& ctx,
             const std::string& name = "",
             const ProjectionType type = ProjectionType::kUndefined)
      : JSONRefObject(ctx, RefType::kProjection, name, json_loc.getPathRef())
      , type_{type} {}

  ~Projection() override {}

  virtual bool updateFromJSONObj(const JSONLocation& json_loc) = 0;

  virtual void setUniformAttributes(gfx::Material& active_material) = 0;
  virtual ProjectionShaderShPtrPair getShaderSrc() = 0;

  virtual void applyProjectionTransformToData(
      const QueryDataTableShPtr data,
      Data_Namespace::DataMgr& data_mgr,
      const GlobalRenderContext& global_ctx,
      const std::vector<BaseMark::CoordAttrInfo2d>& coord_prop_info) const = 0;

  void updateShader(gfx::ShaderManager::Builder& builder,
                    const ProjectionShaderPolicy& mark_policy) {
    auto projection_shader_src = getShaderSrc();
    mark_policy.updateShader(builder, projection_shader_src.x, projection_shader_src.y);
  }

  ProjectionType type() const { return type_; }
  virtual operator std::string() const = 0;

  template <class PROJECTION_TRANSFORM_POLICY>
  static void applyProjectionTransform(
      DataMgrThrustContext& thrust_context,
      int8_t* handle,
      const uint64_t num_bytes,
      const BufferLayoutShPtr& data_layout,
      const std::string& x_attr_name,
      const std::string& y_attr_name,
      const int64_t* const invalid_key,
      PROJECTION_TRANSFORM_POLICY const& TransformPolicy) {
    CHECK(handle);
    TransformPolicy.x(
        thrust_context, handle, num_bytes, data_layout, x_attr_name, invalid_key);
    TransformPolicy.y(
        thrust_context, handle, num_bytes, data_layout, y_attr_name, invalid_key);
  }

  static void updateShaderFunction(gfx::ShaderManager::Builder& builder,
                                   const std::string& func_name,
                                   const std::string& func_type,
                                   const ProjectionShaderShPtr& projection_shader_src);

 protected:
  ProjectionType type_;

  std::string _printInfo() const {
    return "VegaProjection(name: " + name_ + ") " + std::string(ctx_.getRenderSession());
  }

  void toJSONInternal(rapidjson::Value& obj,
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
  MercatorProjection(const JSONLocation& json_loc,
                     QueryRendererContext& ctx,
                     const std::string& name,
                     const ProjectionType type)
      : Projection(json_loc, ctx, name, type) {
    updateFromJSONObj(json_loc);
    initShaderSource();
  }

  bool updateFromJSONObj(const JSONLocation& json_loc) override;

  void applyProjectionTransformToData(
      const QueryDataTableShPtr data,
      Data_Namespace::DataMgr& data_mgr,
      const GlobalRenderContext& global_ctx,
      const std::vector<BaseMark::CoordAttrInfo2d>& coord_attr_info) const override;

  ProjectionShaderShPtrPair getShaderSrc() final;

  void setUniformAttributes(gfx::Material& active_material) final;

  operator std::string() const override {
    return "MercatorProjection(name: " + name_ + ")" +
           std::string(ctx_.getRenderSession());
  }

 protected:
  ProjectionShaderShPtr x_projection_shader_;
  ProjectionShaderShPtr y_projection_shader_;

  std::array<double, 2> x_bounds_ = {{-180., 180.}};
  std::array<double, 2> y_bounds_ = {{-85.06, 85.06}};

  void initShaderSource();
};

}  // namespace QueryRenderer
