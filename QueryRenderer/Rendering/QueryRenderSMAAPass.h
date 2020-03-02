#pragma once

#include <vector>

#include "GfxDriver/Drivers/GL/Resources/Types.h"
#include "GfxDriver/Drivers/GL/Types.h"
#include "GfxDriver/Resources/AttachmentManager.h"
#include "GfxDriver/Resources/ResourcePtr.h"
#include "GfxDriver/ShaderCompiler/Types.h"

namespace QueryRenderer {

class QueryRenderSMAAPass {
 public:
  enum class SMAAQualityPreset { kLow, kMedium, kHigh, kUltra };
  enum class SMAAEdgeDetectionType { kLuma, kColor, kDepth };

  QueryRenderSMAAPass(
      const GfxDriver::DeviceContext& device_ctx,
      const size_t num_samples = 1,
      SMAAQualityPreset quality_preset = SMAAQualityPreset::kHigh,
      SMAAEdgeDetectionType edge_detect_yype = SMAAEdgeDetectionType::kColor);
  ~QueryRenderSMAAPass();
  inline size_t getNumSamples() const { return num_samples_; }
  const std::vector<GfxDriver::resource_ptr<GfxDriver::Texture2d>>&
  getSeparateMultisampleTextures() const {
    return separate_multisample_textures_;
  }

  void prepareRenderTargets(uint32_t width, uint32_t height);

  void runPass(uint32_t viewport_width,
               uint32_t viewport_height,
               const GfxDriver::DeviceContext& device_context,
               GfxDriver::Framebuffer* input_fbo,
               GfxDriver::Framebuffer* output_fbo,
               const bool clear_output_fbo = true);

  void runSeparateMultisamplePass(uint32_t viewport_width,
                                  uint32_t viewport_height,
                                  const GfxDriver::DeviceContext& device_ctx,
                                  GfxDriver::Framebuffer* input_fbo);

  GfxDriver::Framebuffer* getEdgeDetectionFBO() const {
    return edge_detection_fbo_.get();
  }
  GfxDriver::Framebuffer* getBlendingWeightFBO() const {
    return blending_weight_fbo_.get();
  }
  GfxDriver::Framebuffer* getSeparateMultisampleFBO() const {
    return separate_multisample_fbo_.get();
  }

 private:
  const GfxDriver::DeviceContext& device_ctx_;

  GfxDriver::resource_ptr<GfxDriver::Texture2d> edge_detection_texture_;
  GfxDriver::resource_ptr<GfxDriver::Framebuffer> edge_detection_fbo_;
  GfxDriver::AttachmentManager edge_detection_attachment_mgr_;
  GfxDriver::MaterialUqPtr edge_detection_material_;

  GfxDriver::resource_ptr<GfxDriver::Texture2d> blending_weight_texture_;
  GfxDriver::resource_ptr<GfxDriver::Framebuffer> blending_weight_fbo_;
  GfxDriver::AttachmentManager blending_weight_attachment_mgr_;
  GfxDriver::MaterialUqPtr blending_weight_material_;

  GfxDriver::MaterialUqPtr neighborhood_blend_material_;

  GfxDriver::MaterialUqPtr separate_multisample_material_;
  GfxDriver::resource_ptr<GfxDriver::Framebuffer> separate_multisample_fbo_;
  GfxDriver::AttachmentManager separate_multisample_attachment_mgr_;
  std::vector<GfxDriver::resource_ptr<GfxDriver::Texture2d>>
      separate_multisample_textures_;
  std::vector<std::array<float, 4>> subsample_indices_;

  GfxDriver::resource_ptr<GfxDriver::Texture2d> area_texture_;
  GfxDriver::resource_ptr<GfxDriver::Texture2d> search_texture_;

  SMAAQualityPreset quality_preset_;
  SMAAEdgeDetectionType edge_detect_type_;

  bool use_predication_;   // TODO(croot)
  bool use_reprojection_;  // TODO(croot)
  size_t num_samples_;

  bool initialized_;

  void initializeResources(const uint32_t width, const uint32_t height);
  void destroyResources();
  void buildShaders(GfxDriver::ResourceManager& resource_mgr);
};

}  // namespace QueryRenderer
