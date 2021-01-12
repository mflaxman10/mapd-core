#include "QueryRenderer/Rendering/AccumRenderer.h"

#include <limits>

#include <boost/algorithm/string/join.hpp>
#include <boost/algorithm/string/replace.hpp>

#include "GfxDriver/Drivers/GL/OpenGLContext.h"
#include "GfxDriver/Pipeline/Material.h"
#include "GfxDriver/Pipeline/PipelineDescriptor.h"
#include "GfxDriver/RenderLogger.h"
#include "GfxDriver/Resources/Enums.h"
#include "GfxDriver/Resources/Pipeline.h"
#include "QueryRenderer/Data/Types.h"
#include "QueryRenderer/GlobalRenderContext.h"
#include "QueryRenderer/PerGpuData.h"
#include "QueryRenderer/QueryRendererContext.h"
#include "QueryRenderer/Rendering/QueryFramebuffer.h"
#include "QueryRenderer/Rendering/QueryRenderCompositor.h"
#include "QueryRenderer/Rendering/RenderAccumStats.h"
#include "QueryRenderer/Scales/BaseScale.h"
#include "QueryRenderer/Scales/BaseScaleRef.h"
#include "QueryRenderer/Scales/ScaleAccumRenderState.h"
#include "QueryRenderer/Scales/ScaleAccumState.h"
#include "QueryRenderer/Scales/Utils.h"
#include "QueryRenderer/Utils/StringUtils.h"
#include "Shared/scope.h"

