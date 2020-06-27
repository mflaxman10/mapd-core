#include "QueryRenderer/Rendering/QueryRenderSMAAPass.h"

#include <string>
#include <string_view>

#include "GfxDriver/DeviceContext.h"
#include "GfxDriver/Pipeline/Material.h"
#include "GfxDriver/Pipeline/PipelineDescriptor.h"
#include "GfxDriver/RenderLogger.h"
#include "GfxDriver/Resources/Enums.h"
#include "GfxDriver/Resources/Pipeline.h"
#include "GfxDriver/Resources/RenderPass.h"
#include "GfxDriver/Resources/ResourceManager.h"
#include "GfxDriver/Resources/Texture2d.h"
#include "GfxDriver/ShaderCompiler/ShaderManager.h"
#include "QueryRenderer/Rendering/QueryFramebuffer.h"
#include "QueryRenderer/Rendering/SeparateMultiSamplesPass.h"
#include "QueryRenderer/Rendering/textures/AreaTex.h"
#include "QueryRenderer/Rendering/textures/SearchTex.h"
#include "QueryRenderer/ResourceTracking.h"
#include "Shared/scope.h"

using ::gfx::DeviceContext;
using ::gfx::PixelFormat;
using ::gfx::ResourceManager;
using ::gfx::ResourceType;
using ::gfx::SamplerFilterMode;
using ::gfx::SamplerWrapMode;
using ::gfx::TextureSamplerState;

namespace QueryRenderer {

QueryRenderSMAAPass::GpuData::GpuData(const gfx::DeviceContext& device_ctx)
    : device_ctx_{device_ctx} {}

QueryRenderSMAAPass::GpuData::~GpuData() {
  destroyResources();
}

void QueryRenderSMAAPass::GpuData::prepareRenderTargets(
    uint32_t width,
    uint32_t height,
    uint32_t num_samples,
    const gfx::AttachmentManager& aa_fb_attachment_mgr) {
  DeviceContext::ContextGuard ctx_guard(&device_ctx_, false);
  auto& resource_mgr = device_ctx_.getResourceManager();

  // Edge and weight RenderPass and Framebuffer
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

    if (edge_and_weight_render_pass_) {
      resource_mgr.destroyRenderPass(std::move(edge_and_weight_render_pass_));
    }

    std::vector<gfx::SubpassDescriptor> subpasses(2);
    subpasses[0].attachments = {gfx::Framebuffer::Attachment::kColor0};
    subpasses[1].attachments = {gfx::Framebuffer::Attachment::kColor1};
    subpasses[1].input_attachments = {gfx::Framebuffer::Attachment::kColor0};
    edge_and_weight_render_pass_ = resource_mgr.createRenderPass(
        "SMAA Edge and Weight", edge_and_weight_attachment_mgr_, subpasses);

    edge_and_weight_fbo_ = resource_mgr.createFramebuffer("SMAA Edge and Weight",
                                                          *edge_and_weight_render_pass_,
                                                          edge_and_weight_attachment_mgr_,
                                                          width,
                                                          height,
                                                          1);
  } else {
    edge_and_weight_fbo_->resize(width, height);
  }

  if (smaa_render_pass_ == nullptr) {
    // Create RenderPass compatible with the Antialiasing Framebuffer
    smaa_render_pass_ =
        resource_mgr.createRenderPass("SMAA main pass",
                                      aa_fb_attachment_mgr,
                                      {{{gfx::Framebuffer::Attachment::kColor0}}});
  }
}

