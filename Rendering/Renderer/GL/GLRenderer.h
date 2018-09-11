#ifndef RENDERING_GL_GLRENDERER_H_
#define RENDERING_GL_GLRENDERER_H_

#include <glbinding/gl/enum.h>
#include <glbinding/gl/types.h>

#include <cstdint>
#include <mutex>
#include <vector>

#include "../../Objects/Viewport.h"
#include "../../Renderer.h"
#include "../../ShaderCompiler/Types.h"

#include "Resources/Types.h"
#include "State/GLBindState.h"

#include "Types.h"

namespace Rendering {

namespace GL {

class GLRenderer : public Renderer {
 public:
  virtual ~GLRenderer() {}

  // from Renderer
  void initialize() final;

  int32_t getGpuId() const final;
  bool queryDeviceCapability(const DeviceCapability cap) const final;

  std::string getShaderTypeDefinesMacro() const final;
  std::string getShaderExtensionStr() const final;

  // GLRenderer

  // TODO(croot): add a renderer type enum and get the renderer type?
  bool isGLRenderer() final { return true; }
  GLResourceManagerShPtr getResourceManager() const;
  ShaderCompiler::LibraryShPtr getShaderLibrary() const;

  const GLWindow* getGLWindow() const;
  GLWindow* getGLWindow();

  // State related functions

  // TODO(croot): Eventually put in a state machine class
  // that could handle push/pop of state for passes
  // in addition to querying, but for now, just to get things
  // up and running, just do a fixed-function state lookup
  template <typename T>
  T getAttr(const gl::GLenum attrName) {
    typename TypeToGLGetSelector<T>::gltype rtn;
    TypeToGLGetSelector<T>::getFunc(attrName, &rtn);
    return static_cast<T>(rtn);
  }

  template <typename T, int numElems = 1>
  std::array<T, numElems> getAttrv(const gl::GLenum attrName) {
    std::array<typename TypeToGLGetSelector<T>::gltype, numElems> data;
    TypeToGLGetSelector<T>::getFunc(attrName, &data[0]);
    std::array<T, numElems> rtn;
    for (int i = 0; i < numElems; ++i) {
      rtn[i] = static_cast<T>(data[i]);
    }
    return rtn;
  }

  // TODO(scb): Most of the following functions are either setting rasterizer state
  // or leading to functions that should be in a command list. Break this up into
  // a rasterizer state class for the fixed function raster bits (viewport, blending),
  // and command submission (draw calls, binding, etc).

  void setClearColor(const Colors::ColorRGBA& color) final;
  void setClearColor(const std::array<float, 4>& color) final;
  void setClearColor(const float r, const float g, const float b, const float a) final;
  void setClearDepth(const float depth) final;

  void clearColorAttachment(const Colors::ColorRGBA& color, int32_t drawBufferId = 0);
  void clearColorAttachment(const std::array<int32_t, 4>& values,
                            int32_t drawBufferId = 0);
  void clearColorAttachment(const std::array<uint32_t, 4>& values,
                            int32_t drawBufferId = 0);
  void clearColorAttachment(const std::array<float, 4>& values, int32_t drawBufferId = 0);
  void clearDepthAttachment(const float depth);
  void clearStencilAttachment(const int32_t stencil);
  void clearDepthAndStencil(const float depth, const int32_t stencil);

  void clearColor() final;
  void clearDepth() final;
  void clearAll() final;

  void setColorMask(const bool writeRed,
                    const bool writeGreen,
                    const bool writeBlue,
                    const bool writeAlpha,
                    const int32_t drawBufferId = -1);
  void setDepthMask(const bool writeDepth);

  void setDepthFunc(const gl::GLenum func);

  void setViewport(const uint32_t x,
                   const uint32_t y,
                   const uint32_t width,
                   const uint32_t height);
  void setViewport(const Objects::Viewport& viewport);
  Objects::Viewport getViewport() const;

  void enable(const gl::GLenum attr);
  void disable(const gl::GLenum attr);
  void setEnabled(const gl::GLenum attr, const bool enabled);

  void setBlendColor(const Colors::ColorRGBA& color);
  void setBlendColor(const std::array<float, 4>& color);
  void setBlendColor(const float r, const float g, const float b, const float a);
  void setBlendFunc(const gl::GLenum srcFactor,
                    const gl::GLenum dstFactor,
                    const int32_t drawBufferId = -1);
  void setBlendFuncSeparate(const gl::GLenum srcRGB,
                            const gl::GLenum dstRGB,
                            const gl::GLenum srcAlpha,
                            const gl::GLenum dstAlpha,
                            const int32_t drawBufferId = -1);

