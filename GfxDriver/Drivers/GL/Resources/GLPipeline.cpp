#include "GfxDriver/Drivers/GL/Resources/GLPipeline.h"

#include <glbinding/gl/functions.h>

#include "GfxDriver/Drivers/GL/CheckGLError.h"
#include "GfxDriver/Drivers/GL/GLResourceManager.h"
#include "GfxDriver/Drivers/GL/OpenGLContext.h"
#include "GfxDriver/Drivers/GL/Pipeline/GLPrimitiveAssembly.h"
#include "GfxDriver/Drivers/GL/Resources/Utils.h"
#include "GfxDriver/Pipeline/PipelineDescriptor.h"
#include "GfxDriver/RenderLogger.h"

namespace gfx {
namespace GL {

namespace {

void setEnabled(gl::GLenum e, bool v) {
  if (v) {
    CHECK_GL_ERROR(gl::glEnable(e));
  } else {
    CHECK_GL_ERROR(gl::glDisable(e));
  }
}

gl::GLboolean getGLboolean(const gl::GLenum pname) {
  gl::GLboolean value;
  CHECK_GL_ERROR(gl::glGetBooleanv(pname, &value));
  return value;
}

std::array<gl::GLboolean, 4> getGLboolean4(const gl::GLenum pname) {
  std::array<gl::GLboolean, 4> value;
  CHECK_GL_ERROR(gl::glGetBooleanv(pname, &value[0]));
  return value;
}

gl::GLenum getGLenum(const gl::GLenum pname) {
  gl::GLenum value;
  CHECK_GL_ERROR(gl::glGetIntegerv(pname, &value));
  return value;
}

gl::GLint getGLint(const gl::GLenum pname) {
  gl::GLint value;
  CHECK_GL_ERROR(gl::glGetIntegerv(pname, &value));
  return value;
}

std::array<gl::GLfloat, 4> getGLfloat4(const gl::GLenum pname) {
  std::array<gl::GLfloat, 4> value;
  CHECK_GL_ERROR(gl::glGetFloatv(pname, &value[0]));
  return value;
}

}  // namespace

GLPipeline::GLPipeline(const DeviceContext& device_ctx,
                       std::string_view resource_tracking_string,
                       const PipelineDescriptor* pipeline_descriptor,
                       const Material* material,
                       const PrimitiveAssembly* primitive_assembly)
    : Pipeline(device_ctx,
               resource_tracking_string,
               pipeline_descriptor,
               material,
               primitive_assembly) {
  setUsable();
}

GLPipeline::~GLPipeline() {
  cleanupResource();
}

void GLPipeline::cleanupResourceBase() {
  makeEmpty();
}

void GLPipeline::makeEmpty() {}

void GLPipeline::bind() const {
  // get this pipeline's GL context
  OpenGLContext& gl_context = getOpenGLContextNonConst(this);

  // conversions from gfx enums to GL enums

  // Lookup must be [FaceCullMode - 1] since None is handled via glDisable(GL_CULL_FACE)
  static constexpr std::array<gl::GLenum, 3> face_cull_mode_to_gl = {
      gl::GL_FRONT, gl::GL_BACK, gl::GL_FRONT_AND_BACK};

  static constexpr std::array<gl::GLenum, 2> depth_func_to_gl = {gl::GL_LEQUAL,
                                                                 gl::GL_GEQUAL};
  static constexpr std::array<gl::GLenum, 5> blend_func_to_gl = {
      gl::GL_ONE,
      gl::GL_ZERO,
      gl::GL_ONE_MINUS_SRC_ALPHA,
      gl::GL_CONSTANT_ALPHA,
      gl::GL_ONE_MINUS_CONSTANT_ALPHA};
  static constexpr std::array<gl::GLenum, 2> blend_equation_to_gl = {gl::GL_FUNC_ADD,
                                                                     gl::GL_MAX};
  static constexpr std::array<gl::GLenum, 3> stencil_op_to_gl = {
      gl::GL_KEEP, gl::GL_INVERT, gl::GL_ZERO};
  static constexpr std::array<gl::GLenum, 3> stencil_func_to_gl = {
      gl::GL_ALWAYS, gl::GL_EQUAL, gl::GL_NOTEQUAL};
  static constexpr std::array<gl::GLenum, 1> point_sprite_coord_origin_to_gl = {
      gl::GL_LOWER_LEFT};

  //
  // GL state
  //

  CHECK(pipeline_descriptor_);
  auto const& pd = *pipeline_descriptor_;

  setEnabled(gl::GL_BLEND, pd.enable_blend_);
  setEnabled(gl::GL_MULTISAMPLE, pd.enable_multisample_);
  setEnabled(gl::GL_DEPTH_TEST, pd.enable_depth_test_);
  setEnabled(gl::GL_STENCIL_TEST, pd.enable_stencil_test_);
  setEnabled(gl::GL_PROGRAM_POINT_SIZE, pd.enable_program_point_size_);
  if (pd.face_cull_mode_ != FaceCullMode::kNone) {
    CHECK_GL_ERROR(gl::glEnable(gl::GL_CULL_FACE));
    int cull_mode_index = static_cast<int>(pd.face_cull_mode_) - 1;
    CHECK_GE(cull_mode_index, 0);
    CHECK_GL_ERROR(gl::glCullFace(face_cull_mode_to_gl[cull_mode_index]));
  } else {
    CHECK_GL_ERROR(gl::glDisable(gl::GL_CULL_FACE));
  }
  CHECK_GL_ERROR(gl::glDepthFunc(depth_func_to_gl[static_cast<int>(pd.depth_func_)]));
  CHECK_GL_ERROR(
      gl::glColorMask(pd.color_mask_, pd.color_mask_, pd.color_mask_, pd.color_mask_));
  CHECK_GL_ERROR(gl::glDepthMask(pd.depth_mask_));
  CHECK_GL_ERROR(gl::glStencilMask(pd.stencil_mask_));
  CHECK_GL_ERROR(gl::glBlendColor(
      pd.blend_color_[0], pd.blend_color_[1], pd.blend_color_[2], pd.blend_color_[3]));
  CHECK_GL_ERROR(gl::glBlendFunc(blend_func_to_gl[static_cast<int>(pd.blend_func_src_)],
                                 blend_func_to_gl[static_cast<int>(pd.blend_func_dst_)]));
  CHECK_GL_ERROR(
      gl::glBlendEquation(blend_equation_to_gl[static_cast<int>(pd.blend_equation_)]));
  CHECK_GL_ERROR(
      gl::glStencilOp(stencil_op_to_gl[static_cast<int>(pd.stencil_op_sfail_)],
                      stencil_op_to_gl[static_cast<int>(pd.stencil_op_dpfail_)],
                      stencil_op_to_gl[static_cast<int>(pd.stencil_op_dppass_)]));
  CHECK_GL_ERROR(gl::glStencilFunc(stencil_func_to_gl[static_cast<int>(pd.stencil_func_)],
                                   pd.stencil_func_ref_,
                                   pd.stencil_func_mask_));
  CHECK_GL_ERROR(gl::glPointParameteri(
      gl::GL_POINT_SPRITE_COORD_ORIGIN,
      point_sprite_coord_origin_to_gl[static_cast<int>(pd.point_sprite_coord_origin_)]));

  //
  // material
  //

  gl_context.bindMaterial(material_);

  //
  // primitive assembly
  //

  if (primitive_assembly_) {
    static_cast<const GLPrimitiveAssembly*>(primitive_assembly_)->bindGLVertexArray();
  } else {
    gl_context.bindVertexArray(nullptr);
  }
}

void GLPipeline::compare() const {
  // conversions from GL enums to gfx enums
  static const std::unordered_map<gl::GLenum, FaceCullMode> gl_to_face_cull_mode{
      {gl::GL_FRONT, FaceCullMode::kFront},
      {gl::GL_BACK, FaceCullMode::kBack},
      {gl::GL_FRONT_AND_BACK, FaceCullMode::kFrontAndBack}};
  static const std::unordered_map<gl::GLenum, DepthFunc> gl_to_depth_func{
      {gl::GL_LEQUAL, DepthFunc::kLessOrEqual},
      {gl::GL_GEQUAL, DepthFunc::kGreaterOrEqual}};
  static const std::unordered_map<gl::GLenum, BlendFunc> gl_to_blend_func{
      {gl::GL_ONE, BlendFunc::kOne},
      {gl::GL_ZERO, BlendFunc::kZero},
      {gl::GL_ONE_MINUS_SRC_ALPHA, BlendFunc::kOneMinusSrcAlpha},
      {gl::GL_CONSTANT_ALPHA, BlendFunc::kConstantAlpha},
      {gl::GL_ONE_MINUS_CONSTANT_ALPHA, BlendFunc::kOneMinusConstantAlpha}};
  static const std::unordered_map<gl::GLenum, BlendEquation> gl_to_blend_equation{
      {gl::GL_FUNC_ADD, BlendEquation::kAdd}, {gl::GL_MAX, BlendEquation::kMax}};
  static const std::unordered_map<gl::GLenum, StencilOp> gl_to_stencil_op{
      {gl::GL_KEEP, StencilOp::kKeep},
      {gl::GL_INVERT, StencilOp::kInvert},
      {gl::GL_ZERO, StencilOp::kZero}};
  static const std::unordered_map<gl::GLenum, StencilFunc> gl_to_stencil_func{
      {gl::GL_ALWAYS, StencilFunc::kAlways}, {gl::GL_EQUAL, StencilFunc::kEqual}};
  static const std::unordered_map<gl::GLenum, PointSpriteCoordOrigin>
      gl_to_point_sprite_coord_origin{
          {gl::GL_LOWER_LEFT, PointSpriteCoordOrigin::kLowerLeft}};

  auto LOOKUP = [](auto& map, gl::GLenum v) {
    auto const itr = map.find(v);
    CHECK(itr != map.end());
    return itr->second;
  };

  const auto curr_enable_blend = getGLboolean(gl::GL_BLEND);
  const auto curr_enable_multisample = getGLboolean(gl::GL_MULTISAMPLE);
  const auto curr_enable_depth_test = getGLboolean(gl::GL_DEPTH_TEST);
  const auto curr_enable_stencil_test = getGLboolean(gl::GL_STENCIL_TEST);
  const auto curr_enable_program_point_size = getGLboolean(gl::GL_PROGRAM_POINT_SIZE);
  const auto curr_is_face_cull_enabled = getGLboolean(gl::GL_CULL_FACE);
  const auto curr_face_cull_mode =
      LOOKUP(gl_to_face_cull_mode, getGLenum(gl::GL_CULL_FACE_MODE));
  const auto curr_depth_func = LOOKUP(gl_to_depth_func, getGLenum(gl::GL_DEPTH_FUNC));
  const auto curr_color_mask = getGLboolean4(gl::GL_COLOR_WRITEMASK);
  const auto curr_depth_mask = getGLboolean(gl::GL_DEPTH_WRITEMASK);
  const auto curr_stencil_mask = getGLint(gl::GL_STENCIL_WRITEMASK);
  const auto curr_blend_color = getGLfloat4(gl::GL_BLEND_COLOR);
  const auto curr_blend_equation =
      LOOKUP(gl_to_blend_equation, getGLenum(gl::GL_BLEND_EQUATION_RGB));
  const auto curr_blend_func_src_rgb =
      LOOKUP(gl_to_blend_func, getGLenum(gl::GL_BLEND_SRC_RGB));
  const auto curr_blend_func_src_alpha =
      LOOKUP(gl_to_blend_func, getGLenum(gl::GL_BLEND_SRC_ALPHA));
  const auto curr_blend_func_dst_rgb =
      LOOKUP(gl_to_blend_func, getGLenum(gl::GL_BLEND_DST_RGB));
  const auto curr_blend_func_dst_alpha =
      LOOKUP(gl_to_blend_func, getGLenum(gl::GL_BLEND_DST_ALPHA));
  const auto curr_stencil_op_sfail =
      LOOKUP(gl_to_stencil_op, getGLenum(gl::GL_STENCIL_FAIL));
  const auto curr_stencil_op_dpfail =
      LOOKUP(gl_to_stencil_op, getGLenum(gl::GL_STENCIL_PASS_DEPTH_FAIL));
  const auto curr_stencil_op_dppass =
      LOOKUP(gl_to_stencil_op, getGLenum(gl::GL_STENCIL_PASS_DEPTH_PASS));
  const auto curr_stencil_func =
      LOOKUP(gl_to_stencil_func, getGLenum(gl::GL_STENCIL_FUNC));
  const auto curr_stencil_func_ref = getGLint(gl::GL_STENCIL_REF);
  const auto curr_stencil_func_mask = getGLint(gl::GL_STENCIL_VALUE_MASK);
  const auto curr_point_sprite_coord_origin = LOOKUP(
      gl_to_point_sprite_coord_origin, getGLenum(gl::GL_POINT_SPRITE_COORD_ORIGIN));

  // @TODO material, vertex array, indirect buffer

  auto COMPARE = [](auto a, auto b, std::string_view x) {
    RUNTIME_EX_ASSERT(a == b, std::string(x));
    LOG(INFO) << "GL State " << x << " matches";
  };

  CHECK(pipeline_descriptor_);
  auto const& pd = *pipeline_descriptor_;

  COMPARE(curr_enable_blend, pd.enable_blend_, "enable_blend");
  COMPARE(curr_enable_multisample, pd.enable_multisample_, "enable_multisample");
  COMPARE(curr_enable_depth_test, pd.enable_depth_test_, "enable_depth_test");
  COMPARE(curr_enable_stencil_test, pd.enable_stencil_test_, "enable_stencil_test");
  COMPARE(curr_enable_program_point_size,
          pd.enable_program_point_size_,
          "enable_program_point_size");

  COMPARE(curr_is_face_cull_enabled,
          pd.face_cull_mode_ != FaceCullMode::kNone,
          "face_cull enabled");
  if (curr_is_face_cull_enabled) {
    COMPARE(curr_face_cull_mode, pd.face_cull_mode_, "face_cull_mode");
  }
  COMPARE(curr_depth_func, pd.depth_func_, "depth_func");
  COMPARE(curr_color_mask[0], pd.color_mask_, "color_mask");
  COMPARE(curr_depth_mask, pd.depth_mask_, "depth_mask");
  COMPARE((uint32_t)curr_stencil_mask, pd.stencil_mask_, "stencil_mask");
  COMPARE(curr_blend_color[0], pd.blend_color_[0], "blend_color[0]");
  COMPARE(curr_blend_color[1], pd.blend_color_[1], "blend_color[1]");
  COMPARE(curr_blend_color[2], pd.blend_color_[2], "blend_color[2]");
  COMPARE(curr_blend_color[3], pd.blend_color_[3], "blend_color[3]");
  COMPARE(curr_blend_equation, pd.blend_equation_, "blend_equation");
  COMPARE(curr_blend_func_src_rgb, pd.blend_func_src_, "blend_func_src");
  COMPARE(curr_blend_func_src_alpha, pd.blend_func_src_, "blend_func_src");
  COMPARE(curr_blend_func_dst_rgb, pd.blend_func_dst_, "blend_func_dst");
  COMPARE(curr_blend_func_dst_alpha, pd.blend_func_dst_, "blend_func_dst");
  COMPARE(curr_stencil_op_sfail, pd.stencil_op_sfail_, "stencil_op_sfail");
  COMPARE(curr_stencil_op_dpfail, pd.stencil_op_dpfail_, "stencil_op_dpfail");
  COMPARE(curr_stencil_op_dppass, pd.stencil_op_dppass_, "stencil_op_dppass");
  COMPARE(curr_stencil_func, pd.stencil_func_, "stencil_func");
  COMPARE(curr_stencil_func_ref, pd.stencil_func_ref_, "stencil_func_ref");
  COMPARE((uint32_t)curr_stencil_func_mask, pd.stencil_func_mask_, "stencil_func_mask");
  COMPARE(curr_point_sprite_coord_origin,
          pd.point_sprite_coord_origin_,
          "point_sprite_coord_origin");
}

// static
void GLPipeline::unbind(OpenGLContext& gl_context) {
  // unbind stuff that must not persist between render passes
  gl_context.bindMaterial(nullptr);
  gl_context.bindVertexArray(nullptr);
  gl_context.bindIndirectDrawVertexBuffer(nullptr);
  gl_context.bindIndirectDrawIndexBuffer(nullptr);
}

}  // namespace GL
}  // namespace gfx
