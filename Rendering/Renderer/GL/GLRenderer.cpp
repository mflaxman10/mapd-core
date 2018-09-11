#include <glbinding/Binding.h>
#include <glbinding/ContextInfo.h>
#include <glbinding/gl/extension.h>
#include <glbinding/gl/gl.h>

#include <array>
#include <mutex>
#include <thread>
#include "../../Colors/ColorRGBA.h"
#include "../../RenderError.h"
#include "GLProfiler.h"
#include "GLRenderer.h"
#include "GLResourceManager.h"
#include "GLWindow.h"
#include "Resources/GLBufferLayout.h"
#include "Resources/GLFramebuffer.h"

#include <Shared/scope.h>

using namespace gl;

namespace Rendering {
namespace GL {

using Colors::ColorRGBA;
using Resources::FboBind;
using Resources::GLFramebufferShPtr;
using Resources::GLIndexBufferShPtr;
using Resources::GLPixelBuffer2dShPtr;
using Resources::GLResourceShPtr;
using Resources::GLResourceType;
using Resources::GLShaderShPtr;
using Resources::GLShaderStorageBufferShPtr;
using Resources::GLTexture2dArrayShPtr;
using Resources::GLTexture2dShPtr;
using Resources::GLUniformBufferShPtr;
using Resources::GLVertexArrayShPtr;

const std::vector<std::string> requiredGLExtensions = {
    "GL_NV_vertex_attrib_integer_64bit"};

void GLRenderer::initialize() {
  CHECK(!isInitialized());

  // call the derived class's initialize
  initializeGL();
  _initExtensionsAndCapabilities();

  // TODO(scb): We are now initializing the attribute types based
  // on the capabilities of one device instead of considering all devices. In
  // practice this works out for now as we're only checking for 64-bit
  // integer vertex attribute support, which is a driver level (not device level)
  // limitation. That said, we need to be careful of this going forward. Will
  // revisit this as part of the Driver/Device API refactor.
  Resources::GLBaseBufferLayout::initializeAttributeTypes(
      queryDeviceCapability(DeviceCapability::Int64VertexAttribs));
  enableProfiling();

  setInitialized();
}

void GLRenderer::_initExtensionsAndCapabilities() {
  _supportedExtensions.clear();
  int numExts = 0;
  MAPD_CHECK_GL_ERROR(glGetIntegerv(GL_NUM_EXTENSIONS, &numExts));
  for (int i = 0; i < numExts; ++i) {
    _supportedExtensions.emplace(
        (const char*)MAPD_CHECK_GL_ERROR(glGetStringi(GL_EXTENSIONS, i)));
  }

  if (_supportsExtension("GL_NV_vertex_attrib_integer_64bit")) {
    _deviceCapabilities.insert(DeviceCapability::Int64VertexAttribs);
  }
}

bool GLRenderer::queryDeviceCapability(const DeviceCapability cap) const {
  return _deviceCapabilities.find(cap) != _deviceCapabilities.end();
}

bool GLRenderer::_supportsExtension(const std::string& extStr) const {
  return _supportedExtensions.find(extStr) != _supportedExtensions.end();
}

ShaderCompiler::LibraryShPtr GLRenderer::getShaderLibrary() const {
  RUNTIME_EX_ASSERT(
      _shaderLibraryPtr != nullptr,
      "The renderer has not been properly created. Cannot get shader library.");
  return _shaderLibraryPtr;
}

void GLRenderer::setShaderLibrary(ShaderCompiler::LibraryShPtr shaderLibrary) {
  CHECK(_shaderLibraryPtr == nullptr);
  _shaderLibraryPtr = shaderLibrary;
}

GLResourceManagerShPtr GLRenderer::getResourceManager() const {
  RUNTIME_EX_ASSERT(
      _glRsrcMgrPtr != nullptr,
      "The renderer has not been properly created. Cannot get resource manager.");
  return _glRsrcMgrPtr;
}

void GLRenderer::setResourceManager(const GLResourceManagerShPtr& glRsrcMgr) {
  CHECK(_glRsrcMgrPtr == nullptr);
  _glRsrcMgrPtr = glRsrcMgr;
}

const GLWindow* GLRenderer::getGLWindow() const {
  const Window* window = _windowPtr.get();
  if (window) {
    return dynamic_cast<const GLWindow*>(window);
  }
  return nullptr;
}

GLWindow* GLRenderer::getGLWindow() {
  return const_cast<GLWindow*>(static_cast<const GLRenderer&>(*this).getGLWindow());
}

int32_t GLRenderer::getGpuId() const {
  RUNTIME_EX_ASSERT(_windowPtr != nullptr,
                    "The GLRenderer has not been initialized yet. Cannot get the Gpu ID "
                    "associated with it.");
  const GLWindow* glWindow = getGLWindow();
  return glWindow->getGpuId();
}

std::string GLRenderer::getShaderTypeDefinesMacro() const {
  // creates all the macros for the GL types to be used
  // in shaders that need pre-processing of types in #if/#elif
  // This must be called with a gl context active
  // NOTE: can't use GL_ as the prefix as those are considered
  // reserved words, so using _GL_ as the prefix

  std::string rtn =
      ""
      "#define BOOL " +
      std::to_string(static_cast<unsigned int>(GL_BOOL)) +
      "\n"
      "#define BOOL_VEC2 " +
      std::to_string(static_cast<unsigned int>(GL_BOOL_VEC2)) +
      "\n"
      "#define BOOL_VEC3 " +
      std::to_string(static_cast<unsigned int>(GL_BOOL_VEC3)) +
      "\n"
      "#define BOOL_VEC4 " +
      std::to_string(static_cast<unsigned int>(GL_BOOL_VEC4)) +
      "\n"
      "#define INT " +
      std::to_string(static_cast<unsigned int>(GL_INT)) +
      "\n"
      "#define INT_VEC2 " +
      std::to_string(static_cast<unsigned int>(GL_INT_VEC2)) +
      "\n"
      "#define INT_VEC3 " +
      std::to_string(static_cast<unsigned int>(GL_INT_VEC3)) +
      "\n"
      "#define INT_VEC4 " +
      std::to_string(static_cast<unsigned int>(GL_INT_VEC4)) +
      "\n"
      "#define FLOAT " +
      std::to_string(static_cast<unsigned int>(GL_FLOAT)) +
      "\n"
      "#define FLOAT_VEC2 " +
      std::to_string(static_cast<unsigned int>(GL_FLOAT_VEC2)) +
      "\n"
      "#define FLOAT_VEC3 " +
      std::to_string(static_cast<unsigned int>(GL_FLOAT_VEC3)) +
      "\n"
      "#define FLOAT_VEC4 " +
      std::to_string(static_cast<unsigned int>(GL_FLOAT_VEC4)) +
      "\n"
      "#define DOUBLE " +
      std::to_string(static_cast<unsigned int>(GL_DOUBLE)) +
      "\n"
      "#define DOUBLE_VEC2 " +
      std::to_string(static_cast<unsigned int>(GL_DOUBLE_VEC2)) +
      "\n"
      "#define DOUBLE_VEC3 " +
      std::to_string(static_cast<unsigned int>(GL_DOUBLE_VEC3)) +
      "\n"
      "#define DOUBLE_VEC4 " +
      std::to_string(static_cast<unsigned int>(GL_DOUBLE_VEC4)) +
      "\n"
      "#define UNSIGNED_INT " +
      std::to_string(static_cast<unsigned int>(GL_UNSIGNED_INT)) +
      "\n"
      "#define UNSIGNED_INT_VEC2 " +
      std::to_string(static_cast<unsigned int>(GL_UNSIGNED_INT_VEC2)) +
      "\n"
      "#define UNSIGNED_INT_VEC3 " +
      std::to_string(static_cast<unsigned int>(GL_UNSIGNED_INT_VEC3)) +
      "\n"
      "#define UNSIGNED_INT_VEC4 " +
      std::to_string(static_cast<unsigned int>(GL_UNSIGNED_INT_VEC4)) + "\n";
  if (queryDeviceCapability(DeviceCapability::Int64VertexAttribs)) {
    rtn +=
        ""
        "#define UNSIGNED_INT64_NV " +
        std::to_string(static_cast<unsigned int>(GL_UNSIGNED_INT64_NV)) +
        "\n"
        "#define UNSIGNED_INT64_VEC2_NV " +
        std::to_string(static_cast<unsigned int>(GL_UNSIGNED_INT64_VEC2_NV)) +
        "\n"
        "#define UNSIGNED_INT64_VEC3_NV " +
        std::to_string(static_cast<unsigned int>(GL_UNSIGNED_INT64_VEC3_NV)) +
        "\n"
        "#define UNSIGNED_INT64_VEC4_NV " +
        std::to_string(static_cast<unsigned int>(GL_UNSIGNED_INT64_VEC4_NV)) +
        "\n"
        "#define INT64_NV " +
        std::to_string(static_cast<unsigned int>(GL_INT64_NV)) +
        "\n"
        "#define INT64_VEC2_NV " +
        std::to_string(static_cast<unsigned int>(GL_INT64_VEC2_NV)) +
        "\n"
        "#define INT64_VEC3_NV " +
        std::to_string(static_cast<unsigned int>(GL_INT64_VEC3_NV)) +
        "\n"
        "#define INT64_VEC4_NV " +
        std::to_string(static_cast<unsigned int>(GL_INT64_VEC4_NV)) + "\n";
  }
  return rtn + "\n";
}

std::string GLRenderer::getShaderExtensionStr() const {
  if (glbinding::ContextInfo::supported({GLextension::GL_NV_gpu_shader5})) {
    return "#extension GL_NV_gpu_shader5 : enable\n#define EXT_GL_NV_gpu_shader5 1\n";
  } else if (glbinding::ContextInfo::supported({GLextension::GL_ARB_gpu_shader5}) &&
             glbinding::ContextInfo::supported({GLextension::GL_ARB_gpu_shader_int64})) {
    // NOTE(adb): It looks like the ARB_gpu_shader5 extension does not enable all the
    // 64-bit integer features of NV_gpu_shader5. We must also load
    // GL_ARB_gpu_shader_int64
    return "#extension GL_ARB_gpu_shader5 : enable\n#extension GL_ARB_gpu_shader_int64 : "
           "enable\n#define "
           "EXT_GL_ARB_gpu_shader5 1\n";
  } else if (glbinding::ContextInfo::supported({GLextension::GL_AMD_gpu_shader_int64})) {
    return "#extension GL_AMD_gpu_shader_int64 : enable\n#define "
           "EXT_GL_AMD_gpu_shader_int64 1\n";
  }

  return "";
}

void GLRenderer::setClearColor(const ColorRGBA& color) {
  setClearColor(color.r(), color.g(), color.b(), color.a());
}

void GLRenderer::setClearColor(const std::array<float, 4>& color) {
  setClearColor(color[0], color[1], color[2], color[3]);
}

void GLRenderer::setClearColor(const float r,
                               const float g,
                               const float b,
                               const float a) {
  MAPD_CHECK_GL_ERROR(glClearColor(r, g, b, a));
}

void GLRenderer::setClearDepth(const float depth) {
  MAPD_CHECK_GL_ERROR(glClearDepthf(depth));
}

void GLRenderer::clearColorAttachment(const Colors::ColorRGBA& color,
                                      const int32_t drawBufferId) {
  clearColorAttachment(color.getColorArray(), drawBufferId);
}

void GLRenderer::clearColorAttachment(const std::array<int, 4>& values,
                                      const int32_t drawBufferId) {
  MAPD_CHECK_GL_ERROR(glClearBufferiv(GL_COLOR, drawBufferId, &values[0]));
}

void GLRenderer::clearColorAttachment(const std::array<unsigned, 4>& values,
                                      const int32_t drawBufferId) {
  MAPD_CHECK_GL_ERROR(glClearBufferuiv(GL_COLOR, drawBufferId, &values[0]));
}

void GLRenderer::clearColorAttachment(const std::array<float, 4>& values,
                                      const int32_t drawBufferId) {
  MAPD_CHECK_GL_ERROR(glClearBufferfv(GL_COLOR, drawBufferId, &values[0]));
}

void GLRenderer::clearDepthAttachment(const float depth) {
  MAPD_CHECK_GL_ERROR(glClearBufferfv(GL_DEPTH, 0, &depth));
}

void GLRenderer::clearStencilAttachment(const int32_t stencil) {
  MAPD_CHECK_GL_ERROR(glClearBufferiv(GL_STENCIL, 0, &stencil));
}

void GLRenderer::clearDepthAndStencil(const float depth, const int32_t stencil) {
  MAPD_CHECK_GL_ERROR(glClearBufferfi(GL_DEPTH_STENCIL, 0, depth, stencil));
}

void GLRenderer::clearColor() {
  MAPD_CHECK_GL_ERROR(glClear(GL_COLOR_BUFFER_BIT));
}

void GLRenderer::clearDepth() {
  MAPD_CHECK_GL_ERROR(glClear(GL_DEPTH_BUFFER_BIT));
}

void GLRenderer::clearAll() {
  MAPD_CHECK_GL_ERROR(
      glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT));
}

void GLRenderer::setColorMask(const bool writeRed,
                              const bool writeGreen,
                              const bool writeBlue,
                              const bool writeAlpha,
                              const int32_t drawBufferId) {
  if (drawBufferId >= 0) {
    MAPD_CHECK_GL_ERROR(
        glColorMaski(drawBufferId, writeRed, writeGreen, writeBlue, writeAlpha));
  } else {
    MAPD_CHECK_GL_ERROR(glColorMask(writeRed, writeGreen, writeBlue, writeAlpha));
  }
}

void GLRenderer::setDepthMask(const bool writeDepth) {
  MAPD_CHECK_GL_ERROR(glDepthMask(writeDepth));
}

void GLRenderer::setDepthFunc(const GLenum func) {
  MAPD_CHECK_GL_ERROR(glDepthFunc(func));
}

void GLRenderer::setViewport(const uint32_t x,
                             const uint32_t y,
                             const uint32_t width,
                             const uint32_t height) {
  // TODO(croot): support indexed viewports?
  MAPD_CHECK_GL_ERROR(glViewport(x, y, width, height));
}

void GLRenderer::setViewport(const Viewport& viewport) {
  // TODO(croot): support indexed viewports?
  MAPD_CHECK_GL_ERROR(glViewport(
      viewport.getXPos(), viewport.getYPos(), viewport.getWidth(), viewport.getHeight()));
}

Objects::Viewport GLRenderer::getViewport() const {
  // TODO(croot): support indexed viewports?

  std::array<int32_t, 4> data;
  MAPD_CHECK_GL_ERROR(glGetIntegerv(GL_VIEWPORT, &data[0]));

  return Objects::Viewport(data);
}

void GLRenderer::enable(const GLenum attr) {
  MAPD_CHECK_GL_ERROR(glEnable(attr));
}

void GLRenderer::disable(const GLenum attr) {
  MAPD_CHECK_GL_ERROR(glDisable(attr));
}

void GLRenderer::setEnabled(const GLenum attr, const bool enabled) {
  if (enabled) {
    enable(attr);
  } else {
    disable(attr);
  }
}

void GLRenderer::setBlendColor(const Colors::ColorRGBA& color) {
  setBlendColor(color.r(), color.g(), color.b(), color.a());
}

void GLRenderer::setBlendColor(const std::array<float, 4>& color) {
  setBlendColor(color[0], color[1], color[2], color[3]);
}

void GLRenderer::setBlendColor(const float r,
                               const float g,
                               const float b,
                               const float a) {
  MAPD_CHECK_GL_ERROR(glBlendColor(r, g, b, a));
}

void GLRenderer::setBlendFunc(const GLenum srcFactor,
                              const GLenum dstFactor,
                              const int32_t drawBufferId) {
  if (drawBufferId >= 0) {
    MAPD_CHECK_GL_ERROR(glBlendFunci(drawBufferId, srcFactor, dstFactor));
  } else {
    MAPD_CHECK_GL_ERROR(glBlendFunc(srcFactor, dstFactor));
  }
}

void GLRenderer::setBlendFuncSeparate(const GLenum srcRGB,
                                      const GLenum dstRGB,
                                      const GLenum srcAlpha,
                                      const GLenum dstAlpha,
                                      const int32_t drawBufferId) {
  if (drawBufferId >= 0) {
    MAPD_CHECK_GL_ERROR(
        glBlendFuncSeparatei(drawBufferId, srcRGB, dstRGB, srcAlpha, dstAlpha));
  } else {
    MAPD_CHECK_GL_ERROR(glBlendFuncSeparate(srcRGB, dstRGB, srcAlpha, dstAlpha));
  }
}

void GLRenderer::setBlendEquation(const GLenum mode, const int32_t drawBufferId) {
  if (drawBufferId >= 0) {
    MAPD_CHECK_GL_ERROR(glBlendEquationi(drawBufferId, mode));
  } else {
    MAPD_CHECK_GL_ERROR(glBlendEquation(mode));
  }
}

void GLRenderer::setBlendEquationSeparate(const GLenum modeRGB,
                                          const GLenum modeAlpha,
                                          const int32_t drawBufferId) {
  if (drawBufferId >= 0) {
    MAPD_CHECK_GL_ERROR(glBlendEquationSeparatei(drawBufferId, modeRGB, modeAlpha));
  } else {
    MAPD_CHECK_GL_ERROR(glBlendEquationSeparate(modeRGB, modeAlpha));
  }
}

void GLRenderer::setStencilOp(const gl::GLenum sfail,
                              const gl::GLenum dpfail,
                              const gl::GLenum dppass) {
  MAPD_CHECK_GL_ERROR(glStencilOp(sfail, dpfail, dppass));
}

void GLRenderer::setStencilOpSeparate(const gl::GLenum face,
                                      const gl::GLenum sfail,
                                      const gl::GLenum dpfail,
                                      const gl::GLenum dppass) {
  MAPD_CHECK_GL_ERROR(glStencilOpSeparate(face, sfail, dpfail, dppass));
}

void GLRenderer::setStencilFunc(const gl::GLenum func,
                                const gl::GLint ref,
                                const gl::GLuint mask) {
  MAPD_CHECK_GL_ERROR(glStencilFunc(func, ref, mask));
}

void GLRenderer::setStencilFuncSeparate(const gl::GLenum face,
                                        const gl::GLenum func,
                                        const gl::GLint ref,
                                        const gl::GLuint mask) {
  MAPD_CHECK_GL_ERROR(glStencilFuncSeparate(face, func, ref, mask));
}

void GLRenderer::setStencilMask(const gl::GLuint mask) {
  MAPD_CHECK_GL_ERROR(glStencilMask(mask));
}

void GLRenderer::setStencilMaskSeparate(const gl::GLenum face, const gl::GLuint mask) {
  MAPD_CHECK_GL_ERROR(glStencilMaskSeparate(face, mask));
}

void GLRenderer::setLineWidth(const float lineWidth) {
  MAPD_CHECK_GL_ERROR(glLineWidth(lineWidth));
}

void GLRenderer::setMinSampleShading(const float minSampleShading) {
  MAPD_CHECK_GL_ERROR(glMinSampleShading(minSampleShading));
}

void GLRenderer::bindResource(const GLResourceShPtr& rsrc) {
  _bindState.bindResource(rsrc);
}

void GLRenderer::unbindAllTextureResources() {
  _bindState.unbindAllTextureResources();
}

void GLRenderer::bindTexture2d(const GLTexture2dShPtr& texRsrc) {
  _bindState.bindTexture2d(texRsrc);
}

void GLRenderer::bindTexture2dArray(
    const Resources::GLTexture2dArrayShPtr& texArrayRsrc) {
  _bindState.bindTexture2dArray(texArrayRsrc);
}

void GLRenderer::bindVertexBuffer(const Resources::GLVertexBufferShPtr& vboRsrc) {
  _bindState.bindVertexBuffer(vboRsrc);
}

void GLRenderer::bindFramebuffer(const GLFramebufferShPtr& fboRsrc,
                                 const FboBind bindType) {
  _bindState.bindFramebuffer(fboRsrc, bindType);
}

void GLRenderer::bindShader(const GLShaderShPtr& shaderRsrc) {
  _bindState.bindShader(shaderRsrc);
}

void GLRenderer::bindVertexArray(const GLVertexArrayShPtr& vaoRsrc) {
  _bindState.bindVertexArray(vaoRsrc);
}

void GLRenderer::bindReadPixelBuffer(const Resources::GLPixelBuffer2dShPtr& pboRsrc) {
  _bindState.bindReadPixelBuffer(pboRsrc);
}

void GLRenderer::bindWritePixelBuffer(const Resources::GLPixelBuffer2dShPtr& pboRsrc) {
  _bindState.bindWritePixelBuffer(pboRsrc);
}

void GLRenderer::bindUniformBuffer(const Resources::GLUniformBufferShPtr& uboRsrc) {
  _bindState.bindUniformBuffer(uboRsrc);
}

void GLRenderer::bindIndexBuffer(const Resources::GLIndexBufferShPtr& uboRsrc) {
  _bindState.bindIndexBuffer(uboRsrc);
}

void GLRenderer::bindIndirectDrawBuffer(
    const Resources::GLIndirectDrawBufferShPtr& indirectRsrc) {
  _bindState.bindIndirectDrawBuffer(indirectRsrc);
}

void GLRenderer::bindShaderStorageBuffer(
    const Resources::GLShaderStorageBufferShPtr& ssboRsrc) {
  _bindState.bindShaderStorageBuffer(ssboRsrc);
}

Resources::GLTexture2dShPtr GLRenderer::getBoundTexture2d() const {
  return _bindState.getBoundTexture2d();
}

bool GLRenderer::hasBoundTexture2d() const {
  return _bindState.hasBoundTexture2d();
}

Resources::GLTexture2dArrayShPtr GLRenderer::getBoundTexture2dArray() const {
  return _bindState.getBoundTexture2dArray();
}

bool GLRenderer::hasBoundTexture2dArray() const {
  return _bindState.hasBoundTexture2dArray();
}

Resources::GLVertexBufferShPtr GLRenderer::getBoundVertexBuffer() const {
  return _bindState.getBoundVertexBuffer();
}

bool GLRenderer::hasBoundVertexBuffer() const {
  return _bindState.hasBoundVertexBuffer();
}

GLFramebufferShPtr GLRenderer::getBoundFramebuffer(const FboBind bindType) const {
  return _bindState.getBoundFramebuffer(bindType);
}

bool GLRenderer::hasBoundFramebuffer(const Resources::FboBind bindType) const {
  return _bindState.hasBoundFramebuffer(bindType);
}

GLShaderShPtr GLRenderer::getBoundShader() const {
  return _bindState.getBoundShader();
}

bool GLRenderer::hasBoundShader() const {
  return _bindState.hasBoundShader();
}

GLVertexArrayShPtr GLRenderer::getBoundVertexArray() const {
  return _bindState.getBoundVertexArray();
}

bool GLRenderer::hasBoundVertexArray() const {
  return _bindState.hasBoundVertexArray();
}

GLPixelBuffer2dShPtr GLRenderer::getBoundReadPixelBuffer() const {
  return _bindState.getBoundReadPixelBuffer();
}

bool GLRenderer::hasBoundReadPixelBuffer() const {
  return _bindState.hasBoundReadPixelBuffer();
}

GLPixelBuffer2dShPtr GLRenderer::getBoundWritePixelBuffer() const {
  return _bindState.getBoundWritePixelBuffer();
}

bool GLRenderer::hasBoundWritePixelBuffer() const {
  return _bindState.hasBoundWritePixelBuffer();
}

GLUniformBufferShPtr GLRenderer::getBoundUniformBuffer() const {
  return _bindState.getBoundUniformBuffer();
}

bool GLRenderer::hasBoundUniformBuffer() const {
  return _bindState.hasBoundUniformBuffer();
}

GLIndexBufferShPtr GLRenderer::getBoundIndexBuffer() const {
  return _bindState.getBoundIndexBuffer();
}

bool GLRenderer::hasBoundIndexBuffer() const {
  return _bindState.hasBoundIndexBuffer();
}

Resources::GLIndirectDrawBufferShPtr GLRenderer::getBoundIndirectDrawBuffer() const {
  return _bindState.getBoundIndirectDrawBuffer();
}

bool GLRenderer::hasBoundIndirectDrawBuffer() const {
  return _bindState.hasBoundIndirectDrawBuffer();
}

Resources::GLIndirectDrawVertexBufferShPtr GLRenderer::getBoundIndirectDrawVertexBuffer()
    const {
  return _bindState.getBoundIndirectDrawVertexBuffer();
}

bool GLRenderer::hasBoundIndirectDrawVertexBuffer() const {
  return _bindState.hasBoundIndirectDrawVertexBuffer();
}

Resources::GLIndirectDrawIndexBufferShPtr GLRenderer::getBoundIndirectDrawIndexBuffer()
    const {
  return _bindState.getBoundIndirectDrawIndexBuffer();
}

bool GLRenderer::hasBoundIndirectDrawIndexBuffer() const {
  return _bindState.hasBoundIndirectDrawIndexBuffer();
}

GLShaderStorageBufferShPtr GLRenderer::getBoundShaderStorageBuffer() const {
  return _bindState.getBoundShaderStorageBuffer();
}

bool GLRenderer::hasBoundShaderStorageBuffer() const {
  return _bindState.hasBoundShaderStorageBuffer();
}

void GLRenderer::drawVertexBuffers(const GLenum primitiveMode,
                                   const uint32_t startIndex,
                                   int32_t numItemsToDraw,
                                   const Resources::GLBufferLayoutShPtr& layoutPtr) {
  GLResourceShPtr vertRsrc = getBoundVertexArray();
  if (!vertRsrc) {
    vertRsrc = getBoundVertexBuffer();
  }
  RUNTIME_EX_ASSERT(vertRsrc && vertRsrc->isUsable(),
                    "An active and usable vertex buffer or vertex array object needs to "
                    "be bound to the renderer to draw vertices");

  if (numItemsToDraw < 0) {
    if (vertRsrc->getResourceType() == GLResourceType::VERTEXARRAY) {
      auto vao = std::dynamic_pointer_cast<Resources::GLVertexArray>(vertRsrc);
      CHECK(vao);
      numItemsToDraw = vao->numVertices();
    } else {
      auto vbo = std::dynamic_pointer_cast<Resources::GLVertexBuffer>(vertRsrc);
      CHECK(vbo);
      numItemsToDraw = vbo->numVertices(layoutPtr);
    }
  }

  MAPD_CHECK_GL_ERROR(glDrawArrays(primitiveMode, startIndex, numItemsToDraw));
}

void GLRenderer::drawIndirectVertexBuffers(const GLenum primitiveMode,
                                           const uint32_t startIndex,
                                           int32_t numItemsToDraw) {
  Resources::GLIndirectDrawVertexBufferShPtr indirectBuffer =
      getBoundIndirectDrawVertexBuffer();
  CHECK(indirectBuffer != nullptr &&
        indirectBuffer->getResourceType() ==
            GLResourceType::INDIRECT_DRAW_VERTEX_BUFFER &&
        (hasBoundVertexBuffer() || hasBoundVertexArray()));

  if (numItemsToDraw < 0) {
    numItemsToDraw = indirectBuffer->numItems();
  }

  MAPD_CHECK_GL_ERROR(glMultiDrawArraysIndirect(
      primitiveMode,
      BUFFER_OFFSET(startIndex * indirectBuffer->getStructByteSize()),
      numItemsToDraw,
      0));
}

void GLRenderer::drawInstancedVertexBuffers(GLenum primitiveMode,
                                            const uint32_t startInstancedIndex,
                                            int32_t numItemsToDrawInstanced,
                                            const uint32_t startInstancesIndex,
                                            int32_t numInstances) {
  GLResourceShPtr vertRsrc = getBoundVertexArray();
  if (!vertRsrc) {
    vertRsrc = getBoundVertexBuffer();
  }
  RUNTIME_EX_ASSERT(vertRsrc && vertRsrc->isUsable(),
                    "An active and usable vertex buffer or vertex array object needs to "
                    "be bound to the renderer to "
                    "draw instanced vertices");

  if (numItemsToDrawInstanced < 0 || numInstances < 0) {
    RUNTIME_EX_ASSERT(vertRsrc->getResourceType() == GLResourceType::VERTEXARRAY,
                      "Automatically determining the number of vertices and instances to "
                      "draw is only supported when a "
                      "vertex array object is bound.");
    auto vao = std::dynamic_pointer_cast<Resources::GLVertexArray>(vertRsrc);
    CHECK(vao);
    if (numItemsToDrawInstanced < 0) {
      numItemsToDrawInstanced = vao->numVertices();
    }
    if (numInstances < 0) {
      numInstances = vao->numInstances();
    }
  }

  // TODO(croot): This assumes a glVertexAttribDivisor of 1
  // Should we generalize this somehow for other vertex attrib divisors?
  MAPD_CHECK_GL_ERROR(glDrawArraysInstancedBaseInstance(primitiveMode,
                                                        startInstancedIndex,
                                                        numItemsToDrawInstanced,
                                                        numInstances,
                                                        startInstancesIndex));
}

void GLRenderer::drawIndexBuffers(const GLenum primitiveMode,
                                  const uint32_t startIndex,
                                  int32_t numItemsToDraw) {
  GLIndexBufferShPtr ibo;
  auto vao = getBoundVertexArray();
  if (vao) {
    ibo = vao->getLastBoundIbo();
  }
  if (!ibo) {
    ibo = getBoundIndexBuffer();
  }
  RUNTIME_EX_ASSERT(ibo && ibo->isUsable(),
                    "An active and usable index buffer or vertex array object with an "
                    "index buffer needs to be bound "
                    "to the renderer to draw index buffers");

  // TODO(croot): check for a bound vbo as well?

  if (numItemsToDraw < 0) {
    numItemsToDraw = ibo->numItems();
  }

  MAPD_CHECK_GL_ERROR(
      glDrawElements(primitiveMode,
                     numItemsToDraw,
                     static_cast<GLenum>(ibo->getIndexType()),
                     BUFFER_OFFSET(startIndex * ibo->getIndexTypeByteSize())));
}

void GLRenderer::drawIndirectIndexBuffers(const GLenum primitiveMode,
                                          const uint32_t startIndex,
                                          int32_t numItemsToDraw) {
  Resources::GLIndirectDrawIndexBufferShPtr indirectBuffer =
      getBoundIndirectDrawIndexBuffer();
  GLIndexBufferShPtr ibo;
  auto vao = getBoundVertexArray();
  if (vao) {
    ibo = vao->getLastBoundIbo();
  }
  if (!ibo) {
    ibo = getBoundIndexBuffer();
  }

  CHECK(indirectBuffer);
  CHECK(indirectBuffer->getResourceType() == GLResourceType::INDIRECT_DRAW_INDEX_BUFFER);
  CHECK(ibo) << "has vao: " << (vao ? "true" : "false");

  if (numItemsToDraw < 0) {
    numItemsToDraw = indirectBuffer->numItems();
  }

  MAPD_CHECK_GL_ERROR(glMultiDrawElementsIndirect(
      primitiveMode,
      static_cast<GLenum>(ibo->getIndexType()),
      BUFFER_OFFSET(startIndex * indirectBuffer->getStructByteSize()),
      numItemsToDraw,
      0));
}

void GLRenderer::drawInstancedIndexBuffers(const GLenum primitiveMode,
                                           const uint32_t startInstancedIndex,
                                           int32_t numItemsToDrawInstanced,
                                           const uint32_t startInstancesIndex,
                                           int32_t numInstances) {
  GLIndexBufferShPtr ibo;
  auto vao = getBoundVertexArray();
  if (vao) {
    ibo = vao->getLastBoundIbo();
  }
  if (!ibo) {
    ibo = getBoundIndexBuffer();
  }
  CHECK(ibo != nullptr);

  if (numItemsToDrawInstanced < 0) {
    numItemsToDrawInstanced = ibo->numItems();
  }

  if (numInstances < 0) {
    RUNTIME_EX_ASSERT(vao,
                      "Automatically determining the number of instances to draw is only "
                      "supported when a vertex array "
                      "object is bound");
    numInstances = vao->numInstances();
  }

  // TODO(croot): This assumes a glVertexAttribDivisor of 1
  // Should we generalize this somehow for other vertex attrib divisors?
  MAPD_CHECK_GL_ERROR(glDrawElementsInstancedBaseInstance(
      primitiveMode,
      numItemsToDrawInstanced,
      static_cast<GLenum>(ibo->getIndexType()),
      BUFFER_OFFSET(startInstancedIndex * ibo->getIndexTypeByteSize()),
      numInstances,
      startInstancesIndex));
}

void GLRenderer::getReadFramebufferPixels(const GLenum readBuffer,
                                          const uint32_t startx,
                                          const uint32_t starty,
                                          const uint32_t width,
                                          const uint32_t height,
                                          const GLenum format,
                                          const GLenum type,
                                          GLvoid* data) {
  // TODO(croot): validate that this renderer is active on the current thread
  // Such a test could be made into a macro and is only activated in debug
  // mode which might be a reasonable option to keep such checks from
  // bogging the pipe down.
  // validateActiveRenderer();

  GLint currReadBuffer;
  MAPD_CHECK_GL_ERROR(glGetIntegerv(GL_READ_BUFFER, &currReadBuffer));
  MAPD_CHECK_GL_ERROR(glReadBuffer(readBuffer));
  MAPD_CHECK_GL_ERROR(glReadPixels(startx, starty, width, height, format, type, data));

  if (currReadBuffer != static_cast<GLint>(readBuffer)) {
    MAPD_CHECK_GL_ERROR(glReadBuffer(static_cast<GLenum>(currReadBuffer)));
  }
}

void GLRenderer::getTexture2dPixels(const GLTexture2dShPtr& texturePtr,
                                    const uint32_t width,
                                    const uint32_t height,
                                    const GLenum format,
                                    const GLenum type,
                                    GLsizei numBytes,
                                    GLvoid* data) {
  RUNTIME_EX_ASSERT(texturePtr->getNumSamples() == 1,
                    "Cannot get pixels of bound 2D texture. It is a multi-sample "
                    "texture. Can only get pixels of a  "
                    "multi-sampled texture when attached to an FBO");

  uint32_t texWidth = texturePtr->getWidth();
  uint32_t texHeight = texturePtr->getHeight();
  RUNTIME_EX_ASSERT(width == texWidth && height == texHeight,
                    "Cannot get pixels of bound 2D texture. Resolution of output data "
                    "does not match the resolution of "
                    "the bound texture: (" +
                        std::to_string(width) + "x" + std::to_string(height) + " != " +
                        std::to_string(texWidth) + "x" + std::to_string(texHeight) + ")");

  // TODO(croot): expose mipmap level

  // TODO(croot): check the format & type passed as arguments vs format/type of the
  // texture? I think a check like that could be useful, but would that limit usage
  // somehow?
  MAPD_CHECK_GL_ERROR(
      glGetTextureImage(texturePtr->getId(), 0, format, type, numBytes, data));
}

void GLRenderer::_initGLLoader() {
  if (_glloaderInitialized) {
    return;
  }

  _makeActiveOnCurrentThread();
  ::glbinding::Binding::initialize(false);
  _glloaderInitialized = true;
}

void GLRenderer::_cleanupResources() {
  ScopeGuard enforce_ctx_deactivate = [this] {
    // since this method should only be called during destruction,
    // we need to make sure that this context is deactivated on the
    // thread once all the resources are destroyed.
    if (isActiveOnCurrentThread()) {
      makeInactive();
    }
  };
  // need to make ourselves current to cleanup resources
  Renderer::ContextGuard ctx_guard(this, true);
  _glRsrcMgrPtr->_cleanupResources();
  ::glbinding::Binding::releaseCurrentContext();
  _glloaderInitialized = false;
}

void GLRenderer::finish() {
  MAPD_CHECK_GL_ERROR(glFinish());
}

void GLRenderer::enableDebugging(GLDEBUGPROC callback,
                                 void* userParam,
                                 bool synchronous) {
  MAPD_CHECK_GL_ERROR(glDebugMessageCallback(callback, userParam));
  MAPD_CHECK_GL_ERROR(glEnable(GL_DEBUG_OUTPUT));
  if (synchronous) {
    MAPD_CHECK_GL_ERROR(glEnable(GL_DEBUG_OUTPUT_SYNCHRONOUS));
  } else {
    MAPD_CHECK_GL_ERROR(glDisable(GL_DEBUG_OUTPUT_SYNCHRONOUS));
  }
}

void GLRenderer::enableProfiling() {
#if GLRENDERER_PROFILE_MODE != GLRENDERER_PROFILE_NONE
  if (!_glProfilerPtr) {
    _glProfilerPtr = std::make_shared<Rendering::GL::GLProfiler>("GLRenderer");
  }
#endif
}

GLProfilerShPtr GLRenderer::getProfiler() {
  return _glProfilerPtr;
}

/**
 * TEMPLATE SPECIALIZATIONS
 */

void GLRenderer::TypeToGLGetSelector<bool>::getFunc(const GLenum pname, gltype* params) {
  MAPD_CHECK_GL_ERROR(glGetBooleanv(pname, params));
}

void GLRenderer::TypeToGLGetSelector<bool>::getIndexedFunc(const GLenum pname,
                                                           const int32_t index,
                                                           gltype* data) {
  MAPD_CHECK_GL_ERROR(glGetBooleani_v(pname, index, data));
}

void GLRenderer::TypeToGLGetSelector<int32_t>::getFunc(const GLenum pname,
                                                       gltype* params) {
  MAPD_CHECK_GL_ERROR(glGetIntegerv(pname, params));
}

void GLRenderer::TypeToGLGetSelector<int32_t>::getIndexedFunc(const GLenum pname,
                                                              const int32_t index,
                                                              gltype* data) {
  MAPD_CHECK_GL_ERROR(glGetIntegeri_v(pname, index, data));
}

void GLRenderer::TypeToGLGetSelector<float>::getFunc(const GLenum pname, gltype* params) {
  MAPD_CHECK_GL_ERROR(glGetFloatv(pname, params));
}

void GLRenderer::TypeToGLGetSelector<float>::getIndexedFunc(const GLenum pname,
                                                            const int32_t index,
                                                            gltype* data) {
  MAPD_CHECK_GL_ERROR(glGetFloati_v(pname, index, data));
}

void GLRenderer::TypeToGLGetSelector<double>::getFunc(const GLenum pname,
                                                      gltype* params) {
  MAPD_CHECK_GL_ERROR(glGetDoublev(pname, params));
}

void GLRenderer::TypeToGLGetSelector<double>::getIndexedFunc(const GLenum pname,
                                                             const int32_t index,
                                                             gltype* data) {
  MAPD_CHECK_GL_ERROR(glGetDoublei_v(pname, index, data));
}

void GLRenderer::TypeToGLGetSelector<int64_t>::getFunc(const GLenum pname,
                                                       gltype* params) {
  MAPD_CHECK_GL_ERROR(glGetInteger64v(pname, params));
}

void GLRenderer::TypeToGLGetSelector<int64_t>::getIndexedFunc(const GLenum pname,
                                                              const int32_t index,
                                                              gltype* data) {
  MAPD_CHECK_GL_ERROR(glGetInteger64i_v(pname, index, data));
}

void GLRenderer::TypeToGLGetSelector<GLenum>::getFunc(const GLenum pname,
                                                      gltype* params) {
  MAPD_CHECK_GL_ERROR(glGetIntegerv(pname, params));
}

void GLRenderer::TypeToGLGetSelector<GLenum>::getIndexedFunc(const GLenum pname,
                                                             const int32_t index,
                                                             gltype* data) {
  MAPD_CHECK_GL_ERROR(glGetIntegeri_v(pname, index, data));
}

}  // namespace GL
}  // namespace Rendering