void QueryRenderSMAAPass::GpuData::destroyResources() {
  DeviceContext::ContextGuard ctx_guard(&device_ctx_, false);
  auto& resource_mgr = device_ctx_.getResourceManager();

  // destroy renderpasses
  if (edge_and_weight_render_pass_) {
    resource_mgr.destroyRenderPass(std::move(edge_and_weight_render_pass_));
  }
  if (smaa_render_pass_) {
    resource_mgr.destroyRenderPass(std::move(smaa_render_pass_));
  }

  // destroy standalone textures
  if (area_texture_) {
    resource_mgr.destroyTexture2d(std::move(area_texture_));
  }
  if (search_texture_) {
    resource_mgr.destroyTexture2d(std::move(search_texture_));
  }

  // destroy FBO
  if (edge_and_weight_fbo_) {
    resource_mgr.destroyFramebuffer(std::move(edge_and_weight_fbo_));
  }

  // destroy FBO textures
  if (edge_detection_texture_) {
    resource_mgr.destroyTexture2d(std::move(edge_detection_texture_));
  }
  if (blending_weight_texture_) {
    resource_mgr.destroyTexture2d(std::move(blending_weight_texture_));
  }

  // destroy materials
  edge_detection_material_ = nullptr;
  blending_weight_material_ = nullptr;
  neighborhood_blend_material_ = nullptr;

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
  // TODO: blending_weight_pipeline_descriptor_->setSubpassIndex(1);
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
  auto edge_detect_caches = shader_mgr.createCacheVector(std::move(edge_detect_builders));

  // build the blending weight calculation shader
  auto blend_weight_builders =
      shader_mgr.createBuilderVector({{"Rendering/SMAAPassThru.vert"},
                                      {"Rendering/SMAABlendingWeightCalculation.frag"}});

  blend_weight_builders[1]->addPreambleString(quality_preset_str);
  auto blend_weight_caches =
      shader_mgr.createCacheVector(std::move(blend_weight_builders));

  // build the neighborhood blending shader
  auto blend_builders = shader_mgr.createBuilderVector(
      {{"Rendering/SMAAPassThru.vert"}, {"Rendering/SMAANeighborhoodBlending.frag"}});

  blend_builders[1]->addPreambleString(quality_preset_str);
  if (use_reprojection_) {
    blend_builders[1]->addPreambleString("#define SMAA_REPROJECTION");
  }
  auto blend_caches = shader_mgr.createCacheVector(std::move(blend_builders));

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
        resource_mgr.createMaterial("SMAA Edge Detection", edge_detect_caches);
    gpu_data.blending_weight_material_ =
        resource_mgr.createMaterial("SMAA Blending Weight", blend_weight_caches);
    gpu_data.neighborhood_blend_material_ =
        resource_mgr.createMaterial("SMAA Neighborhood Blend", blend_caches);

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

  initialized_ = false;
}

void QueryRenderSMAAPass::prepareRenderTargets(uint32_t width, uint32_t height) {
  if (!initialized_) {
    initBaseResources();
    CHECK(initialized_);
  }
  for (auto& gpu_data_itr : gpu_data_map_) {
    auto const* aa_framebuffer =
        global_ctx_.getGpuData(gpu_data_itr.second.device_ctx_.getGpuId())
            .getAntiAliasingFramebuffer();
    gpu_data_itr.second.prepareRenderTargets(
        width, height, num_samples_, aa_framebuffer->getAttachmentManager());
  }
}

void QueryRenderSMAAPass::updateViewportUniforms(uint32_t viewport_width,
                                                 uint32_t viewport_height,
                                                 GpuData& gpu_data) {
  auto fwidth = static_cast<float>(viewport_width);
  auto fheight = static_cast<float>(viewport_height);

  auto full_width = static_cast<float>(gpu_data.edge_detection_texture_->getWidth());
  auto full_height = static_cast<float>(gpu_data.edge_detection_texture_->getHeight());

  std::array<float, 4> viewport_metrics({1.0f / fwidth, 1.0f / fheight, fwidth, fheight});
  std::array<float, 4> full_viewport_metrics(
      {1.0f / full_width, 1.0f / full_height, full_width, full_height});

  std::array<float, 2> viewport_scaling(
      {full_width / viewport_width, full_height / viewport_height});

  // edge detection material
  auto& edge_detection_material = gpu_data.edge_detection_material_;
  edge_detection_material->setUniformAttribute<std::array<float, 4>>("SMAA_RT_METRICS",
                                                                     viewport_metrics);
  edge_detection_material->setUniformAttribute<std::array<float, 4>>(
      "FULL_SMAA_RT_METRICS", full_viewport_metrics);
  edge_detection_material->setUniformAttribute<std::array<float, 2>>("VIEWPORT_SCALING",
                                                                     viewport_scaling);

  // blending weight material
  auto& blending_weight_material = gpu_data.blending_weight_material_;
  blending_weight_material->setUniformAttribute<std::array<float, 4>>("SMAA_RT_METRICS",
                                                                      viewport_metrics);
  blending_weight_material->setUniformAttribute<std::array<float, 4>>(
      "FULL_SMAA_RT_METRICS", full_viewport_metrics);
  blending_weight_material->setUniformAttribute<std::array<float, 2>>("VIEWPORT_SCALING",
                                                                      viewport_scaling);

  // neighborhood blending material
  auto& neighborhood_blend_material = gpu_data.neighborhood_blend_material_;
  neighborhood_blend_material->setUniformAttribute<std::array<float, 4>>(
      "SMAA_RT_METRICS", viewport_metrics);
  neighborhood_blend_material->setUniformAttribute<std::array<float, 4>>(
      "FULL_SMAA_RT_METRICS", full_viewport_metrics);
  neighborhood_blend_material->setUniformAttribute<std::array<float, 2>>(
      "VIEWPORT_SCALING", viewport_scaling);
}

