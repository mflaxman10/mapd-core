#include "QueryRenderer/Rendering/QueryRenderSMAAPass.h"

#include <string>
#include <string_view>

#include "GfxDriver/Drivers/GL/OpenGLContext.h"
#include "GfxDriver/Pipeline/Material.h"
#include "GfxDriver/Pipeline/PipelineDescriptor.h"
#include "GfxDriver/Resources/Enums.h"
#include "GfxDriver/Resources/Pipeline.h"
#include "GfxDriver/Resources/ResourceManager.h"
#include "GfxDriver/ShaderCompiler/ShaderManager.h"
#include "QueryRenderer/Rendering/textures/AreaTex.h"
#include "QueryRenderer/Rendering/textures/SearchTex.h"
#include "QueryRenderer/ResourceTracking.h"
#include "Shared/scope.h"

using namespace gl;

using ::gfx::DeviceContext;
using ::gfx::PixelFormat;
using ::gfx::ResourceManager;
using ::gfx::ResourceType;
using ::gfx::SamplerFilterMode;
using ::gfx::SamplerWrapMode;
using ::gfx::TextureSamplerState;
using ::gfx::GL::OpenGLContext;

namespace QueryRenderer {

QueryRenderSMAAPass::GpuData::GpuData(const gfx::DeviceContext& device_ctx)
    : device_ctx_{device_ctx} {}

QueryRenderSMAAPass::GpuData::~GpuData() {
  destroyResources();
}

void QueryRenderSMAAPass::GpuData::prepareRenderTargets(uint32_t width,
                                                        uint32_t height,
                                                        uint32_t num_samples) {
  DeviceContext::ContextGuard ctx_guard(&device_ctx_, false);
  auto& resource_mgr = device_ctx_.getResourceManager();

  // Create or resize edge detect and blend weight FBO
  if (edge_and_weight_fbo_ == nullptr) {
    edge_and_weight_attachment_mgr_.clear();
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
    edge_and_weight_attachment_mgr_.addAttachment(gfx::Framebuffer::Attachment::kColor0,
                                                  edge_detection_texture_.get());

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
    edge_and_weight_attachment_mgr_.addAttachment(gfx::Framebuffer::Attachment::kColor1,
                                                  blending_weight_texture_.get());
    edge_and_weight_fbo_ = resource_mgr.createFramebuffer(
        "SMAA Edge and Weight", edge_and_weight_attachment_mgr_);
  } else {
    edge_and_weight_fbo_->resize(width, height);
  }

  // Create or resize multisample sample separation FBO
  if (num_samples > 1) {
    if (separate_multisample_fbo_ == nullptr) {
      separate_multisample_attachment_mgr_.clear();
      for (size_t i = 0; i < num_samples; ++i) {
        auto ms_tex = resource_mgr.createTexture2d(
            ResourceTrackingString("SMAA Separate MS", i),
            width,
            height,
            PixelFormat::kRGBA8,
            1,
            TextureSamplerState(SamplerFilterMode::kLinear,
                                SamplerFilterMode::kLinear,
                                SamplerWrapMode::kClampEdge,
                                SamplerWrapMode::kClampEdge));
        separate_multisample_textures_.push_back(std::move(ms_tex));
        auto attachment = static_cast<gfx::Framebuffer::Attachment>(
            static_cast<int>(gfx::Framebuffer::Attachment::kColor0) + i);
        separate_multisample_attachment_mgr_.addAttachment(
            attachment, separate_multisample_textures_.back().get());
      }
      separate_multisample_fbo_ = resource_mgr.createFramebuffer(
          "SMAA Separate MS", separate_multisample_attachment_mgr_);
    } else {
      separate_multisample_fbo_->resize(width, height);
    }
  }
}

void QueryRenderSMAAPass::GpuData::destroyResources() {
  DeviceContext::ContextGuard ctx_guard(&device_ctx_, false);
  auto& resource_mgr = device_ctx_.getResourceManager();
  // destroy standalone textures
  if (area_texture_) {
    resource_mgr.destroyTexture2d(std::move(area_texture_));
  }
  if (search_texture_) {
    resource_mgr.destroyTexture2d(std::move(search_texture_));
  }

  // destroy FBOs
  if (edge_and_weight_fbo_) {
    resource_mgr.destroyFramebuffer(std::move(edge_and_weight_fbo_));
  }
  if (separate_multisample_fbo_) {
    resource_mgr.destroyFramebuffer(std::move(separate_multisample_fbo_));
  }

  // destroy FBO textures
  if (edge_detection_texture_) {
    resource_mgr.destroyTexture2d(std::move(edge_detection_texture_));
  }
  if (blending_weight_texture_) {
    resource_mgr.destroyTexture2d(std::move(blending_weight_texture_));
  }
  for (auto& tex : separate_multisample_textures_) {
    resource_mgr.destroyTexture2d(std::move(tex));
  }
  separate_multisample_textures_.clear();

  // destroy materials
  edge_detection_material_ = nullptr;
  blending_weight_material_ = nullptr;
  neighborhood_blend_material_ = nullptr;
  separate_multisample_material_ = nullptr;

  // destroy pipelines
  if (edge_detection_pipeline_) {
    resource_mgr.destroyPipeline(std::move(edge_detection_pipeline_));
  }
  if (blending_weight_pipeline_) {
    resource_mgr.destroyPipeline(std::move(blending_weight_pipeline_));
  }
  if (neighborhood_blend_first_pipeline_) {
    resource_mgr.destroyPipeline(std::move(neighborhood_blend_first_pipeline_));
  }
  if (neighborhood_blend_other_pipeline_) {
    resource_mgr.destroyPipeline(std::move(neighborhood_blend_other_pipeline_));
  }
  if (separate_multisample_pipeline_) {
    resource_mgr.destroyPipeline(std::move(separate_multisample_pipeline_));
  }
}

QueryRenderSMAAPass::QueryRenderSMAAPass(const GlobalRenderContext& global_ctx,
                                         SMAAQualityPreset quality_preset,
                                         SMAAEdgeDetectionType edge_detect_type)
    : global_ctx_{global_ctx}
    , quality_preset_{quality_preset}
    , edge_detect_type_{edge_detect_type}
    , use_predication_{false}
    , use_reprojection_{false}
    , num_samples_{global_ctx.getNumSamples()}
    , initialized_{false} {
  CHECK(num_samples_ == 1 || num_samples_ == 2 || num_samples_ == 4)
      << "SMAA Anti-aliasing is currently only supported for 1, 2, or 4 samples "
         "per-pixel, not "
      << num_samples_ << " samples.";

  if (num_samples_ > 1) {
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
  }

  edge_detection_pipeline_descriptor_ = std::make_unique<gfx::PipelineDescriptor>();
  edge_detection_pipeline_descriptor_->setEnableBlend(false);

  blending_weight_pipeline_descriptor_ = std::make_unique<gfx::PipelineDescriptor>();
  blending_weight_pipeline_descriptor_->setEnableBlend(false);

  neighborhood_blend_first_pipeline_descriptor_ =
      std::make_unique<gfx::PipelineDescriptor>();
  neighborhood_blend_first_pipeline_descriptor_->setEnableBlend(false);

  neighborhood_blend_other_pipeline_descriptor_ =
      std::make_unique<gfx::PipelineDescriptor>();
  neighborhood_blend_other_pipeline_descriptor_->setEnableBlend(true);
  neighborhood_blend_other_pipeline_descriptor_->setBlendColor(0.0f, 0.0f, 0.0f, 0.5f);
  neighborhood_blend_other_pipeline_descriptor_->setBlendFunc(
      gfx::BlendFunc::kConstantAlpha, gfx::BlendFunc::kOneMinusConstantAlpha);

  separate_multisample_pipeline_descriptor_ = std::make_unique<gfx::PipelineDescriptor>();
  separate_multisample_pipeline_descriptor_->setEnableBlend(false);
}

QueryRenderSMAAPass::~QueryRenderSMAAPass() {
  destroyResources();
}

void QueryRenderSMAAPass::initBaseResources() {
  // create shader builders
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

  auto const& shader_mgr = global_ctx_.getGfxContext().getShaderManager();

  constexpr static std::array<std::string_view, 3> edge_detect_type_to_func_name = {
      "SMAALumaEdgeDetection", "SMAAColorEdgeDetection", "SMAADepthEdgeDetection"};
  CHECK_LE(static_cast<int>(edge_detect_type_), 3);

  auto edge_detect_builders = shader_mgr.createBuilderVector(
      {{"Rendering/SMAAPassThru.vert"},
       {"Rendering/SMAAEdgeDetection.frag",
        gfx::ShaderManager::Builder::Requires::kNothing,
        std::string(
            edge_detect_type_to_func_name[static_cast<int>(edge_detect_type_)])}});

  edge_detect_builders[1]->addPreambleString(quality_preset_str);
  if (use_predication_) {
    edge_detect_builders[1]->addPreambleString("#define SMAA_PREDICATION");
  }

  // build the blending weight calculation shader
  auto blend_weight_builders =
      shader_mgr.createBuilderVector({{"Rendering/SMAAPassThru.vert"},
                                      {"Rendering/SMAABlendingWeightCalculation.frag"}});

  blend_weight_builders[1]->addPreambleString(quality_preset_str);

  // build the neighborhood blending shader
  auto blend_builders = shader_mgr.createBuilderVector(
      {{"Rendering/SMAAPassThru.vert"}, {"Rendering/SMAANeighborhoodBlending.frag"}});

  blend_builders[1]->addPreambleString(quality_preset_str);
  if (use_reprojection_) {
    blend_builders[1]->addPreambleString("#define SMAA_REPROJECTION");
  }

  // multisample separation shader
  gfx::ShaderManager::BuilderShPtrVector separate_multisample_builders;
  if (num_samples_ > 1) {
    separate_multisample_builders = shader_mgr.createBuilderVector(
        {{"Rendering/SMAAPassThru.vert"}, {"Rendering/SMAASeparateMultiSample.frag"}});
  }

  //
  // initialize GpuData map, creating the GpuData classes and materials
  //
  auto& root_gpu_data_map = global_ctx_.getRootPerGpuData();
  DeviceContext::ContextGuard ctx_guard(nullptr, false);
  for (auto& root_gpu_data_itr : root_gpu_data_map) {
    auto const& device_ctx = root_gpu_data_itr->getDeviceContext();
    auto [gpu_data_itr, result] =
        gpu_data_map_.try_emplace(device_ctx.getGpuId(), device_ctx);
    CHECK(result) << "Failed to create GpuData for SMAA pass";
    auto& gpu_data = gpu_data_itr->second;

    ctx_guard.activate(&device_ctx);
    auto& resource_mgr = device_ctx.getResourceManager();

    gpu_data.edge_detection_material_ =
        resource_mgr.createMaterial("SMAA Edge Detection", edge_detect_builders);
    gpu_data.blending_weight_material_ =
        resource_mgr.createMaterial("SMAA Blending Weight", blend_weight_builders);
    gpu_data.neighborhood_blend_material_ =
        resource_mgr.createMaterial("SMAA Neighborhood Blend", blend_builders);

    gpu_data.area_texture_ =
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

    gpu_data.search_texture_ =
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
    if (num_samples_ > 1) {
      gpu_data.separate_multisample_material_ =
          resource_mgr.createMaterial("SMAA Separate MS", separate_multisample_builders);
    }

    gpu_data.edge_detection_pipeline_ =
        resource_mgr.createPipeline("SMAA Edge Detection",
                                    edge_detection_pipeline_descriptor_.get(),
                                    gpu_data.edge_detection_material_.get());

    gpu_data.blending_weight_pipeline_ =
        resource_mgr.createPipeline("SMAA Blending Weight",
                                    blending_weight_pipeline_descriptor_.get(),
                                    gpu_data.blending_weight_material_.get());

    gpu_data.neighborhood_blend_first_pipeline_ =
        resource_mgr.createPipeline("SMAA Blending Weight (first pass)",
                                    neighborhood_blend_first_pipeline_descriptor_.get(),
                                    gpu_data.neighborhood_blend_material_.get());

    gpu_data.neighborhood_blend_other_pipeline_ =
        resource_mgr.createPipeline("SMAA Blending Weight (other passes)",
                                    neighborhood_blend_other_pipeline_descriptor_.get(),
                                    gpu_data.neighborhood_blend_material_.get());

    gpu_data.separate_multisample_pipeline_ =
        resource_mgr.createPipeline("SMAA Separate MS",
                                    separate_multisample_pipeline_descriptor_.get(),
                                    gpu_data.separate_multisample_material_.get());
  }

  initialized_ = true;
}

void QueryRenderSMAAPass::destroyResources() {
  ScopeGuard exit_destroy = [this]() {
    if (initialized_) {
      LOG(WARNING) << "QueryRenderSMAAPass failed to destroy";
    }
    initialized_ = false;
  };

  for (auto& gpu_data_itr : gpu_data_map_) {
    gpu_data_itr.second.destroyResources();
  }
  gpu_data_map_.clear();

  edge_detection_pipeline_descriptor_ = nullptr;
  blending_weight_pipeline_descriptor_ = nullptr;
  neighborhood_blend_first_pipeline_descriptor_ = nullptr;
  neighborhood_blend_other_pipeline_descriptor_ = nullptr;
  separate_multisample_pipeline_descriptor_ = nullptr;

  initialized_ = false;
}

void QueryRenderSMAAPass::prepareRenderTargets(uint32_t width, uint32_t height) {
  if (!initialized_) {
    initBaseResources();
    CHECK(initialized_);
  }
  for (auto& gpu_data_itr : gpu_data_map_) {
    gpu_data_itr.second.prepareRenderTargets(width, height, num_samples_);
  }
}
const std::vector<gfx::resource_ptr<gfx::Texture2d>>&
QueryRenderSMAAPass::getSeparateMultisampleTextures(GpuId gpu_id) const {
  return gpu_data_map_.at(gpu_id).separate_multisample_textures_;
}

void QueryRenderSMAAPass::runSeparateMultisamplePass(uint32_t viewport_width,
                                                     uint32_t viewport_height,
                                                     const DeviceContext& device_ctx,
                                                     gfx::Framebuffer* input_fbo) {
  CHECK(initialized_);
  CHECK(input_fbo);
  auto& gpu_data = gpu_data_map_.at(device_ctx.getGpuId());

  auto gl_context = OpenGLContext::getGLFromDevice(device_ctx);

  auto input_texture = input_fbo->getAttachmentManager().getAttachmentTexture(
      gfx::Framebuffer::Attachment::kColor0);
  RUNTIME_EX_ASSERT(
      input_texture && input_texture->getResourceType() == gfx::ResourceType::kTexture2d,
      "Texture attachment in runSeparateMultisamplePass input framebuffer is not a 2D "
      "texture");

  std::array<float, 2> viewport_scaling({1.0f, 1.0f});

  const auto bound_fbo = gl_context->getBoundFramebuffer();

  ScopeGuard const unbind_framebuffer = [&] { gl_context->bindFramebuffer(bound_fbo); };

  ScopeGuard const reset_pipeline = [&] { gl_context->unbindPipeline(); };

  gl_context->bindFramebuffer(gpu_data.separate_multisample_fbo_.get());
  gl_context->clearAttachmentsToZero();

  gpu_data.separate_multisample_material_->setUniformAttribute<std::array<float, 2>>(
      "VIEWPORT_SCALING", viewport_scaling);
  gpu_data.separate_multisample_material_->setSamplerAttribute("colorTex",
                                                               *input_texture);

  gl_context->bindPipeline(*gpu_data.separate_multisample_pipeline_);
  gl_context->drawFullscreenQuad();
}

void QueryRenderSMAAPass::runPass(uint32_t viewport_width,
                                  uint32_t viewport_height,
                                  const DeviceContext& device_ctx,
                                  gfx::Framebuffer* input_fbo,
                                  gfx::Framebuffer* output_fbo,
                                  const bool clear_output_fbo) {
  CHECK(initialized_);
  CHECK(input_fbo && output_fbo);

  auto& gpu_data = gpu_data_map_.at(device_ctx.getGpuId());

  auto input_texture = input_fbo->getAttachmentManager().getAttachmentTexture(
      gfx::Framebuffer::Attachment::kColor0);
  RUNTIME_EX_ASSERT(
      input_texture && input_texture->getResourceType() == ResourceType::kTexture2d,
      "Texture attachment in SMAA::runPass input framebuffer is not a 2D texture");

  auto output_texture = output_fbo->getAttachmentManager().getAttachmentTexture(
      gfx::Framebuffer::Attachment::kColor0);
  RUNTIME_EX_ASSERT(
      output_texture && output_texture->getResourceType() == ResourceType::kTexture2d,
      "Texture attachment in SMAA::runPass output framebuffer is not a 2D texture");

  auto fwidth = static_cast<float>(viewport_width);
  auto fheight = static_cast<float>(viewport_height);

  auto full_width = static_cast<float>(gpu_data.edge_detection_texture_->getWidth());
  auto full_height = static_cast<float>(gpu_data.edge_detection_texture_->getHeight());

  std::array<float, 4> viewport_metrics({1.0f / fwidth, 1.0f / fheight, fwidth, fheight});
  std::array<float, 4> full_viewport_metrics(
      {1.0f / full_width, 1.0f / full_height, full_width, full_height});

  std::array<float, 2> viewport_scaling(
      {full_width / viewport_width, full_height / viewport_height});

  auto gl_context = OpenGLContext::getGLFromDevice(device_ctx);

  const auto curr_output_attachments =
      output_fbo->getAttachmentManager().getEnabledAttachments();

  ScopeGuard const reset_attachments = [&] {
    output_fbo->getAttachmentManager().setEnabledAttachments(curr_output_attachments);
  };

  gfx::DeviceContext::ContextGuard ctx_guard(gl_context, false);

  gl_context->setViewport(0, 0, viewport_width, viewport_height);

  bool do_multisample = input_fbo->getNumSamples() > 1;
  if (do_multisample) {
    runSeparateMultisamplePass(viewport_width, viewport_height, device_ctx, input_fbo);
  }

  for (size_t i = 0; i < input_fbo->getNumSamples(); ++i) {
    gl_context->bindFramebuffer(gpu_data.edge_and_weight_fbo_.get());
    gpu_data.edge_and_weight_attachment_mgr_.enableAllAttachments();
    gpu_data.edge_and_weight_fbo_->activateEnabledAttachmentsForDrawing();
    gl_context->clearAttachmentsToZero();
    {
      ScopeGuard reset_pipeline = [&] { gl_context->unbindPipeline(); };

      input_texture = (gpu_data.separate_multisample_textures_.size()
                           ? gpu_data.separate_multisample_textures_[i].get()
                           : input_texture);

      auto& edge_detection_material = gpu_data.edge_detection_material_;
      edge_detection_material->setUniformAttribute<std::array<float, 4>>(
          "SMAA_RT_METRICS", viewport_metrics);
      edge_detection_material->setUniformAttribute<std::array<float, 4>>(
          "FULL_SMAA_RT_METRICS", full_viewport_metrics);
      edge_detection_material->setUniformAttribute<std::array<float, 2>>(
          "VIEWPORT_SCALING", viewport_scaling);
      edge_detection_material->setSamplerAttribute("colorTex", *input_texture);

      gl_context->bindPipeline(*gpu_data.edge_detection_pipeline_);
      gl_context->drawFullscreenQuad();
    }

    // Ensure the edge detect pass is dispatched before submitting the blend weight draw
    gl_context->flush();

    {
      ScopeGuard reset_pipeline = [&] { gl_context->unbindPipeline(); };

      auto& blending_weight_material = gpu_data.blending_weight_material_;
      blending_weight_material->setUniformAttribute<std::array<float, 4>>(
          "SMAA_RT_METRICS", viewport_metrics);
      blending_weight_material->setUniformAttribute<std::array<float, 4>>(
          "FULL_SMAA_RT_METRICS", full_viewport_metrics);
      blending_weight_material->setUniformAttribute<std::array<float, 2>>(
          "VIEWPORT_SCALING", viewport_scaling);
      if (do_multisample) {
        blending_weight_material->setUniformAttribute<std::array<float, 4>>(
            "subsampleIndices", subsample_indices_[i]);
      }
      blending_weight_material->setSamplerAttribute("edgeTex",
                                                    *gpu_data.edge_detection_texture_);
      blending_weight_material->setSamplerAttribute("areaTex", *gpu_data.area_texture_);
      blending_weight_material->setSamplerAttribute("searchTex",
                                                    *gpu_data.search_texture_);

      gl_context->bindPipeline(*gpu_data.blending_weight_pipeline_);
      gl_context->drawFullscreenQuad();
    }

    {
      ScopeGuard reset_pipeline = [&] { gl_context->unbindPipeline(); };

      // now do the neighborhood blend pass
      gl_context->bindFramebuffer(output_fbo);

      // TODO(croot): restore attachments?
      output_fbo->getAttachmentManager().setEnabledAttachments(
          {gfx::Framebuffer::Attachment::kColor0});
      output_fbo->activateEnabledAttachmentsForDrawing();

      if (i == 0 && clear_output_fbo) {
        gl_context->clearAttachmentsToZero();
      }

      auto& neighborhood_blend_material = gpu_data.neighborhood_blend_material_;
      neighborhood_blend_material->setUniformAttribute<std::array<float, 4>>(
          "SMAA_RT_METRICS", viewport_metrics);
      neighborhood_blend_material->setUniformAttribute<std::array<float, 4>>(
          "FULL_SMAA_RT_METRICS", full_viewport_metrics);
      neighborhood_blend_material->setUniformAttribute<std::array<float, 2>>(
          "VIEWPORT_SCALING", viewport_scaling);
      neighborhood_blend_material->setSamplerAttribute("colorTex", *input_texture);
      neighborhood_blend_material->setSamplerAttribute(
          "blendTex", *gpu_data.blending_weight_texture_);

      if (i == 0) {
        gl_context->bindPipeline(*gpu_data.neighborhood_blend_first_pipeline_);
      } else {
        gl_context->bindPipeline(*gpu_data.neighborhood_blend_other_pipeline_);
      }

      gl_context->drawFullscreenQuad();
    }
  }
}

}  // namespace QueryRenderer
