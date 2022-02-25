#pragma once

#include <array>
#include <cstdint>
#include <string_view>
#include <vector>

#include "GfxDriver/Resources/Types.h"
#include "GfxDriver/ShaderCompiler/Types.h"
#include "Logger/Logger.h"

namespace gfx {

// add new values as required
// keep in sync with string_view conversions below
enum class FaceCullMode : uint8_t { kNone, kFront, kBack, kFrontAndBack };
enum class DepthFunc : uint8_t { kLessOrEqual, kGreaterOrEqual };
enum class BlendEquation : uint8_t { kAdd, kMax };
enum class StencilOp : uint8_t { kKeep, kInvert, kZero };
enum class StencilFunc : uint8_t { kAlways, kEqual, kNotEqual };
enum class BlendFunc : uint8_t {
  kOne,
  kZero,
  kSrcColor,
  kOneMinusSrcColor,
  kDstColor,
  kOneMinusDstColor,
  kSrcAlpha,
  kOneMinusSrcAlpha,
  kDstAlpha,
  kOneMinusDstAlpha,
  kConstantAlpha,
  kOneMinusConstantAlpha
};
enum class PointSpriteCoordOrigin : uint8_t { kLowerLeft };

// string_view conversions for enum class above
static constexpr std::array<std::string_view, 4> face_cull_mode_to_string = {
    "NONE",
    "FRONT",
    "BACK",
    "FRONT_AND_BACK"};
static constexpr std::array<std::string_view, 2> depth_func_to_string = {
    "LESS_OR_EQUAL",
    "GREATER_OR_EQUAL"};
static constexpr std::array<std::string_view, 12> blend_func_to_string = {
    "ONE",
    "ZERO",
    "SRC_COLOR",
    "ONE_MINUS_SRC_COLOR",
    "DST_COLOR",
    "ONE_MINUS_DST_COLOR",
    "SRC_ALPHA",
    "ONE_MINUS_SRC_ALPHA",
    "DST_ALPHA",
    "ONE_MINUS_DST_ALPHA"
    "CONSTANT_ALPHA",
    "ONE_MINUS_CONSTANT_ALPHA"};
static constexpr std::array<std::string_view, 2> blend_equation_to_string = {"FUNC_ADD",
                                                                             "MAX"};
static constexpr std::array<std::string_view, 3> stencil_op_to_string = {"KEEP",
                                                                         "INVERT",
                                                                         "ZERO"};
static constexpr std::array<std::string_view, 3> stencil_func_to_string = {"ALWAYS",
                                                                           "EQUAL",
                                                                           "NOT_EQUAL"};
static constexpr std::array<std::string_view, 1> point_sprite_coord_origin_to_string = {
    "LOWER_LEFT"};

struct PushConstantRange {
  explicit PushConstantRange(ShaderStageBits shader_stages,
                             uint32_t offset,
                             uint32_t size)
      : shader_stages{shader_stages}, offset{offset}, size{size} {}
  ShaderStageBits shader_stages;
  uint32_t offset;
  uint32_t size;
};

class PipelineDescriptor {
 public:
  PipelineDescriptor();

