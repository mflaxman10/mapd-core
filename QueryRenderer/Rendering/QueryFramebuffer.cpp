#include "QueryFramebuffer.h"
#include "QueryIdMapPixelBuffer.h"
#include "QueryRenderCompositor.h"

#include <QueryRenderer/ResourceTracking.h>

#include <GfxDriver/Drivers/GL/OpenGLContext.h>
#include <GfxDriver/Enums.h>
#include <GfxDriver/Resources/ResourceManager.h>

// for casting abstract FBO handle back to GL to call image transfer methods
// that are not in the abstract API, and will be done differently on Vulkan
#include <GfxDriver/Drivers/GL/Resources/GLFramebuffer.h>

#include <cstring>

using namespace gl;

namespace QueryRenderer {

using ::GfxDriver::DeviceContext;
using ::GfxDriver::Framebuffer;
using ::GfxDriver::PixelFormat;
using ::GfxDriver::ResourceManager;
using ::GfxDriver::SamplerFilterMode;
using ::GfxDriver::Texture2d;
using ::GfxDriver::GL::OpenGLContext;

static bool clampWidthAndHeightToSrc(uint32_t startx,
                                     uint32_t starty,
                                     int32_t width,
                                     int32_t height,
                                     uint32_t srcWidth,
                                     uint32_t srcHeight,
                                     uint32_t& clampedWidth,
                                     uint32_t& clampedHeight) {
  bool rtn = false;

  clampedWidth = (width < 0 ? srcWidth - startx : width);
  clampedHeight = (height < 0 ? srcHeight - starty : height);

  bool widthOverflow = (startx + clampedWidth > srcWidth);
  bool heightOverflow = (starty + clampedHeight > srcHeight);

  if (widthOverflow || heightOverflow) {
    rtn = true;

    if (widthOverflow) {
      clampedWidth = srcWidth - startx;
    }

    if (heightOverflow) {
      clampedHeight = srcHeight - starty;
    }
  }

  return rtn;
}

template <typename T, typename GLType>
static void readIdBuffer(uint32_t startx,
                         uint32_t starty,
                         int32_t width,
                         int32_t height,
                         T* idBuffer,
                         const GLenum atchmt,
                         Texture2d* txt,
                         Framebuffer* fbo) {}

QueryFramebuffer::QueryFramebuffer(const DeviceContext& deviceContext,
                                   int32_t width,
                                   int32_t height,
                                   bool doHitTest,
                                   bool doDepthTest,
                                   bool doStencil,
                                   uint32_t numSamples)
    : _defaultDoHitTest(doHitTest)
    , _defaultDoDepthTest(doDepthTest)
    , _defaultDoStencil(doStencil)
    , _doHitTest(doHitTest)
    , _doDepthTest(doDepthTest)
    , _doStencil(doStencil)
    , _rgbaTex(nullptr)
    , _idTex1A(nullptr)
    , _idTex1B(nullptr)
    , _idTex2(nullptr)
    , _depthTex(nullptr) {
  _init(deviceContext, width, height, numSamples);
}

QueryFramebuffer::QueryFramebuffer(QueryRenderCompositor* compositor,
                                   const DeviceContext& deviceContext,
                                   const bool* overrideDepth,
                                   const bool* overrideStencil)
    // TODO(croot): Temporarily creating a way to override whether depth
    // testing can be activated for the framebuffer. We're doing this
    // because we're currently only using depth testing for symbols/polys in
    // order to properly layer filled and stroked geom. This rendering doesn't
    // need to be composited using depth across multi gpus.
    // When we get to a point that we need to composite using depth
    // too, then we can remove the overrideDepth argument.

