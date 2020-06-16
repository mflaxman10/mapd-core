
#include "QueryRenderer/Rendering/GL/GLMultiGpuCompositor.h"

#include "CudaMgr/CudaMgr.h"
#include "GfxDriver/DeviceContext.h"
#include "GfxDriver/Drivers/GL/OpenGLContext.h"
#include "GfxDriver/Pipeline/PipelineDescriptor.h"
#include "GfxDriver/Resources/Pipeline.h"
#include "GfxDriver/ShaderCompiler/ShaderManager.h"
#include "QueryRenderer/GlobalRenderContext.h"
#include "QueryRenderer/QueryRenderer.h"
#include "QueryRenderer/QueryRendererContext.h"
#include "QueryRenderer/Rendering/SeparateMultiSamplesPass.h"
#include "QueryRenderer/ResourceTracking.h"
#include "QueryRenderer/Scales/ScaleAccumRender.h"
#include "Shared/Logger.h"
#include "Shared/scope.h"

// TODO(scb) Use a header with defines for selection and make it sharable with the shader
// and standard compositor which uses the same selection method
constexpr int COMP_FUNC_COLOR_SELECTOR = 0;
constexpr int COMP_FUNC_ID_SELECTOR = 1;

namespace QueryRenderer {

GLMultiGpuCompositor::GLMultiGpuCompositor(const GlobalRenderContext& global_context,
                                           const CudaMgr_Namespace::CudaMgr* cuda_mgr,
                                           const bool use_last_gpu)
    : global_context_{global_context}
    , cuda_mgr_{cuda_mgr}
    , comp_device_ctx_{global_context
                           .getGpuData(use_last_gpu ? global_context.getLastGpuId()
                                                    : global_context.getStartGpuId())
                           .getDeviceContext()}
    , start_gpu_id_{global_context.getStartGpuId()}
    , num_samples_{global_context_.getNumSamples()}
    , used_texture_array_bitmap_{0u}
    , width_{0}
    , height_{0} {
  LOG(INFO) << "Multi-GPU compositor using GPU " << comp_device_ctx_.getGpuId();
  framebuffer_ = std::make_unique<QueryFramebuffer>(
      comp_device_ctx_, true, false, false, num_samples_);
  initMaterialResources();
  initPipelines();
}

GLMultiGpuCompositor::~GLMultiGpuCompositor() {
  // Transfer contexts must be destroyed before destroying the texture arrays
  // to ensure cuda graphics resources are disconnected first
  rgba_transfer_ctx_ = nullptr;
  id_transfer_ctx_ = nullptr;
  accum_transfer_ctx_ = nullptr;
  destroyTextureArrays();
  destroyPipelines();
}

const gfx::DeviceContext& GLMultiGpuCompositor::getDeviceContext() const {
  return comp_device_ctx_;
}

QueryFramebuffer& GLMultiGpuCompositor::getFramebuffer() {
  CHECK(framebuffer_);
  return *framebuffer_;
}

void GLMultiGpuCompositor::destroyTextureArrays() {
  gpu_id_to_texture_array_index_map_.clear();
  gfx::DeviceContext::ContextGuard ctx_guard(&comp_device_ctx_);

  auto& resource_mgr = comp_device_ctx_.getResourceManager();

  for (auto& rgba_texture_array : rgba_texture_arrays_) {
    resource_mgr.destroyTexture2dArray(std::move(rgba_texture_array));
  }
  rgba_texture_arrays_.resize(0);

  if (id1A_texture_array_) {
    resource_mgr.destroyTexture2dArray(std::move(id1A_texture_array_));
  }
  if (id1B_texture_array_) {
    resource_mgr.destroyTexture2dArray(std::move(id1B_texture_array_));
  }
  if (id2_texture_array_) {
    resource_mgr.destroyTexture2dArray(std::move(id2_texture_array_));
  }

  if (accumulation_texture_array_) {
    resource_mgr.destroyTexture2dArray(std::move(accumulation_texture_array_));
  }
  if (accumulation_copy_texture_array_) {
    resource_mgr.destroyTexture2dArray(std::move(accumulation_copy_texture_array_));
  }
}

void GLMultiGpuCompositor::prepareRenderTargets(
    uint32_t width,
    uint32_t height,
    const QueryRendererContext& render_context,
    const std::set<GpuId>& used_gpus) {
  // check if all used_gpus have been registered
  bool did_used_gpus_change = false;
  for (auto id : used_gpus) {
    if (registered_gpus_.find(id) == registered_gpus_.end()) {
      did_used_gpus_change = true;
      break;
    }
  }

  // Check if we need to grow the accumulation texture arrays
  auto required_accum_textures = render_context.getNumRequiredAccumulatorTextures();
  auto current_accum_textures =
      accumulation_texture_array_ ? accumulation_texture_array_->getDepth() : size_t(0);
  bool did_accum_texture_count_change = current_accum_textures < required_accum_textures;

  // Check for render target size change
  bool did_render_target_size_change = (width_ != width) || (height_ != height);

  // TODO(scb): Accumulation resource management is currently integrated with
  // non-accumulation resource management. Since accumulation texture counts change
  // more frequently than other resources it would be more efficient to handle them
  // independent of the base rgba and id resources
  if (did_used_gpus_change || (did_render_target_size_change) ||
      did_accum_texture_count_change) {
    rgba_transfer_ctx_ = nullptr;
    id_transfer_ctx_ = nullptr;
    accum_transfer_ctx_ = nullptr;

    registered_gpus_ = used_gpus;
    size_t num_gpus = registered_gpus_.size();

    width_ = width;
    height_ = height;

    destroyTextureArrays();

    if (num_gpus > 1) {
      createTextureArrays(num_gpus, render_context.getNumRequiredAccumulatorTextures());

      framebuffer_->resize(width, height);
      for (auto& rgba_texture_array : rgba_texture_arrays_) {
        rgba_texture_array->resize(width, height);
      }
      if (id1A_texture_array_) {
        id1A_texture_array_->resize(width, height);
      }
      if (id1B_texture_array_) {
        id1B_texture_array_->resize(width, height);
      }
      if (id2_texture_array_) {
        id2_texture_array_->resize(width, height);
      }
      initTransferContexts(render_context);
    }
  }
  // fill bitmap
  used_texture_array_bitmap_ = 0u;
  for (auto id : used_gpus) {
    used_texture_array_bitmap_ =
        used_texture_array_bitmap_ | (1u << gpu_id_to_texture_array_index_map_[id]);
  }
}

void GLMultiGpuCompositor::purgeResourceCache() {
  registered_gpus_.clear();
  rgba_transfer_ctx_ = nullptr;
  id_transfer_ctx_ = nullptr;
  accum_transfer_ctx_ = nullptr;
}

static constexpr std::array<FboAttachment, 3> id_attachment_types = {FboAttachment::ID1A,
                                                                     FboAttachment::ID1B,
                                                                     FboAttachment::ID2};
void GLMultiGpuCompositor::initTransferContexts(
    const QueryRendererContext& render_context) {
  bool init_rgba_context = rgba_transfer_ctx_ == nullptr;
  bool init_id_context = render_context.doHitTest() && (id_transfer_ctx_ == nullptr);
  bool init_accum_context = (render_context.getNumRequiredAccumulatorTextures() > 0) &&
                            (accum_transfer_ctx_ == nullptr);
  // Set destination texture arrays
  if (init_rgba_context) {
    rgba_transfer_ctx_ =
        std::make_unique<GLTextureTransferContext>(cuda_mgr_, comp_device_ctx_);
    std::vector<gfx::Texture2dArray*> dest_texture_arrays(num_samples_);
    for (size_t i = 0; i < dest_texture_arrays.size(); ++i) {
      dest_texture_arrays[i] = rgba_texture_arrays_[i].get();
    }
    rgba_transfer_ctx_->setDestinationTextureArrays(std::move(dest_texture_arrays));
  }

  if (init_id_context) {
    id_transfer_ctx_ =
        std::make_unique<GLTextureTransferContext>(cuda_mgr_, comp_device_ctx_);
    id_transfer_ctx_->setDestinationTextureArrays(
        {id1A_texture_array_.get(), id1B_texture_array_.get(), id2_texture_array_.get()});
  }

  if (init_accum_context) {
    accum_transfer_ctx_ =
        std::make_unique<GLTextureTransferContext>(cuda_mgr_, comp_device_ctx_);
    accum_transfer_ctx_->setDestinationTextureArrays(
        {accumulation_copy_texture_array_.get()});
  }

  // Register source devices and source textures
  auto* separate_multisamples_pass = global_context_.getSeparateMultiSamplesPass();
  uint32_t texture_array_index = 0;
  for (auto gpu_id : registered_gpus_) {
    gpu_id_to_texture_array_index_map_[gpu_id] = texture_array_index;

    auto& gpu_data = global_context_.getGpuData(gpu_id);
    if (init_rgba_context) {
      auto const& multisample_textures = separate_multisamples_pass->getTextures(gpu_id);
      std::vector<gfx::Texture2d*> src_textures;
      for (auto const& texture : multisample_textures) {
        src_textures.push_back(texture.get());
      }
      rgba_transfer_ctx_->registerSourceDevice(
          gpu_data, std::move(src_textures), texture_array_index);
    }
    if (init_id_context) {
      auto* src_framebuffer = gpu_data.getAntiAliasingFramebuffer();
      std::vector<gfx::Texture2d*> src_textures(id_attachment_types.size());
      for (size_t i = 0; i < id_attachment_types.size(); ++i) {
        src_textures[i] = src_framebuffer->getTexture2d(id_attachment_types[i]);
      }
      id_transfer_ctx_->registerSourceDevice(
          gpu_data, std::move(src_textures), texture_array_index);
    }
    if (init_accum_context) {
      // source accumulation cuda resources are not cached, so just register
      // the source device with an empty vector
      accum_transfer_ctx_->registerSourceDevice(gpu_data, {}, texture_array_index);
    }
    texture_array_index++;
  }

  if (init_rgba_context) {
    rgba_transfer_ctx_->buildCudaResources(width_, height_);
  }
  if (init_id_context) {
    id_transfer_ctx_->buildCudaResources(width_, height_);
  }
  if (init_accum_context) {
    accum_transfer_ctx_->buildCudaResources(width_, height_);
  }
}

gfx::Texture2dArray* GLMultiGpuCompositor::getAccumulationTextureArrayPtr() {
  return accumulation_texture_array_.get();
}

void GLMultiGpuCompositor::createTextureArrays(uint32_t num_gpus,
                                               uint32_t num_accum_textures) {
  gfx::DeviceContext::ContextGuard ctx_guard(&comp_device_ctx_);

  rgba_texture_arrays_.resize(num_samples_);
  auto& resource_mgr = comp_device_ctx_.getResourceManager();

  for (uint32_t i = 0; i < num_samples_; ++i) {
    rgba_texture_arrays_[i] = resource_mgr.createTexture2dArray(
        ResourceTrackingString("GLQueryRenderCompositor RGBA", i),
        width_,
        height_,
        num_gpus,
        gfx::PixelFormat::kRGBA8,
        1);
  }
  if (framebuffer_->doHitTest()) {
    id1A_texture_array_ = resource_mgr.createTexture2dArray(
        ResourceTrackingString("GLQueryRenderCompositor ID1A"),
        width_,
        height_,
        num_gpus,
        gfx::PixelFormat::kR32UI,
        1);
    id1B_texture_array_ = resource_mgr.createTexture2dArray(
        ResourceTrackingString("GLQueryRenderCompositor ID1B"),
        width_,
        height_,
        num_gpus,
        gfx::PixelFormat::kR32UI,
        1);

    id2_texture_array_ = resource_mgr.createTexture2dArray(
        ResourceTrackingString("GLQueryRenderCompositor ID2"),
        width_,
        height_,
        num_gpus,
        gfx::PixelFormat::kR32I,
        1);
  }
  if (num_accum_textures > 0) {
    accumulation_texture_array_ = resource_mgr.createTexture2dArray(
        ResourceTrackingString("GLQueryRenderCompositor Accum"),
        width_,
        height_,
        num_accum_textures,
        gfx::PixelFormat::kR32UI);
    accumulation_copy_texture_array_ = resource_mgr.createTexture2dArray(
        ResourceTrackingString("GLQueryRenderCompositor Accum Cp"),
        width_,
        height_,
        num_accum_textures,
        gfx::PixelFormat::kR32UI);
  }
}

void GLMultiGpuCompositor::initMaterialResources() {
  auto& shader_mgr = global_context_.getGfxContext().getShaderManager();
  bool do_multisample = (num_samples_ > 1);

  // Select the appropriate fragment shader (multi or single sample)
  std::string frag_template = do_multisample ? "Rendering/MSMultiGpuComposite.frag"
                                             : "Rendering/multiGpuComposite.frag";

  // Create builders for material for standard RGBA and id texture compositing
  auto builders = shader_mgr.createBuilderVector(
      {{"Rendering/fullScreenTriangle.vert"}, frag_template});
  if (do_multisample) {
    builders[1]->replaceFirstTag("numSamples", std::to_string(num_samples_));
  }
  builders[1]->replaceFirstTag("doMultiSample", std::to_string(do_multisample));
  auto caches = shader_mgr.createCacheVector(builders);

  // Create the compositing material
  gfx::DeviceContext::ContextGuard ctx_guard(&comp_device_ctx_);
  compositor_material_ =
      comp_device_ctx_.getResourceManager().createMaterial("Multi GPU Comp", caches);

  // Create builders and material for accumulation compositing pass
  auto accum_builders =
      shader_mgr.createBuilderVector({{"Rendering/fullScreenTriangle.vert"},
                                      {"Rendering/multiGpuCompositeAccumulator.frag"}});
  auto accum_caches = shader_mgr.createCacheVector(accum_builders);

  accumulator_material_ = comp_device_ctx_.getResourceManager().createMaterial(
      "Multi GPU Comp Accum", accum_caches);
}

void GLMultiGpuCompositor::postPassPerGpuCB(const gfx::DeviceContext& src_device_ctx,
                                            QueryFramebuffer& framebuffer,
                                            const QueryRendererContext& render_context,
                                            const int gpu_index,
                                            ScaleAccumRender* accum_render,
                                            const int accumulator_index) {
  auto src_gpu_id = src_device_ctx.getGpuId();
  auto& src_gpu_data = global_context_.getGpuData(src_gpu_id);

  if (accum_render) {
    // Loop over each source texture2d on the source device and copy it
    // into our "copy_texture_array", with the source texture index being
    // the target texture array's array index (depth will match accum texture count).

    // We then run a pass that adds our local copy of the source textures (now in a
    // single texture array), to the values in accumulation_texture_array_. This
    // texture is where we are summing the accumulation values from all the gpus

    // copy the source textures into the copy texture array
    auto& src_textures = accum_render->getTextureArrayRef(src_gpu_id);
    accum_transfer_ctx_->copyTexturesFromDevice(src_gpu_id, src_textures);

    gfx::DeviceContext::ContextGuard ctx_guard(&comp_device_ctx_, true);
    auto gl_context = gfx::GL::OpenGLContext::getGLFromDevice(comp_device_ctx_);

    ScopeGuard const reset_pipeline = [&] { gl_context->unbindPipeline(); };

    // deactivate writing to the id/depth buffers - do that by disabling hit/depth
    // on the fbo before binding
    const auto curr_hit_test = framebuffer_->doHitTest();
    const auto curr_depth_test = framebuffer_->doDepthTest();

    ScopeGuard const reset_framebuffer = [&] {
      framebuffer_->setHitTest(curr_hit_test);
      framebuffer_->setDepthTest(curr_depth_test);
    };

    framebuffer_->setHitTest(false);
    framebuffer_->setDepthTest(false);

    framebuffer_->bind();

    accumulator_material_->setSamplerAttribute("accumulatorSampler",
                                               *accumulation_copy_texture_array_);
    accumulator_material_->setImageLoadStoreAttribute("inTxPixelCounter",
                                                      *accumulation_texture_array_);
    accumulator_material_->setUniformAttribute("numAccumTextures",
                                               static_cast<int32_t>(src_textures.size()));

    gl_context->setViewport(0, 0, render_context.getWidth(), render_context.getHeight());

    gl_context->bindPipeline(*accumulator_pipeline_);
    gl_context->drawFullscreenQuad();
  } else {
    if (num_samples_ > 1) {
      global_context_.getSeparateMultiSamplesPass()->runPass(
          render_context.getWidth(),
          render_context.getHeight(),
          src_device_ctx,
          framebuffer.getFramebuffer());

      rgba_transfer_ctx_->copyTexturesFromDevice(src_gpu_id);
    } else {
      // TODO(scb): Fix rendering without multi-sampling
      CHECK(false) << "Disabling multi-sampling is not supported";
    }
  }

  if (render_context.doHitTest()) {
    CHECK(id_transfer_ctx_);
    auto aaFbo = src_gpu_data.getAntiAliasingFramebuffer();
    framebuffer.copyToFramebuffer(*(aaFbo), 0, 0, width_, height_, false, true, false);

    id_transfer_ctx_->copyTexturesFromDevice(src_gpu_id);
  }
}

void GLMultiGpuCompositor::compositePass(const std::set<GpuId>& render_used_gpus,
                                         const std::set<GpuId>& pass_used_gpus,
                                         const QueryRendererContext& render_context,
                                         const int pass_index,
                                         ScaleAccumRender* accum_renderer) {
  gfx::DeviceContext::ContextGuard ctx_guard(&comp_device_ctx_);

  auto viewport_width = render_context.getWidth();
  auto viewport_height = render_context.getHeight();
  auto do_hit_test = render_context.doHitTest();

  // TODO(scb): these checks are now superfluous
  CHECK_LE(viewport_width, width_);
  CHECK_LE(viewport_height, height_);

  // no hit testing with accumulation
  framebuffer_->setHitTest(accum_renderer ? false : do_hit_test);

  // TODO(croot): when full depth testing is supported, make sure to
  // do setDepthTest(doDepthTest)
  framebuffer_->setDepthTest(false);
  framebuffer_->bind();

  auto gl_context = gfx::GL::OpenGLContext::getGLFromDevice(comp_device_ctx_);
  gl_context->setViewport(0, 0, viewport_width, viewport_height);

  if (pass_index == 0) {
    comp_device_ctx_.clearAttachmentsToZero();
  }

  if (pass_used_gpus.size() > 0) {
    if (accum_renderer) {
      // NOTE: the blend equations should have been set in QueryRenderer
      // gl_context->enable(static_cast<gl::GLenum>(gl::GL_BLEND)); ???
      // @TODO accum render should set this itself?!

      if (!pass_complete_override_cb_) {
        accum_renderer->render(comp_device_ctx_,
                               *framebuffer_,
                               viewport_width,
                               viewport_height,
                               accumulation_texture_array_.get());
      }

      if (!do_hit_test) {
        // can just return at this point
        // TODO(croot): this may need to change at some point if other things need to be
        // rendered with an accumulation Depth? Alternate rendering styles (i.e.
        // stroking?)
        if (pass_complete_override_cb_) {
          pass_complete_override_cb_(render_used_gpus,
                                     pass_used_gpus,
                                     render_context,
                                     pass_index,
                                     accum_renderer);
        }
        return;
      }

      framebuffer_->setHitTest(do_hit_test);
      // TODO(croot): when full depth testing is supported, make sure to
      // do setDepthTest(doDepthTest)
      framebuffer_->setDepthTest(false);
      framebuffer_->bind();
    }

    {
      // scope for this actual render pass
      ScopeGuard reset_pipeline = [&] { gl_context->unbindPipeline(); };

      compositor_material_->setSamplerArrayAttribute("rgbaArraySampler",
                                                     rgba_texture_arrays_);

      compositor_material_->setUniformAttribute(
          "usedIndexRangeStart",
          static_cast<int32_t>(
              gpu_id_to_texture_array_index_map_[*pass_used_gpus.begin()]));

      compositor_material_->setUniformAttribute(
          "usedIndexRangeEnd",
          static_cast<int32_t>(
              gpu_id_to_texture_array_index_map_[*pass_used_gpus.rbegin()]));

      compositor_material_->setUniformAttribute("usedIndexBitmap",
                                                used_texture_array_bitmap_);

      if (do_hit_test) {
        CHECK(id1A_texture_array_->getDepth() == id2_texture_array_->getDepth());
        compositor_material_->setSamplerAttribute("id1AArraySampler",
                                                  *id1A_texture_array_);
        if (id1B_texture_array_) {
          CHECK(id1A_texture_array_->getDepth() == id1B_texture_array_->getDepth());
          compositor_material_->setSamplerAttribute("id1BArraySampler",
                                                    *id1B_texture_array_);
        }
        compositor_material_->setSamplerAttribute("id2ArraySampler", *id2_texture_array_);
        compositor_material_->setUniformAttribute("useIds", static_cast<int32_t>(true));
        compositor_material_->setUniformAttribute(
            "useIdsB",
            (id1B_texture_array_ ? static_cast<int32_t>(true)
                                 : static_cast<int32_t>(false)));
      } else {
        compositor_material_->setUniformAttribute("useIds", static_cast<int32_t>(false));
        compositor_material_->setUniformAttribute("useIdsB", static_cast<int32_t>(false));
      }

      compositor_material_->setUniformAttribute("passIdx", pass_index);

      compositor_material_->setUniformAttribute(
          "functionSelector",
          (accum_renderer ? COMP_FUNC_ID_SELECTOR : COMP_FUNC_COLOR_SELECTOR));

      gl_context->bindPipeline(*compositor_pipeline_);
      gl_context->drawFullscreenQuad();
    }
  }

  if (pass_complete_override_cb_) {
    pass_complete_override_cb_(
        render_used_gpus, pass_used_gpus, render_context, pass_index, accum_renderer);
  }
}

void GLMultiGpuCompositor::render(const QueryRendererContext& ctx,
                                  const std::set<GpuId>& used_gpus,
                                  PassCompleteCBFunc pass_complete_override_cb) {
  ScopeGuard compositeStateHolder = [this] { pass_complete_override_cb_ = nullptr; };

  // store the overide callback
  pass_complete_override_cb_ = pass_complete_override_cb;

  auto per_pass_gpu_cb = [this](auto&&... args) {
    postPassPerGpuCB(std::forward<decltype(args)>(args)...);
  };

  auto pass_complete_cb = [this](auto&&... args) {
    compositePass(std::forward<decltype(args)>(args)...);
  };

  // clear out the accumulation texture if needed
  if (ctx.getNumRequiredAccumulatorTextures()) {
    gfx::DeviceContext::ContextGuard ctx_guard(&comp_device_ctx_, false);
    accumulation_texture_array_->clear(gfx::PixelFormat::kR32UI, nullptr);
  }

  global_context_.getRenderer().renderPasses(
      ctx, used_gpus, per_pass_gpu_cb, pass_complete_cb);
}

void GLMultiGpuCompositor::initPipelines() {
  //
  // pipeline descriptors
  //

  if (!compositor_pipeline_descriptor_) {
    CHECK(!accumulator_pipeline_descriptor_);
    compositor_pipeline_descriptor_ = std::make_unique<gfx::PipelineDescriptor>();
    accumulator_pipeline_descriptor_ = std::make_unique<gfx::PipelineDescriptor>();
    CHECK(compositor_pipeline_descriptor_);
    CHECK(accumulator_pipeline_descriptor_);
  }

  compositor_pipeline_descriptor_->setEnableMultisample(true);

  // accumulator PD default

  //
  // pipelines
  //

  auto gl_context = gfx::GL::OpenGLContext::getGLFromDevice(comp_device_ctx_);

  compositor_pipeline_ = gl_context->getResourceManager().createPipeline(
      "GL multi-comp composite pass",
      compositor_pipeline_descriptor_.get(),
      compositor_material_.get());

  accumulator_pipeline_ = gl_context->getResourceManager().createPipeline(
      "GL multi-comp accumulation pass",
      accumulator_pipeline_descriptor_.get(),
      accumulator_material_.get());
}

void GLMultiGpuCompositor::destroyPipelines() {
  auto gl_context = gfx::GL::OpenGLContext::getGLFromDevice(comp_device_ctx_);

  gl_context->getResourceManager().destroyPipeline(std::move(compositor_pipeline_));
  gl_context->getResourceManager().destroyPipeline(std::move(accumulator_pipeline_));
  compositor_pipeline_descriptor_ = nullptr;
  accumulator_pipeline_descriptor_ = nullptr;
}

}  // namespace QueryRenderer
