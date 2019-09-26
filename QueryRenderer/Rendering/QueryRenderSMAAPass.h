#pragma once

#include <vector>

#include "GfxDriver/Drivers/GL/Resources/Types.h"
#include "GfxDriver/Drivers/GL/Types.h"
#include "GfxDriver/Resources/AttachmentManager.h"
#include "GfxDriver/ShaderCompiler/Types.h"

namespace QueryRenderer {

class QueryRenderSMAAPass {
 public:
  enum class SMAAQualityPreset { kLow, kMedium, kHigh, kUltra };
  enum class SMAAEdgeDetectionType { kLuma, kColor, kDepth };

  QueryRenderSMAAPass(
      const GfxDriver::DeviceContext& device_ctx,
      const GfxDriver::ShaderManager& shader_mgr,
      const size_t num_samples = 1,
      SMAAQualityPreset quality_preset = SMAAQualityPreset::kHigh,
      SMAAEdgeDetectionType edge_detect_yype = SMAAEdgeDetectionType::kColor);
  ~QueryRenderSMAAPass();
  size_t getWidth() const;
  size_t getHeight() const;
  inline size_t getNumSamples() const { return num_samples_; }
  const std::vector<GfxDriver::Texture2d*>& getSeparateMSTextures() const {
    return separate_ms_texs_;
  }

  void resize(size_t width, size_t height);

  void runPass(size_t width,
               size_t height,
               const GfxDriver::DeviceContext& deviceContext,
               GfxDriver::Framebuffer* inputFbo,
               GfxDriver::Framebuffer* outputFbo,
               const bool clearOutputFbo = true);

  void runSeparateMSPass(size_t width,
                         size_t height,
                         const GfxDriver::DeviceContext& device_ctx,
                         GfxDriver::Framebuffer* inputFbo);

  GfxDriver::Framebuffer* getEdgeDetectionFBO() const { return edge_detection_fbo_; }
  GfxDriver::Framebuffer* getBlendingWeightFBO() const { return blending_weight_fbo_; }
  GfxDriver::Framebuffer* getSeparateMSFBO() const { return separate_ms_fbo_; }

 private:
  const GfxDriver::DeviceContext& device_ctx_;
  const GfxDriver::ShaderManager& shader_mgr_;

  GfxDriver::Texture2d* edge_detection_tex_;
  GfxDriver::Framebuffer* edge_detection_fbo_;
  GfxDriver::AttachmentManager edge_detection_attachment_mgr_;
  GfxDriver::MaterialUqPtr edge_detection_material_;

  GfxDriver::Texture2d* blending_weight_tex_;
  GfxDriver::Framebuffer* blending_weight_fbo_;
  GfxDriver::AttachmentManager blending_weight_attachment_mgr_;
  GfxDriver::MaterialUqPtr blending_weight_material_;

  GfxDriver::MaterialUqPtr neighborhood_blend_material_;

  GfxDriver::MaterialUqPtr separate_ms_material_;
  GfxDriver::Framebuffer* separate_ms_fbo_;
  GfxDriver::AttachmentManager separate_ms_attachment_mgr_;
  std::vector<GfxDriver::Texture2d*> separate_ms_texs_;
  std::vector<std::array<float, 4>> subsample_indices_;

  GfxDriver::Texture2d* area_tex_;
  GfxDriver::Texture2d* search_tex_;

  SMAAQualityPreset quality_preset_;
  SMAAEdgeDetectionType edge_detect_type_;

  bool use_predication_;   // TODO(croot)
  bool use_reprojection_;  // TODO(croot)
  size_t num_samples_;

  bool initialized_;

  void initializeRsrcs(const size_t width, const size_t height);
  void destroyRsrcs();
  void buildShaders(GfxDriver::ResourceManager& rsrc_mgr);
};

}  // namespace QueryRenderer
