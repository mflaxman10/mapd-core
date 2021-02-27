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
              gfx::Texture2dArray& accum_texture_array,
              QueryFramebuffer& framebuffer,
              const bool do_clear_framebuffer);

 private:
  // extents_texture (may be null), do_std_dev
  std::pair<gfx::Texture2d*, bool> updateMaterials(
      ScaleAccumRenderState& scale_accum_render_state,
      const gfx::Texture2dArray& accum_texture_array,
      const RootPerGpuData& gpu_data);

  GlobalRenderContext& global_ctx_;
};

}  // namespace QueryRenderer
