#pragma once

#include <set>
#include <unordered_map>

#include "CudaMgr/CudaMgr.h"
#include "GfxDriver/DeviceContext.h"
#include "GfxDriver/Types.h"
#include "QueryRenderer/Rendering/TextureTransferContext.h"
#include "QueryRenderer/Rendering/Types.h"

namespace QueryRenderer {

/**
 *
 * Multi-Gpu Compositor
 *
 * The compositor is responsible for combining rendered results from multiple GPUs into a
 * single framebuffer, which is then treated as if rendering completed on a single gpu.
 *
 * - RGBA must handle multi-sampling. Samples need to be composited individually to match
 *   single gpu output. This is implemented as a special pass that reads the samples from
 *   a multi-sample texture attachment and writes them out as individual vec4 colors.
 *
 *   RGBA samples are stored in a vector of texture array objects, with one texture array
 *   for each sample (num samples of 4 = vector of size 4). Texture array indexing is
 *   controlled by gpu id
 *   (tex array index = gpu index, vector index = sample index)
 *
 * - ID buffers are handled if hit-testing is enabled in QueryRendererContext. In the case
 *   of multi-sampling, a single ID is extracted by first "blitting" from the source
 *   framebuffer into the dedicated anti-aliasing framebuffer on the source GPU. The AA
 *   framebuffer ID attachments are then copied to the compositor GPU's framebuffer.
 *   As with RGBA the texture array index is controlled by GPU id.
 *
 *   When the final composite is performed, IDs are taken from the first layer that
 *   is not fully transparent.
 *
 * - Accumulation color requires a special accumulation pass in the compositor. If the
 *   current scale is targeting N accumulation textures, then we need to copy these N
 *   textures and sum them in the compositor.
 *
 * Data transfer is handled by 3 separate TextureTransferContext instances. Each
 * instance is responsible for copying N Texture resources from source gpus into
 * texture array resources on the compositing gpu (even if the source and comp gpu are
 * the same). Since OpenGL does not provide peer-to-peer copying, Cuda is used to handle
 * copying resources between devices.
 */
class MultiGpuCompositor {
 public:
  explicit MultiGpuCompositor(const GlobalRenderContext& global_context,
                              const CudaMgr_Namespace::CudaMgr* cuda_mgr,
                              const bool use_last_gpu);
  MultiGpuCompositor() = delete;

  ~MultiGpuCompositor();

  const gfx::DeviceContext& getDeviceContext() const;
  QueryFramebuffer& getFramebuffer();

  // Ensure the required texture arrays and transfer contexts are initialized and
  // properly sized for the set of used gpus for the current render context.
  void prepareRenderTargets(uint32_t render_target_width,
                            uint32_t render_target_height,
                            const QueryRendererContext& render_context,
                            const std::set<GpuId>& used_gpus);

  // Destroy any resources used by the compositor, including transfer context
  // resources. Ensures Cuda graphics resources are destroyed prior to resizing or
  // recreating render target textures
  void purgeResourceCache();

  // Primary render function called by QueryRenderer. Sets up the per gpu post
  // render callback and the per pass post render callback
  void render(const QueryRendererContext& ctx,
              const std::set<GpuId>& used_gpus,
              PassCompleteCBFunc pass_complete_callback);

  // Get a pointer to the composited accumulation textures. There is one texture
  // layer for each accumulation texture
  gfx::Texture* getAccumulationTextureArrayPtr();

 private:
  const GlobalRenderContext& global_context_;
  const CudaMgr_Namespace::CudaMgr* cuda_mgr_;
  const gfx::DeviceContext& comp_device_ctx_;
  GpuId start_gpu_id_;
  uint32_t num_samples_;

  std::set<GpuId> registered_gpus_;
  std::unordered_map<GpuId, uint32_t> gpu_id_to_texture_array_index_map_;
  uint32_t used_texture_array_bitmap_;

  bool are_resources_complete_;
  bool is_accum_texture_dirty_;

