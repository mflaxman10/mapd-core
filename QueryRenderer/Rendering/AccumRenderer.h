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

  void render(const gfx::DeviceContext& device_context,
              ScaleAccumRenderState& scale_accum_render_state,
              const gfx::Texture2dArray& accum_texture_array,
              QueryFramebuffer& framebuffer,
              const bool do_clear_framebuffer);

 private:
  RenderAccumStatsUqPtr runExtentsPass(const gfx::DeviceContext& device_context,
                                       gfx::Framebuffer& framebuffer,
                                       const AccumExtentsPipelines& pipelines,
                                       gfx::Texture2d& extent_texture,
                                       const gfx::Texture2dArray& accum_texture_array,
                                       bool do_calc_std_dev);

  GlobalRenderContext& global_ctx_;
};

}  // namespace QueryRenderer
