#pragma once

#include <unordered_map>
#include <vector>

#include <boost/noncopyable.hpp>

#include "GfxDriver/Commands/CommandList.h"
#include "GfxDriver/Resources/AttachmentManager.h"
#include "GfxDriver/Resources/ResourcePtr.h"
#include "GfxDriver/Resources/Types.h"
#include "QueryRenderer/GlobalRenderContext.h"

namespace QueryRenderer {

class SeparateMultiSamplesPass : boost::noncopyable {
 public:
  SeparateMultiSamplesPass(const GlobalRenderContext& global_ctx);
  ~SeparateMultiSamplesPass();

  void prepareRenderTargets(uint32_t width, uint32_t height);

  const std::vector<gfx::resource_ptr<gfx::Texture2d>>& getTextures(GpuId gpu_id) const;

  void runPass(uint32_t viewport_width,
               uint32_t viewport_height,
               const gfx::DeviceContext& device_ctx,
               gfx::CommandList& command_list,
               gfx::Framebuffer* input_fbo);

 private:
  class GpuData {
   public:
    explicit GpuData(const gfx::DeviceContext& device_ctx);
    ~GpuData();

    void prepareRenderTargets(uint32_t width, uint32_t height, uint32_t num_samples);
    void destroyResources();

   private:
    const gfx::DeviceContext& device_ctx_;

    // Separate multi-sample support
    gfx::MaterialUqPtr material_;
    gfx::resource_ptr<gfx::Framebuffer> fbo_;
    gfx::AttachmentManager attachment_mgr_;
    std::vector<gfx::resource_ptr<gfx::Texture2d>> textures_;
    gfx::resource_ptr<gfx::Pipeline> pipeline_;

    friend class SeparateMultiSamplesPass;
  };

  const GlobalRenderContext& global_ctx_;
  std::unordered_map<GpuId, GpuData> gpu_data_map_;

  uint32_t num_samples_;

  bool initialized_;

  gfx::PipelineDescriptorUqPtr pipeline_descriptor_;

  // Initialize the gpu data map and build the material resources
  void initBaseResources();
  void destroyResources();
};

}  // namespace QueryRenderer