namespace smaa_attr_names {
static constexpr std::string_view kEdgeTex{"edgeTex"};
static constexpr std::string_view kAreaTex{"areaTex"};
static constexpr std::string_view kSearchTex{"searchTex"};
static constexpr std::string_view kColorTex{"colorTex"};
static constexpr std::string_view kBlendTex{"blendTex"};
}  // namespace smaa_attr_names

void QueryRenderSMAAPass::runPass(uint32_t viewport_width,
                                  uint32_t viewport_height,
                                  GpuId gpu_id,
                                  gfx::CommandList& cmd_list,
                                  gfx::Framebuffer* input_fbo,
                                  gfx::Framebuffer* output_fbo,
                                  const bool clear_output_fbo) {
  CHECK(initialized_);
  CHECK(input_fbo && output_fbo);

  auto& gpu_data = gpu_data_map_.at(gpu_id);

  RENDER_LOG_SCOPE_P(gpu_id);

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

  const auto curr_output_attachments =
      output_fbo->getAttachmentManager().getEnabledAttachments();

  ScopeGuard const reset_attachments = [&] {
    output_fbo->getAttachmentManager().setEnabledAttachments(curr_output_attachments);
  };

  bool do_multisample = input_fbo->getNumSamples() > 1;
  auto* separate_multisample_pass = global_ctx_.getSeparateMultiSamplesPass();
  if (do_multisample) {
    separate_multisample_pass->runPass(gpu_id, cmd_list, input_fbo);
  }

  // Required to set uniforms
  gfx::DeviceContext::ContextGuard ctx_guard(&gpu_data.device_ctx_, false);

  // Viewport
  updateViewportUniforms(viewport_width, viewport_height, gpu_data);

  for (uint32_t i = 0; i < input_fbo->getNumSamples(); ++i) {
    // Edge detect and weight calc RenderPass
    {
      // Edge detection subpass
      input_texture = do_multisample
                          ? separate_multisample_pass->getTextures(gpu_id)[i].get()
                          : input_texture;
      CHECK(input_texture) << "Failed to get input texture for gpu " << gpu_id
                           << "sample " << i;

      cmd_list.setSamplerAttribute(gpu_data.edge_detection_material_.get(),
                                   smaa_attr_names::kColorTex,
                                   input_texture);

      cmd_list.beginRenderPass(gpu_data.edge_and_weight_render_pass_.get(),
                               gpu_data.edge_and_weight_fbo_.get(),
                               true);
      cmd_list.drawFullscreen(gpu_data.edge_detection_pipeline_.get());

      cmd_list.nextSubpass();

      // Compute blend weights subpass
      auto* blending_weight_material = gpu_data.blending_weight_material_.get();
      if (do_multisample) {
        // Note that this works despite being outside the command list since it doesn't
        // step on anything, it just needs to be set somewhere in the per sample loop
        // prior to the flush().
        blending_weight_material->setUniformAttribute<std::array<float, 4>>(
            "subsampleIndices", subsample_indices_[i]);
      }

      cmd_list.setSamplerAttribute(blending_weight_material,
                                   smaa_attr_names::kEdgeTex,
                                   gpu_data.edge_detection_texture_.get());
      cmd_list.setSamplerAttribute(blending_weight_material,
                                   smaa_attr_names::kAreaTex,
                                   gpu_data.area_texture_.get());
      cmd_list.setSamplerAttribute(blending_weight_material,
                                   smaa_attr_names::kSearchTex,
                                   gpu_data.search_texture_.get());

      cmd_list.drawFullscreen(gpu_data.blending_weight_pipeline_.get());
      cmd_list.endRenderPass();
    }

    // SMAA RenderPass
    {
      cmd_list.beginRenderPass(
          gpu_data.smaa_render_pass_.get(), output_fbo, clear_output_fbo && (i == 0));

      auto* neighborhood_blend_material = gpu_data.neighborhood_blend_material_.get();
      cmd_list.setSamplerAttribute(
          neighborhood_blend_material, smaa_attr_names::kColorTex, input_texture);
      cmd_list.setSamplerAttribute(neighborhood_blend_material,
                                   smaa_attr_names::kBlendTex,
                                   gpu_data.blending_weight_texture_.get());

      if (i == 0) {
        cmd_list.drawFullscreen(gpu_data.neighborhood_blend_first_pipeline_.get());
      } else {
        cmd_list.drawFullscreen(gpu_data.neighborhood_blend_other_pipeline_.get());
      }
      cmd_list.endRenderPass();
    }
    cmd_list.flush();
  }
}

}  // namespace QueryRenderer
