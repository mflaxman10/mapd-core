#include "QueryRenderUnpremultiplyPass.h"

#include <Rendering/ShaderCompiler/Library.h>
#include <Rendering/Renderer/GL/GLRenderer.h>
#include <Rendering/Renderer/GL/GLResourceManager.h>
#include <Rendering/Renderer/GL/Resources/GLShader.h>

using namespace gl;

namespace QueryRenderer {

QueryRenderUnpremultiplyPass::QueryRenderUnpremultiplyPass(::Rendering::GL::GLRendererShPtr& rendererPtr)
    : _rendererPtr(rendererPtr) {
  _initializeRsrcs();
}

QueryRenderUnpremultiplyPass::~QueryRenderUnpremultiplyPass() {
  // TODO(croot): make sure our renderer is properly activated when we reach here?
  // This should be controlled by the object managing this resource.
}

void QueryRenderUnpremultiplyPass::_initializeRsrcs() {
  CHECK(_rendererPtr);

  // TODO(croot): restore active renderer state?
  _rendererPtr->makeActiveOnCurrentThread();
  auto rsrcMgr = _rendererPtr->getResourceManager();
  auto shaderLib = _rendererPtr->getShaderLibrary();

  std::string vertSrc = shaderLib->get("Rendering/unpremultiplyPass.vert");
  std::string fragSrc = shaderLib->get("Rendering/unpremultiplyPass.frag");

  _unpremultiplyShader = rsrcMgr->createShader(vertSrc, fragSrc);

  ::Rendering::GL::Resources::GLInterleavedBufferLayoutShPtr bufferLayout(
      new ::Rendering::GL::Resources::GLInterleavedBufferLayout(_rendererPtr->getSupportedExtensions()));

  bufferLayout->addAttribute<float, 2>("pos");
  _rectvbo = rsrcMgr->createVertexBuffer<float>({-1.0, -1.0, 1.0, -1.0, -1.0, 1.0, 1.0, 1.0}, bufferLayout);

  _rendererPtr->bindShader(_unpremultiplyShader);
  _unpremultiplyShader->setSamplerTextureImageUnit("colorTex", GL_TEXTURE0);

  _vao = rsrcMgr->createVertexArray({{_rectvbo, {}}});
}

void QueryRenderUnpremultiplyPass::runPass(size_t width,
                                           size_t height,
                                           ::Rendering::GL::GLRenderer* renderer,
                                           QueryFramebufferShPtr& inputFbo) {
  CHECK(renderer == _rendererPtr.get() && inputFbo);

  CHECK(width <= inputFbo->getWidth() && height <= inputFbo->getHeight())
      << "width: " << width << ", height: " << height << ", inputFbo: [" << inputFbo->getWidth() << ", "
      << inputFbo->getHeight() << "]";

  auto inputRsrcTex = inputFbo->getGLTexture2d(FboColorBuffer::COLOR_BUFFER);

  renderer->makeActiveOnCurrentThread();
  renderer->disable(GL_BLEND);

  // turn off the hit/depth test buffers
  // TODO(croot): restore the hittest/depthtest state of the fbo?
  inputFbo->setHitTest(false);
  inputFbo->setDepthTest(false);
  inputFbo->bindToRenderer(renderer);

  renderer->setViewport(0, 0, width, height);

  // renderer->setClearColor(0, 0, 0, 0);
  // renderer->clearAll();

  renderer->bindShader(_unpremultiplyShader);
  renderer->bindVertexArray(_vao);

  _unpremultiplyShader->setSamplerAttribute("colorTex", inputRsrcTex);

  renderer->drawVertexBuffers(GL_TRIANGLE_STRIP);

  MAPD_CHECK_GL_ERROR(glTextureBarrierNV());
}

}  // namespace QueryRenderer
