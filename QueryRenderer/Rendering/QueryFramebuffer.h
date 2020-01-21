#pragma once

#include <glbinding/gl/types.h>

#include "GfxDriver/Drivers/GL/Resources/Enums.h"
#include "GfxDriver/Drivers/GL/Resources/Types.h"
#include "GfxDriver/Drivers/GL/Types.h"
#include "GfxDriver/Resources/AttachmentManager.h"
#include "GfxDriver/Resources/Framebuffer.h"
#include "GfxDriver/Resources/ResourcePtr.h"
#include "QueryRenderer/Interface/RawBufferTypes.h"
#include "QueryRenderer/Rendering/Types.h"

namespace QueryRenderer {

class QueryRenderCompositor;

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
  QueryFramebuffer(const GfxDriver::DeviceContext& device_ctx,
                   bool do_hit_test = false,
                   bool do_depth_test = false,
                   bool do_stencil = false,
                   uint32_t num_samples = 1);

  QueryFramebuffer(QueryRenderCompositor* compositor,
                   const GfxDriver::DeviceContext& device_ctx,
                   const bool* override_depth = nullptr,
                   const bool* override_stencil = nullptr);
  ~QueryFramebuffer();

  void resize(int32_t width, int32_t height);

  void bind();

  std::shared_ptr<uint8_t> readColorBuffer(uint32_t start_x = 0,
                                           uint32_t start_y = 0,
                                           int32_t width = -1,
                                           int32_t height = -1);
  RowIdPtr readRowIdBuffer(const bool least_significant_bits = true,
                           uint32_t start_x = 0,
                           uint32_t start_y = 0,
                           int32_t width = -1,
                           int32_t height = -1);
  TableIdPtr readTableIdBuffer(uint32_t start_x = 0,
                               uint32_t start_y = 0,
                               int32_t width = -1,
                               int32_t height = -1);
  IdBufferTuple readIdBuffers(int32_t width, int32_t height);

  std::shared_ptr<float> readDepthBuffer(uint32_t start_x = 0,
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

  const GfxDriver::DeviceContext& getDeviceContext() const;

  GfxDriver::Framebuffer* getFramebuffer() const { return fbo_.get(); }
  GfxDriver::Texture2d* getTexture2d(FboAttachment texture_type) const;

  static GfxDriver::resource_ptr<GfxDriver::Texture2d> createFboTexture2d(
      const std::string& resource_tracking_string,
      GfxDriver::ResourceManager& resource_mgr,
      FboAttachment texture_type,
      uint32_t width,
      uint32_t height,
      uint32_t num_samples);

 private:
  const GfxDriver::DeviceContext& device_ctx_;
  bool default_do_hit_test_, default_do_depth_test_, default_do_stencil_;
  bool do_hit_test_, do_depth_test_, do_stencil_;
  uint32_t num_samples_;
  bool initialized_;

  GfxDriver::resource_ptr<GfxDriver::Texture2d> rgba_texture_;
  GfxDriver::resource_ptr<GfxDriver::Texture2d> id1A_texture_;
  GfxDriver::resource_ptr<GfxDriver::Texture2d> id1B_texture_;
  GfxDriver::resource_ptr<GfxDriver::Texture2d> id2_texture_;
  GfxDriver::resource_ptr<GfxDriver::Texture2d> depth_texture_;  // depth or depth+stencil
  GfxDriver::resource_ptr<GfxDriver::Framebuffer> fbo_;
  GfxDriver::AttachmentManager attachment_mgr_;

  void init(uint32_t width, uint32_t height);
  void init(QueryRenderCompositor* compositor);
  void destroy();
  std::pair<GfxDriver::Framebuffer::AttachmentVector,
            GfxDriver::Framebuffer::AttachmentVector>
  _getEnabledDisabledAttachments() const;
};

using QueryFramebufferUqPtr = std::unique_ptr<QueryFramebuffer>;
using QueryFramebufferShPtr = std::shared_ptr<QueryFramebuffer>;
}  // namespace QueryRenderer