  // render target dimensions
  uint32_t render_target_width_;
  uint32_t render_target_height_;

  // Composited framebuffer (manager)
  std::unique_ptr<QueryFramebuffer> framebuffer_;

  // Composite pass RenderPasses
  gfx::resource_ptr<gfx::RenderPass> render_pass_;
  gfx::resource_ptr<gfx::RenderPass> render_pass_clear_;
  gfx::resource_ptr<gfx::RenderPass> render_pass_id_;
  gfx::resource_ptr<gfx::RenderPass> render_pass_id_clear_;
  gfx::Framebuffer* id_only_pass_framebuffer_;

  // Transfer contexts
  std::unique_ptr<TextureTransferContext> transfer_ctx_;

  std::unique_ptr<TextureTransferContext> gl_rgba_transfer_ctx_;
  std::unique_ptr<TextureTransferContext> gl_id_transfer_ctx_;
  std::unique_ptr<TextureTransferContext> gl_accum_transfer_ctx_;

  //
  // Compositing texture arrays
  // These are the targets for the transfer contexts
  //
  using TextureResource = gfx::resource_ptr<gfx::Texture>;

  // TextureArray index = gpu index
  // RGBA vector index = sample index
  std::vector<TextureResource> rgba_texture_arrays_;

  // ID textures for hit testing
  // TextureArray index = gpu index
  enum IDIndex { k1A, k1B, k2, kCount };
  std::vector<TextureResource> id_texture_arrays_;

  // Accumulation
  // Texture array index = accumulation texture index
  TextureResource accumulation_texture_array_;  // Summed textures
  TextureResource accumulation_copy_texture_;   // copy of texture layer from src

  //
  // Compositing materials for fullscreen passes
  //
  gfx::MaterialUqPtr compositor_material_;     // composite RGBA and ID texture arrays
  gfx::MaterialUqPtr compositor_id_material_;  // composite ID texture arrays only
  gfx::MaterialUqPtr accumulator_material_;    // add copy texture array to texture array
  gfx::MaterialUqPtr accumulator_peer_material_;  // add copy texture to texture array

  // Pipeline Descriptors and Pipelines
  gfx::PipelineDescriptorUqPtr compositor_pipeline_descriptor_;
  gfx::PipelineDescriptorUqPtr accumulator_pipeline_descriptor_;
  gfx::resource_ptr<gfx::Pipeline> compositor_pipeline_;
  gfx::resource_ptr<gfx::Pipeline> compositor_id_pipeline_;
  gfx::resource_ptr<gfx::Pipeline> accumulator_pipeline_;
  gfx::resource_ptr<gfx::Pipeline> accumulator_peer_pipeline_;

  void createBaseTextureArrays(uint32_t num_gpus);
  void createAccumTextureArrays(uint32_t num_accum_textures);

  void destroyBaseTextureArrays();
  void destroyAccumTextureArrays();

  void initRenderPasses();
  void destroyRenderPasses();

  void initMaterialResources();
  void initTransferContexts(const QueryRendererContext& render_context);
  void initMaterialResourceBindingCaches();

  void initPipelines();
  void destroyPipelines();

  void compAccumLayerCB(uint32_t layer_index,
                        const std::vector<gfx::SemaphoreHandle>& signal_semaphore);

  void postPassPerGpuCB(const gfx::DeviceContext& src_device_ctx,
                        QueryFramebuffer& framebuffer,
                        const QueryRendererContext& render_context,
                        const int pass_index,
                        ScaleAccumRenderState* scale_accum_render_state,
                        const int accumulator_index);

  void compositePass(const std::set<GpuId>& render_used_gpus,
                     const std::set<GpuId>& pass_used_gpus,
                     const QueryRendererContext& render_context,
                     const int pass_index,
                     ScaleAccumRenderState* scale_accum_render_state);

  PassCompleteCBFunc pass_complete_override_cb_;
};

}  // namespace QueryRenderer