namespace QueryRenderer {

using ::gfx::DeviceContext;
using ::gfx::Framebuffer;
using ::gfx::ShaderManager;
using ::gfx::ShaderStage;
using ::gfx::Texture2d;
using ::gfx::Texture2dArray;
using ::gfx::TypeGLSLShPtr;
using ::gfx::GL::OpenGLContext;

RenderAccumStatsUqPtr AccumRenderer::runExtentsPass(
    const gfx::DeviceContext& device_context,
    const AccumExtentsPipelines& pipelines,
    Texture2d* extent_texture,
    const Texture2d* texture,
    const Texture2dArray* texture_array,
    bool do_calc_std_dev,
    const uint32_t width,
    const uint32_t height) {
  auto gl_context = OpenGLContext::getGLFromDevice(device_context);
  CHECK(texture || texture_array) << "runExtentsPass requires a texture or texture array";
  {
    // flushing to make sure all commands from the previous passes are complete
    // to ensure that the accumulation buffers are updated properly
    gl_context->flush();

    ScopeGuard reset_pipeline = [&] { gl_context->unbindPipeline(); };

    static constexpr std::array<uint32_t, 6> init_extents(
        {std::numeric_limits<uint32_t>::max(),
         std::numeric_limits<uint32_t>::min(),
         0,
         0,
         0,
         0});

    extent_texture->setPixels(5, 1, gfx::PixelFormat::kR32UI, init_extents.data());

    int index = texture ? AccumExtentsPipelines::kSingle : AccumExtentsPipelines::kArray;
    pipelines.extents_materials[index]->clearResourceBindingCache();
    if (texture) {
      pipelines.extents_materials[index]->setSamplerAttribute("inTxPixelCounter",
                                                              *texture);
    } else {  // texture_array
      pipelines.extents_materials[index]->setSamplerAttribute("inTxArrayPixelCounter",
                                                              *texture_array);
    }
    pipelines.extents_materials[index]->setImageLoadStoreAttribute("inExtents",
                                                                   *extent_texture);
    gl_context->bindPipeline(*pipelines.extents_pipelines[index]);

    gl_context->drawFullscreenQuad();
  }

  if (do_calc_std_dev) {
    // flushing to make sure all commands from the above extents pass complete
    // as we're using the extents texture here.
    gl_context->flush();

    ScopeGuard reset_pipeline = [&] { gl_context->unbindPipeline(); };

    int index = texture ? AccumExtentsPipelines::kSingle : AccumExtentsPipelines::kArray;
    pipelines.std_dev_materials[index]->clearResourceBindingCache();
    if (texture) {
      pipelines.std_dev_materials[index]->setImageLoadStoreAttribute("inExtents",
                                                                     *extent_texture);
      pipelines.std_dev_materials[index]->setSamplerAttribute("inTxPixelCounter",
                                                              *texture);
      gl_context->bindPipeline(*pipelines.std_dev_pipelines[index]);
    } else {  // texture_array
      pipelines.std_dev_materials[index]->setImageLoadStoreAttribute("inExtents",
                                                                     *extent_texture);
      pipelines.std_dev_materials[index]->setSamplerAttribute("inTxArrayPixelCounter",
                                                              *texture_array);
      gl_context->bindPipeline(*pipelines.std_dev_pipelines[index]);
    }

    gl_context->drawFullscreenQuad();
  }

  std::array<unsigned int, 5> extents({0, 0, 0, 0, 0});
  extent_texture->getPixels(5,
                            1,
                            gfx::PixelFormat::kR32UI,
                            extents.data(),
                            sizeof(unsigned int) * extents.size());

  return std::make_unique<RenderAccumStats>(extents);
}

void AccumRenderer::render(ScaleAccumRenderState& scale_accum_render_state,
                           const gfx::DeviceContext& device_context,
                           QueryFramebuffer& framebuffer,
                           const uint32_t width,
                           const uint32_t height,
                           const bool do_clear_framebuffer,
                           const Texture2dArray* comp_texture_array) {
  RENDER_LOG_SCOPE();

  auto gpu_id = device_context.getGpuId();
  auto fbo = framebuffer.getFramebuffer();
  CHECK(fbo != nullptr);
  auto gl_context = OpenGLContext::getGLFromDevice(device_context);

  // Functionality moved from MultiGpuCompositor
  // This will be removable once CommandLists/RenderPasses are integrated
  auto* restore_fbo = gl_context->getBoundFramebuffer();
  ScopeGuard restore_framebuffer = [&]() { gl_context->bindFramebuffer(restore_fbo); };
  gl_context->bindFramebuffer(fbo);
  if (do_clear_framebuffer) {
    device_context.clearAttachmentsToZero();
  }
  ///

  Texture2d* extent_texture = nullptr;

  // the 2nd pass of the accumulation, when using 1 gpu, does not
  // do anything with the ids, or in other words GL_COLOR_ATTACHMENT1 of
  // the fbo, so disable it.
  auto& attachment_mgr = fbo->getAttachmentManager();
  auto attachment_state = attachment_mgr.getEnabledAttachments();
  ScopeGuard reset_fbo_attachments = [&] {
    attachment_mgr.setEnabledAttachments(attachment_state);
  };

  attachment_mgr.disableAttachments({Framebuffer::Attachment::kColor1,
                                     Framebuffer::Attachment::kColor2,
                                     Framebuffer::Attachment::kColor3});

  fbo->activateEnabledAttachmentsForDrawing();

  auto& accumulator_texture_array = scale_accum_render_state.getTextureArrayRef(gpu_id);

  if (scale_accum_render_state.getAccumulatorType() == AccumulatorType::kDensity &&
      (scale_accum_render_state.getDoFindMinDensity() ||
       scale_accum_render_state.getDoFindMaxDensity() ||
       scale_accum_render_state.getDoFindStdDev())) {
    // there should only be 1 accumulation texture when the accumulation
    // type is DENSITY

    auto& global_gpu_data = global_ctx_.getGpuDataFromIndex(gpu_id);

    // Get the extents from the texture pools. This involves building a shader
    // and running a full-screen pass.
    RenderAccumStatsUqPtr accum_stats;
    extent_texture = global_gpu_data.getAccumTxPool().acquireExtentsTexture();
    CHECK(extent_texture);
    if (comp_texture_array) {  // compositor texture array
      CHECK_GE(comp_texture_array->getDepth(), 1u) << "GpuId: " << gpu_id;
      accum_stats = runExtentsPass(device_context,
                                   global_gpu_data.getAccumExtentsPipelines(),
                                   extent_texture,
                                   nullptr,
                                   comp_texture_array,
                                   scale_accum_render_state.getDoFindStdDev(),
                                   width,
                                   height);
    } else {
      CHECK_EQ(accumulator_texture_array.size(), 1u) << "GpuId: " << gpu_id;
      accum_stats = runExtentsPass(device_context,
                                   global_gpu_data.getAccumExtentsPipelines(),
                                   extent_texture,
                                   accumulator_texture_array[0],
                                   nullptr,
                                   scale_accum_render_state.getDoFindStdDev(),
                                   width,
                                   height);
    }
    scale_accum_render_state.setAccumStats(std::move(accum_stats));
  }

  // make sure the command buffer is flushed to ensure all previous commands are
  // buffered first

  gl_context->flush();

  ScopeGuard const release_texture = [&] {
    if (extent_texture) {
      global_ctx_.getGpuDataFromIndex(gpu_id).getAccumTxPool().releaseExtentsTexture(
          extent_texture);
    }
  };

  ScopeGuard reset_pipeline = [&] { gl_context->unbindPipeline(); };

  gfx::Material* accum_material_ptr = nullptr;
  if (comp_texture_array) {
    accum_material_ptr = scale_accum_render_state.get2ndPassMaterialArray(gpu_id);
  } else {
    accum_material_ptr = scale_accum_render_state.get2ndPassMaterialSingle(gpu_id);
  }
  accum_material_ptr->clearResourceBindingCache();

  if (comp_texture_array) {
    accum_material_ptr->setImageLoadStoreAttribute("inTxArrayPixelCounter",
                                                   *comp_texture_array);
  } else {
    accum_material_ptr->setImageLoadStoreAttribute("inTxPixelCounter",
                                                   accumulator_texture_array);
  }

  if (scale_accum_render_state.getDoFindMinDensity() ||
      scale_accum_render_state.getDoFindMaxDensity() ||
      scale_accum_render_state.getDoFindStdDev()) {
    CHECK(extent_texture);
    accum_material_ptr->setSamplerAttribute("densityExtents", *extent_texture);
  }

  bool use_domain, use_range;
  switch (scale_accum_render_state.getAccumulatorType()) {
    case AccumulatorType::kMin:
    case AccumulatorType::kMax:
    case AccumulatorType::kBlend:
      use_domain = false;
      use_range = false;
      break;
    case AccumulatorType::kDensity:
    case AccumulatorType::kPct:
      use_domain = true;
      use_range = true;
      break;
    default:
      THROW_RUNTIME_EX("Accumulator type " +
                       to_string(scale_accum_render_state.getAccumulatorType()) +
                       " is currently unsupported for rendering");
  }

  scale_accum_render_state.getParentScale().bindUniforms(
      *accum_material_ptr,
      "_ACCUMULATION",  // TODO(croot): expose as global
      use_domain,
      use_range,
      false,
      nullptr);

  accum_material_ptr->setUniformAttribute<uint32_t>(
      "minDensity", scale_accum_render_state.getMinDensity());
  accum_material_ptr->setUniformAttribute<uint32_t>(
      "maxDensity", scale_accum_render_state.getMaxDensity());
  accum_material_ptr->setUniformAttribute<float>(
      "minStdDev", static_cast<float>(scale_accum_render_state.getNumMinStdDev()));
  accum_material_ptr->setUniformAttribute<float>(
      "maxStdDev", static_cast<float>(scale_accum_render_state.getNumMaxStdDev()));

  scale_accum_render_state.getParentScale().bindAccumulatorColors(*accum_material_ptr,
                                                                  "inColors");

  if (comp_texture_array) {
    gl_context->bindPipeline(*scale_accum_render_state.getPipelineArray(gpu_id));
  } else {
    gl_context->bindPipeline(*scale_accum_render_state.getPipelineSingle(gpu_id));
  }

  gl_context->drawFullscreenQuad();
}

}  // namespace QueryRenderer
