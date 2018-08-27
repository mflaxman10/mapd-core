#include "QueryFramebuffer.h"
#include "QueryIdMapPixelBuffer.h"
#include "QueryRenderCompositor.h"

#include <Rendering/Renderer/GL/GLRenderer.h>
#include <Rendering/Renderer/GL/GLResourceManager.h>

#include <cstring>

using namespace gl;

namespace QueryRenderer {

using ::Rendering::GL::GLRenderer;
using ::Rendering::GL::GLResourceManagerShPtr;
using ::Rendering::GL::Resources::FboBind;
using ::Rendering::GL::Resources::GLFramebufferAttachmentMap;
using ::Rendering::GL::Resources::GLTexture2dShPtr;

static bool clampWidthAndHeightToSrc(size_t startx,
                                     size_t starty,
                                     int width,
                                     int height,
                                     size_t srcWidth,
                                     size_t srcHeight,
                                     int& clampedWidth,
                                     int& clampedHeight) {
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
static void readIdBuffer(size_t startx,
                         size_t starty,
                         int width,
                         int height,
                         T* idBuffer,
                         const GLenum atchmt,
                         ::Rendering::GL::Resources::GLTexture2dShPtr& txt,
                         ::Rendering::GL::Resources::GLFramebufferShPtr& fbo) {}

QueryFramebuffer::QueryFramebuffer(::Rendering::Renderer* renderer,
                                   int width,
                                   int height,
                                   bool doHitTest,
                                   bool doDepthTest,
                                   bool doStencil,
                                   size_t numSamples,
                                   const bool useInt64Id)
    : _defaultDoHitTest(doHitTest)
    , _defaultDoDepthTest(doDepthTest)
    , _defaultDoStencil(doStencil)
    , _doHitTest(doHitTest)
    , _doDepthTest(doDepthTest)
    , _doStencil(doStencil) {
  _init(renderer, width, height, numSamples, useInt64Id);
}

QueryFramebuffer::QueryFramebuffer(QueryRenderCompositor* compositor,
                                   ::Rendering::Renderer* renderer,
                                   const bool useInt64Id,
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
    , _doStencil(overrideStencil ? *overrideStencil : compositor->doStencil()) {
  _init(compositor, renderer, useInt64Id);
}

QueryFramebuffer::~QueryFramebuffer() {}

void QueryFramebuffer::_init(::Rendering::Renderer* renderer,
                             int width,
                             int height,
                             size_t numSamples,
                             const bool useInt64Id) {
  GLResourceManagerShPtr rsrcMgr =
      dynamic_cast<GLRenderer*>(renderer)->getResourceManager();

  _rgbaTex = createFboTexture2d(rsrcMgr, FboAttachment::Color, width, height, numSamples);

  GLFramebufferAttachmentMap attachments({{GL_COLOR_ATTACHMENT0, _rgbaTex}});

  if (_defaultDoHitTest) {
    _idTex1A =
        createFboTexture2d(rsrcMgr, FboAttachment::ID1A, width, height, numSamples);
    attachments.insert({GL_COLOR_ATTACHMENT1, _idTex1A});

    if (useInt64Id) {
      _idTex1B =
          createFboTexture2d(rsrcMgr, FboAttachment::ID1B, width, height, numSamples);
      attachments.insert({GL_COLOR_ATTACHMENT2, _idTex1B});
    }

    _idTex2 = createFboTexture2d(rsrcMgr, FboAttachment::ID2, width, height, numSamples);
    attachments.insert({GL_COLOR_ATTACHMENT3, _idTex2});
  }

  if (_defaultDoDepthTest && _defaultDoStencil) {
    _depthTex = createFboTexture2d(
        rsrcMgr, FboAttachment::Depth_And_Stencil, width, height, numSamples);
    attachments.insert({GL_DEPTH_ATTACHMENT, _depthTex});
    attachments.insert({GL_STENCIL_ATTACHMENT, _depthTex});
  } else if (_defaultDoDepthTest) {
    _depthTex =
        createFboTexture2d(rsrcMgr, FboAttachment::Depth, width, height, numSamples);
    attachments.insert({GL_DEPTH_ATTACHMENT, _depthTex});
  }

  _fbo = rsrcMgr->createFramebuffer(attachments);
}

void QueryFramebuffer::_init(QueryRenderCompositor* compositor,
                             ::Rendering::Renderer* renderer,
                             const bool useInt64Id) {
  GLRenderer* glRenderer = dynamic_cast<GLRenderer*>(renderer);
  GLResourceManagerShPtr rsrcMgr = glRenderer->getResourceManager();

  _rgbaTex = compositor->createFboTexture2d(glRenderer, FboAttachment::Color);
  GLFramebufferAttachmentMap attachments({{GL_COLOR_ATTACHMENT0, _rgbaTex}});

  if (_defaultDoHitTest) {
    _idTex1A = compositor->createFboTexture2d(glRenderer, FboAttachment::ID1A);
    attachments.insert({GL_COLOR_ATTACHMENT1, _idTex1A});

    if (useInt64Id) {
      _idTex1B = compositor->createFboTexture2d(glRenderer, FboAttachment::ID1B);
      attachments.insert({GL_COLOR_ATTACHMENT2, _idTex1B});
    }

    _idTex2 = compositor->createFboTexture2d(glRenderer, FboAttachment::ID2);
    attachments.insert({GL_COLOR_ATTACHMENT3, _idTex2});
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
    _depthTex = createFboTexture2d(rsrcMgr,
                                   FboAttachment::Depth_And_Stencil,
                                   compositor->getWidth(),
                                   compositor->getHeight(),
                                   compositor->getNumSamples());
    attachments.insert({GL_DEPTH_ATTACHMENT, _depthTex});
    attachments.insert({GL_STENCIL_ATTACHMENT, _depthTex});
  } else if (_defaultDoDepthTest) {
    _depthTex = createFboTexture2d(rsrcMgr,
                                   FboAttachment::Depth,
                                   compositor->getWidth(),
                                   compositor->getHeight(),
                                   compositor->getNumSamples());
    attachments.insert({GL_DEPTH_ATTACHMENT, _depthTex});
  }

  _fbo = rsrcMgr->createFramebuffer(attachments);
}

void QueryFramebuffer::resize(int width, int height) {
  CHECK(_fbo);
  _fbo->resize(width, height);
}

size_t QueryFramebuffer::getWidth() const {
  return _fbo->getWidth();
}

size_t QueryFramebuffer::getHeight() const {
  return _fbo->getHeight();
}

size_t QueryFramebuffer::getNumSamples() const {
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

::Rendering::Renderer* QueryFramebuffer::getRenderer() {
  return _fbo->getRenderer();
}

GLTexture2dShPtr QueryFramebuffer::getGLTexture2d(FboAttachment texType) const {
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

GLuint QueryFramebuffer::getId(FboAttachment buffer) {
  switch (buffer) {
    case FboAttachment::Color:
      return (_rgbaTex ? _rgbaTex->getId() : 0);
    case FboAttachment::ID1A:
      return (_idTex1A ? _idTex1A->getId() : 0);
    case FboAttachment::ID1B:
      return (_idTex1B ? _idTex1B->getId() : 0);
    case FboAttachment::ID2:
      return (_idTex2 ? _idTex2->getId() : 0);
    case FboAttachment::Depth:
    case FboAttachment::Depth_And_Stencil:
      return (_depthTex ? _depthTex->getId() : 0);
    default:
      return 0;
  }
  return 0;
}

std::pair<std::vector<GLenum>, std::vector<GLenum>>
QueryFramebuffer::_getEnabledDisabledAttachments() const {
  std::vector<GLenum> enableAttachments = {};
  std::vector<GLenum> disableAttachments = {};

  if (_doHitTest) {
    enableAttachments.push_back(GL_COLOR_ATTACHMENT1);
    if (_idTex1B) {
      enableAttachments.push_back(GL_COLOR_ATTACHMENT2);
    } else {
      disableAttachments.push_back(GL_COLOR_ATTACHMENT2);
    }
    enableAttachments.push_back(GL_COLOR_ATTACHMENT3);
  } else if (_defaultDoHitTest) {
    disableAttachments.push_back(GL_COLOR_ATTACHMENT1);
    disableAttachments.push_back(GL_COLOR_ATTACHMENT2);
    disableAttachments.push_back(GL_COLOR_ATTACHMENT3);
  }

  if (_doDepthTest) {
    enableAttachments.push_back(GL_DEPTH_ATTACHMENT);
  } else if (_defaultDoDepthTest) {
    disableAttachments.push_back(GL_DEPTH_ATTACHMENT);
  }

  return {std::move(enableAttachments), std::move(disableAttachments)};
}

void QueryFramebuffer::bindToRenderer(::Rendering::Renderer* renderer, FboBind bindType) {
  dynamic_cast<GLRenderer*>(renderer)->bindFramebuffer(_fbo, bindType);

  if (bindType == FboBind::DRAW || bindType == FboBind::READ_AND_DRAW) {
    auto attachments = _getEnabledDisabledAttachments();

    _fbo->enableAttachments(attachments.first);
    _fbo->disableAttachments(attachments.second);

    _fbo->activateEnabledAttachmentsForDrawing();
  }
}

std::shared_ptr<unsigned char> QueryFramebuffer::readColorBuffer(size_t startx,
                                                                 size_t starty,
                                                                 int width,
                                                                 int height) {
  size_t myWidth = getWidth();
  size_t myHeight = getHeight();

  if (width < 0) {
    width = myWidth;
  }

  if (height < 0) {
    height = myHeight;
  }

  int widthToUse, heightToUse;
  if (clampWidthAndHeightToSrc(
          startx, starty, width, height, myWidth, myHeight, widthToUse, heightToUse)) {
    LOG(WARNING) << "QueryFramebuffer: bounds of the pixels to read ((x, y) = (" << startx
                 << ", " << starty << "), width = " << width << ", height = " << height
                 << ") extend beyond the bounds of the framebuffer (width = " << myWidth
                 << ", height = " << myHeight
                 << "). Only pixels within the bounds will be read. The rest will be "
                    "initialized to (0,0,0,0).";
  }

  std::shared_ptr<unsigned char> pixels(new unsigned char[width * height * 4],
                                        std::default_delete<unsigned char[]>());
  unsigned char* rawPixels = pixels.get();
  std::memset(rawPixels, 0, width * height * 4 * sizeof(unsigned char));

  if (widthToUse > 0 && heightToUse > 0) {
    _fbo->readPixels(GL_COLOR_ATTACHMENT0,
                     startx,
                     starty,
                     widthToUse,
                     heightToUse,
                     GL_RGBA,
                     GL_UNSIGNED_BYTE,
                     rawPixels);
  }

  return pixels;
}

std::shared_ptr<unsigned int> QueryFramebuffer::readRowIdBuffer(
    const bool leastSignificantBits,
    size_t startx,
    size_t starty,
    int width,
    int height) {
  RUNTIME_EX_ASSERT(_defaultDoHitTest,
                    "QueryFramebuffer: The framebuffer was not setup for hit-testing. "
                    "Cannot read row IDs.");

  LOG_IF(WARNING, !_doHitTest)
      << "Requesting to read row ids from a framebuffer with hit-testing disabled";

  size_t myWidth = getWidth();
  size_t myHeight = getHeight();

  if (width < 0) {
    width = myWidth;
  }

  if (height < 0) {
    height = myHeight;
  }

  std::shared_ptr<unsigned int> pixels;
  if ((leastSignificantBits || _idTex1B)) {
    int widthToUse, heightToUse;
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

    pixels.reset(new unsigned int[width * height], std::default_delete<unsigned int[]>());
    auto rawPixels = pixels.get();
    std::memset(rawPixels, 0, width * height * sizeof(unsigned int));
    if (widthToUse > 0 && heightToUse > 0) {
      _fbo->readPixels(
          (leastSignificantBits ? GL_COLOR_ATTACHMENT1 : GL_COLOR_ATTACHMENT2),
          startx,
          starty,
          widthToUse,
          heightToUse,
          GL_RED_INTEGER,
          GL_UNSIGNED_INT,
          rawPixels);
    }
  }

  return pixels;
}

std::shared_ptr<int> QueryFramebuffer::readTableIdBuffer(size_t startx,
                                                         size_t starty,
                                                         int width,
                                                         int height) {
  RUNTIME_EX_ASSERT(_defaultDoHitTest,
                    "QueryFramebuffer: The framebuffer was not setup for hit-testing. "
                    "Cannot read table IDs.");

  LOG_IF(WARNING, !_doHitTest)
      << "Requesting to read table ids from a framebuffer with hit-testing disabled";

  size_t myWidth = getWidth();
  size_t myHeight = getHeight();

  if (width < 0) {
    width = myWidth;
  }

  if (height < 0) {
    height = myHeight;
  }

  int widthToUse, heightToUse;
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

  std::shared_ptr<int> pixels(new int[width * height], std::default_delete<int[]>());
  auto rawPixels = pixels.get();
  std::memset(rawPixels, 0, width * height * sizeof(int));
  if (widthToUse > 0 && heightToUse > 0) {
    _fbo->readPixels(GL_COLOR_ATTACHMENT3,
                     startx,
                     starty,
                     widthToUse,
                     heightToUse,
                     GL_RED_INTEGER,
                     GL_INT,
                     rawPixels);
  }

  return pixels;
}

std::shared_ptr<float> QueryFramebuffer::readDepthBuffer(size_t startx,
                                                         size_t starty,
                                                         int width,
                                                         int height) {
  RUNTIME_EX_ASSERT(_defaultDoDepthTest,
                    "QueryFramebuffer: The framebuffer was not setup for depth testing. "
                    "Cannot read the depth buffer.");

  LOG_IF(WARNING, !_doDepthTest)
      << "Requesting to read depth values from a framebuffer with depth-testing disabled";

  size_t myWidth = getWidth();
  size_t myHeight = getHeight();

  if (width < 0) {
    width = myWidth;
  }

  if (height < 0) {
    height = myHeight;
  }

  int widthToUse, heightToUse;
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
    _fbo->readPixels(GL_DEPTH_ATTACHMENT,
                     startx,
                     starty,
                     widthToUse,
                     heightToUse,
                     GL_DEPTH_COMPONENT,
                     GL_FLOAT,
                     rawPixels);
  }

  return pixels;
}

void QueryFramebuffer::blitToFramebuffer(QueryFramebuffer& dstFboPtr,
                                         const size_t startx,
                                         const size_t starty,
                                         const size_t width,
                                         const size_t height,
                                         const bool doColor,
                                         const bool doHit,
                                         const bool doDepth) {
  CHECK(dstFboPtr.getRenderer() == getRenderer());

  size_t myWidth = getWidth();
  size_t myHeight = getHeight();

  CHECK(myWidth == dstFboPtr.getWidth() && myHeight == dstFboPtr.getHeight());

  if (doColor) {
    _fbo->blitToFramebuffer(*(dstFboPtr.getGLFramebuffer()),
                            GL_COLOR_ATTACHMENT0,
                            startx,
                            starty,
                            width,
                            height,
                            GL_COLOR_ATTACHMENT0,
                            startx,
                            starty,
                            width,
                            height,
                            GL_NEAREST);
  }

  if (_doHitTest && doHit && dstFboPtr.doHitTest()) {
    _fbo->blitToFramebuffer(*(dstFboPtr.getGLFramebuffer()),
                            GL_COLOR_ATTACHMENT1,
                            startx,
                            starty,
                            width,
                            height,
                            GL_COLOR_ATTACHMENT1,
                            startx,
                            starty,
                            width,
                            height,
                            GL_NEAREST);

    if (_idTex1B) {
      _fbo->blitToFramebuffer(*(dstFboPtr.getGLFramebuffer()),
                              GL_COLOR_ATTACHMENT2,
                              startx,
                              starty,
                              width,
                              height,
                              GL_COLOR_ATTACHMENT2,
                              startx,
                              starty,
                              width,
                              height,
                              GL_NEAREST);
    }

    _fbo->blitToFramebuffer(*(dstFboPtr.getGLFramebuffer()),
                            GL_COLOR_ATTACHMENT3,
                            startx,
                            starty,
                            width,
                            height,
                            GL_COLOR_ATTACHMENT3,
                            startx,
                            starty,
                            width,
                            height,
                            GL_NEAREST);
  }

  if (_doDepthTest && doDepth && dstFboPtr.doDepthTest()) {
    _fbo->blitToFramebuffer(*(dstFboPtr.getGLFramebuffer()),
                            GL_DEPTH_ATTACHMENT,
                            startx,
                            starty,
                            width,
                            height,
                            GL_DEPTH_ATTACHMENT,
                            startx,
                            starty,
                            width,
                            height,
                            GL_NEAREST);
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

  size_t myWidth = getWidth();
  size_t myHeight = getHeight();

  size_t pboWidth = pbo->getWidth();
  size_t pboHeight = pbo->getHeight();

  RUNTIME_EX_ASSERT(pboWidth <= myWidth && pboHeight <= myHeight,
                    "The pbo for the idmap is too big for the framebuffer. It is " +
                        std::to_string(pboWidth) + "x" + std::to_string(pboHeight) +
                        " and the fbo is " + std::to_string(myWidth) + "x" +
                        std::to_string(myHeight) +
                        ". The pbo size needs to be <= the fbo size.");

  // TODO(croot): should we initialize the buffer to something? Like all 0s beforehand?
  // If so, see glClearBufferData()/glClearBufferSubData()
  CHECK(myWidth > 0 && myHeight > 0);

  auto renderer = _fbo->getRenderer();
  auto glRenderer = dynamic_cast<GLRenderer*>(renderer);
  glRenderer->bindWritePixelBuffer(pbo->getPixelBuffer2d());
  _fbo->copyPixelsToBoundPixelBuffer(
      (leastSignificantBits ? GL_COLOR_ATTACHMENT1 : GL_COLOR_ATTACHMENT2),
      0,
      0,
      pboWidth,
      pboHeight,
      0,
      GL_RED_INTEGER,
      GL_UNSIGNED_INT);
  glRenderer->bindWritePixelBuffer(nullptr);
}

void QueryFramebuffer::copyTableIdBufferToPbo(QueryIdMapPixelBufferIntShPtr& pbo) {
  RUNTIME_EX_ASSERT(pbo != nullptr,
                    "Pbo is empty. Cannot copy pixels to an undefined pbo.");

  RUNTIME_EX_ASSERT(_idTex2 != nullptr,
                    "QueryFramebuffer: The framebuffer was not setup for an ID map. "
                    "Cannot copy ID map to pixel buffer object.");

  size_t myWidth = getWidth();
  size_t myHeight = getHeight();

  size_t pboWidth = pbo->getWidth();
  size_t pboHeight = pbo->getHeight();

  RUNTIME_EX_ASSERT(pboWidth <= myWidth && pboHeight <= myHeight,
                    "The pbo for the idmap is too big for the framebuffer. It is " +
                        std::to_string(pboWidth) + "x" + std::to_string(pboHeight) +
                        " and the fbo is " + std::to_string(myWidth) + "x" +
                        std::to_string(myHeight) +
                        ". The pbo size needs to be <= the fbo size.");

  // TODO(croot): should we initialize the buffer to something? Like all 0s beforehand?
  // If so, see glClearBufferData()/glClearBufferSubData()
  CHECK(myWidth > 0 && myHeight > 0);

  auto renderer = _fbo->getRenderer();
  auto glRenderer = dynamic_cast<GLRenderer*>(renderer);
  glRenderer->bindWritePixelBuffer(pbo->getPixelBuffer2d());
  _fbo->copyPixelsToBoundPixelBuffer(
      GL_COLOR_ATTACHMENT3, 0, 0, pboWidth, pboHeight, 0, GL_RED_INTEGER, GL_INT);
  glRenderer->bindWritePixelBuffer(nullptr);
}

GLTexture2dShPtr QueryFramebuffer::createFboTexture2d(GLResourceManagerShPtr& rsrcMgr,
                                                      FboAttachment texType,
                                                      size_t width,
                                                      size_t height,
                                                      size_t numSamples) {
  switch (texType) {
    case FboAttachment::Color:
      return rsrcMgr->createTexture2d(
          width, height, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, numSamples);
    case FboAttachment::ID1A:
    case FboAttachment::ID1B:
      return rsrcMgr->createTexture2d(
          width, height, GL_R32UI, GL_RED_INTEGER, GL_UNSIGNED_INT, numSamples);
    case FboAttachment::ID2:
      // The ID2_BUFFER is used to store the table-id of the id stored in ID_BUFFER.
      // We need the table id hit-testing in multi-layer rendering.
      return rsrcMgr->createTexture2d(
          width, height, GL_R32I, GL_RED_INTEGER, GL_INT, numSamples);
    case FboAttachment::Depth:
      return rsrcMgr->createTexture2d(
          width, height, GL_DEPTH_COMPONENT32F, GL_DEPTH, GL_FLOAT, numSamples);
    case FboAttachment::Depth_And_Stencil:
      return rsrcMgr->createTexture2d(
          width, height, GL_DEPTH32F_STENCIL8, GL_DEPTH_STENCIL, GL_FLOAT, numSamples);
    default:
      CHECK(false);
  }

  return nullptr;
}

}  // namespace QueryRenderer
