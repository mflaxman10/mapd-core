#pragma once

#include "GfxDriver/Resources/AttachmentManager.h"
#include "GfxDriver/Resources/Framebuffer.h"
#include "GfxDriver/Resources/ResourcePtr.h"
#include "QueryRenderer/Interface/RawBufferTypes.h"
#include "QueryRenderer/Rendering/Types.h"

namespace QueryRenderer {

enum class FboAttachment : uint8_t {
  Color,
  ID1A,
  ID1B,
  ID2,
  Depth,
  Depth_And_Stencil,
  Max_Attachments = Depth_And_Stencil
};

///////////////////////////////////////////////////////////////////////
/**
 * QueryFramebuffer
 *  Class used for managing framebuffers for backend rendering of
 *  database queries.
 */

class QueryFramebuffer {
 public:
  QueryFramebuffer(const gfx::DeviceContext& device_ctx,
                   std::string_view name,
                   bool do_hit_test,
                   bool do_depth_test,
                   bool do_stencil,
                   uint32_t num_samples,
                   bool enable_api_export);

  ~QueryFramebuffer();

  void resize(int32_t width, int32_t height);

  void bind();

  std::vector<std::byte> readColorBuffer(uint32_t start_x = 0,
                                         uint32_t start_y = 0,
                                         int32_t width = -1,
                                         int32_t height = -1);
  RowIdVector readRowIdBuffer(const bool least_significant_bits = true,
                              uint32_t start_x = 0,
                              uint32_t start_y = 0,
                              int32_t width = -1,
                              int32_t height = -1);
  TableIdVector readTableIdBuffer(uint32_t start_x = 0,
                                  uint32_t start_y = 0,
                                  int32_t width = -1,
                                  int32_t height = -1);
  IdBufferTuple readIdBuffers(int32_t width, int32_t height);

  std::vector<float> readDepthBuffer(uint32_t start_x = 0,
                                     uint32_t start_y = 0,
                                     int32_t width = -1,
                                     int32_t height = -1);

  void copyToFramebuffer(QueryFramebuffer& dst_fbo,
                         const uint32_t start_x,
                         const uint32_t start_y,
                         const uint32_t width,
                         const uint32_t height,
                         const bool do_color = true,
                         const bool do_hit = true,
                         const bool do_depth = true);

  void copyRowIdBufferToPbo(QueryIdMapPixelBufferUIntShPtr& pbo,
                            const bool least_significant_bits = true);
  void copyTableIdBufferToPbo(QueryIdMapPixelBufferIntShPtr& pbo);

  uint32_t getWidth() const;
  uint32_t getHeight() const;
  uint32_t getNumSamples() const;
  bool doHitTest() const { return do_hit_test_; }
  bool doDepthTest() const { return do_depth_test_; }
  bool doStencil() const { return do_stencil_; }

  void setHitTest(bool doHitTest);
  void setDepthTest(bool doDepthTest);

  const gfx::DeviceContext& getDeviceContext() const;

  gfx::Framebuffer* getFramebuffer() const { return fbo_.get(); }
  gfx::Texture2d* getTexture2d(FboAttachment texture_type) const;
  gfx::AttachmentManager& getAttachmentManager() { return attachment_mgr_; }
  const gfx::Framebuffer::Layout& getFramebufferLayout() const {
    return framebuffer_layout_;
  }

  gfx::Framebuffer* getOrCreateFramebufferForRenderPass(
      const gfx::RenderPass& render_pass);

  // kColorAttachment, and kDepthStencilAttachment usage bits will be handled
  // automatically. Other bits like kTransferDest and kSampled should be passed in
  // extra_usage_bits if required
  static gfx::resource_ptr<gfx::Texture2d> createFboTexture2d(
      const std::string& resource_tracking_string,
      gfx::ResourceManager& resource_mgr,
      FboAttachment texture_type,
      uint32_t width,
      uint32_t height,
      uint32_t num_samples,
      gfx::ImageUsageBits extra_usage_bits);

 private:
  const gfx::DeviceContext& device_ctx_;
  const std::string name_;
  bool default_do_hit_test_, default_do_depth_test_, default_do_stencil_;
  bool do_hit_test_, do_depth_test_, do_stencil_;
  uint32_t num_samples_;
  bool enable_api_export_;
  bool initialized_;

  gfx::resource_ptr<gfx::Texture2d> rgba_texture_;
  gfx::resource_ptr<gfx::Texture2d> id1A_texture_;
  gfx::resource_ptr<gfx::Texture2d> id1B_texture_;
  gfx::resource_ptr<gfx::Texture2d> id2_texture_;
  gfx::resource_ptr<gfx::Texture2d> depth_texture_;  // depth or depth+stencil
  gfx::resource_ptr<gfx::Framebuffer> fbo_;
  gfx::resource_ptr<gfx::RenderPass> render_pass_;
  gfx::Framebuffer::Layout framebuffer_layout_;
  gfx::AttachmentManager attachment_mgr_;

  using FramebufferMap =
      std::unordered_map<const gfx::RenderPass*, gfx::resource_ptr<gfx::Framebuffer>>;
  FramebufferMap custom_framebuffer_map_;

  void init(uint32_t width, uint32_t height);
  void destroy();
  std::pair<gfx::Framebuffer::AttachmentVector, gfx::Framebuffer::AttachmentVector>
  getEnabledDisabledAttachments() const;
};

using QueryFramebufferUqPtr = std::unique_ptr<QueryFramebuffer>;
using QueryFramebufferShPtr = std::shared_ptr<QueryFramebuffer>;
}  // namespace QueryRenderer