  void setBlendEquation(const gl::GLenum mode, const int32_t drawBufferId = -1);
  void setBlendEquationSeparate(const gl::GLenum modeRGB,
                                const gl::GLenum modeAlpha,
                                const int32_t drawBufferId = -1);

  void setStencilOp(const gl::GLenum sfail,
                    const gl::GLenum dpfail,
                    const gl::GLenum dppass);
  void setStencilOpSeparate(const gl::GLenum face,
                            const gl::GLenum sfail,
                            const gl::GLenum dpfail,
                            const gl::GLenum dppass);
  void setStencilFunc(const gl::GLenum func, const gl::GLint ref, const gl::GLuint mask);
  void setStencilFuncSeparate(const gl::GLenum face,
                              const gl::GLenum func,
                              const gl::GLint ref,
                              const gl::GLuint mask);
  void setStencilMask(const gl::GLuint mask);
  void setStencilMaskSeparate(const gl::GLenum face, const gl::GLuint mask);

  void setLineWidth(const float lineWidth);
  void setMinSampleShading(const float minSampleShading);

  void bindResource(const Resources::GLResourceShPtr& rsrc);
  void unbindAllTextureResources();
  void bindTexture2d(const Resources::GLTexture2dShPtr& texRsrc);
  void bindTexture2dArray(const Resources::GLTexture2dArrayShPtr& texArrayRsrc);
  void bindVertexBuffer(const Resources::GLVertexBufferShPtr& vboRsrc);
  void bindFramebuffer(
      const Resources::GLFramebufferShPtr& fboRsrc,
      const Resources::FboBind bindType = Resources::FboBind::READ_AND_DRAW);
  void bindShader(const Resources::GLShaderShPtr& shaderRsrc);
  void bindVertexArray(const Resources::GLVertexArrayShPtr& vaoRsrc);
  void bindReadPixelBuffer(const Resources::GLPixelBuffer2dShPtr& pboRsrc);
  void bindWritePixelBuffer(const Resources::GLPixelBuffer2dShPtr& pboRsrc);
  void bindUniformBuffer(const Resources::GLUniformBufferShPtr& uboRsrc);
  void bindIndexBuffer(const Resources::GLIndexBufferShPtr& uboRsrc);
  void bindIndirectDrawBuffer(const Resources::GLIndirectDrawBufferShPtr& indirectRsrc);
  void bindShaderStorageBuffer(const Resources::GLShaderStorageBufferShPtr& ssboRsrc);

  Resources::GLTexture2dShPtr getBoundTexture2d() const;
  bool hasBoundTexture2d() const;

  Resources::GLTexture2dArrayShPtr getBoundTexture2dArray() const;
  bool hasBoundTexture2dArray() const;

  Resources::GLVertexBufferShPtr getBoundVertexBuffer() const;
  bool hasBoundVertexBuffer() const;

  Resources::GLFramebufferShPtr getBoundFramebuffer(
      const Resources::FboBind bindType) const;
  bool hasBoundFramebuffer(const Resources::FboBind bindType) const;

  Resources::GLShaderShPtr getBoundShader() const;
  bool hasBoundShader() const;

  Resources::GLVertexArrayShPtr getBoundVertexArray() const;
  bool hasBoundVertexArray() const;

  Resources::GLPixelBuffer2dShPtr getBoundReadPixelBuffer() const;
  bool hasBoundReadPixelBuffer() const;

  Resources::GLPixelBuffer2dShPtr getBoundWritePixelBuffer() const;
  bool hasBoundWritePixelBuffer() const;

  Resources::GLUniformBufferShPtr getBoundUniformBuffer() const;
  bool hasBoundUniformBuffer() const;

  Resources::GLIndexBufferShPtr getBoundIndexBuffer() const;
  bool hasBoundIndexBuffer() const;

  Resources::GLIndirectDrawBufferShPtr getBoundIndirectDrawBuffer() const;
  bool hasBoundIndirectDrawBuffer() const;

  Resources::GLIndirectDrawVertexBufferShPtr getBoundIndirectDrawVertexBuffer() const;
  bool hasBoundIndirectDrawVertexBuffer() const;

  Resources::GLIndirectDrawIndexBufferShPtr getBoundIndirectDrawIndexBuffer() const;
  bool hasBoundIndirectDrawIndexBuffer() const;

  Resources::GLShaderStorageBufferShPtr getBoundShaderStorageBuffer() const;
  bool hasBoundShaderStorageBuffer() const;

  void drawVertexBuffers(const gl::GLenum primitiveMode,
                         const uint32_t startIndex = 0,
                         int32_t numItemsToDraw = -1,
                         const Resources::GLBufferLayoutShPtr& layoutPtr = nullptr);

  void drawIndirectVertexBuffers(const gl::GLenum primitiveMode,
                                 const uint32_t startIndex = 0,
                                 int32_t numItemsToDraw = -1);

