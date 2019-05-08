#include "GLTexture2d.h"
#include <glbinding-aux/types_to_string.h>
#include <glbinding/gl/functions.h>
#include "../MapDGL.h"
#include "../OpenGLContext.h"
#include "GLPixelBuffer2d.h"

using namespace gl;

namespace GfxDriver {
namespace GL {

static void resizeTexture2d(GLenum& target,
                            GLuint tex,
                            GLint width,
                            GLint height,
                            PixelFormat pixelFormat,
                            int numSamples = 1,
                            GLTexture2dSampleProps* sampleProps = nullptr,
                            const GLvoid* pixelData = nullptr,
                            bool keepBound = false) {
  int maxSize = -1;
  MAPD_CHECK_GL_ERROR(glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxSize));

  RUNTIME_EX_ASSERT(width <= maxSize,
                    "Cannot resize texture with width " + std::to_string(width) +
                        ". It exceeds the max width of " + std::to_string(maxSize));
  RUNTIME_EX_ASSERT(height <= maxSize,
                    "Cannot resize texture with height " + std::to_string(height) +
                        ". It exceeds the max height of " + std::to_string(maxSize));

  int maxSamples = -1;
  MAPD_CHECK_GL_ERROR(glGetIntegerv(GL_MAX_SAMPLES, &maxSamples));
  RUNTIME_EX_ASSERT(numSamples <= maxSamples,
                    "Cannot resize texture with " + std::to_string(numSamples) +
                        " samples. The render context only supports " +
                        std::to_string(maxSamples) + " samples.");

  GLenum bindingTarget = GL_TEXTURE_BINDING_2D;

  CHECK(numSamples > 0);

  RUNTIME_EX_ASSERT(
      !pixelData || numSamples == 1,
      "Initializing a multisampled 2D texture with pixel data is unsupported.");

  if (numSamples > 1) {
    if (target != GL_TEXTURE_2D_MULTISAMPLE) {
      LOG(WARNING) << "resizeTexture2d(): target " << target
                   << " is the wrong type for a 2D texture with multisampling. Changing "
                      "the target to "
                   << GL_TEXTURE_2D_MULTISAMPLE << ".";
      target = GL_TEXTURE_2D_MULTISAMPLE;
    }

    bindingTarget = GL_TEXTURE_BINDING_2D_MULTISAMPLE;
  } else if (target != GL_TEXTURE_2D) {
    LOG(WARNING) << "resizeTexture2d(): target " << target
                 << " is the wrong type for a 2D texture without multisampling. Changing "
                    "the target to "
                 << GL_TEXTURE_2D << ".";
    target = GL_TEXTURE_2D;
  }

  GLint currTex = tex;
  if (!keepBound) {
    MAPD_CHECK_GL_ERROR(glGetIntegerv(bindingTarget, &currTex));
  }

  MAPD_CHECK_GL_ERROR(glBindTexture(target, tex));

  if (sampleProps && numSamples == 1) {
    sampleProps->apply(target);
  }

  const auto& glPixelFormat = pixelFormatToGLEnum(pixelFormat);
  if (numSamples > 1) {
    MAPD_CHECK_GL_ERROR(glTexImage2DMultisample(
        target, numSamples, glPixelFormat.internalFormat, width, height, GL_TRUE));
  } else {
    MAPD_CHECK_GL_ERROR(glTexImage2D(target,
                                     0,
                                     glPixelFormat.internalFormat,
                                     width,
                                     height,
                                     0,
                                     glPixelFormat.pixelFormat,
                                     glPixelFormat.pixelType,
                                     pixelData));
  }

