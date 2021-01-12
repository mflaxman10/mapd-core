#pragma once

#include <boost/noncopyable.hpp>

#include "GfxDriver/ShaderCompiler/ShaderManager.h"
#include "QueryRenderer/PerGpuData.h"
#include "QueryRenderer/Rendering/RenderAccumStats.h"
#include "QueryRenderer/Scales/Types.h"
#include "QueryRenderer/Types.h"

namespace QueryRenderer {

class AccumRenderer : boost::noncopyable {
 public:
  explicit AccumRenderer(GlobalRenderContext& global_ctx) : global_ctx_{global_ctx} {}
  AccumRenderer() = delete;
  ~AccumRenderer() = default;

  void render(ScaleAccumRenderState& scale_accum_render_state,
              const gfx::DeviceContext& device_context,
              QueryFramebuffer& framebuffer,
              const uint32_t width,
              const uint32_t height,
              const bool do_clear_framebuffer,
              const gfx::Texture2dArray* comp_texture_array);

 private:
  RenderAccumStatsUqPtr runExtentsPass(const gfx::DeviceContext& device_context,
                                       const AccumExtentsPipelines& pipelines,
                                       gfx::Texture2d* extent_texture,
                                       const gfx::Texture2d* texture,
                                       const gfx::Texture2dArray* texture_array,
                                       bool do_calc_std_dev,
                                       const uint32_t width,
                                       const uint32_t height);

  GlobalRenderContext& global_ctx_;
};

}  // namespace QueryRenderer
