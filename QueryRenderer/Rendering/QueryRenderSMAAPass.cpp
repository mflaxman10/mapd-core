#include "QueryRenderer/Rendering/QueryRenderSMAAPass.h"

#include <iostream>

#include "GfxDriver/Drivers/GL/GLProfiler.h"
#include "GfxDriver/Drivers/GL/OpenGLContext.h"
#include "GfxDriver/Drivers/GL/Resources/GLShader.h"
#include "GfxDriver/Pipeline/Material.h"
#include "GfxDriver/Resources/Enums.h"
#include "GfxDriver/Resources/ResourceManager.h"
#include "GfxDriver/ShaderCompiler/ShaderManager.h"
#include "QueryRenderer/PngData.h"
#include "QueryRenderer/Rendering/textures/AreaTex.h"
#include "QueryRenderer/Rendering/textures/SearchTex.h"
#include "QueryRenderer/ResourceTracking.h"
#include "Shared/scope.h"

using namespace gl;

namespace QueryRenderer {

using ::GfxDriver::DeviceContext;
using ::GfxDriver::PixelFormat;
using ::GfxDriver::ResourceManager;
using ::GfxDriver::ResourceType;
using ::GfxDriver::SamplerFilterMode;
using ::GfxDriver::SamplerMipmapMode;
using ::GfxDriver::SamplerWrapMode;
using ::GfxDriver::ShaderManager;
using ::GfxDriver::ShaderStage;
using ::GfxDriver::TextureSamplerState;
using ::GfxDriver::GL::OpenGLContext;
using ShaderBuilder = ::GfxDriver::ShaderManager::Builder;

namespace {
std::string get_edge_detect_function_name(
    QueryRenderSMAAPass::SMAAEdgeDetectionType type) {
  switch (type) {
    case QueryRenderSMAAPass::SMAAEdgeDetectionType::kLuma:
      return std::string("SMAALumaEdgeDetection");
    case QueryRenderSMAAPass::SMAAEdgeDetectionType::kColor:
      return std::string("SMAAColorEdgeDetection");
    case QueryRenderSMAAPass::SMAAEdgeDetectionType::kDepth:
      return std::string("SMAADepthEdgeDetection");
  }
  return std::string();
}
}  // namespace

QueryRenderSMAAPass::QueryRenderSMAAPass(const DeviceContext& device_ctx,
                                         const size_t num_samples,
                                         SMAAQualityPreset quality_preset,
                                         SMAAEdgeDetectionType edge_detect_type)
    : device_ctx_(device_ctx)
    , edge_detection_texture_(nullptr)
    , edge_detection_fbo_(nullptr)
    , blending_weight_texture_(nullptr)
    , blending_weight_fbo_(nullptr)
    , separate_multisample_fbo_(nullptr)
    , area_texture_(nullptr)
    , search_texture_(nullptr)
    , quality_preset_(quality_preset)
    , edge_detect_type_(edge_detect_type)
    , use_predication_(false)
    , use_reprojection_(false)
    , num_samples_(num_samples)
    , initialized_(false) {
  RUNTIME_EX_ASSERT(num_samples == 1 || num_samples == 2 || num_samples == 4,
                    "SMAA Anti-aliasing is currently only supported for 1, 2, or 4 "
                    "samples per-pixel, not " +
                        std::to_string(num_samples) + " samples.");
}

QueryRenderSMAAPass::~QueryRenderSMAAPass() {
  destroyResources();
}

void QueryRenderSMAAPass::initializeResources(const uint32_t width,
                                              const uint32_t height) {
  CHECK(!initialized_);

  ScopeGuard exit_init = [this]() {
    if (!initialized_) {
      LOG(WARNING) << "QueryRenderSMAAPass failed to initialize completely";
      destroyResources();
    }
  };

  // TODO(croot): restore active renderer state?
  DeviceContext::ContextGuard ctx_guard(&device_ctx_, false);
  auto gl_context = OpenGLContext::getGLFromDevice(device_ctx_);
  auto& resource_mgr = gl_context->getResourceManager();

  edge_detection_texture_ =
      resource_mgr.createTexture2d(ResourceTrackingString("SMAA Edge Detection"),
                                   width,
                                   height,
                                   PixelFormat::kRGBA8,
                                   1,
                                   TextureSamplerState(SamplerFilterMode::kLinear,
                                                       SamplerFilterMode::kLinear,
                                                       SamplerWrapMode::kClampEdge,
                                                       SamplerWrapMode::kClampEdge));
  edge_detection_attachment_mgr_.clear();
  edge_detection_attachment_mgr_.addAttachment(
      GfxDriver::Framebuffer::Attachment::kColor0, edge_detection_texture_.get());
  edge_detection_fbo_ = resource_mgr.createFramebuffer("SMAA Edge Detection",
                                                       edge_detection_attachment_mgr_);

  blending_weight_texture_ =
      resource_mgr.createTexture2d(ResourceTrackingString("SMAA Blending Weight"),
                                   width,
                                   height,
                                   PixelFormat::kRGBA8,
                                   1,
                                   TextureSamplerState(SamplerFilterMode::kLinear,
                                                       SamplerFilterMode::kLinear,
                                                       SamplerWrapMode::kClampEdge,
                                                       SamplerWrapMode::kClampEdge));
  blending_weight_attachment_mgr_.clear();
  blending_weight_attachment_mgr_.addAttachment(
      GfxDriver::Framebuffer::Attachment::kColor0, blending_weight_texture_.get());
  blending_weight_fbo_ = resource_mgr.createFramebuffer("SMAA Blending Weight",
                                                        blending_weight_attachment_mgr_);

  if (num_samples_ > 1) {
    separate_multisample_attachment_mgr_.clear();
    for (size_t i = 0; i < num_samples_; ++i) {
      auto ms_tex =
          resource_mgr.createTexture2d(ResourceTrackingString("SMAA Separate MS", i),
                                       width,
                                       height,
                                       PixelFormat::kRGBA8,
                                       1,
                                       TextureSamplerState(SamplerFilterMode::kLinear,
                                                           SamplerFilterMode::kLinear,
                                                           SamplerWrapMode::kClampEdge,
                                                           SamplerWrapMode::kClampEdge));
      separate_multisample_textures_.push_back(std::move(ms_tex));
      auto attachment = static_cast<GfxDriver::Framebuffer::Attachment>(
          static_cast<int>(GfxDriver::Framebuffer::Attachment::kColor0) + i);
      separate_multisample_attachment_mgr_.addAttachment(
          attachment, separate_multisample_textures_.back().get());
    }
    separate_multisample_fbo_ = resource_mgr.createFramebuffer(
        "SMAA Separate MS", separate_multisample_attachment_mgr_);

    subsample_indices_.resize(num_samples_);
    if (num_samples_ == 2) {
      subsample_indices_[0] = {1, 1, 1, 0};
      subsample_indices_[1] = {2, 2, 2, 0};
    } else if (num_samples_ == 4) {
      // TODO(croot): the following values are test indices for 4-samples
      // This may need some configuring yet
      subsample_indices_[0] = {1, 1, 1, 0};
      subsample_indices_[1] = {2, 1, 1, 0};
      subsample_indices_[2] = {1, 2, 2, 0};
      subsample_indices_[3] = {2, 2, 2, 0};
    }
  } else {
    subsample_indices_.clear();
  }

  buildShaders(resource_mgr);

  area_texture_ =
      resource_mgr.createTexture2d(ResourceTrackingString("SMAA Area"),
                                   AREATEX_WIDTH,
                                   AREATEX_HEIGHT,
                                   PixelFormat::kRG8,
                                   1,
                                   TextureSamplerState(SamplerFilterMode::kLinear,
                                                       SamplerFilterMode::kLinear,
                                                       SamplerWrapMode::kClampEdge,
                                                       SamplerWrapMode::kClampEdge),
                                   areaTexBytes);

  search_texture_ =
      resource_mgr.createTexture2d(ResourceTrackingString("SMAA Search"),
                                   SEARCHTEX_WIDTH,
                                   SEARCHTEX_HEIGHT,
                                   PixelFormat::kR8,
                                   1,
                                   TextureSamplerState(SamplerFilterMode::kLinear,
                                                       SamplerFilterMode::kLinear,
                                                       SamplerWrapMode::kClampEdge,
                                                       SamplerWrapMode::kClampEdge),
                                   searchTexBytes);

  initialized_ = true;
}

void QueryRenderSMAAPass::destroyResources() {
  ScopeGuard exit_destroy = [this]() {
    if (initialized_) {
      LOG(WARNING) << "QueryRenderSMAAPass failed to destroy";
    }
    initialized_ = false;
  };

  auto& resource_mgr = device_ctx_.getResourceManager();

  // destroy standalone textures
  if (area_texture_) {
    resource_mgr.destroyTexture2d(std::move(area_texture_));
    area_texture_ = nullptr;
  }
  if (search_texture_) {
    resource_mgr.destroyTexture2d(std::move(search_texture_));
    search_texture_ = nullptr;
  }

  // destroy FBOs
  if (edge_detection_fbo_) {
    resource_mgr.destroyFramebuffer(std::move(edge_detection_fbo_));
  }
  if (blending_weight_fbo_) {
    resource_mgr.destroyFramebuffer(std::move(blending_weight_fbo_));
  }
  if (separate_multisample_fbo_) {
    resource_mgr.destroyFramebuffer(std::move(separate_multisample_fbo_));
  }

  // destroy FBO textures
  if (edge_detection_texture_) {
    resource_mgr.destroyTexture2d(std::move(edge_detection_texture_));
    edge_detection_texture_ = nullptr;
  }
  if (blending_weight_texture_) {
    resource_mgr.destroyTexture2d(std::move(blending_weight_texture_));
    blending_weight_texture_ = nullptr;
  }
  for (auto& tex : separate_multisample_textures_) {
    resource_mgr.destroyTexture2d(std::move(tex));
  }
  separate_multisample_textures_.clear();

  // destroy shaders
  edge_detection_material_ = nullptr;
  blending_weight_material_ = nullptr;
  neighborhood_blend_material_ = nullptr;
  separate_multisample_material_ = nullptr;

  // other stuff
  subsample_indices_.clear();

  initialized_ = false;
}

void QueryRenderSMAAPass::buildShaders(ResourceManager& resource_mgr) {
  std::string quality_preset_str = "\n#define SMAA_PRESET_";
  switch (quality_preset_) {
    case SMAAQualityPreset::kLow:
      quality_preset_str += "LOW";
      break;
    case SMAAQualityPreset::kMedium:
      quality_preset_str += "MEDIUM";
      break;
    case SMAAQualityPreset::kHigh:
      quality_preset_str += "HIGH";
      break;
    case SMAAQualityPreset::kUltra:
      quality_preset_str += "ULTRA";
      break;
  }

  auto const& shader_mgr = resource_mgr.getShaderManager();
  {
    auto edge_detect_function = get_edge_detect_function_name(edge_detect_type_);

    // build the edge detection shader first
    auto builders = shader_mgr.createBuilderVector(
        {{"Rendering/SMAAPassThru.vert"},
         {"Rendering/SMAAEdgeDetection.frag",
          ShaderBuilder::Requires::kNothing,
          edge_detect_function}});  // custom entry point for spirv path

    builders[1]->addPreambleString(quality_preset_str);
    if (use_predication_) {
      builders[1]->addPreambleString("#define SMAA_PREDICATION");
    }

    edge_detection_material_ =
        resource_mgr.createMaterial("SMAA Edge Detection", builders);
  }

  {
    // build the blending weight calculation shader
    auto builders = shader_mgr.createBuilderVector(
        {{"Rendering/SMAAPassThru.vert"},
         {"Rendering/SMAABlendingWeightCalculation.frag"}});

    builders[1]->addPreambleString(quality_preset_str);

    blending_weight_material_ =
        resource_mgr.createMaterial("SMAA Blending Weight", builders);
  }

  {
    // build the neighborhood blending shader
    auto builders = shader_mgr.createBuilderVector(
        {{"Rendering/SMAAPassThru.vert"}, {"Rendering/SMAANeighborhoodBlending.frag"}});

    builders[1]->addPreambleString(quality_preset_str);
    if (use_reprojection_) {
      builders[1]->addPreambleString("#define SMAA_REPROJECTION");
    }

    neighborhood_blend_material_ =
        resource_mgr.createMaterial("SMAA Neighborhood Blend", builders);
  }

  if (num_samples_ > 1) {
    auto builders = shader_mgr.createBuilderVector(
        {{"Rendering/SMAAPassThru.vert"}, {"Rendering/SMAASeparateMultiSample.frag"}});

    separate_multisample_material_ =
        resource_mgr.createMaterial("SMAA Separate MS", builders);
  }
}

void QueryRenderSMAAPass::prepareRenderTargets(uint32_t width, uint32_t height) {
  DeviceContext::ContextGuard ctx_guard(&device_ctx_, true);
  if (!initialized_) {
    initializeResources(width, height);
    CHECK(initialized_);
  } else {
    edge_detection_fbo_->resize(width, height);
    blending_weight_fbo_->resize(width, height);
    if (separate_multisample_fbo_) {
      separate_multisample_fbo_->resize(width, height);
    }
  }
}

void QueryRenderSMAAPass::runSeparateMultisamplePass(uint32_t viewport_width,
                                                     uint32_t viewport_height,
                                                     const DeviceContext& device_ctx,
                                                     GfxDriver::Framebuffer* input_fbo) {
  // TODO(scb) remove lazy initialization
  if (!initialized_) {
    initializeResources(viewport_width, viewport_height);
    CHECK(initialized_);
  }

  CHECK(input_fbo);

  auto gl_context = OpenGLContext::getGLFromDevice(device_ctx);

  RUNTIME_EX_ASSERT(
      input_fbo->getNumSamples() > 1 && input_fbo->getNumSamples() == num_samples_,
      "The input fbo needs to be multisampled and needs to have " +
          std::to_string(num_samples_) +
          " samples in order to run the separateMultisample pass. The input fbo has " +
          std::to_string(input_fbo->getNumSamples()) + " samples.");

  CHECK(gl_context->getGpuId() == device_ctx_.getGpuId() && input_fbo);

  CHECK(viewport_width <= input_fbo->getWidth() &&
        viewport_width <= separate_multisample_fbo_->getWidth() &&
        viewport_height <= input_fbo->getHeight() &&
        viewport_height <= separate_multisample_fbo_->getHeight())
      << "width: " << viewport_width << ", height: " << viewport_height
      << ", input_fbo: [" << input_fbo->getWidth() << ", " << input_fbo->getHeight()
      << "], SMAA fbos: [" << separate_multisample_fbo_->getWidth() << ", "
      << separate_multisample_fbo_->getHeight() << "]";

  auto input_texture = input_fbo->getAttachmentManager().getAttachmentTexture(
      GfxDriver::Framebuffer::Attachment::kColor0);
  RUNTIME_EX_ASSERT(
      input_texture &&
          input_texture->getResourceType() == GfxDriver::ResourceType::kTexture2d,
      "GL Resource at GL_COLOR_ATTACHMENT0 attachment in input framebuffer is not a 2D "
      "texture. It must be a 2D "
      "texture");

  std::array<float, 2> viewport_scaling({1.0f, 1.0f});

  const auto blend_enabled = gl_context->getAttr<bool>(GL_BLEND);
  const auto multisample_enabled = gl_context->getAttr<bool>(GL_MULTISAMPLE);
  const auto bound_fbo = gl_context->getBoundFramebuffer();

  ScopeGuard const unbind_and_disable = [&] {
    gl_context->setEnabled(GL_BLEND, blend_enabled);
    gl_context->setEnabled(GL_MULTISAMPLE, multisample_enabled);
    gl_context->bindMaterial(nullptr);
    gl_context->bindFramebuffer(bound_fbo);
  };

  gl_context->disable(GL_BLEND);
  gl_context->disable(GL_MULTISAMPLE);
  gl_context->bindFramebuffer(separate_multisample_fbo_.get());
  gl_context->clearAttachmentsToZero();
  gl_context->bindMaterial(separate_multisample_material_.get());
  separate_multisample_material_->setUniformAttribute<std::array<float, 2>>(
      "VIEWPORT_SCALING", viewport_scaling);
  separate_multisample_material_->setSamplerAttribute("colorTex", *input_texture);

  gl_context->drawFullscreenQuad();
}

void QueryRenderSMAAPass::runPass(uint32_t viewport_width,
                                  uint32_t viewport_height,
                                  const DeviceContext& device_ctx,
                                  GfxDriver::Framebuffer* input_fbo,
                                  GfxDriver::Framebuffer* output_fbo,
                                  const bool clear_output_fbo) {
  if (!initialized_) {
    initializeResources(viewport_width, viewport_height);
    CHECK(initialized_);
  }

  CHECK(input_fbo && output_fbo);

  GLRENDERER_PROFILE_GL(renderer->getProfiler(), "QueryRenderSMAAPass::runPass");

  RUNTIME_EX_ASSERT(
      input_fbo->getNumSamples() == num_samples_ || input_fbo->getNumSamples() == 1,
      "SMAA Anti-aliasing is currently configured for " + std::to_string(num_samples_) +
          " samples per-pixel, but the input framebuffer has " +
          std::to_string(input_fbo->getNumSamples()) + " samples.");

  bool do_multisample = (input_fbo->getNumSamples() > 1);

  RUNTIME_EX_ASSERT(output_fbo->getNumSamples() == 1,
                    "The output framebuffer must be 1 sample per-pixel when rendering "
                    "SMAA Anti-aliasing. The output fbo has " +
                        std::to_string(output_fbo->getNumSamples()) + " samples.");

  CHECK(device_ctx.getGpuId() == device_ctx_.getGpuId() && input_fbo && output_fbo);

  CHECK(viewport_width <= input_fbo->getWidth() &&
        viewport_width <= output_fbo->getWidth() &&
        viewport_width <= edge_detection_fbo_->getWidth() &&
        viewport_height <= input_fbo->getHeight() &&
        viewport_height <= output_fbo->getHeight() &&
        viewport_height <= edge_detection_fbo_->getHeight())
      << "width: " << viewport_width << ", height: " << viewport_height
      << ", input_fbo: [" << input_fbo->getWidth() << ", " << input_fbo->getHeight()
      << "], output_fbo: [" << output_fbo->getWidth() << ", " << output_fbo->getHeight()
      << "], SMAA fbos: [" << edge_detection_fbo_->getWidth() << ", "
      << edge_detection_fbo_->getHeight() << "]";

  auto input_texture = input_fbo->getAttachmentManager().getAttachmentTexture(
      GfxDriver::Framebuffer::Attachment::kColor0);
  RUNTIME_EX_ASSERT(
      input_texture && input_texture->getResourceType() == ResourceType::kTexture2d,
      "GL Resource at GL_COLOR_ATTACHMENT0 attachment in input framebuffer is not a 2D "
      "texture. It must be a 2D "
      "texture");

  auto output_texture = output_fbo->getAttachmentManager().getAttachmentTexture(
      GfxDriver::Framebuffer::Attachment::kColor0);
  RUNTIME_EX_ASSERT(
      output_texture && output_texture->getResourceType() == ResourceType::kTexture2d,
      "GL Resource at GL_COLOR_ATTACHMENT0 attachment in output framebuffer is not a 2D "
      "texture. It must be a 2D "
      "texture");

  auto fwidth = static_cast<float>(viewport_width);
  auto fheight = static_cast<float>(viewport_height);

  auto full_width = static_cast<float>(edge_detection_texture_->getWidth());
  auto full_height = static_cast<float>(edge_detection_texture_->getHeight());

  std::array<float, 4> viewport_metrics({1.0f / fwidth, 1.0f / fheight, fwidth, fheight});
  std::array<float, 4> full_viewport_metrics(
      {1.0f / full_width, 1.0f / full_height, full_width, full_height});

  std::array<float, 2> viewport_scaling(
      {full_width / viewport_width, full_height / viewport_height});

  auto gl_context = OpenGLContext::getGLFromDevice(device_ctx_);
  const auto curr_enable_blend = gl_context->getAttr<bool>(GL_BLEND);
  const auto curr_enable_depth = gl_context->getAttr<bool>(GL_DEPTH_TEST);
  const auto curr_blend_color = gl_context->getAttrv<float, 4>(GL_BLEND_COLOR);
  const auto curr_blend_eq_rgb = gl_context->getAttr<GLenum>(GL_BLEND_EQUATION_RGB);
  const auto curr_blend_eq_alpha = gl_context->getAttr<GLenum>(GL_BLEND_EQUATION_ALPHA);
  const auto curr_src_blend_rgb = gl_context->getAttr<GLenum>(GL_BLEND_SRC_RGB);
  const auto curr_src_blend_alpha = gl_context->getAttr<GLenum>(GL_BLEND_SRC_ALPHA);
  const auto curr_dst_blend_rgb = gl_context->getAttr<GLenum>(GL_BLEND_DST_RGB);
  const auto curr_dst_blend_alpha = gl_context->getAttr<GLenum>(GL_BLEND_DST_ALPHA);
  const auto curr_output_attachments =
      output_fbo->getAttachmentManager().getEnabledAttachments();

  ScopeGuard const unbind_and_reset = [&] {
    gl_context->bindMaterial(nullptr);
    gl_context->setEnabled(GL_BLEND, curr_enable_blend);
    gl_context->setEnabled(GL_DEPTH_TEST, curr_enable_depth);
    gl_context->setBlendColor(curr_blend_color);
    gl_context->setBlendEquationSeparate(curr_blend_eq_rgb, curr_blend_eq_alpha);
    gl_context->setBlendFuncSeparate(curr_src_blend_rgb,
                                     curr_dst_blend_rgb,
                                     curr_src_blend_alpha,
                                     curr_dst_blend_alpha);
    output_fbo->getAttachmentManager().setEnabledAttachments(curr_output_attachments);
  };

  GfxDriver::DeviceContext::ContextGuard ctx_guard(gl_context, false);

  gl_context->disable(GL_BLEND);
  gl_context->disable(GL_DEPTH_TEST);
  gl_context->setViewport(0, 0, viewport_width, viewport_height);
  gl_context->setBlendColor(0, 0, 0, 0);

  if (do_multisample) {
    gl_context->bindFramebuffer(separate_multisample_fbo_.get());
    separate_multisample_fbo_->activateEnabledAttachmentsForDrawing();
    gl_context->clearAttachmentsToZero();
    gl_context->bindMaterial(separate_multisample_material_.get());
    separate_multisample_material_->setUniformAttribute<std::array<float, 2>>(
        "VIEWPORT_SCALING", viewport_scaling);
    separate_multisample_material_->setSamplerAttribute("colorTex", *input_texture);
    gl_context->drawFullscreenQuad();
    gl_context->bindMaterial(nullptr);
  }

  for (size_t i = 0; i < input_fbo->getNumSamples(); ++i) {
    gl_context->disable(GL_BLEND);
    input_texture =
        (separate_multisample_textures_.size() ? separate_multisample_textures_[i].get()
                                               : input_texture);

    // run the edge detection pass first
    // TODO(croot): use a stencil buffer here to use in
    // the second pass to improve performance a bit
    gl_context->bindFramebuffer(edge_detection_fbo_.get());
    gl_context->clearAttachmentsToZero();

    gl_context->bindMaterial(edge_detection_material_.get());

    edge_detection_material_->setUniformAttribute<std::array<float, 4>>("SMAA_RT_METRICS",
                                                                        viewport_metrics);
    edge_detection_material_->setUniformAttribute<std::array<float, 4>>(
        "FULL_SMAA_RT_METRICS", full_viewport_metrics);
    edge_detection_material_->setUniformAttribute<std::array<float, 2>>(
        "VIEWPORT_SCALING", viewport_scaling);
    edge_detection_material_->setSamplerAttribute("colorTex", *input_texture);

    gl_context->drawFullscreenQuad();

    gl_context->bindMaterial(nullptr);

    // now run the blending weight calculation pass
    gl_context->bindFramebuffer(blending_weight_fbo_.get());
    gl_context->clearAttachmentsToZero();
    gl_context->bindMaterial(blending_weight_material_.get());

    blending_weight_material_->setUniformAttribute<std::array<float, 4>>(
        "SMAA_RT_METRICS", viewport_metrics);
    blending_weight_material_->setUniformAttribute<std::array<float, 4>>(
        "FULL_SMAA_RT_METRICS", full_viewport_metrics);
    blending_weight_material_->setUniformAttribute<std::array<float, 2>>(
        "VIEWPORT_SCALING", viewport_scaling);
    if (do_multisample) {
      blending_weight_material_->setUniformAttribute<std::array<float, 4>>(
          "subsampleIndices", subsample_indices_[i]);
    }
    blending_weight_material_->setSamplerAttribute("edgeTex", *edge_detection_texture_);
    blending_weight_material_->setSamplerAttribute("areaTex", *area_texture_);
    blending_weight_material_->setSamplerAttribute("searchTex", *search_texture_);

    gl_context->drawFullscreenQuad();

    gl_context->bindMaterial(nullptr);

    // now do the neighborhood blend pass
    gl_context->bindFramebuffer(output_fbo);

    // TODO(croot): restore attachments?
    output_fbo->getAttachmentManager().setEnabledAttachments(
        {GfxDriver::Framebuffer::Attachment::kColor0});
    output_fbo->activateEnabledAttachmentsForDrawing();

    gl_context->bindMaterial(neighborhood_blend_material_.get());

    if (i > 0) {
      gl_context->enable(GL_BLEND);
      gl_context->setBlendColor(0, 0, 0, 0.5);
      gl_context->setBlendEquation(GL_FUNC_ADD);
      gl_context->setBlendFunc(GL_CONSTANT_ALPHA, GL_ONE_MINUS_CONSTANT_ALPHA);
    } else {
      if (clear_output_fbo) {
        gl_context->clearAttachmentsToZero();
      } else {
        gl_context->setEnabled(GL_BLEND, curr_enable_blend);
        gl_context->setBlendColor(curr_blend_color);
        gl_context->setBlendEquationSeparate(curr_blend_eq_rgb, curr_blend_eq_alpha);
        gl_context->setBlendFuncSeparate(curr_src_blend_rgb,
                                         curr_dst_blend_rgb,
                                         curr_src_blend_alpha,
                                         curr_dst_blend_alpha);
      }
    }

    neighborhood_blend_material_->setUniformAttribute<std::array<float, 4>>(
        "SMAA_RT_METRICS", viewport_metrics);
    neighborhood_blend_material_->setUniformAttribute<std::array<float, 4>>(
        "FULL_SMAA_RT_METRICS", full_viewport_metrics);
    neighborhood_blend_material_->setUniformAttribute<std::array<float, 2>>(
        "VIEWPORT_SCALING", viewport_scaling);
    neighborhood_blend_material_->setSamplerAttribute("colorTex", *input_texture);
    neighborhood_blend_material_->setSamplerAttribute("blendTex",
                                                      *blending_weight_texture_);

    gl_context->drawFullscreenQuad();

    gl_context->bindMaterial(nullptr);
  }
}

}  // namespace QueryRenderer
