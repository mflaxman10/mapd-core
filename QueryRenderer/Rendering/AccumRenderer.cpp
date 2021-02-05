#include "QueryRenderer/Rendering/AccumRenderer.h"

#include <limits>

#include <boost/algorithm/string/join.hpp>
#include <boost/algorithm/string/replace.hpp>

#include "GfxDriver/DeviceContext.h"
#include "GfxDriver/Pipeline/Material.h"
#include "GfxDriver/Pipeline/PipelineDescriptor.h"
#include "GfxDriver/RenderLogger.h"
#include "GfxDriver/Resources/Enums.h"
#include "GfxDriver/Resources/Pipeline.h"
#include "GfxDriver/Resources/Texture2d.h"
#include "QueryRenderer/Data/Types.h"
#include "QueryRenderer/GlobalRenderContext.h"
#include "QueryRenderer/PerGpuData.h"
#include "QueryRenderer/QueryRendererContext.h"
#include "QueryRenderer/Rendering/QueryFramebuffer.h"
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

RenderAccumStatsUqPtr AccumRenderer::runExtentsPass(
    const gfx::DeviceContext& device_context,
    gfx::Framebuffer& framebuffer,
    const AccumExtentsPipelines& pipelines,
    Texture2d* extent_texture,
    const Texture2dArray* texture_array,
    bool do_calc_std_dev,
    const uint32_t width,
    const uint32_t height) {
  auto const gpu_id = device_context.getGpuId();
  auto& gpu_data = global_ctx_.getGpuData(gpu_id);

  CHECK(texture_array);
  {
    // flushing to make sure all commands from the previous passes are complete
    // to ensure that the accumulation buffers are updated properly
    gpu_data.getCommandList().flush(gfx::CommandList::SubmitType::kGLFlush);

    static constexpr std::array<uint32_t, 6> init_extents(
        {std::numeric_limits<uint32_t>::max(),
         std::numeric_limits<uint32_t>::min(),
         0,
         0,
         0,
         0});

    extent_texture->setPixels(5, 1, gfx::PixelFormat::kR32UI, init_extents.data());

    pipelines.extents_material->clearResourceBindingCache();
    pipelines.extents_material->setSamplerAttribute("inTxArrayPixelCounter",
                                                    *texture_array);
    pipelines.extents_material->setImageLoadStoreAttribute("inExtents", *extent_texture);

    gpu_data.getCommandList()
        .beginRenderPass(gpu_data.getCommonRenderPass(CommonRenderPassType::kColorOnly),
                         framebuffer)
        .drawFullscreen(*pipelines.extents_pipeline)
        .endRenderPass()
        .flush();
  }

  if (do_calc_std_dev) {
    // flushing to make sure all commands from the above extents pass complete
    // as we're using the extents texture here.
    gpu_data.getCommandList().flush(gfx::CommandList::SubmitType::kGLFlush);

    pipelines.std_dev_material->clearResourceBindingCache();
    pipelines.std_dev_material->setImageLoadStoreAttribute("inExtents", *extent_texture);
    pipelines.std_dev_material->setSamplerAttribute("inTxArrayPixelCounter",
                                                    *texture_array);
    gpu_data.getCommandList()
        .beginRenderPass(gpu_data.getCommonRenderPass(CommonRenderPassType::kColorOnly),
                         framebuffer)
        .drawFullscreen(*pipelines.std_dev_pipeline)
        .endRenderPass()
        .flush();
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

  auto& gpu_data = global_ctx_.getGpuData(gpu_id);

  Texture2d* extent_texture = nullptr;

  auto const* texture_array = comp_texture_array
                                  ? comp_texture_array
                                  : scale_accum_render_state.getTextureArray(gpu_id);

  if (scale_accum_render_state.getAccumulatorType() == AccumulatorType::kDensity &&
      (scale_accum_render_state.getDoFindMinDensity() ||
       scale_accum_render_state.getDoFindMaxDensity() ||
       scale_accum_render_state.getDoFindStdDev())) {
    // there should only be 1 accumulation texture when the accumulation
    // type is DENSITY

    auto& global_gpu_data = global_ctx_.getGpuDataFromIndex(gpu_id);

    // Get the extents from the texture pools. This involves building a shader
    // and running a full-screen pass.
    extent_texture = global_gpu_data.getAccumTxPool().acquireExtentsTexture();
    CHECK(extent_texture);

    auto accum_stats = runExtentsPass(device_context,
                                      *fbo,
                                      global_gpu_data.getAccumExtentsPipelines(),
                                      extent_texture,
                                      texture_array,
                                      scale_accum_render_state.getDoFindStdDev(),
                                      width,
                                      height);

    scale_accum_render_state.setAccumStats(std::move(accum_stats));
  }

  // make sure the command buffer is flushed to ensure all previous commands are
  // buffered first
  gpu_data.getCommandList().flush(gfx::CommandList::SubmitType::kGLFlush);

  ScopeGuard const release_texture = [&] {
    if (extent_texture) {
      global_ctx_.getGpuDataFromIndex(gpu_id).getAccumTxPool().releaseExtentsTexture(
          extent_texture);
    }
  };

  auto* accum_material = scale_accum_render_state.get2ndPassMaterial(gpu_id);
  CHECK(accum_material);

  accum_material->clearResourceBindingCache();

  accum_material->setImageLoadStoreAttribute("inTxArrayPixelCounter", *texture_array);

  if (scale_accum_render_state.getDoFindMinDensity() ||
      scale_accum_render_state.getDoFindMaxDensity() ||
      scale_accum_render_state.getDoFindStdDev()) {
    CHECK(extent_texture);
    accum_material->setSamplerAttribute("densityExtents", *extent_texture);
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
      *accum_material,
      "_ACCUMULATION",  // TODO(croot): expose as global
      use_domain,
      use_range,
      false,
      nullptr);

  accum_material->setUniformAttribute<uint32_t>("minDensity",
                                                scale_accum_render_state.getMinDensity());
  accum_material->setUniformAttribute<uint32_t>("maxDensity",
                                                scale_accum_render_state.getMaxDensity());
  accum_material->setUniformAttribute<float>(
      "minStdDev", static_cast<float>(scale_accum_render_state.getNumMinStdDev()));
  accum_material->setUniformAttribute<float>(
      "maxStdDev", static_cast<float>(scale_accum_render_state.getNumMaxStdDev()));

  scale_accum_render_state.getParentScale().bindAccumulatorColors(*accum_material,
                                                                  "inColors");

  auto& render_pass =
      do_clear_framebuffer
          ? gpu_data.getCommonRenderPass(CommonRenderPassType::kColorOnlyClear)
          : gpu_data.getCommonRenderPass(CommonRenderPassType::kColorOnly);

  gpu_data.getCommandList()
      .beginRenderPass(render_pass, *fbo)
      .drawFullscreen(*scale_accum_render_state.getPipeline(gpu_id))
      .endRenderPass()
      .flush();
}

}  // namespace QueryRenderer