  void setSubpassIndex(uint32_t value) { subpass_index_ = value; }
  void setEnableBlend(bool value) { enable_blend_ = value; }
  void setEnableMultisample(bool value) { enable_multisample_ = value; }
  void setEnableDepthTest(bool value) { enable_depth_test_ = value; }
  void setEnableStencilTest(bool value) { enable_stencil_test_ = value; }
  void setEnableProgramPointSize(bool value) { enable_program_point_size_ = value; }
  void setFaceCullMode(FaceCullMode value) { face_cull_mode_ = value; }
  void setDepthFunc(DepthFunc value) { depth_func_ = value; }
  void setColorMask(bool value) { color_mask_ = value; }
  void setDepthMask(bool value) { depth_mask_ = value; }
  void setStencilMask(uint32_t value) { stencil_mask_ = value; }
  void setBlendColor(float r, float g, float b, float a) { blend_color_ = {r, g, b, a}; }
  void setBlendFunc(BlendFunc src, BlendFunc dst) {
    blend_func_src_ = src;
    blend_func_dst_ = dst;
  }
  void setAlphaBlendFunc(BlendFunc src, BlendFunc dst) {
    alpha_blend_func_src_ = src;
    alpha_blend_func_dst_ = dst;
    have_alpha_blend_func_ = true;
  }
  void setBlendEquation(BlendEquation eqn) { blend_equation_ = eqn; }
  void setAlphaBlendEquation(BlendEquation eqn) {
    alpha_blend_equation_ = eqn;
    have_alpha_blend_equation_ = true;
  }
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
  void clearPushConstantRanges() { push_constant_ranges_.clear(); }
  void insertPushConstantRange(ShaderStageBits shader_stages,
                               uint32_t offset,
                               uint32_t size) {
    // Ensure size < min guaranteed size (iGPU only supports 128 bytes)
    CHECK_LE(offset + size, 128u);
    push_constant_ranges_.emplace_back(shader_stages, offset, size);
  }
  // Pass a vector of PushConstantRanges and overwrite existing ranges
  void setPushConstantRanges(const std::vector<PushConstantRange>& new_ranges) {
    for (auto const& range : new_ranges) {
      // Ensure size < min guaranteed size (iGPU only supports 128 bytes)
      CHECK_LE(range.offset + range.size, 128u);
    }
    push_constant_ranges_ = new_ranges;
  }

  uint32_t subpass_index_;
  bool enable_blend_;
  bool enable_multisample_;
  bool enable_depth_test_;
  bool enable_stencil_test_;
  bool enable_program_point_size_;
  FaceCullMode face_cull_mode_;
  DepthFunc depth_func_;
  bool color_mask_;
  bool depth_mask_;
  uint32_t stencil_mask_;
  std::array<float, 4> blend_color_;
  BlendFunc blend_func_src_;
  BlendFunc blend_func_dst_;
  BlendFunc alpha_blend_func_src_;
  BlendFunc alpha_blend_func_dst_;
  bool have_alpha_blend_func_;
  BlendEquation blend_equation_;
  BlendEquation alpha_blend_equation_;
  bool have_alpha_blend_equation_;
  StencilOp stencil_op_sfail_;
  StencilOp stencil_op_dpfail_;
  StencilOp stencil_op_dppass_;
  StencilFunc stencil_func_;
  int32_t stencil_func_ref_;
  uint32_t stencil_func_mask_;
  PointSpriteCoordOrigin point_sprite_coord_origin_;
  std::vector<PushConstantRange> push_constant_ranges_;
};

}  // namespace gfx

constexpr std::string_view to_string(const gfx::FaceCullMode value);
constexpr std::string_view to_string(const gfx::DepthFunc value);
constexpr std::string_view to_string(const gfx::BlendEquation value);
constexpr std::string_view to_string(const gfx::StencilOp value);
constexpr std::string_view to_string(const gfx::StencilFunc value);
constexpr std::string_view to_string(const gfx::BlendFunc value);
constexpr std::string_view to_string(const gfx::PointSpriteCoordOrigin value);

std::ostream& operator<<(std::ostream& os, const gfx::FaceCullMode value);
std::ostream& operator<<(std::ostream& os, const gfx::DepthFunc value);
std::ostream& operator<<(std::ostream& os, const gfx::BlendEquation value);
std::ostream& operator<<(std::ostream& os, const gfx::StencilOp value);
std::ostream& operator<<(std::ostream& os, const gfx::StencilFunc value);
std::ostream& operator<<(std::ostream& os, const gfx::BlendFunc value);
std::ostream& operator<<(std::ostream& os, const gfx::PointSpriteCoordOrigin value);