  if (currTex != static_cast<GLint>(tex)) {
    // now reset the context bound state back
    MAPD_CHECK_GL_ERROR(glBindTexture(target, currTex));
  }
}

GLTexture2dSampleProps::GLTexture2dSampleProps()
    : minFilter(GL_NEAREST)
    , magFilter(GL_LINEAR)
    , wrapS(GL_CLAMP_TO_EDGE)
    , wrapT(GL_CLAMP_TO_EDGE) {}

GLTexture2dSampleProps::GLTexture2dSampleProps(const GLenum minFilter,
                                               const GLenum magFilter,
                                               const GLenum wrapS,
                                               const GLenum wrapT)
    : minFilter(minFilter), magFilter(magFilter), wrapS(wrapS), wrapT(wrapT) {}

GLTexture2dSampleProps::GLTexture2dSampleProps(const GLTexture2dSampleProps& props)
    : minFilter(props.minFilter)
    , magFilter(props.magFilter)
    , wrapS(props.wrapS)
    , wrapT(props.wrapT) {}

GLTexture2dSampleProps::GLTexture2dSampleProps(GLTexture2dSampleProps&& props)
    : minFilter(std::move(props.minFilter))
    , magFilter(std::move(props.magFilter))
    , wrapS(std::move(props.wrapS))
    , wrapT(std::move(props.wrapT)) {}

bool GLTexture2dSampleProps::operator==(const GLTexture2dSampleProps& rhs) const {
  return (minFilter == rhs.minFilter && magFilter == rhs.magFilter &&
          wrapS == rhs.wrapS && wrapT == rhs.wrapT);
}

bool GLTexture2dSampleProps::operator!=(const GLTexture2dSampleProps& rhs) const {
  return !(operator==(rhs));
}

GLTexture2dSampleProps& GLTexture2dSampleProps::operator=(
    const GLTexture2dSampleProps& rhs) {
  minFilter = rhs.minFilter;
  magFilter = rhs.magFilter;
  wrapS = rhs.wrapS;
  wrapT = rhs.wrapT;

  return *this;
}

void GLTexture2dSampleProps::apply(const GLenum target) {
  MAPD_CHECK_GL_ERROR(glTexParameteri(target, GL_TEXTURE_MIN_FILTER, minFilter));
  MAPD_CHECK_GL_ERROR(glTexParameteri(target, GL_TEXTURE_MAG_FILTER, magFilter));
  MAPD_CHECK_GL_ERROR(glTexParameteri(target, GL_TEXTURE_WRAP_S, wrapS));
  MAPD_CHECK_GL_ERROR(glTexParameteri(target, GL_TEXTURE_WRAP_T, wrapT));
}

GLTexture2d::GLTexture2d(const DeviceContext& deviceCtx,
                         uint32_t width,
                         uint32_t height,
                         PixelFormat pixelFormat,
                         uint32_t numSamples,
                         const GLTexture2dSampleProps& sampleProps,
                         const GLvoid* pixelData)
    : GLResource(deviceCtx, GLResourceType::TEXTURE_2D)
    , _width(width)
    , _height(height)
    , _pixelFormat(pixelFormat)
    , _sampleProps(sampleProps)
    , _numSamples(numSamples)
    , _textureId(0) {
  RUNTIME_EX_ASSERT(width > 0 && height > 0,
                    "Invalid dimensions for the texture. Dimensions must be > 0");
  _initResource(pixelData);
}

GLTexture2d::~GLTexture2d() {
  cleanupResource();
}

GLenum GLTexture2d::getTarget() const {
  if (_numSamples > 1) {
    return GL_TEXTURE_2D_MULTISAMPLE;
  }
  return GL_TEXTURE_2D;
}

void GLTexture2d::_initResource(const GLvoid* pixelData) {
  RUNTIME_EX_ASSERT(_numSamples > 0,
                    "Invalid number of samples " + std::to_string(_numSamples));

  if (_numSamples > 1) {
    _target = GL_TEXTURE_2D_MULTISAMPLE;
  } else {
    _target = GL_TEXTURE_2D;
  }

  MAPD_CHECK_GL_ERROR(glGenTextures(1, &_textureId));

  resizeTexture2d(_target,
                  _textureId,
                  _width,
                  _height,
                  _pixelFormat,
                  _numSamples,
                  &_sampleProps,
                  pixelData);

  setUsable();
}

void GLTexture2d::_cleanupResource() {
  if (_textureId) {
    MAPD_CHECK_GL_ERROR(glDeleteTextures(1, &_textureId));
    _textureId = 0;
  }

  _makeEmpty();
}

void GLTexture2d::_makeEmpty() {
  _width = _height = 0;
  _textureId = 0;
}

void GLTexture2d::clear(const PixelFormat pixelFormat, void* pixelData) {
  CHECK(_pixelFormat == pixelFormat);
  const auto& glPixelFormat = pixelFormatToGLEnum(_pixelFormat);
  MAPD_CHECK_GL_ERROR(glClearTexImage(
      _textureId, 0, glPixelFormat.pixelFormat, glPixelFormat.pixelType, pixelData));
}

void GLTexture2d::clearRegion(const uint32_t startx,
                              const uint32_t starty,
                              const uint32_t width,
                              const uint32_t height,
                              const PixelFormat pixelFormat,
                              void* pixelData) {
  CHECK(_pixelFormat == pixelFormat);
  RUNTIME_EX_ASSERT(
      startx + width <= _width && starty + height <= _height,
      "The clear area: [" + std::to_string(startx) + "," + std::to_string(starty) +
          "] x [" + std::to_string(startx + width) + "," +
          std::to_string(starty + height) +
          "] extends beyond the bounds of the GLTexture2D: " + std::to_string(_width) +
          "x" + std::to_string(_height) + ".");

  const auto& glPixelFormat = pixelFormatToGLEnum(_pixelFormat);
  MAPD_CHECK_GL_ERROR(glClearTexSubImage(_textureId,
                                         0,
                                         startx,
                                         starty,
                                         0,
                                         width,
                                         height,
                                         1,
                                         glPixelFormat.pixelFormat,
                                         glPixelFormat.pixelType,
                                         pixelData));
}

void GLTexture2d::resize(uint32_t width, uint32_t height) {
  if (width != _width || height != _height) {
    RUNTIME_EX_ASSERT(width > 0 && height > 0,
                      "Invalid dimensions " + std::to_string(width) + "x" +
                          std::to_string(height) +
                          " for the texture. Dimensions must be > 0");

    validateUsability(__FILE__, __LINE__);

    _width = width;
    _height = height;

    // TODO(croot): do we need to supply the sample props down on a resize or will
    // the stay intact?
    resizeTexture2d(
        _target, _textureId, _width, _height, _pixelFormat, _numSamples, &_sampleProps);
  }
}

void GLTexture2d::uploadPixelsToTexture(const uint32_t width,
                                        const uint32_t height,
                                        const PixelFormat pixelFormat,
                                        const GLvoid* pixelData,
                                        const uint32_t startx,
                                        const uint32_t starty) {
  CHECK(pixelFormat == _pixelFormat);

  RUNTIME_EX_ASSERT(_numSamples == 1,
                    "Cannot copy pixels from to a multi-sampled 2d texture");

  auto myWidth = getWidth();
  auto myHeight = getHeight();
  RUNTIME_EX_ASSERT(
      startx < myWidth && startx + width <= myWidth && starty < myHeight &&
          starty + height <= myHeight,
      "The area of pixels to set: " + std::to_string(width) + "x" +
          std::to_string(height) + " starting at [" + std::to_string(startx) + ", " +
          std::to_string(starty) +
          "] extends beyond the bounds of the textures in the GLTexture2d: " +
          std::to_string(myWidth) + "x" + std::to_string(myHeight) + ".");

  // TODO(croot): do something to verify that the pixel format uploaded matches that of
  // the internal texture?

  // TODO(croot): support mipmaps
  // TODO(croot): support byte offset into pbo data?

  CHECK(_target == GL_TEXTURE_2D);

  GLint currTex;
  MAPD_CHECK_GL_ERROR(glGetIntegerv(GL_TEXTURE_BINDING_2D, &currTex));
  MAPD_CHECK_GL_ERROR(glBindTexture(_target, _textureId));

  const auto& glPixelFormat = pixelFormatToGLEnum(_pixelFormat);
  MAPD_CHECK_GL_ERROR(glTexSubImage2D(_target,
                                      0,
                                      startx,
                                      starty,
                                      width,
                                      height,
                                      glPixelFormat.pixelFormat,
                                      glPixelFormat.pixelType,
                                      pixelData));

  if (currTex != static_cast<GLint>(_textureId)) {
    // now reset the context bound state back
    MAPD_CHECK_GL_ERROR(glBindTexture(_target, currTex));
  }
}

void GLTexture2d::getPixels(const PixelFormat pixelFormat, GLvoid* pixelData) {
  // TODO(croot): check that the pixel format/type of the pbo is compatible with
  // the internal format of the GLTexture2dArray
  CHECK(pixelFormat == _pixelFormat);

  // TODO(croot): should we templatize this function so that the pixelFormat/type are
  // implied? Doing so could also indicate size. Otherwise it's up to the user
  // here to make sure pixelData is properly allocated to handle the pixel transfer.
  // If not, a crash will likely ensue.

  // TODO(croot): Should we take into account GL_PACK_ALIGNMENT parameters?
  RUNTIME_EX_ASSERT(_numSamples == 1,
                    "Cannot get pixels from a multi-sampled 2d texture");

  CHECK(_target == GL_TEXTURE_2D);

  GLint currTex;
  MAPD_CHECK_GL_ERROR(glGetIntegerv(GL_TEXTURE_BINDING_2D, &currTex));
  MAPD_CHECK_GL_ERROR(glBindTexture(_target, _textureId));

  const auto& glPixelFormat = pixelFormatToGLEnum(_pixelFormat);
  MAPD_CHECK_GL_ERROR(glGetTexImage(
      _target, 0, glPixelFormat.pixelFormat, glPixelFormat.pixelType, pixelData));

  if (currTex != static_cast<GLint>(_textureId)) {
    // now reset the context bound state back
    MAPD_CHECK_GL_ERROR(glBindTexture(_target, currTex));
  }
}

void GLTexture2d::getPixels(const uint32_t width,
                            const uint32_t height,
                            const PixelFormat pixelFormat,
                            GLvoid* pixelData,
                            const GLsizei bufSize,
                            const uint32_t startx,
                            const uint32_t starty) {
  // TODO(croot): check that the pixel format/type of the pbo is compatible with
  // the internal format of the GLTexture2dArray
  CHECK(pixelFormat == _pixelFormat);

  // TODO(croot): should we templatize this function so that the pixelFormat/type are
  // implied? Doing so could also indicate size. Otherwise it's up to the user
  // here to make sure pixelData is properly allocated to handle the pixel transfer.
  // If not, a crash will likely ensue.

  // TODO(croot): Should we take into account GL_PACK_ALIGNMENT parameters?
  RUNTIME_EX_ASSERT(_numSamples == 1,
                    "Cannot get pixels from a multi-sampled 2d texture");

  CHECK(_target == GL_TEXTURE_2D);

  // we use the bindless glGetTextureSubImage, so no need to change the binding

  const auto& glPixelFormat = pixelFormatToGLEnum(_pixelFormat);
  MAPD_CHECK_GL_ERROR(glGetTextureSubImage(_textureId,
                                           0,
                                           startx,
                                           starty,
                                           0,
                                           width,
                                           height,
                                           1,
                                           glPixelFormat.pixelFormat,
                                           glPixelFormat.pixelType,
                                           bufSize,
                                           pixelData));
}

}  // namespace GL
}  // namespace GfxDriver
