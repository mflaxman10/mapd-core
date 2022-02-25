#include "GfxDriver/Pipeline/PipelineDescriptor.h"

#include "Logger/Logger.h"

namespace gfx {

// the values below are all the GL defaults
// other than the two noted
// this allows a default PD to be used for
// most of our render operations

PipelineDescriptor::PipelineDescriptor()
    : subpass_index_{0u}
    , enable_blend_{true}         // not GL default
    , enable_multisample_{false}  // not GL default
    , enable_depth_test_{false}
    , enable_stencil_test_{false}
    , enable_program_point_size_{false}
    , face_cull_mode_{FaceCullMode::kNone}
    , depth_func_{DepthFunc::kGreaterOrEqual}  // not GL default
    , color_mask_{true}
    , depth_mask_{true}
    , stencil_mask_{0xFFFFFFFFU}
    , blend_color_{{0.0f, 0.0f, 0.0f, 0.0f}}
    , blend_func_src_{BlendFunc::kOne}
    , blend_func_dst_{BlendFunc::kOneMinusSrcAlpha}  // not GL default
    , alpha_blend_func_src_{BlendFunc::kOne}
    , alpha_blend_func_dst_{BlendFunc::kOneMinusSrcAlpha}
    , have_alpha_blend_func_{false}
    , blend_equation_{BlendEquation::kAdd}
    , alpha_blend_equation_{BlendEquation::kAdd}
    , have_alpha_blend_equation_{false}
    , stencil_op_sfail_{StencilOp::kKeep}
    , stencil_op_dpfail_{StencilOp::kKeep}
    , stencil_op_dppass_{StencilOp::kKeep}
    , stencil_func_{StencilFunc::kAlways}
    , stencil_func_ref_{0}
    , stencil_func_mask_{0xFFFFFFFF}
    , point_sprite_coord_origin_{PointSpriteCoordOrigin::kLowerLeft} {}

}  // namespace gfx

constexpr std::string_view to_string(const gfx::FaceCullMode value) {
  return gfx::face_cull_mode_to_string[static_cast<int>(value)];
}

constexpr std::string_view to_string(const gfx::DepthFunc value) {
  return gfx::depth_func_to_string[static_cast<int>(value)];
}

constexpr std::string_view to_string(const gfx::BlendFunc value) {
  return gfx::blend_func_to_string[static_cast<int>(value)];
}

constexpr std::string_view to_string(const gfx::BlendEquation value) {
  return gfx::blend_equation_to_string[static_cast<int>(value)];
}

constexpr std::string_view to_string(const gfx::StencilOp value) {
  return gfx::stencil_op_to_string[static_cast<int>(value)];
}

constexpr std::string_view to_string(const gfx::StencilFunc value) {
  return gfx::stencil_func_to_string[static_cast<int>(value)];
}

constexpr std::string_view to_string(const gfx::PointSpriteCoordOrigin value) {
  return gfx::point_sprite_coord_origin_to_string[static_cast<int>(value)];
}

std::ostream& operator<<(std::ostream& os, const gfx::FaceCullMode value) {
  os << to_string(value);
  return os;
}

std::ostream& operator<<(std::ostream& os, const gfx::DepthFunc value) {
  os << to_string(value);
  return os;
}

std::ostream& operator<<(std::ostream& os, const gfx::BlendEquation value) {
  os << to_string(value);
  return os;
}

std::ostream& operator<<(std::ostream& os, const gfx::StencilOp value) {
  os << to_string(value);
  return os;
}

std::ostream& operator<<(std::ostream& os, const gfx::StencilFunc value) {
  os << to_string(value);
  return os;
}

std::ostream& operator<<(std::ostream& os, const gfx::BlendFunc value) {
  os << to_string(value);
  return os;
}

std::ostream& operator<<(std::ostream& os, const gfx::PointSpriteCoordOrigin value) {
  os << to_string(value);
  return os;
}
