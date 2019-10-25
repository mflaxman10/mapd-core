#include "QueryRenderer/Rendering/QueryFramebuffer.h"

#include <cstring>

#include "GfxDriver/Drivers/GL/OpenGLContext.h"
#include "GfxDriver/Drivers/GL/Resources/GLFramebuffer.h"
#include "GfxDriver/Enums.h"
#include "GfxDriver/Resources/ResourceManager.h"
#include "QueryRenderer/Rendering/QueryIdMapPixelBuffer.h"
#include "QueryRenderer/Rendering/QueryRenderCompositor.h"
#include "QueryRenderer/ResourceTracking.h"
#include "Shared/scope.h"

using namespace gl;

namespace QueryRenderer {

using ::GfxDriver::DeviceContext;
using ::GfxDriver::Framebuffer;
using ::GfxDriver::PixelFormat;
using ::GfxDriver::ResourceManager;
using ::GfxDriver::SamplerFilterMode;
using ::GfxDriver::Texture2d;
using ::GfxDriver::GL::OpenGLContext;

static bool clampWidthAndHeightToSrc(uint32_t start_x,
                                     uint32_t start_y,
                                     int32_t width,
                                     int32_t height,
                                     uint32_t src_width,
                                     uint32_t src_height,
                                     uint32_t& clamped_width,
                                     uint32_t& clamped_height) {
  bool rtn = false;

  clamped_width = (width < 0 ? src_width - start_x : width);
  clamped_height = (height < 0 ? src_height - start_y : height);

  bool width_overflow = (start_x + clamped_width > src_width);
  bool height_overflow = (start_y + clamped_height > src_height);

  if (width_overflow || height_overflow) {
    rtn = true;

    if (width_overflow) {
      clamped_width = src_width - start_x;
    }

    if (height_overflow) {
      clamped_height = src_height - start_y;
    }
  }

  return rtn;
}

template <typename T, typename GLType>
static void readIdBuffer(uint32_t start_x,
                         uint32_t start_y,
                         int32_t width,
                         int32_t height,
                         T* id_buffer,
                         const GLenum attachment,
                         Texture2d* tex,
                         Framebuffer* fbo) {}

QueryFramebuffer::QueryFramebuffer(const DeviceContext& device_ctx,
                                   bool do_hit_test,
                                   bool do_depth_test,
                                   bool do_stencil,
                                   uint32_t num_samples)
    : device_ctx_(device_ctx)
    , default_do_hit_test_(do_hit_test)
    , default_do_depth_test_(do_depth_test)
    , default_do_stencil_(do_stencil)
    , do_hit_test_(do_hit_test)
    , do_depth_test_(do_depth_test)
    , do_stencil_(do_stencil)
    , num_samples_(num_samples)
    , initialized_(false)
    , rgba_texture_(nullptr)
    , id1A_texture_(nullptr)
    , id1B_texture_(nullptr)
    , id2_texture_(nullptr)
    , depth_texture_(nullptr)
    , fbo_(nullptr) {}

QueryFramebuffer::QueryFramebuffer(QueryRenderCompositor* compositor,
                                   const DeviceContext& device_ctx,
                                   const bool* override_depth,
                                   const bool* override_stencil)
    // TODO(croot): Temporarily creating a way to override whether depth
    // testing can be activated for the framebuffer. We're doing this
    // because we're currently only using depth testing for symbols/polys in
    // order to properly layer filled and stroked geom. This rendering doesn't
    // need to be composited using depth across multi gpus.
    // When we get to a point that we need to composite using depth
    // too, then we can remove the overrideDepth argument.