    : _defaultDoHitTest(compositor->doHitTest())
    , _defaultDoDepthTest(overrideDepth ? *overrideDepth : compositor->doDepthTest())
    , _defaultDoStencil(overrideStencil ? *overrideStencil : compositor->doStencil())
    , _doHitTest(compositor->doHitTest())
    , _doDepthTest(overrideDepth ? *overrideDepth : compositor->doDepthTest())
    , _doStencil(overrideStencil ? *overrideStencil : compositor->doStencil())
    , _rgbaTex(nullptr)
    , _idTex1A(nullptr)
    , _idTex1B(nullptr)
    , _idTex2(nullptr)
    , _depthTex(nullptr) {
  _init(compositor, deviceContext);
}

QueryFramebuffer::~QueryFramebuffer() {
  _destroy();
}

void QueryFramebuffer::_init(const DeviceContext& deviceContext,
                             int32_t width,
                             int32_t height,
                             uint32_t numSamples) {
  auto& rsrcMgr = deviceContext.getResourceManager();

  _attachmentMgr.clear();

  _rgbaTex = createFboTexture2d(ResourceTrackingString("QueryFramebuffer RGBA"),
                                rsrcMgr,
                                FboAttachment::Color,
                                width,
                                height,
                                numSamples);
  _attachmentMgr.addAttachment(Framebuffer::Attachment::kColor0, _rgbaTex);

  if (_defaultDoHitTest) {
    _idTex1A = createFboTexture2d(ResourceTrackingString("QueryFramebuffer ID1A"),
                                  rsrcMgr,
                                  FboAttachment::ID1A,
                                  width,
                                  height,
                                  numSamples);
    _attachmentMgr.addAttachment(Framebuffer::Attachment::kColor1, _idTex1A);

    _idTex1B = createFboTexture2d(ResourceTrackingString("QueryFramebuffer ID1B"),
                                  rsrcMgr,
                                  FboAttachment::ID1B,
                                  width,
                                  height,
                                  numSamples);
    _attachmentMgr.addAttachment(Framebuffer::Attachment::kColor2, _idTex1B);

    _idTex2 = createFboTexture2d(ResourceTrackingString("QueryFramebuffer ID2"),
                                 rsrcMgr,
                                 FboAttachment::ID2,
                                 width,
                                 height,
                                 numSamples);
    _attachmentMgr.addAttachment(Framebuffer::Attachment::kColor3, _idTex2);
  }

  if (_defaultDoDepthTest && _defaultDoStencil) {
    _depthTex =
        createFboTexture2d(ResourceTrackingString("QueryFramebuffer Depth/Stencil"),
                           rsrcMgr,
                           FboAttachment::Depth_And_Stencil,
                           width,
                           height,
                           numSamples);
    _attachmentMgr.addAttachment(Framebuffer::Attachment::kDepth, _depthTex);
    _attachmentMgr.addAttachment(Framebuffer::Attachment::kStencil, _depthTex);
  } else if (_defaultDoDepthTest) {
    _depthTex = createFboTexture2d(ResourceTrackingString("QueryFramebuffer Depth"),
                                   rsrcMgr,
                                   FboAttachment::Depth,
                                   width,
                                   height,
                                   numSamples);
    _attachmentMgr.addAttachment(Framebuffer::Attachment::kDepth, _depthTex);
  }

  _fbo = rsrcMgr.createFramebuffer("QueryFramebuffer", _attachmentMgr);
}

void QueryFramebuffer::_init(QueryRenderCompositor* compositor,
                             const DeviceContext& deviceContext) {
  auto& rsrcMgr = deviceContext.getResourceManager();

  _attachmentMgr.clear();

  _rgbaTex = compositor->createFboTexture2d(
      ResourceTrackingString("QueryFramebuffer Compositor RGBA"),
      deviceContext,
      FboAttachment::Color);
  _attachmentMgr.addAttachment(Framebuffer::Attachment::kColor0, _rgbaTex);

  if (_defaultDoHitTest) {
    _idTex1A = compositor->createFboTexture2d(
        ResourceTrackingString("QueryFramebuffer Compositor ID1A"),
        deviceContext,
        FboAttachment::ID1A);
    _attachmentMgr.addAttachment(Framebuffer::Attachment::kColor1, _idTex1A);

    _idTex1B = compositor->createFboTexture2d(
        ResourceTrackingString("QueryFramebuffer Compositor ID1B"),
        deviceContext,
        FboAttachment::ID1B);
    _attachmentMgr.addAttachment(Framebuffer::Attachment::kColor2, _idTex1B);

    _idTex2 = compositor->createFboTexture2d(
        ResourceTrackingString("QueryFramebuffer Compositor ID2"),
        deviceContext,
        FboAttachment::ID2);
    _attachmentMgr.addAttachment(Framebuffer::Attachment::kColor3, _idTex2);
  }

  // TODO(croot): Temporarily creating a texture buffer here that isn't
  // registered with the compositor. This is because we're currently only
  // using depth rendering for symbols/polys to properly layer filled
  // and stroked geom and don't need to composite using depth across multi
  // gpus. When we get to a point that we need to composite using depth
  // too, replace the following createFboTexture2d(...) call with:
  //
  // _depthTex = compositor->createFboTexture2d(renderer, FboAttachment::Depth);
  if (_defaultDoDepthTest && _defaultDoStencil) {
    _depthTex =
        createFboTexture2d(ResourceTrackingString("QueryFramebuffer Temporary RGBA"),
                           rsrcMgr,
                           FboAttachment::Depth_And_Stencil,
                           compositor->getWidth(),
                           compositor->getHeight(),
                           compositor->getNumSamples());
    _attachmentMgr.addAttachment(Framebuffer::Attachment::kDepth, _depthTex);
    _attachmentMgr.addAttachment(Framebuffer::Attachment::kStencil, _depthTex);
  } else if (_defaultDoDepthTest) {
    _depthTex =
        createFboTexture2d(ResourceTrackingString("QueryFramebuffer Temporary Depth"),
                           rsrcMgr,
                           FboAttachment::Depth,
                           compositor->getWidth(),
                           compositor->getHeight(),
                           compositor->getNumSamples());
    _attachmentMgr.addAttachment(Framebuffer::Attachment::kDepth, _depthTex);
  }

  _fbo = rsrcMgr.createFramebuffer("QueryFramebuffer (Compositor)", _attachmentMgr);
}

void QueryFramebuffer::_destroy() {
  CHECK(_fbo);
  auto& rsrcMgr = _fbo->getDeviceContext().getResourceManager();

  // destroy FBO
  rsrcMgr.destroyFramebuffer(_fbo);
  _fbo = nullptr;

  // destroy mandatory FBO textures
  CHECK(_rgbaTex);
  rsrcMgr.destroyTexture2d(_rgbaTex);
  _rgbaTex = nullptr;

  // destroy optional FBO textures
  if (_idTex1A) {
    rsrcMgr.destroyTexture2d(_idTex1A);
    _idTex1A = nullptr;
  }
  if (_idTex1B) {
    rsrcMgr.destroyTexture2d(_idTex1B);
    _idTex1B = nullptr;
  }
  if (_idTex2) {
    rsrcMgr.destroyTexture2d(_idTex2);
    _idTex2 = nullptr;
  }
  if (_depthTex) {
    rsrcMgr.destroyTexture2d(_depthTex);
    _depthTex = nullptr;
  }
}

void QueryFramebuffer::resize(int32_t width, int32_t height) {
  CHECK(_fbo);
  _fbo->resize(width, height);
}

uint32_t QueryFramebuffer::getWidth() const {
  return _fbo->getWidth();
}

uint32_t QueryFramebuffer::getHeight() const {
  return _fbo->getHeight();
}

uint32_t QueryFramebuffer::getNumSamples() const {
  return _fbo->getNumSamples();
}

void QueryFramebuffer::setHitTest(bool doHitTest) {
  if (doHitTest) {
    RUNTIME_EX_ASSERT(_defaultDoHitTest,
                      "Cannot activate hit testing for query framebuffer that wasn't "
                      "initialized for hit-testing.");
  }
  _doHitTest = doHitTest;
}

void QueryFramebuffer::setDepthTest(bool doDepthTest) {
  if (doDepthTest) {
    RUNTIME_EX_ASSERT(_defaultDoDepthTest,
                      "Cannot activate depth testing for query framebuffer that wasn't "
                      "initialized for depth-testing.");
  }
  _doDepthTest = doDepthTest;
}

const DeviceContext& QueryFramebuffer::getDeviceContext() {
  return _fbo->getDeviceContext();
}

Texture2d* QueryFramebuffer::getTexture2d(FboAttachment texType) const {
  switch (texType) {
    case FboAttachment::Color:
      return _rgbaTex;
    case FboAttachment::ID1A:
      return _idTex1A;
    case FboAttachment::ID1B:
      return _idTex1B;
    case FboAttachment::ID2:
      return _idTex2;
    case FboAttachment::Depth:
    case FboAttachment::Depth_And_Stencil:
      return _depthTex;
    default:
      CHECK(false);
  }
  return nullptr;
}

std::pair<Framebuffer::AttachmentVector, Framebuffer::AttachmentVector>
QueryFramebuffer::_getEnabledDisabledAttachments() const {
  Framebuffer::AttachmentVector enableAttachments = {};
  Framebuffer::AttachmentVector disableAttachments = {};

  if (_doHitTest) {
    enableAttachments.push_back(Framebuffer::Attachment::kColor1);
    if (_idTex1B) {
      enableAttachments.push_back(Framebuffer::Attachment::kColor2);
    } else {
      disableAttachments.push_back(Framebuffer::Attachment::kColor2);
    }
    enableAttachments.push_back(Framebuffer::Attachment::kColor3);
  } else if (_defaultDoHitTest) {
    disableAttachments.push_back(Framebuffer::Attachment::kColor1);
    disableAttachments.push_back(Framebuffer::Attachment::kColor2);
    disableAttachments.push_back(Framebuffer::Attachment::kColor3);
  }

  if (_doDepthTest) {
    enableAttachments.push_back(Framebuffer::Attachment::kDepth);
  } else if (_defaultDoDepthTest) {
    disableAttachments.push_back(Framebuffer::Attachment::kDepth);
  }

  return {std::move(enableAttachments), std::move(disableAttachments)};
}

void QueryFramebuffer::bind() {
  auto glContext = OpenGLContext::getGLFromDevice(getDeviceContext());
  glContext->bindFramebuffer(_fbo);

  auto attachments = _getEnabledDisabledAttachments();
  _fbo->getAttachmentManager().enableAttachments(attachments.first);
  _fbo->getAttachmentManager().disableAttachments(attachments.second);
  _fbo->activateEnabledAttachmentsForDrawing();
}

std::shared_ptr<uint8_t> QueryFramebuffer::readColorBuffer(uint32_t startx,
                                                           uint32_t starty,
                                                           int32_t width,
                                                           int32_t height) {
  uint32_t myWidth = getWidth();
  uint32_t myHeight = getHeight();

  if (width < 0) {
    width = static_cast<int32_t>(myWidth);
  }

  if (height < 0) {
    height = static_cast<int32_t>(myHeight);
  }

  uint32_t widthToUse, heightToUse;
  if (clampWidthAndHeightToSrc(
          startx, starty, width, height, myWidth, myHeight, widthToUse, heightToUse)) {
    LOG(WARNING) << "QueryFramebuffer: bounds of the pixels to read ((x, y) = (" << startx
                 << ", " << starty << "), width = " << width << ", height = " << height
                 << ") extend beyond the bounds of the framebuffer (width = " << myWidth
                 << ", height = " << myHeight
                 << "). Only pixels within the bounds will be read. The rest will be "
                    "initialized to (0,0,0,0).";
  }

  std::shared_ptr<uint8_t> pixels(new uint8_t[width * height * 4],
                                  std::default_delete<uint8_t[]>());
  uint8_t* rawPixels = pixels.get();
  std::memset(rawPixels, 0, width * height * 4);

  if (widthToUse > 0 && heightToUse > 0) {
    auto glFbo = static_cast<GfxDriver::GL::GLFramebuffer*>(_fbo);
    glFbo->readPixels(Framebuffer::Attachment::kColor0,
                      startx,
                      starty,
                      widthToUse,
                      heightToUse,
                      PixelFormat::kRGBA8,
                      rawPixels);
  }

  return pixels;
}

QueryFramebuffer::RowIdPtr QueryFramebuffer::readRowIdBuffer(
    const bool leastSignificantBits,
    uint32_t startx,
    uint32_t starty,
    int32_t width,
    int32_t height) {
  RUNTIME_EX_ASSERT(_defaultDoHitTest,
                    "QueryFramebuffer: The framebuffer was not setup for hit-testing. "
                    "Cannot read row IDs.");

  LOG_IF(WARNING, !_doHitTest)
      << "Requesting to read row ids from a framebuffer with hit-testing disabled";

  uint32_t myWidth = getWidth();
  uint32_t myHeight = getHeight();

  if (width < 0) {
    width = static_cast<int32_t>(myWidth);
  }

  if (height < 0) {
    height = static_cast<int32_t>(myHeight);
  }

  RowIdPtr pixels;
  if ((leastSignificantBits || _idTex1B)) {
    uint32_t widthToUse, heightToUse;
    if (clampWidthAndHeightToSrc(
            startx, starty, width, height, myWidth, myHeight, widthToUse, heightToUse)) {
      LOG(WARNING) << "QueryFramebuffer: bounds of the row ids to read ((x, y) = ("
                   << startx << ", " << starty << "), width = " << width
                   << ", height = " << height
                   << ") extend beyond the bounds of the framebuffer (width = " << myWidth
                   << ", height = " << myHeight
                   << "). Only pixels within the bounds will be read. The rest will be "
                      "initialized to 0.";
    }

    pixels.reset(new uint32_t[width * height], std::default_delete<uint32_t[]>());
    auto rawPixels = pixels.get();
    std::memset(rawPixels, 0, width * height * 4);
    if (widthToUse > 0 && heightToUse > 0) {
      auto glFbo = static_cast<GfxDriver::GL::GLFramebuffer*>(_fbo);
      glFbo->readPixels((leastSignificantBits ? Framebuffer::Attachment::kColor1
                                              : Framebuffer::Attachment::kColor2),
                        startx,
                        starty,
                        widthToUse,
                        heightToUse,
                        PixelFormat::kR32UI,
                        rawPixels);
    }
  }

  return pixels;
}

QueryFramebuffer::TableIdPtr QueryFramebuffer::readTableIdBuffer(uint32_t startx,
                                                                 uint32_t starty,
                                                                 int32_t width,
                                                                 int32_t height) {
  RUNTIME_EX_ASSERT(_defaultDoHitTest,
                    "QueryFramebuffer: The framebuffer was not setup for hit-testing. "
                    "Cannot read table IDs.");

  LOG_IF(WARNING, !_doHitTest)
      << "Requesting to read table ids from a framebuffer with hit-testing disabled";

  uint32_t myWidth = getWidth();
  uint32_t myHeight = getHeight();

  if (width < 0) {
    width = static_cast<int32_t>(myWidth);
  }

  if (height < 0) {
    height = static_cast<int32_t>(myHeight);
  }

  uint32_t widthToUse, heightToUse;
  if (clampWidthAndHeightToSrc(
          startx, starty, width, height, myWidth, myHeight, widthToUse, heightToUse)) {
    LOG(WARNING) << "QueryFramebuffer: bounds of the table ids to read ((x, y) = ("
                 << startx << ", " << starty << "), width = " << width
                 << ", height = " << height
                 << ") extend beyond the bounds of the framebuffer (width = " << myWidth
                 << ", height = " << myHeight
                 << "). Only pixels within the bounds will be read. The rest will be "
                    "initialized to 0.";
  }

  TableIdPtr pixels(new int32_t[width * height], std::default_delete<int32_t[]>());
  auto rawPixels = pixels.get();
  std::memset(rawPixels, 0, width * height * 4);
  if (widthToUse > 0 && heightToUse > 0) {
    auto glFbo = static_cast<GfxDriver::GL::GLFramebuffer*>(_fbo);
    glFbo->readPixels(Framebuffer::Attachment::kColor3,
                      startx,
                      starty,
                      widthToUse,
                      heightToUse,
                      PixelFormat::kR32I,
                      rawPixels);
  }

  return pixels;
}

QueryFramebuffer::IdBufferTuple QueryFramebuffer::readIdBuffers(int32_t width,
                                                                int32_t height) {
  // TODO(scb): lots of redundant checks going through these 3 functions, but that's
  // cleanup for later. This at least pulls the 3 calls into this class instead of having
  // them scattered in several places in QueryRenderer.cpp
  return {readRowIdBuffer(true, 0, 0, width, height),
          readRowIdBuffer(false, 0, 0, width, height),
          readTableIdBuffer(0, 0, width, height)};
}

std::shared_ptr<float> QueryFramebuffer::readDepthBuffer(uint32_t startx,
                                                         uint32_t starty,
                                                         int32_t width,
                                                         int32_t height) {
  RUNTIME_EX_ASSERT(_defaultDoDepthTest,
                    "QueryFramebuffer: The framebuffer was not setup for depth testing. "
                    "Cannot read the depth buffer.");

  LOG_IF(WARNING, !_doDepthTest)
      << "Requesting to read depth values from a framebuffer with depth-testing disabled";

  uint32_t myWidth = getWidth();
  uint32_t myHeight = getHeight();

  if (width < 0) {
    width = static_cast<int32_t>(myWidth);
  }

  if (height < 0) {
    height = static_cast<int32_t>(myHeight);
  }

  uint32_t widthToUse, heightToUse;
  if (clampWidthAndHeightToSrc(
          startx, starty, width, height, myWidth, myHeight, widthToUse, heightToUse)) {
    LOG(WARNING) << "QueryFramebuffer: bounds of the depth buffer to read ((x, y) = ("
                 << startx << ", " << starty << "), width = " << width
                 << ", height = " << height
                 << ") extend beyond the bounds of the framebuffer (width = " << myWidth
                 << ", height = " << myHeight
                 << "). Only pixels within the bounds will be read. The rest will be "
                    "initialized to 0.";
  }

  std::shared_ptr<float> pixels(new float[width * height],
                                std::default_delete<float[]>());
  auto rawPixels = pixels.get();
  std::memset(rawPixels, 0, width * height * sizeof(float));
  if (widthToUse > 0 && heightToUse > 0) {
    auto glFbo = static_cast<GfxDriver::GL::GLFramebuffer*>(_fbo);
    glFbo->readPixels(Framebuffer::Attachment::kDepth,
                      startx,
                      starty,
                      widthToUse,
                      heightToUse,
                      PixelFormat::kDepth32F,
                      rawPixels);
  }

  return pixels;
}

void QueryFramebuffer::blitToFramebuffer(QueryFramebuffer& dstFbo,
                                         const uint32_t startx,
                                         const uint32_t starty,
                                         const uint32_t width,
                                         const uint32_t height,
                                         const bool doColor,
                                         const bool doHit,
                                         const bool doDepth) {
  CHECK(dstFbo.getDeviceContext().getGpuId() == getDeviceContext().getGpuId());
  uint32_t myWidth = getWidth();
  uint32_t myHeight = getHeight();

  CHECK(myWidth == dstFbo.getWidth() && myHeight == dstFbo.getHeight());

  auto glFbo = static_cast<GfxDriver::GL::GLFramebuffer*>(_fbo);

  if (doColor) {
    glFbo->blitToFramebuffer(*(dstFbo.getFramebuffer()),
                             Framebuffer::Attachment::kColor0,
                             startx,
                             starty,
                             width,
                             height,
                             Framebuffer::Attachment::kColor0,
                             startx,
                             starty,
                             width,
                             height,
                             SamplerFilterMode::kNearest);
  }

  if (_doHitTest && doHit && dstFbo.doHitTest()) {
    glFbo->blitToFramebuffer(*(dstFbo.getFramebuffer()),
                             Framebuffer::Attachment::kColor1,
                             startx,
                             starty,
                             width,
                             height,
                             Framebuffer::Attachment::kColor1,
                             startx,
                             starty,
                             width,
                             height,
                             SamplerFilterMode::kNearest);

    if (_idTex1B) {
      glFbo->blitToFramebuffer(*(dstFbo.getFramebuffer()),
                               Framebuffer::Attachment::kColor2,
                               startx,
                               starty,
                               width,
                               height,
                               Framebuffer::Attachment::kColor2,
                               startx,
                               starty,
                               width,
                               height,
                               SamplerFilterMode::kNearest);
    }

    glFbo->blitToFramebuffer(*(dstFbo.getFramebuffer()),
                             Framebuffer::Attachment::kColor3,
                             startx,
                             starty,
                             width,
                             height,
                             Framebuffer::Attachment::kColor3,
                             startx,
                             starty,
                             width,
                             height,
                             SamplerFilterMode::kNearest);
  }

  if (_doDepthTest && doDepth && dstFbo.doDepthTest()) {
    glFbo->blitToFramebuffer(*(dstFbo.getFramebuffer()),
                             Framebuffer::Attachment::kDepth,
                             startx,
                             starty,
                             width,
                             height,
                             Framebuffer::Attachment::kDepth,
                             startx,
                             starty,
                             width,
                             height,
                             SamplerFilterMode::kNearest);
  }
}

void QueryFramebuffer::copyRowIdBufferToPbo(QueryIdMapPixelBufferUIntShPtr& pbo,
                                            const bool leastSignificantBits) {
  RUNTIME_EX_ASSERT(pbo != nullptr,
                    "Pbo is empty. Cannot copy pixels to an undefined pbo.");

  RUNTIME_EX_ASSERT((leastSignificantBits && _idTex1A != nullptr) ||
                        (!leastSignificantBits && _idTex1B),
                    "QueryFramebuffer: The framebuffer was not setup for an ID map. "
                    "Cannot copy ID map to pixel buffer object.");

  uint32_t myWidth = getWidth();
  uint32_t myHeight = getHeight();

  uint32_t pboWidth = pbo->getWidth();
  uint32_t pboHeight = pbo->getHeight();

  RUNTIME_EX_ASSERT(pboWidth <= myWidth && pboHeight <= myHeight,
                    "The pbo for the idmap is too big for the framebuffer. It is " +
                        std::to_string(pboWidth) + "x" + std::to_string(pboHeight) +
                        " and the fbo is " + std::to_string(myWidth) + "x" +
                        std::to_string(myHeight) +
                        ". The pbo size needs to be <= the fbo size.");

  // TODO(croot): should we initialize the buffer to something? Like all 0s beforehand?
  // If so, see glClearBufferData()/glClearBufferSubData()
  CHECK(myWidth > 0 && myHeight > 0);

  auto glContext = OpenGLContext::getGLFromDevice(getDeviceContext());
  glContext->bindWritePixelBuffer(pbo->getPixelBuffer2d());
  auto glFbo = static_cast<GfxDriver::GL::GLFramebuffer*>(_fbo);
  glFbo->copyPixelsToBoundPixelBuffer(
      (leastSignificantBits ? Framebuffer::Attachment::kColor1
                            : Framebuffer::Attachment::kColor2),
      0,
      0,
      pboWidth,
      pboHeight,
      0,
      PixelFormat::kR32UI);
  glContext->bindWritePixelBuffer(nullptr);
}

void QueryFramebuffer::copyTableIdBufferToPbo(QueryIdMapPixelBufferIntShPtr& pbo) {
  RUNTIME_EX_ASSERT(pbo != nullptr,
                    "Pbo is empty. Cannot copy pixels to an undefined pbo.");

  RUNTIME_EX_ASSERT(_idTex2 != nullptr,
                    "QueryFramebuffer: The framebuffer was not setup for an ID map. "
                    "Cannot copy ID map to pixel buffer object.");

  uint32_t myWidth = getWidth();
  uint32_t myHeight = getHeight();

  uint32_t pboWidth = pbo->getWidth();
  uint32_t pboHeight = pbo->getHeight();

  RUNTIME_EX_ASSERT(pboWidth <= myWidth && pboHeight <= myHeight,
                    "The pbo for the idmap is too big for the framebuffer. It is " +
                        std::to_string(pboWidth) + "x" + std::to_string(pboHeight) +
                        " and the fbo is " + std::to_string(myWidth) + "x" +
                        std::to_string(myHeight) +
                        ". The pbo size needs to be <= the fbo size.");

  // TODO(croot): should we initialize the buffer to something? Like all 0s beforehand?
  // If so, see glClearBufferData()/glClearBufferSubData()
  CHECK(myWidth > 0 && myHeight > 0);

  auto glContext = OpenGLContext::getGLFromDevice(getDeviceContext());
  glContext->bindWritePixelBuffer(pbo->getPixelBuffer2d());
  auto glFbo = static_cast<GfxDriver::GL::GLFramebuffer*>(_fbo);
  glFbo->copyPixelsToBoundPixelBuffer(
      Framebuffer::Attachment::kColor3, 0, 0, pboWidth, pboHeight, 0, PixelFormat::kR32I);
  glContext->bindWritePixelBuffer(nullptr);
}

Texture2d* QueryFramebuffer::createFboTexture2d(const std::string& resourceTrackingString,
                                                ResourceManager& rsrcMgr,
                                                FboAttachment texType,
                                                uint32_t width,
                                                uint32_t height,
                                                uint32_t numSamples) {
  switch (texType) {
    case FboAttachment::Color:
      return rsrcMgr.createTexture2d(
          resourceTrackingString, width, height, PixelFormat::kRGBA8, numSamples);
    case FboAttachment::ID1A:
    case FboAttachment::ID1B:
      return rsrcMgr.createTexture2d(
          resourceTrackingString, width, height, PixelFormat::kR32UI, numSamples);
    case FboAttachment::ID2:
      // The ID2_BUFFER is used to store the table-id of the id stored in ID_BUFFER.
      // We need the table id hit-testing in multi-layer rendering.
      return rsrcMgr.createTexture2d(
          resourceTrackingString, width, height, PixelFormat::kR32I, numSamples);
    case FboAttachment::Depth:
      return rsrcMgr.createTexture2d(
          resourceTrackingString, width, height, PixelFormat::kDepth32F, numSamples);
    case FboAttachment::Depth_And_Stencil:
      return rsrcMgr.createTexture2d(resourceTrackingString,
                                     width,
                                     height,
                                     PixelFormat::kDepth32FStencil8,
                                     numSamples);
    default:
      CHECK(false);
  }

  return nullptr;
}

}  // namespace QueryRenderer
