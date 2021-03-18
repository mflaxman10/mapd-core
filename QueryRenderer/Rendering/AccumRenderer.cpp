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

#define PROFILE_ACCUMULATION 0
#define LOG_EXTENTS_VALUES 0

#if LOG_EXTENTS_VALUES || PROFILE_ACCUMULATION
#include <iostream>
#endif
#if PROFILE_ACCUMULATION
#include "Shared/measure.h"
#endif

namespace QueryRenderer {

using ::gfx::DeviceContext;
using ::gfx::Framebuffer;
using ::gfx::HostVisibleBufferWrapper;
using ::gfx::ShaderManager;
using ::gfx::ShaderStage;
using ::gfx::ShaderStorageBuffer;
using ::gfx::Texture2dArray;
using ::gfx::TypeGLSLShPtr;

std::pair<HostVisibleBufferWrapper*, bool> AccumRenderer::updateMaterials(
    ScaleAccumRenderState& scale_accum_render_state,
    const gfx::Texture2dArray& accum_texture_array,
    const RootPerGpuData& gpu_data) {
  bool do_extents = scale_accum_render_state.getDoFindExtents();
  bool do_find_std_dev = scale_accum_render_state.getDoFindStdDev();

  gfx::HostVisibleBufferWrapper* extents_buffer = nullptr;

  // Update 2nd pass material
  auto* accum_material = scale_accum_render_state.get2ndPassMaterial(gpu_data.getGpuId());
  CHECK(accum_material);

  accum_material->clearResourceBindingCache();
  accum_material->setImageLoadStoreAttribute("inTxArrayPixelCounter",
                                             accum_texture_array);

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

  if (do_extents) {
    extents_buffer = gpu_data.getAccumExtentsBuffer();
    CHECK(extents_buffer);

    // Initialize image stats
    Extents* extents_map{};
    extents_buffer->map((void**)&extents_map);
    CHECK(extents_map != nullptr);
    extents_map->totalNonZeroCount = 0ull;
    extents_map->totalSqrDiff = 0ull;
    extents_map->minCount = std::numeric_limits<uint32_t>::max();
    extents_map->maxCount = std::numeric_limits<uint32_t>::min();
    extents_map->numNonZeroCount = 0u;
    extents_buffer->unmap();

    auto const* extents_ssbo = static_cast<const gfx::ShaderStorageBuffer*>(
        &extents_buffer->getSourceBufferWrapper());

    accum_material->bindShaderStorageBufferToBlock("EXTENTS_SSBO", extents_ssbo);

    auto& extent_pipelines = gpu_data.getAccumExtentsPipelines();
    auto& extents_material = extent_pipelines.extents_material;
    extents_material->clearResourceBindingCache();
    extents_material->setImageLoadStoreAttribute("inTxArrayPixelCounter",
                                                 accum_texture_array);
    extents_material->bindShaderStorageBufferToBlock("EXTENTS_SSBO", extents_ssbo);
    extents_material->updateDescriptorSets();

    if (do_find_std_dev) {
      auto& std_dev_material = extent_pipelines.std_dev_material;
      std_dev_material->clearResourceBindingCache();
      std_dev_material->bindShaderStorageBufferToBlock("EXTENTS_SSBO", extents_ssbo);
      std_dev_material->setImageLoadStoreAttribute("inTxArrayPixelCounter",
                                                   accum_texture_array);
      std_dev_material->updateDescriptorSets();
    }
  }

  if (gpu_data.getDeviceContext().getDriverType() == gfx::DriverType::kVulkan) {
    // in Vulkan
    // bind SS FBO ID buffers as textures
    auto const* ss_fbo = gpu_data.getAntiAliasingFramebuffer()->getFramebuffer();
    auto const& am = ss_fbo->getAttachmentManager();
    auto const* id1A_tx = am.getAttachmentTexture(gfx::Framebuffer::Attachment::kColor1);
    auto const* id1B_tx = am.getAttachmentTexture(gfx::Framebuffer::Attachment::kColor2);
    auto const* id2_tx = am.getAttachmentTexture(gfx::Framebuffer::Attachment::kColor3);
    CHECK(id1A_tx);
    CHECK(id1B_tx);
    CHECK(id2_tx);
    accum_material->setSamplerAttribute("id1ASampler", *id1A_tx);
    accum_material->setSamplerAttribute("id1BSampler", *id1B_tx);
    accum_material->setSamplerAttribute("id2Sampler", *id2_tx);
  }

  accum_material->updateDescriptorSets();

  return {extents_buffer, do_find_std_dev};
}

void AccumRenderer::render(const gfx::DeviceContext& device_context,
                           ScaleAccumRenderState& scale_accum_render_state,
                           Texture2dArray& accum_texture_array,
                           QueryFramebuffer& framebuffer,
                           const bool do_clear_framebuffer) {
  RENDER_LOG_SCOPE();

  auto gpu_id = device_context.getGpuId();
  auto& gpu_data = global_ctx_.getGpuData(gpu_id);
  auto& cmd_list = device_context.getCommandList();

  auto [extents_buffer, do_find_std_dev] =
      updateMaterials(scale_accum_render_state, accum_texture_array, gpu_data);

  // Get RenderPass with correct number of subpasses
  auto& render_pass = gpu_data.getAccumRenderPass(
      scale_accum_render_state.getNumSubpasses(), do_clear_framebuffer);

  // Get FBO for the RenderPass from the QueryFramebuffer
  // TODO(scb): Ideally these would be cached in advance so we aren't creating any
  // resources here, but that gets messy given the prepareRenderTargets ordering.
  // Will save it for a dedicated set of changes
  auto* fbo = framebuffer.getOrCreateFramebufferForRenderPass(render_pass);
  CHECK(fbo != nullptr);

#if PROFILE_ACCUMULATION
  // Final image will be incorrect, this is just for timing
  const int kProfileLoopCount = 10;
  int64_t total_time{0};
  // Ensure all previous commands are complete
  device_context.getCommandExecutor().waitForCompletion(true);
  for (int i = 0; i < kProfileLoopCount; i++) {
    auto const clock_begin = timer_start();
#endif

    cmd_list.beginRenderPass(render_pass, *fbo);

    // Do extents and stddev passes if needed
    if (extents_buffer) {
      auto& pipelines = gpu_data.getAccumExtentsPipelines();
      cmd_list.drawFullscreen(*pipelines.extents_pipelines[do_find_std_dev ? 1 : 0]);
      cmd_list.nextSubpass();
      if (do_find_std_dev) {
        cmd_list.drawFullscreen(*pipelines.std_dev_pipeline);
        cmd_list.nextSubpass();
      }
    }

    // Do the final color pass
    cmd_list.drawFullscreen(*scale_accum_render_state.getPipeline(gpu_id));

    cmd_list.endRenderPass().flush();

#if PROFILE_ACCUMULATION
    // Wait for draw commands to complete
    device_context.getCommandExecutor().waitForCompletion(true);
    auto const this_time =
        timer_stop<std::chrono::steady_clock::time_point, std::chrono::microseconds>(
            clock_begin);
    total_time += this_time;
  }
  auto const average_time = total_time / kProfileLoopCount;
  std::cout << "AccumRenderer wall time (average): " << average_time << std::endl;
#endif

  // update accumulation stats
  if (extents_buffer) {
    // fetch final values from buffer
    Extents extents;
    Extents* extents_map{};
    extents_buffer->map((void**)&extents_map);
    CHECK(extents_map != nullptr);
    std::memcpy(&extents, extents_map, sizeof(Extents));
    extents_buffer->unmap();

#if LOG_EXTENTS_VALUES
    std::cout << "DEBUG: Extents:" << std::endl;
    std::cout << "DEBUG:   minCount          " << extents.minCount << std::endl;
    std::cout << "DEBUG:   maxCount          " << extents.maxCount << std::endl;
    std::cout << "DEBUG:   totalNonZeroCount " << extents.totalNonZeroCount << std::endl;
    std::cout << "DEBUG:   numNonZeroCount   " << extents.numNonZeroCount << std::endl;
    std::cout << "DEBUG:   totalSqrDiff      " << extents.totalSqrDiff << std::endl;
#endif

    // send to state
    scale_accum_render_state.setAccumStats(
        std::make_unique<RenderAccumStats>(extents.minCount,
                                           extents.maxCount,
                                           extents.totalNonZeroCount,
                                           extents.numNonZeroCount,
                                           extents.totalSqrDiff));
  }
}

}  // namespace QueryRenderer
