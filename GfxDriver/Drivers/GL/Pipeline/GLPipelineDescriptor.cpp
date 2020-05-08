#include "GfxDriver/Drivers/GL/Pipeline/GLPipelineDescriptor.h"

#include "Shared/Logger.h"

#include <glbinding/gl/functions.h>
#include "GfxDriver/Drivers/GL/CheckGLError.h"
#include "GfxDriver/Drivers/GL/Pipeline/GLPrimitiveAssembly.h"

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

GLPipelineDescriptor::~GLPipelineDescriptor() {}

void GLPipelineDescriptor::activate(OpenGLContext& gl_context) const {
  // conversions from gfx enums to GL enums
  static constexpr std::array<gl::GLenum, 2> depth_func_to_gl = {gl::GL_LESS,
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
  static constexpr std::array<gl::GLenum, 2> stencil_func_to_gl = {gl::GL_ALWAYS,
                                                                   gl::GL_EQUAL};
  static constexpr std::array<gl::GLenum, 1> point_sprite_coord_origin_to_gl = {
      gl::GL_LOWER_LEFT};

  //
  // GL state
  //

  setEnabled(gl::GL_BLEND, enable_blend_);
  setEnabled(gl::GL_MULTISAMPLE, enable_multisample_);
  setEnabled(gl::GL_DEPTH_TEST, enable_depth_test_);
  setEnabled(gl::GL_STENCIL_TEST, enable_stencil_test_);
  setEnabled(gl::GL_PROGRAM_POINT_SIZE, enable_program_point_size_);
  CHECK_GL_ERROR(gl::glDepthFunc(depth_func_to_gl[static_cast<int>(depth_func_)]));
  CHECK_GL_ERROR(gl::glColorMask(color_mask_, color_mask_, color_mask_, color_mask_));
  CHECK_GL_ERROR(gl::glDepthMask(depth_mask_));
  CHECK_GL_ERROR(gl::glStencilMask(stencil_mask_));
  CHECK_GL_ERROR(gl::glBlendColor(
      blend_color_[0], blend_color_[1], blend_color_[2], blend_color_[3]));
  CHECK_GL_ERROR(gl::glBlendFunc(blend_func_to_gl[static_cast<int>(blend_func_src_)],
                                 blend_func_to_gl[static_cast<int>(blend_func_dst_)]));
  CHECK_GL_ERROR(
      gl::glBlendEquation(blend_equation_to_gl[static_cast<int>(blend_equation_)]));
  CHECK_GL_ERROR(gl::glStencilOp(stencil_op_to_gl[static_cast<int>(stencil_op_sfail_)],
                                 stencil_op_to_gl[static_cast<int>(stencil_op_dpfail_)],
                                 stencil_op_to_gl[static_cast<int>(stencil_op_dppass_)]));
  CHECK_GL_ERROR(gl::glStencilFunc(stencil_func_to_gl[static_cast<int>(stencil_func_)],
                                   stencil_func_ref_,
                                   stencil_func_mask_));
  CHECK_GL_ERROR(gl::glPointParameteri(
      gl::GL_POINT_SPRITE_COORD_ORIGIN,
      point_sprite_coord_origin_to_gl[static_cast<int>(point_sprite_coord_origin_)]));

  //
  // material
  //

  gl_context.bindMaterial(material_);

  //
  // primitive assembly
  //

  if (primitive_assembly_) {
    static_cast<GLPrimitiveAssembly*>(primitive_assembly_)->bindGLVertexArray();
  } else {
    gl_context.bindVertexArray(nullptr);
  }

  //
  // indirect buffers (mutually exclusive)
  //

  CHECK(!(indirect_draw_vertex_buffer_ && indirect_draw_index_buffer_))
      << "Invalid Indirect Buffer Config";

  if (indirect_draw_vertex_buffer_) {
    gl_context.bindIndirectDrawVertexBuffer(indirect_draw_vertex_buffer_);
  } else if (indirect_draw_index_buffer_) {
    gl_context.bindIndirectDrawIndexBuffer(indirect_draw_index_buffer_);
  } else {
    gl_context.bindIndirectDrawVertexBuffer(nullptr);
    gl_context.bindIndirectDrawIndexBuffer(nullptr);
  }
}

void GLPipelineDescriptor::compare(OpenGLContext& gl_context) const {
  // conversions from GL enums to gfx enums
  static const std::unordered_map<gl::GLenum, DepthFunc> gl_to_depth_func{
      {gl::GL_LESS, DepthFunc::kLess}, {gl::GL_GEQUAL, DepthFunc::kGreaterOrEqual}};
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

  COMPARE(curr_enable_blend, enable_blend_, "enable_blend");
  COMPARE(curr_enable_multisample, enable_multisample_, "enable_multisample");
  COMPARE(curr_enable_depth_test, enable_depth_test_, "enable_depth_test");
  COMPARE(curr_enable_stencil_test, enable_stencil_test_, "enable_stencil_test");
  COMPARE(curr_enable_program_point_size,
          enable_program_point_size_,
          "enable_program_point_size");
  COMPARE(curr_depth_func, depth_func_, "depth_func");
  COMPARE(curr_color_mask[0], color_mask_, "color_mask");
  COMPARE(curr_depth_mask, depth_mask_, "depth_mask");
  COMPARE((uint32_t)curr_stencil_mask, stencil_mask_, "stencil_mask");
  COMPARE(curr_blend_color[0], blend_color_[0], "blend_color[0]");
  COMPARE(curr_blend_color[1], blend_color_[1], "blend_color[1]");
  COMPARE(curr_blend_color[2], blend_color_[2], "blend_color[2]");
  COMPARE(curr_blend_color[3], blend_color_[3], "blend_color[3]");
  COMPARE(curr_blend_equation, blend_equation_, "blend_equation");
  COMPARE(curr_blend_func_src_rgb, blend_func_src_, "blend_func_src");
  COMPARE(curr_blend_func_src_alpha, blend_func_src_, "blend_func_src");
  COMPARE(curr_blend_func_dst_rgb, blend_func_dst_, "blend_func_dst");
  COMPARE(curr_blend_func_dst_alpha, blend_func_dst_, "blend_func_dst");
  COMPARE(curr_stencil_op_sfail, stencil_op_sfail_, "stencil_op_sfail");
  COMPARE(curr_stencil_op_dpfail, stencil_op_dpfail_, "stencil_op_dpfail");
  COMPARE(curr_stencil_op_dppass, stencil_op_dppass_, "stencil_op_dppass");
  COMPARE(curr_stencil_func, stencil_func_, "stencil_func");
  COMPARE(curr_stencil_func_ref, stencil_func_ref_, "stencil_func_ref");
  COMPARE((uint32_t)curr_stencil_func_mask, stencil_func_mask_, "stencil_func_mask");
  COMPARE(curr_point_sprite_coord_origin,
          point_sprite_coord_origin_,
          "point_sprite_coord_origin");
}

}  // namespace GL
}  // namespace gfx
