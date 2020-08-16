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
#include "QueryRenderer/Scales/ScaleAccumRender.h"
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

RenderAccumStats AccumRenderer::runExtentsPass(const gfx::DeviceContext& device_context,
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
  RenderAccumStats stats(extents);

#if 0
  std::cerr << "CROOT - the extents - min: " << stats.min << ", max: " << stats.max << ", allCnt: " << stats.count
            << ", numAccumPixels: " << stats.numpixels << ", mean: " << stats.avg << ", stdDev cnt: " << stats.sqdiffsum
            << ", variance: " << stats.variance << ", std dev: " << stats.stddev << std::endl;
#endif

  return stats;
}

void AccumRenderer::render(ScaleAccumRender& scale,
                           const gfx::DeviceContext& device_context,
                           QueryFramebuffer& framebuffer,
                           const uint32_t width,
                           const uint32_t height,
                           const Texture2dArray* comp_texture_array) {
  auto gpu_id = device_context.getGpuId();

  auto fbo = framebuffer.getFramebuffer();
  CHECK(fbo != nullptr);

  auto gl_context = OpenGLContext::getGLFromDevice(device_context);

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

  auto& accumulator_texture_array = scale.getTextureArrayRef(gpu_id);

  if (scale.getType() == AccumulatorType::kDensity &&
      (scale.doFindMinDensity() || scale.doFindMaxDensity() || scale.doFindStdDev())) {
    // there should only be 1 accumulation texture when the accumulation
    // type is DENSITY

    auto& global_gpu_data = global_ctx_.getGpuDataFromIndex(gpu_id);

    // Get the extents from the texture pools. This involves building a shader
    // and running a full-screen pass.
    RenderAccumStats accum_stats;
    extent_texture = global_gpu_data.getAccumTxPool().acquireExtentsTexture();
    CHECK(extent_texture);
    if (comp_texture_array) {  // compositor texture array
      CHECK_GE(comp_texture_array->getDepth(), 1u) << "GpuId: " << gpu_id;
      accum_stats = runExtentsPass(device_context,
                                   global_gpu_data.getAccumExtentsPipelines(),
                                   extent_texture,
                                   nullptr,
                                   comp_texture_array,
                                   scale.doFindStdDev(),
                                   width,
                                   height);
    } else {
      CHECK_EQ(accumulator_texture_array.size(), 1u) << "GpuId: " << gpu_id;
      accum_stats = runExtentsPass(device_context,
                                   global_gpu_data.getAccumExtentsPipelines(),
                                   extent_texture,
                                   accumulator_texture_array[0],
                                   nullptr,
                                   scale.doFindStdDev(),
                                   width,
                                   height);
    }
    scale.setAccumStats(accum_stats);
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
    accum_material_ptr = scale.get2ndPassMaterialArray(gpu_id);
  } else {
    accum_material_ptr = scale.get2ndPassMaterialSingle(gpu_id);
  }
  accum_material_ptr->clearResourceBindingCache();

  if (comp_texture_array) {
    accum_material_ptr->setImageLoadStoreAttribute("inTxArrayPixelCounter",
                                                   *comp_texture_array);
  } else {
    accum_material_ptr->setImageLoadStoreAttribute("inTxPixelCounter",
                                                   accumulator_texture_array);
  }

  if (scale.doFindMinDensity() || scale.doFindMaxDensity() || scale.doFindStdDev()) {
    CHECK(extent_texture);
    accum_material_ptr->setSamplerAttribute("densityExtents", *extent_texture);
  }

  bool use_domain, use_range;
  switch (scale.getType()) {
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
      THROW_RUNTIME_EX("Accumulator type " + to_string(scale.getType()) +
                       " is currently unsupported for rendering");
  }

  scale.getParentScale().bindUniforms(*accum_material_ptr,
                                      "_ACCUMULATION",  // TODO(croot): expose as global
                                      use_domain,
                                      use_range,
                                      false,
                                      nullptr);

  accum_material_ptr->setUniformAttribute<uint32_t>("minDensity", scale.getMinDensity());
  accum_material_ptr->setUniformAttribute<uint32_t>("maxDensity", scale.getMaxDensity());
  accum_material_ptr->setUniformAttribute<float>(
      "minStdDev", static_cast<float>(scale.getNumMinStdDev()));
  accum_material_ptr->setUniformAttribute<float>(
      "maxStdDev", static_cast<float>(scale.getNumMaxStdDev()));

  scale.getParentScale().bindAccumulatorColors(*accum_material_ptr, "inColors");

  if (comp_texture_array) {
    gl_context->bindPipeline(*scale.getPipelineArray(gpu_id));
  } else {
    gl_context->bindPipeline(*scale.getPipelineSingle(gpu_id));
  }

  gl_context->drawFullscreenQuad();
}

}  // namespace QueryRenderer