  void drawInstancedVertexBuffers(const gl::GLenum primitiveMode,
                                  const uint32_t startInstancedIndex = 0,
                                  int32_t numItemsToDrawInstanced = -1,
                                  const uint32_t startInstancesIndex = 0,
                                  int32_t numInstances = -1);

  void drawIndexBuffers(const gl::GLenum primitiveMode,
                        const uint32_t startIndex = 0,
                        int32_t numItemsToDraw = -1);
  void drawIndirectIndexBuffers(const gl::GLenum primitiveMode,
                                const uint32_t startIndex = 0,
                                int32_t numItemsToDraw = -1);

  void drawInstancedIndexBuffers(const gl::GLenum primitiveMode,
                                 const uint32_t startInstancedIndex = 0,
                                 int32_t numItemsToDrawInstanced = -1,
                                 const uint32_t startInstancesIndex = 0,
                                 int32_t numInstances = -1);

  void getReadFramebufferPixels(const gl::GLenum attachment,
                                const uint32_t startx,
                                const uint32_t starty,
                                const uint32_t width,
                                const uint32_t height,
                                const gl::GLenum format,
                                const gl::GLenum type,
                                gl::GLvoid* data);

  // TODO(scb) possibly move this directly into GLTexture2d. It is currently
  // only used by accumulation to read back the extents texture. In Vulkan
  // it will need to come through a staging buffer, and will also need to be
  // properly fenced, so maybe just wait until I formalize that API.
  void getTexture2dPixels(const Resources::GLTexture2dShPtr& texturePtr,
                          const uint32_t width,
                          const uint32_t height,
                          const gl::GLenum format,
                          const gl::GLenum type,
                          gl::GLsizei numBytes,
                          gl::GLvoid* data);

  // force completion on current thread, for timing purposes
  void finish();

  // debugging
  void enableDebugging(gl::GLDEBUGPROC callback, void* userParam, bool synchronous);

  // profiling
  void enableProfiling();
  GLProfilerShPtr getProfiler();

 protected:
  GLRenderer(const RendererSettings& settings)
      : Renderer(settings), _glloaderInitialized(false), _bindState() {}

  void _initGLLoader();
  void _cleanupResources();

  GLResourceManagerShPtr _glRsrcMgrPtr;
  GLProfilerShPtr _glProfilerPtr;
  ShaderCompiler::LibraryShPtr _shaderLibraryPtr;

 private:
  template <typename T>
  struct TypeToGLGetSelector {};

  virtual void initializeGL() = 0;
  void _initExtensionsAndCapabilities();
  bool _supportsExtension(const std::string& extStr) const;

  void setResourceManager(const GLResourceManagerShPtr& glRsrcMgr);
  void setShaderLibrary(ShaderCompiler::LibraryShPtr shaderLibrary);

  bool _glloaderInitialized;

  std::set<std::string> _supportedExtensions;
  std::set<DeviceCapability> _deviceCapabilities;
  State::GLBindState _bindState;

  friend class GLWindow;
  friend class ::Rendering::RendererFactory;
};

// specializations
template <>
struct GLRenderer::TypeToGLGetSelector<bool> {
  using gltype = gl::GLboolean;
  static void getFunc(const gl::GLenum, gltype*);
  static void getIndexedFunc(const gl::GLenum, const int32_t, gltype*);
};

template <>
struct GLRenderer::TypeToGLGetSelector<int32_t> {
  using gltype = int32_t;
  static void getFunc(const gl::GLenum, gltype*);
  static void getIndexedFunc(const gl::GLenum, const int32_t, gltype*);
};

template <>
struct GLRenderer::TypeToGLGetSelector<float> {
  using gltype = float;
  static void getFunc(const gl::GLenum, gltype*);
  static void getIndexedFunc(const gl::GLenum, const int32_t, gltype*);
};

template <>
struct GLRenderer::TypeToGLGetSelector<double> {
  using gltype = double;
  static void getFunc(const gl::GLenum, gltype*);
  static void getIndexedFunc(const gl::GLenum, const int32_t, gltype*);
};

template <>
struct GLRenderer::TypeToGLGetSelector<int64_t> {
  using gltype = int64_t;
  static void getFunc(const gl::GLenum, gltype*);
  static void getIndexedFunc(const gl::GLenum, const int32_t, gltype*);
};

template <>
struct GLRenderer::TypeToGLGetSelector<gl::GLenum> {
  using gltype = gl::GLenum;
  static void getFunc(const gl::GLenum, gltype*);
  static void getIndexedFunc(const gl::GLenum, const int32_t, gltype*);
};

}  // namespace GL

}  // namespace Rendering

#endif  // RENDERING_GL_GLRENDERER_H_
