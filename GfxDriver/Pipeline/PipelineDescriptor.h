#pragma once

#include <array>
#include <cstdint>
#include <string_view>

#include "GfxDriver/Resources/Types.h"

namespace gfx {

// add new values as required
// keep in sync with string_view conversions below
enum class DepthFunc : uint8_t { kLess, kGreaterOrEqual };
enum class BlendEquation : uint8_t { kAdd, kMax };
enum class StencilOp : uint8_t { kKeep, kInvert, kZero };
enum class StencilFunc : uint8_t { kAlways, kEqual };
enum class BlendFunc : uint8_t {
  kOne,
  kZero,
  kOneMinusSrcAlpha,
  kConstantAlpha,
  kOneMinusConstantAlpha
};
enum class PointSpriteCoordOrigin : uint8_t { kLowerLeft };

// string_view conversions for enum class above
static constexpr std::array<std::string_view, 2> depth_func_to_string = {
    "LESS",
    "GREATER_OR_EQUAL"};
static constexpr std::array<std::string_view, 5> blend_func_to_string =
    {"ONE", "ZERO", "ONE_MINUS_SRC_ALPHA", "CONSTANT_ALPHA", "ONE_MINUS_CONSTANT_ALPHA"};
static constexpr std::array<std::string_view, 2> blend_equation_to_string = {"FUNC_ADD",
                                                                             "MAX"};
static constexpr std::array<std::string_view, 3> stencil_op_to_string = {"KEEP",
                                                                         "INVERT",
                                                                         "ZERO"};
static constexpr std::array<std::string_view, 2> stencil_func_to_string = {"ALWAYS",
                                                                           "EQUAL"};
static constexpr std::array<std::string_view, 1> point_sprite_coord_origin_to_string = {
    "LOWER_LEFT"};

class PipelineDescriptor {
 public:
  PipelineDescriptor();
  virtual ~PipelineDescriptor() {}

  void setToDefault();

  void setEnableBlend(bool value) { enable_blend_ = value; }

  void setEnableMultisample(bool value) { enable_multisample_ = value; }

  void setEnableDepthTest(bool value) { enable_depth_test_ = value; }

  void setEnableStencilTest(bool value) { enable_stencil_test_ = value; }

  void setEnableProgramPointSize(bool value) { enable_program_point_size_ = value; }

  void setDepthFunc(DepthFunc value) { depth_func_ = value; }

  void setColorMask(bool value) { color_mask_ = value; }

  void setDepthMask(bool value) { depth_mask_ = value; }

  void setStencilMask(uint32_t value) { stencil_mask_ = value; }

  void setBlendColor(float r, float g, float b, float a) { blend_color_ = {r, g, b, a}; }

  void setBlendFunc(BlendFunc src, BlendFunc dst) {
    blend_func_src_ = src;
    blend_func_dst_ = dst;
  }
  void setBlendEquation(BlendEquation eqn) { blend_equation_ = eqn; }

  void setStencilOp(StencilOp sfail, StencilOp dpfail, StencilOp dppass) {
    stencil_op_sfail_ = sfail;
    stencil_op_dpfail_ = dpfail;
    stencil_op_dppass_ = dppass;
  }

  void setStencilFunc(StencilFunc func, int32_t ref, uint32_t mask) {
    stencil_func_ = func;
    stencil_func_ref_ = ref;
    stencil_func_mask_ = mask;
  }

  void setPointSpriteCoordOrigin(PointSpriteCoordOrigin value) {
    point_sprite_coord_origin_ = value;
  }

  void setMaterial(Material* material) { material_ = material; }

  void setPrimitiveAssembly(PrimitiveAssembly* primitive_assembly) {
    primitive_assembly_ = primitive_assembly;
  }

  void setIndirectDrawVertexBuffer(IndirectDrawVertexBuffer* buffer) {
    indirect_draw_vertex_buffer_ = buffer;
    indirect_draw_index_buffer_ = nullptr;
  }

  void setIndirectDrawIndexBuffer(IndirectDrawIndexBuffer* buffer) {
    indirect_draw_index_buffer_ = buffer;
    indirect_draw_vertex_buffer_ = nullptr;
  }

 protected:
  bool enable_blend_;
  bool enable_multisample_;
  bool enable_depth_test_;
  bool enable_stencil_test_;
  bool enable_program_point_size_;
  DepthFunc depth_func_;
  bool color_mask_;
  bool depth_mask_;
  uint32_t stencil_mask_;
  std::array<float, 4> blend_color_;
  BlendFunc blend_func_src_;
  BlendFunc blend_func_dst_;
  BlendEquation blend_equation_;
  StencilOp stencil_op_sfail_;
  StencilOp stencil_op_dpfail_;
  StencilOp stencil_op_dppass_;
  StencilFunc stencil_func_;
  int32_t stencil_func_ref_;
  uint32_t stencil_func_mask_;
  PointSpriteCoordOrigin point_sprite_coord_origin_;
  Material* material_;
  PrimitiveAssembly* primitive_assembly_;
  IndirectDrawVertexBuffer* indirect_draw_vertex_buffer_;
  IndirectDrawIndexBuffer* indirect_draw_index_buffer_;
};

}  // namespace gfx

constexpr std::string_view to_string(const gfx::DepthFunc value);
constexpr std::string_view to_string(const gfx::BlendEquation value);
constexpr std::string_view to_string(const gfx::StencilOp value);
constexpr std::string_view to_string(const gfx::StencilFunc value);
constexpr std::string_view to_string(const gfx::BlendFunc value);
constexpr std::string_view to_string(const gfx::PointSpriteCoordOrigin value);

std::ostream& operator<<(std::ostream& os, const gfx::DepthFunc value);
std::ostream& operator<<(std::ostream& os, const gfx::BlendEquation value);
std::ostream& operator<<(std::ostream& os, const gfx::StencilOp value);
std::ostream& operator<<(std::ostream& os, const gfx::StencilFunc value);
std::ostream& operator<<(std::ostream& os, const gfx::BlendFunc value);
std::ostream& operator<<(std::ostream& os, const gfx::PointSpriteCoordOrigin value);
