#include "DistributedRenderBufferCompositor.h"
#include <Rendering/Renderer/GL/GLResourceManager.h>
#include <Rendering/Renderer/GL/OpenGLContext.h>
#include <Rendering/Renderer/GL/Resources/GLBufferLayout.h>
#include <Rendering/ShaderCompiler/Builder.h>
#include "../Marks/BaseMark.h"
#include "../QueryRendererContext.h"
#include "QueryRenderSMAAPass.h"

#include <Shared/measure.h>

using namespace gl;
using ::Rendering::GL::GLInterleavedBufferLayout;
using ::Rendering::GL::GLInterleavedBufferLayoutShPtr;
using ::Rendering::GL::GLTexture2dSampleProps;

namespace QueryRenderer {

DistributedRenderBufferCompositor::DistributedRenderBufferCompositor(
    const QueryFramebufferShPtr& framebufferPtr,
    const bool supportsInt64)
    : _framebufferPtr(framebufferPtr) {
  CHECK(framebufferPtr && framebufferPtr->getNumSamples() == 1);
  _initResources(supportsInt64);
}

DistributedRenderBufferCompositor::~DistributedRenderBufferCompositor() {
  // make our renderer active on the current thread to ensure
  // all resources are properly deleted
  auto deviceContext = _framebufferPtr->getDeviceContext();
  ::Rendering::DeviceContext::ContextGuard ctx_guard(deviceContext, false);
}

void DistributedRenderBufferCompositor::_initResources(const bool supportsInt64) {
  auto deviceContext = _framebufferPtr->getDeviceContext();

  ::Rendering::DeviceContext::ContextGuard ctx_guard(deviceContext, true);

  auto glContext = dynamic_cast<::Rendering::GL::OpenGLContext*>(deviceContext);
  auto rsrcMgr = glContext->getResourceManager();
  auto builder = glContext->getShaderBuilder();  // TODO(scb) move library

  // create a rectangle vertex buffer that will cover the entire buffer
  GLInterleavedBufferLayoutShPtr bufferLayout =
      std::make_shared<GLInterleavedBufferLayout>();
  bufferLayout->addAttribute<float, 2>("pos");
  _rectvbo = rsrcMgr->createVertexBuffer<float>(
      {-1.0, -1.0, 1.0, -1.0, -1.0, 1.0, 1.0, 1.0}, bufferLayout);

  std::string fragSrc(builder->getTemplate("Rendering/distributedCompositor.frag"));
  _shader = rsrcMgr->createShader(
      builder->getTemplate("Rendering/multiGpuComposite.vert"), fragSrc);
  glContext->bindShader(_shader);

  // TODO(croot): automate the texture image unit binding
  _shader->setSamplerTextureImageUnit("rgbaSampler", GL_TEXTURE0);
  _shader->setSamplerTextureImageUnit("id1ASampler", GL_TEXTURE1);
  _shader->setSamplerTextureImageUnit("id1BSampler", GL_TEXTURE2);
  _shader->setSamplerTextureImageUnit("id2Sampler", GL_TEXTURE3);

  _vao = rsrcMgr->createVertexArray({{_rectvbo, {}}});

  auto width = _framebufferPtr->getWidth();
  auto height = _framebufferPtr->getHeight();

  _rgbaTexture = QueryFramebuffer::createFboTexture2d(
      rsrcMgr, FboAttachment::Color, width, height, 1);
  _id1ATexture = QueryFramebuffer::createFboTexture2d(
      rsrcMgr, FboAttachment::ID1A, width, height, 1);
  if (supportsInt64) {
    _id1BTexture = QueryFramebuffer::createFboTexture2d(
        rsrcMgr, FboAttachment::ID1B, width, height, 1);
  }
  _id2Texture =
      QueryFramebuffer::createFboTexture2d(rsrcMgr, FboAttachment::ID2, width, height, 1);
}

::Rendering::DeviceContext* DistributedRenderBufferCompositor::getDeviceContext() {
  return _framebufferPtr->getDeviceContext();
}

size_t DistributedRenderBufferCompositor::getWidth() const {
  return (_rgbaTexture ? _rgbaTexture->getWidth() : 0);
}

size_t DistributedRenderBufferCompositor::getHeight() const {
  return (_rgbaTexture ? _rgbaTexture->getHeight() : 0);
}

void DistributedRenderBufferCompositor::resize(const size_t width, const size_t height) {
  _rgbaTexture->resize(width, height);
  _id1ATexture->resize(width, height);

  if (_id1BTexture) {
    _id1BTexture->resize(width, height);
  }

  _id2Texture->resize(width, height);

  // TODO(croot): do depth
}

void DistributedRenderBufferCompositor::_combineAccumulationLayers(
    ::Rendering::DeviceContext* deviceContext,
    const std::vector<RawRenderData>::const_iterator& startDataItr,
    const std::vector<RawRenderData>::const_iterator& endDataItr,
    const RawPassData& startAccumPassData,
    const int layerIdx) {
  auto width = startDataItr->width;
  auto height = startDataItr->height;
  auto accumData = startAccumPassData.getUncompressedAccumData(width, height);
  auto depth = accumData.size() / (width * height);

  auto glContext = dynamic_cast<::Rendering::GL::OpenGLContext*>(deviceContext);
  if (!_accumulationCpTextureArray) {
    auto rsrcMgr = glContext->getResourceManager();
    auto builder = glContext->getShaderBuilder();

    _accumulationCpTextureArray =
        rsrcMgr->createTexture2dArray(width, height, depth, GL_R32UI);
    _accumulationTextureArray =
        rsrcMgr->createTexture2dArray(width, height, depth, GL_R32UI);

    _accumulatorShader = rsrcMgr->createShader(
        builder->getTemplate("Rendering/multiGpuComposite.vert"),
        builder->getTemplate("Rendering/multiGpuCompositeAccumulator.frag"));
  } else {
    if (static_cast<size_t>(width) > _accumulationCpTextureArray->getWidth() ||
        static_cast<size_t>(height) > _accumulationCpTextureArray->getHeight()) {
      _accumulationCpTextureArray->resize(width, height);
      _accumulationTextureArray->resize(width, height);
    }

    if (depth != _accumulationCpTextureArray->getDepth()) {
      _accumulationCpTextureArray->resize(depth);
      _accumulationTextureArray->resize(depth);
    }
  }

  _accumulationCpTextureArray->uploadPixels(
      0, 0, 0, width, height, depth, GL_RED_INTEGER, GL_UNSIGNED_INT, &accumData[0]);
  _accumulationTextureArray->clear(GL_RED_INTEGER, GL_UNSIGNED_INT, nullptr);

  // deactivate writing to the id/depth buffers - do that by disabling hit/depth
  // on the fbo before binding
  const auto currHitTest = _framebufferPtr->doHitTest();
  const auto currDepthTest = _framebufferPtr->doDepthTest();
  _framebufferPtr->setHitTest(false);
  _framebufferPtr->setDepthTest(false);

  _framebufferPtr->bindToDeviceContext(deviceContext);
  glContext->bindShader(_accumulatorShader);

  _accumulatorShader->setSamplerTextureImageUnit("accumulatorSampler", GL_TEXTURE0);
  _accumulatorShader->setSamplerAttribute("accumulatorSampler",
                                          _accumulationCpTextureArray);
  _accumulatorShader->setImageLoadStoreAttribute("inTxPixelCounter",
                                                 _accumulationTextureArray);
  _accumulatorShader->setUniformAttribute("numAccumTextures", depth);
  glContext->bindVertexArray(_vao);

  // NOTE: the blend equations should have been set in QueryRenderer
  glContext->enable(GL_BLEND);

  // no multisampling, so force-disable any sample shading
  const auto multisampleEnabled = glContext->getAttr<bool>(GL_MULTISAMPLE);

  glContext->setViewport(0, 0, width, height);

  glContext->drawVertexBuffers(GL_TRIANGLE_STRIP);

  for (auto itr = startDataItr + 1; itr != endDataItr; itr++) {
    auto passItr = itr->passData.find(layerIdx);
    if (passItr == itr->passData.end() || passItr->second.isEmpty()) {
      continue;
    }
    auto passAccumData = passItr->second.getUncompressedAccumData(width, height);
    _accumulationCpTextureArray->uploadPixels(0,
                                              0,
                                              0,
                                              width,
                                              height,
                                              depth,
                                              GL_RED_INTEGER,
                                              GL_UNSIGNED_INT,
                                              &passAccumData[0]);
    glContext->drawVertexBuffers(GL_TRIANGLE_STRIP);
  }

  // TODO(croot): push/pop state
  glContext->setEnabled(GL_MULTISAMPLE, multisampleEnabled);

  // reset framebuffer hit/depth settings
  _framebufferPtr->setHitTest(currHitTest);
  _framebufferPtr->setDepthTest(currDepthTest);
}

void DistributedRenderBufferCompositor::render(
    const QueryRendererContextShPtr& ctx,
    const std::vector<RawRenderData>& pixelData) {
  auto deviceContext = _framebufferPtr->getDeviceContext();
  auto glContext = dynamic_cast<Rendering::GL::OpenGLContext*>(deviceContext);
  // TODO(scb): restore state?
  ::Rendering::DeviceContext::ContextGuard ctx_guard(deviceContext, false);

  bool doHitTest = false;
  bool doDepthTest = false;
  int width = 0, height = 0;

  std::array<int, 2> passIdxRange = {std::numeric_limits<int>::max(), -1};
  for (auto& bufferData : pixelData) {
    if (!bufferData.isEmpty()) {
      width = bufferData.width;
      height = bufferData.height;

      passIdxRange[0] = std::min(passIdxRange[0], bufferData.passData.begin()->first);
      passIdxRange[1] = std::max(passIdxRange[1], bufferData.passData.rbegin()->first);

      if (!doHitTest) {
        for (auto& passDataItr : bufferData.passData) {
          if (!passDataItr.second.isEmpty() && passDataItr.second.rowIdsA.size()) {
            doHitTest = true;
            break;
          }
        }
      }
    }
  }

  auto qrmGpuCache = ctx->getRootGpuCache();
  CHECK(qrmGpuCache);
  auto qrmPerGpuDataPtr = qrmGpuCache->perGpuData;
  auto qrmItr = qrmPerGpuDataPtr->find(deviceContext->getGpuId());
  CHECK(qrmItr != qrmPerGpuDataPtr->end());

  auto aaPassPtr = (*qrmItr)->getSMAAPassPtr();
  CHECK(aaPassPtr);

  auto aaFbo = (*qrmItr)->getAntiAliasingFramebuffer();
  auto rndrFbo = aaFbo->getGLFramebuffer();
  if (aaFbo == _framebufferPtr) {
    // hijack the fbo from the anti-alias's separate muli-sample
    // framebuffer
    rndrFbo = aaPassPtr->getSeparateMSFBO();
  }

  _framebufferPtr->setHitTest(doHitTest);
  _framebufferPtr->setDepthTest(doDepthTest);
  _framebufferPtr->bindToDeviceContext(deviceContext);
  glContext->enable(GL_BLEND);
  glContext->setBlendEquation(GL_FUNC_ADD);
  glContext->setBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
  glContext->setViewport(0, 0, width, height);
  glContext->setClearColor(0, 0, 0, 0);
  glContext->clearAll();
  glContext->disable(GL_DEPTH_TEST);

  glContext->bindShader(_shader);
  glContext->bindVertexArray(_vao);

  for (int i = passIdxRange[0]; i <= passIdxRange[1]; i++) {
    bool passFound = false;
    bool isAccumPass = false;
    for (auto leafitr = pixelData.begin(); leafitr != pixelData.end(); leafitr++) {
      auto& bufferData = *leafitr;
      if (!bufferData.isEmpty()) {
        auto itr = bufferData.passData.find(i);
        if (itr == bufferData.passData.end()) {
          continue;
        }
        CHECK(bufferData.width == width && bufferData.height == height);

        if (!itr->second.isEmpty()) {
          if (!passFound) {
            passFound = true;
            if (itr->second.isAccumulationLayer()) {
              _combineAccumulationLayers(
                  deviceContext, leafitr, pixelData.end(), itr->second, i);
              isAccumPass = true;

              auto geomConfigs = ctx->getGeomConfigsForPassIdx(i);
              CHECK(geomConfigs.size() >= 1 && geomConfigs[0]->hasAccumulator());
              auto scalePtr = geomConfigs[0]->getAccumulatorScale();
              CHECK(scalePtr);
              scalePtr->_initGpuResources(ctx.get(), false);

              glContext->bindFramebuffer(rndrFbo,
                                         ::Rendering::GL::FboBind::READ_AND_DRAW);
              rndrFbo->setEnabledAttachments({GL_COLOR_ATTACHMENT0});
              rndrFbo->activateEnabledAttachmentsForDrawing();
              deviceContext->clearAll();
              scalePtr->renderAccumulation(
                  glContext, deviceContext->getGpuId(), _accumulationTextureArray);

              // run an antialiasing pass only for accumulation layers
              // all other layers should have been anti-aliased at the
              // leaf level
              auto outFbo = _framebufferPtr->getGLFramebuffer();
              aaPassPtr->runPass(
                  bufferData.width, bufferData.height, glContext, rndrFbo, outFbo, false);

              _framebufferPtr->setHitTest(doHitTest);
              _framebufferPtr->setDepthTest(doDepthTest);
              _framebufferPtr->bindToDeviceContext(deviceContext);
              glContext->bindShader(_shader);
              glContext->bindVertexArray(_vao);
              _shader->setSubroutine("Compositor", "compositeAccumulatorIds");

              // reset state on the fbo we've hijacked
              rndrFbo->enableAllAttachments();
            } else {
              _shader->setSubroutine("Compositor", "compositeColor");
            }
          }

          CHECK((!doHitTest ||
                 (!itr->second.rowIdsA.empty() && !itr->second.tableIds.empty())));

          if (!isAccumPass) {
            auto pixels = itr->second.getUncompressedPixels(width, height);
            CHECK(pixels);
            _rgbaTexture->uploadPixelsToTexture(bufferData.width,
                                                bufferData.height,
                                                GL_RGBA,
                                                GL_UNSIGNED_BYTE,
                                                pixels.get());
            _shader->setSamplerAttribute("rgbaSampler", _rgbaTexture);
          }

          if (doHitTest) {
            auto rowIds1AData = itr->second.getUncompressedRowIdsA(width, height);
            CHECK(rowIds1AData);
            _id1ATexture->uploadPixelsToTexture(bufferData.width,
                                                bufferData.height,
                                                GL_RED_INTEGER,
                                                GL_UNSIGNED_INT,
                                                rowIds1AData.get());
            _shader->setSamplerAttribute("id1ASampler", _id1ATexture);
            if (_id1BTexture) {
              auto rowIds1BData = itr->second.getUncompressedRowIdsB(width, height);
              CHECK(rowIds1BData);
              _id1BTexture->uploadPixelsToTexture(bufferData.width,
                                                  bufferData.height,
                                                  GL_RED_INTEGER,
                                                  GL_UNSIGNED_INT,
                                                  rowIds1BData.get());
              _shader->setSamplerAttribute("id1BSampler", _id1BTexture);
              _shader->setUniformAttribute("useIdBSampler", true);
            } else {
              _shader->setUniformAttribute("useIdBSampler", false);
            }
            auto tableIdData = itr->second.getUncompressedTableIds(width, height);
            CHECK(tableIdData);
            _id2Texture->uploadPixelsToTexture(bufferData.width,
                                               bufferData.height,
                                               GL_RED_INTEGER,
                                               GL_INT,
                                               tableIdData.get());
            _shader->setSamplerAttribute("id2Sampler", _id2Texture);
          }

          if (doHitTest || !isAccumPass) {
            glContext->drawVertexBuffers(GL_TRIANGLE_STRIP);
          }
        }
      }
    }
  }
  // TODO(croot): push/pop a state?
}

}  // namespace QueryRenderer
