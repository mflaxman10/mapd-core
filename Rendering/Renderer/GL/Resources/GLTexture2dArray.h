#ifndef RENDERING_GL_RESOURCES_GLTEXTURE2DARRAY_H_
#define RENDERING_GL_RESOURCES_GLTEXTURE2DARRAY_H_

#include <vector>
#include "../Types.h"
#include "GLResource.h"
#include "GLTexture2d.h"
#include "Types.h"

namespace Rendering {
namespace GL {

namespace Resources {

class GLTexture2dArray : public GLResource {
 public:
  ~GLTexture2dArray();

  gl::GLuint getId() const final { return _textureArrayId; }

  // TODO (scb) remove getTarget. This is only called by GLShader
  // see note there.
  gl::GLenum getTarget() const;

  uint32_t getWidth() const { return _width; }
  uint32_t getHeight() const { return _height; }
  uint32_t getDepth() const { return _depth; }
  gl::GLenum getInternalFormat() const { return _internalFormat; }
  uint32_t getNumSamples() const { return _numSamples; }

  // NOTE: cannot resize a texture array after it's been initialized.
  // It is considered immutable after creation.
  // See: https://www.opengl.org/wiki/GLAPI/glTexStorage3D#Description
  // So a resize will result in an entirely new object internally
  // and therefore invalidate anything currently being stored
  void resize(uint32_t depth);
  void resize(uint32_t width, uint32_t height);
  void resize(uint32_t width, uint32_t height, uint32_t depth);

  void clear(const gl::GLenum pixelFormat,
             const gl::GLenum pixelType,
             const void* pixelData = nullptr);

  // set arrayIdx to -1 to clear the subregion in all array textures
  void clearRegion(const int32_t arrayIdx,
                   const uint32_t startx,
                   const uint32_t starty,
                   const uint32_t width,
                   const uint32_t height,
                   const gl::GLenum pixelFormat,
                   const gl::GLenum pixelType,
                   const void* pixelData = nullptr);

  /**
   * Update the pixel contents of the texture array
   * to the internally referenced textures.
   * This would be called after any textures this
   * texture array references has been updated.
   * This is necessary to keep the two in sync.
   */
  void updateFromTextures();

  void uploadPixels(const uint32_t xoffset,
                    const uint32_t yoffset,
                    const uint32_t zoffset,
                    const uint32_t width,
                    const uint32_t height,
                    const uint32_t depth,
                    const gl::GLenum pixelFormat,
                    const gl::GLenum pixelType,
                    const gl::GLvoid* pixelData);

  void uploadPixelsToBufferIndex(const uint32_t width,
                                 const uint32_t height,
                                 const gl::GLenum pixelFormat,
                                 const gl::GLenum pixelType,
                                 const gl::GLvoid* pixelData,
                                 const int arrayIdx = -1,
                                 const uint32_t startx = 0,
                                 const uint32_t starty = 0);

  void getPixels(const gl::GLenum pixelFormat,
                 const gl::GLenum pixelType,
                 gl::GLvoid* pixelData);

 private:
  GLTexture2dArray(const RendererWkPtr& rendererPtr,
                   uint32_t width,
                   uint32_t height,
                   uint32_t depth,
                   gl::GLenum internalFormat,
                   uint32_t numSamples = 1,
                   const GLTexture2dSampleProps& sampleProps = GLTexture2dSampleProps());

  GLTexture2dArray(const RendererWkPtr& rendererPtr,
                   const std::vector<GLTexture2dShPtr>& initTextures);

  void _initResource();
  void _cleanupResource() final;
  void _validateTexture(const GLTexture2dShPtr& texture);
  void _makeEmpty() final;
  void _rebuild(uint32_t width, uint32_t height, uint32_t depth);

  uint32_t _width;
  uint32_t _height;
  uint32_t _depth;
  gl::GLenum _internalFormat;
  GLTexture2dSampleProps _sampleProps;
  uint32_t _numSamples;

  gl::GLuint _textureArrayId;
  gl::GLenum _target;

  std::vector<GLTexture2dShPtr> _textureReferences;

  friend class ::Rendering::GL::GLResourceManager;
};

}  // namespace Resources
}  // namespace GL
}  // namespace Rendering

#endif  // RENDERING_GL_RESOURCES_GLTEXTURE2DARRAY_H_