    : device_ctx_(device_ctx)
    , default_do_hit_test_(compositor->doHitTest())
    , default_do_depth_test_(override_depth ? *override_depth : compositor->doDepthTest())
    , default_do_stencil_(override_stencil ? *override_stencil : compositor->doStencil())
    , do_hit_test_(compositor->doHitTest())
    , do_depth_test_(override_depth ? *override_depth : compositor->doDepthTest())
    , do_stencil_(override_stencil ? *override_stencil : compositor->doStencil())
    , num_samples_(compositor->getNumSamples())
    , initialized_(false)
    , rgba_texture_(nullptr)
    , id1A_texture_(nullptr)
    , id1B_texture_(nullptr)
    , id2_texture_(nullptr)
    , depth_texture_(nullptr)
    , fbo_(nullptr) {
  init(compositor);
}

QueryFramebuffer::~QueryFramebuffer() {
  destroy();
}

void QueryFramebuffer::init(const uint32_t width, const uint32_t height) {
  CHECK(!initialized_);

  ScopeGuard exit_init = [this]() {
    if (!initialized_) {
      LOG(WARNING) << "QueryFramebuffer failed to initialize completely";
      destroy();
    }
  };

  auto& resource_mgr = device_ctx_.getResourceManager();

  attachment_mgr_.clear();

  rgba_texture_ = createFboTexture2d(ResourceTrackingString("QueryFramebuffer RGBA"),
                                     resource_mgr,
                                     FboAttachment::Color,
                                     width,
                                     height,
                                     num_samples_);
  attachment_mgr_.addAttachment(Framebuffer::Attachment::kColor0, rgba_texture_);

  if (default_do_hit_test_) {
    id1A_texture_ = createFboTexture2d(ResourceTrackingString("QueryFramebuffer ID1A"),
                                       resource_mgr,
                                       FboAttachment::ID1A,
                                       width,
                                       height,
                                       num_samples_);
    attachment_mgr_.addAttachment(Framebuffer::Attachment::kColor1, id1A_texture_);

    id1B_texture_ = createFboTexture2d(ResourceTrackingString("QueryFramebuffer ID1B"),
                                       resource_mgr,
                                       FboAttachment::ID1B,
                                       width,
                                       height,
                                       num_samples_);
    attachment_mgr_.addAttachment(Framebuffer::Attachment::kColor2, id1B_texture_);

    id2_texture_ = createFboTexture2d(ResourceTrackingString("QueryFramebuffer ID2"),
                                      resource_mgr,
                                      FboAttachment::ID2,
                                      width,
                                      height,
                                      num_samples_);
    attachment_mgr_.addAttachment(Framebuffer::Attachment::kColor3, id2_texture_);
  }

  if (default_do_depth_test_ && default_do_stencil_) {
    depth_texture_ =
        createFboTexture2d(ResourceTrackingString("QueryFramebuffer Depth/Stencil"),
                           resource_mgr,
                           FboAttachment::Depth_And_Stencil,
                           width,
                           height,
                           num_samples_);
    attachment_mgr_.addAttachment(Framebuffer::Attachment::kDepth, depth_texture_);
    attachment_mgr_.addAttachment(Framebuffer::Attachment::kStencil, depth_texture_);
  } else if (default_do_depth_test_) {
    depth_texture_ = createFboTexture2d(ResourceTrackingString("QueryFramebuffer Depth"),
                                        resource_mgr,
                                        FboAttachment::Depth,
                                        width,
                                        height,
                                        num_samples_);
    attachment_mgr_.addAttachment(Framebuffer::Attachment::kDepth, depth_texture_);
  }

  fbo_ = resource_mgr.createFramebuffer("QueryFramebuffer", attachment_mgr_);

  initialized_ = true;
}

void QueryFramebuffer::init(QueryRenderCompositor* compositor) {
  CHECK(!initialized_);

  ScopeGuard exit_init = [this]() {
    if (!initialized_) {
      LOG(WARNING) << "QueryFramebuffer failed to initialize completely";
      destroy();
    }
  };

  auto& resource_mgr = device_ctx_.getResourceManager();

  attachment_mgr_.clear();

  rgba_texture_ = compositor->createFboTexture2d(
      ResourceTrackingString("QueryFramebuffer Compositor RGBA"),
      device_ctx_,
      FboAttachment::Color);
  attachment_mgr_.addAttachment(Framebuffer::Attachment::kColor0, rgba_texture_);

  if (default_do_hit_test_) {
    id1A_texture_ = compositor->createFboTexture2d(
        ResourceTrackingString("QueryFramebuffer Compositor ID1A"),
        device_ctx_,
        FboAttachment::ID1A);
    attachment_mgr_.addAttachment(Framebuffer::Attachment::kColor1, id1A_texture_);

    id1B_texture_ = compositor->createFboTexture2d(
        ResourceTrackingString("QueryFramebuffer Compositor ID1B"),
        device_ctx_,
        FboAttachment::ID1B);
    attachment_mgr_.addAttachment(Framebuffer::Attachment::kColor2, id1B_texture_);

    id2_texture_ = compositor->createFboTexture2d(
        ResourceTrackingString("QueryFramebuffer Compositor ID2"),
        device_ctx_,
        FboAttachment::ID2);
    attachment_mgr_.addAttachment(Framebuffer::Attachment::kColor3, id2_texture_);
  }

  // TODO(croot): Temporarily creating a texture buffer here that isn't
  // registered with the compositor. This is because we're currently only
  // using depth rendering for symbols/polys to properly layer filled
  // and stroked geom and don't need to composite using depth across multi
  // gpus. When we get to a point that we need to composite using depth
  // too, replace the following createFboTexture2d(...) call with:
  //
  // _depthTex = compositor->createFboTexture2d(renderer, FboAttachment::Depth);
  if (default_do_depth_test_ && default_do_stencil_) {
    depth_texture_ =
        createFboTexture2d(ResourceTrackingString("QueryFramebuffer Temporary RGBA"),
                           resource_mgr,
                           FboAttachment::Depth_And_Stencil,
                           compositor->getWidth(),
                           compositor->getHeight(),
                           compositor->getNumSamples());
    attachment_mgr_.addAttachment(Framebuffer::Attachment::kDepth, depth_texture_);
    attachment_mgr_.addAttachment(Framebuffer::Attachment::kStencil, depth_texture_);
  } else if (default_do_depth_test_) {
    depth_texture_ =
        createFboTexture2d(ResourceTrackingString("QueryFramebuffer Temporary Depth"),
                           resource_mgr,
                           FboAttachment::Depth,
                           compositor->getWidth(),
                           compositor->getHeight(),
                           compositor->getNumSamples());
    attachment_mgr_.addAttachment(Framebuffer::Attachment::kDepth, depth_texture_);
  }

  fbo_ = resource_mgr.createFramebuffer("QueryFramebuffer (Compositor)", attachment_mgr_);

  initialized_ = true;
}

void QueryFramebuffer::destroy() {
  ScopeGuard exit_destroy = [this]() {
    if (initialized_) {
      LOG(WARNING) << "QueryFramebuffer failed to destroy";
    }
    initialized_ = false;
  };

  auto& resource_mgr = device_ctx_.getResourceManager();

  // destroy FBO
  if (fbo_) {
    resource_mgr.destroyFramebuffer(fbo_);
    fbo_ = nullptr;
  }

  // destroy mandatory FBO textures
  if (rgba_texture_) {
    resource_mgr.destroyTexture2d(rgba_texture_);
    rgba_texture_ = nullptr;
  }

  // destroy optional FBO textures
  if (id1A_texture_) {
    resource_mgr.destroyTexture2d(id1A_texture_);
    id1A_texture_ = nullptr;
  }
  if (id1B_texture_) {
    resource_mgr.destroyTexture2d(id1B_texture_);
    id1B_texture_ = nullptr;
  }
  if (id2_texture_) {
    resource_mgr.destroyTexture2d(id2_texture_);
    id2_texture_ = nullptr;
  }
  if (depth_texture_) {
    resource_mgr.destroyTexture2d(depth_texture_);
    depth_texture_ = nullptr;
  }

  initialized_ = false;
}

void QueryFramebuffer::resize(int32_t width, int32_t height) {
  if (!initialized_) {
    init(width, height);
    CHECK(initialized_);
  } else {
    CHECK(fbo_);
    fbo_->resize(width, height);
  }
}

uint32_t QueryFramebuffer::getWidth() const {
  if (!initialized_) {
    return 1;
  }
  return fbo_->getWidth();
}

uint32_t QueryFramebuffer::getHeight() const {
  if (!initialized_) {
    return 1;
  }
  return fbo_->getHeight();
}

uint32_t QueryFramebuffer::getNumSamples() const {
  return num_samples_;
}

void QueryFramebuffer::setHitTest(bool do_hit_test) {
  if (do_hit_test) {
    RUNTIME_EX_ASSERT(default_do_hit_test_,
                      "Cannot activate hit testing for query framebuffer that wasn't "
                      "initialized for hit-testing.");
  }
  do_hit_test_ = do_hit_test;
}

void QueryFramebuffer::setDepthTest(bool do_depth_test) {
  if (do_depth_test) {
    RUNTIME_EX_ASSERT(default_do_depth_test_,
                      "Cannot activate depth testing for query framebuffer that wasn't "
                      "initialized for depth-testing.");
  }
  do_depth_test_ = do_depth_test;
}

const DeviceContext& QueryFramebuffer::getDeviceContext() const {
  return device_ctx_;
}

Texture2d* QueryFramebuffer::getTexture2d(FboAttachment texType) const {
  CHECK(initialized_);
  switch (texType) {
    case FboAttachment::Color:
      return rgba_texture_;
    case FboAttachment::ID1A:
      return id1A_texture_;
    case FboAttachment::ID1B:
      return id1B_texture_;
    case FboAttachment::ID2:
      return id2_texture_;
    case FboAttachment::Depth:
    case FboAttachment::Depth_And_Stencil:
      return depth_texture_;
    default:
      CHECK(false);
  }
  return nullptr;
}

std::pair<Framebuffer::AttachmentVector, Framebuffer::AttachmentVector>
QueryFramebuffer::_getEnabledDisabledAttachments() const {
  Framebuffer::AttachmentVector enableAttachments = {};
  Framebuffer::AttachmentVector disableAttachments = {};

  if (do_hit_test_) {
    enableAttachments.push_back(Framebuffer::Attachment::kColor1);
    if (id1B_texture_) {
      enableAttachments.push_back(Framebuffer::Attachment::kColor2);
    } else {
      disableAttachments.push_back(Framebuffer::Attachment::kColor2);
    }
    enableAttachments.push_back(Framebuffer::Attachment::kColor3);
  } else if (default_do_hit_test_) {
    disableAttachments.push_back(Framebuffer::Attachment::kColor1);
    disableAttachments.push_back(Framebuffer::Attachment::kColor2);
    disableAttachments.push_back(Framebuffer::Attachment::kColor3);
  }

  if (do_depth_test_) {
    enableAttachments.push_back(Framebuffer::Attachment::kDepth);
  } else if (default_do_depth_test_) {
    disableAttachments.push_back(Framebuffer::Attachment::kDepth);
  }

  return {std::move(enableAttachments), std::move(disableAttachments)};
}

void QueryFramebuffer::bind() {
  CHECK(initialized_);
  auto gl_context = OpenGLContext::getGLFromDevice(device_ctx_);
  gl_context->bindFramebuffer(fbo_);

  auto attachments = _getEnabledDisabledAttachments();
  fbo_->getAttachmentManager().enableAttachments(attachments.first);
  fbo_->getAttachmentManager().disableAttachments(attachments.second);
  fbo_->activateEnabledAttachmentsForDrawing();
}

std::shared_ptr<uint8_t> QueryFramebuffer::readColorBuffer(uint32_t start_x,
                                                           uint32_t start_y,
                                                           int32_t width,
                                                           int32_t height) {
  CHECK(initialized_);
  uint32_t my_width = getWidth();
  uint32_t my_height = getHeight();

  if (width < 0) {
    width = static_cast<int32_t>(my_width);
  }

  if (height < 0) {
    height = static_cast<int32_t>(my_height);
  }

  uint32_t width_to_use, height_to_use;
  if (clampWidthAndHeightToSrc(start_x,
                               start_y,
                               width,
                               height,
                               my_width,
                               my_height,
                               width_to_use,
                               height_to_use)) {
    LOG(WARNING) << "QueryFramebuffer: bounds of the pixels to read ((x, y) = ("
                 << start_x << ", " << start_y << "), width = " << width
                 << ", height = " << height
                 << ") extend beyond the bounds of the framebuffer (width = " << my_width
                 << ", height = " << my_height
                 << "). Only pixels within the bounds will be read. The rest will be "
                    "initialized to (0,0,0,0).";
  }

  std::shared_ptr<uint8_t> pixels(new uint8_t[width * height * 4],
                                  std::default_delete<uint8_t[]>());
  uint8_t* raw_pixels = pixels.get();
  std::memset(raw_pixels, 0, width * height * 4);

  if (width_to_use > 0 && height_to_use > 0) {
    auto gl_fbo = static_cast<GfxDriver::GL::GLFramebuffer*>(fbo_);
    gl_fbo->readPixels(Framebuffer::Attachment::kColor0,
                       start_x,
                       start_y,
                       width_to_use,
                       height_to_use,
                       PixelFormat::kRGBA8,
                       raw_pixels);
  }

  return pixels;
}

QueryFramebuffer::RowIdPtr QueryFramebuffer::readRowIdBuffer(
    const bool least_significant_bits,
    uint32_t start_x,
    uint32_t start_y,
    int32_t width,
    int32_t height) {
  CHECK(initialized_);
  RUNTIME_EX_ASSERT(default_do_hit_test_,
                    "QueryFramebuffer: The framebuffer was not setup for hit-testing. "
                    "Cannot read row IDs.");

  LOG_IF(WARNING, !do_hit_test_)
      << "Requesting to read row ids from a framebuffer with hit-testing disabled";

  uint32_t my_width = getWidth();
  uint32_t my_height = getHeight();

  if (width < 0) {
    width = static_cast<int32_t>(my_width);
  }

  if (height < 0) {
    height = static_cast<int32_t>(my_height);
  }

  RowIdPtr pixels;
  if ((least_significant_bits || id1B_texture_)) {
    uint32_t width_to_use, height_to_use;
    if (clampWidthAndHeightToSrc(start_x,
                                 start_y,
                                 width,
                                 height,
                                 my_width,
                                 my_height,
                                 width_to_use,
                                 height_to_use)) {
      LOG(WARNING) << "QueryFramebuffer: bounds of the row ids to read ((x, y) = ("
                   << start_x << ", " << start_y << "), width = " << width
                   << ", height = " << height
                   << ") extend beyond the bounds of the framebuffer (width = "
                   << my_width << ", height = " << my_height
                   << "). Only pixels within the bounds will be read. The rest will be "
                      "initialized to 0.";
    }

    pixels.reset(new uint32_t[width * height], std::default_delete<uint32_t[]>());
    auto raw_pixels = pixels.get();
    std::memset(raw_pixels, 0, width * height * 4);
    if (width_to_use > 0 && height_to_use > 0) {
      auto gl_fbo = static_cast<GfxDriver::GL::GLFramebuffer*>(fbo_);
      gl_fbo->readPixels((least_significant_bits ? Framebuffer::Attachment::kColor1
                                                 : Framebuffer::Attachment::kColor2),
                         start_x,
                         start_y,
                         width_to_use,
                         height_to_use,
                         PixelFormat::kR32UI,
                         raw_pixels);
    }
  }

  return pixels;
}

QueryFramebuffer::TableIdPtr QueryFramebuffer::readTableIdBuffer(uint32_t start_x,
                                                                 uint32_t start_y,
                                                                 int32_t width,
                                                                 int32_t height) {
  CHECK(initialized_);
  RUNTIME_EX_ASSERT(default_do_hit_test_,
                    "QueryFramebuffer: The framebuffer was not setup for hit-testing. "
                    "Cannot read table IDs.");

  LOG_IF(WARNING, !do_hit_test_)
      << "Requesting to read table ids from a framebuffer with hit-testing disabled";

  uint32_t my_width = getWidth();
  uint32_t my_height = getHeight();

  if (width < 0) {
    width = static_cast<int32_t>(my_width);
  }

  if (height < 0) {
    height = static_cast<int32_t>(my_height);
  }

  uint32_t width_to_use, height_to_use;
  if (clampWidthAndHeightToSrc(start_x,
                               start_y,
                               width,
                               height,
                               my_width,
                               my_height,
                               width_to_use,
                               height_to_use)) {
    LOG(WARNING) << "QueryFramebuffer: bounds of the table ids to read ((x, y) = ("
                 << start_x << ", " << start_y << "), width = " << width
                 << ", height = " << height
                 << ") extend beyond the bounds of the framebuffer (width = " << my_width
                 << ", height = " << my_height
                 << "). Only pixels within the bounds will be read. The rest will be "
                    "initialized to 0.";
  }

  TableIdPtr pixels(new int32_t[width * height], std::default_delete<int32_t[]>());
  auto raw_pixels = pixels.get();
  std::memset(raw_pixels, 0, width * height * 4);
  if (width_to_use > 0 && height_to_use > 0) {
    auto gl_fbo = static_cast<GfxDriver::GL::GLFramebuffer*>(fbo_);
    gl_fbo->readPixels(Framebuffer::Attachment::kColor3,
                       start_x,
                       start_y,
                       width_to_use,
                       height_to_use,
                       PixelFormat::kR32I,
                       raw_pixels);
  }

  return pixels;
}

QueryFramebuffer::IdBufferTuple QueryFramebuffer::readIdBuffers(int32_t width,
                                                                int32_t height) {
  // TODO(scb): lots of redundant checks going through these 3 functions, but that's
  // cleanup for later. This at least pulls the 3 calls into this class instead of having
  // them scattered in several places in QueryRenderer.cpp
  CHECK(initialized_);
  return {readRowIdBuffer(true, 0, 0, width, height),
          readRowIdBuffer(false, 0, 0, width, height),
          readTableIdBuffer(0, 0, width, height)};
}

std::shared_ptr<float> QueryFramebuffer::readDepthBuffer(uint32_t start_x,
                                                         uint32_t start_y,
                                                         int32_t width,
                                                         int32_t height) {
  CHECK(initialized_);
  RUNTIME_EX_ASSERT(default_do_depth_test_,
                    "QueryFramebuffer: The framebuffer was not setup for depth testing. "
                    "Cannot read the depth buffer.");

  LOG_IF(WARNING, !do_depth_test_)
      << "Requesting to read depth values from a framebuffer with depth-testing disabled";

  uint32_t my_width = getWidth();
  uint32_t my_height = getHeight();

  if (width < 0) {
    width = static_cast<int32_t>(my_width);
  }

  if (height < 0) {
    height = static_cast<int32_t>(my_height);
  }

  uint32_t width_to_use, height_to_use;
  if (clampWidthAndHeightToSrc(start_x,
                               start_y,
                               width,
                               height,
                               my_width,
                               my_height,
                               width_to_use,
                               height_to_use)) {
    LOG(WARNING) << "QueryFramebuffer: bounds of the depth buffer to read ((x, y) = ("
                 << start_x << ", " << start_y << "), width = " << width
                 << ", height = " << height
                 << ") extend beyond the bounds of the framebuffer (width = " << my_width
                 << ", height = " << my_height
                 << "). Only pixels within the bounds will be read. The rest will be "
                    "initialized to 0.";
  }

  std::shared_ptr<float> pixels(new float[width * height],
                                std::default_delete<float[]>());
  auto raw_pixels = pixels.get();
  std::memset(raw_pixels, 0, width * height * sizeof(float));
  if (width_to_use > 0 && height_to_use > 0) {
    auto glFbo = static_cast<GfxDriver::GL::GLFramebuffer*>(fbo_);
    glFbo->readPixels(Framebuffer::Attachment::kDepth,
                      start_x,
                      start_y,
                      width_to_use,
                      height_to_use,
                      PixelFormat::kDepth32F,
                      raw_pixels);
  }

  return pixels;
}

void QueryFramebuffer::blitToFramebuffer(QueryFramebuffer& dst_fbo,
                                         const uint32_t start_x,
                                         const uint32_t start_y,
                                         const uint32_t width,
                                         const uint32_t height,
                                         const bool do_color,
                                         const bool do_hit,
                                         const bool do_depth) {
  CHECK(initialized_);
  CHECK(dst_fbo.getDeviceContext().getGpuId() == device_ctx_.getGpuId());
  uint32_t my_width = getWidth();
  uint32_t my_height = getHeight();

  CHECK(my_width == dst_fbo.getWidth() && my_height == dst_fbo.getHeight());

  auto gl_fbo = static_cast<GfxDriver::GL::GLFramebuffer*>(fbo_);

  if (do_color) {
    gl_fbo->blitToFramebuffer(*(dst_fbo.getFramebuffer()),
                              Framebuffer::Attachment::kColor0,
                              start_x,
                              start_y,
                              width,
                              height,
                              Framebuffer::Attachment::kColor0,
                              start_x,
                              start_y,
                              width,
                              height,
                              SamplerFilterMode::kNearest);
  }

  if (do_hit_test_ && do_hit && dst_fbo.doHitTest()) {
    gl_fbo->blitToFramebuffer(*(dst_fbo.getFramebuffer()),
                              Framebuffer::Attachment::kColor1,
                              start_x,
                              start_y,
                              width,
                              height,
                              Framebuffer::Attachment::kColor1,
                              start_x,
                              start_y,
                              width,
                              height,
                              SamplerFilterMode::kNearest);

    if (id1B_texture_) {
      gl_fbo->blitToFramebuffer(*(dst_fbo.getFramebuffer()),
                                Framebuffer::Attachment::kColor2,
                                start_x,
                                start_y,
                                width,
                                height,
                                Framebuffer::Attachment::kColor2,
                                start_x,
                                start_y,
                                width,
                                height,
                                SamplerFilterMode::kNearest);
    }

    gl_fbo->blitToFramebuffer(*(dst_fbo.getFramebuffer()),
                              Framebuffer::Attachment::kColor3,
                              start_x,
                              start_y,
                              width,
                              height,
                              Framebuffer::Attachment::kColor3,
                              start_x,
                              start_y,
                              width,
                              height,
                              SamplerFilterMode::kNearest);
  }

  if (do_depth_test_ && do_depth && dst_fbo.doDepthTest()) {
    gl_fbo->blitToFramebuffer(*(dst_fbo.getFramebuffer()),
                              Framebuffer::Attachment::kDepth,
                              start_x,
                              start_y,
                              width,
                              height,
                              Framebuffer::Attachment::kDepth,
                              start_x,
                              start_y,
                              width,
                              height,
                              SamplerFilterMode::kNearest);
  }
}

void QueryFramebuffer::copyRowIdBufferToPbo(QueryIdMapPixelBufferUIntShPtr& pbo,
                                            const bool least_significant_bits) {
  CHECK(initialized_);
  RUNTIME_EX_ASSERT(pbo != nullptr,
                    "Pbo is empty. Cannot copy pixels to an undefined pbo.");

  RUNTIME_EX_ASSERT((least_significant_bits && id1A_texture_ != nullptr) ||
                        (!least_significant_bits && id1B_texture_),
                    "QueryFramebuffer: The framebuffer was not setup for an ID map. "
                    "Cannot copy ID map to pixel buffer object.");

  uint32_t my_width = getWidth();
  uint32_t my_height = getHeight();

  uint32_t pbo_width = pbo->getWidth();
  uint32_t pbo_height = pbo->getHeight();

  RUNTIME_EX_ASSERT(pbo_width <= my_width && pbo_height <= my_height,
                    "The pbo for the idmap is too big for the framebuffer. It is " +
                        std::to_string(pbo_width) + "x" + std::to_string(pbo_height) +
                        " and the fbo is " + std::to_string(my_width) + "x" +
                        std::to_string(my_height) +
                        ". The pbo size needs to be <= the fbo size.");

  // TODO(croot): should we initialize the buffer to something? Like all 0s beforehand?
  // If so, see glClearBufferData()/glClearBufferSubData()
  CHECK(my_width > 0 && my_height > 0);

  auto gl_context = OpenGLContext::getGLFromDevice(device_ctx_);
  gl_context->bindWritePixelBuffer(pbo->getPixelBuffer2d());

  ScopeGuard const unbind = [&] { gl_context->bindWritePixelBuffer(nullptr); };

  auto gl_fbo = static_cast<GfxDriver::GL::GLFramebuffer*>(fbo_);
  gl_fbo->copyPixelsToBoundPixelBuffer(
      (least_significant_bits ? Framebuffer::Attachment::kColor1
                              : Framebuffer::Attachment::kColor2),
      0,
      0,
      pbo_width,
      pbo_height,
      0,
      PixelFormat::kR32UI);
}

void QueryFramebuffer::copyTableIdBufferToPbo(QueryIdMapPixelBufferIntShPtr& pbo) {
  CHECK(initialized_);
  RUNTIME_EX_ASSERT(pbo != nullptr,
                    "Pbo is empty. Cannot copy pixels to an undefined pbo.");

  RUNTIME_EX_ASSERT(id2_texture_ != nullptr,
                    "QueryFramebuffer: The framebuffer was not setup for an ID map. "
                    "Cannot copy ID map to pixel buffer object.");

  uint32_t my_width = getWidth();
  uint32_t my_height = getHeight();

  uint32_t pbo_width = pbo->getWidth();
  uint32_t pbo_height = pbo->getHeight();

  RUNTIME_EX_ASSERT(pbo_width <= my_width && pbo_height <= my_height,
                    "The pbo for the idmap is too big for the framebuffer. It is " +
                        std::to_string(pbo_width) + "x" + std::to_string(pbo_height) +
                        " and the fbo is " + std::to_string(my_width) + "x" +
                        std::to_string(my_height) +
                        ". The pbo size needs to be <= the fbo size.");

  // TODO(croot): should we initialize the buffer to something? Like all 0s beforehand?
  // If so, see glClearBufferData()/glClearBufferSubData()
  CHECK(my_width > 0 && my_height > 0);

  auto gl_context = OpenGLContext::getGLFromDevice(device_ctx_);
  gl_context->bindWritePixelBuffer(pbo->getPixelBuffer2d());
  auto gl_fbo = static_cast<GfxDriver::GL::GLFramebuffer*>(fbo_);
  gl_fbo->copyPixelsToBoundPixelBuffer(Framebuffer::Attachment::kColor3,
                                       0,
                                       0,
                                       pbo_width,
                                       pbo_height,
                                       0,
                                       PixelFormat::kR32I);
  gl_context->bindWritePixelBuffer(nullptr);
}

Texture2d* QueryFramebuffer::createFboTexture2d(
    const std::string& resource_tracking_string,
    ResourceManager& resource_mgr,
    FboAttachment texture_type,
    uint32_t width,
    uint32_t height,
    uint32_t num_samples) {
  switch (texture_type) {
    case FboAttachment::Color:
      return resource_mgr.createTexture2d(
          resource_tracking_string, width, height, PixelFormat::kRGBA8, num_samples);
    case FboAttachment::ID1A:
    case FboAttachment::ID1B:
      return resource_mgr.createTexture2d(
          resource_tracking_string, width, height, PixelFormat::kR32UI, num_samples);
    case FboAttachment::ID2:
      // The ID2_BUFFER is used to store the table-id of the id stored in ID_BUFFER.
      // We need the table id hit-testing in multi-layer rendering.
      return resource_mgr.createTexture2d(
          resource_tracking_string, width, height, PixelFormat::kR32I, num_samples);
    case FboAttachment::Depth:
      return resource_mgr.createTexture2d(
          resource_tracking_string, width, height, PixelFormat::kDepth32F, num_samples);
    case FboAttachment::Depth_And_Stencil:
      return resource_mgr.createTexture2d(resource_tracking_string,
                                          width,
                                          height,
                                          PixelFormat::kDepth32FStencil8,
                                          num_samples);
    default:
      CHECK(false);
  }

  return nullptr;
}

}  // namespace QueryRenderer
