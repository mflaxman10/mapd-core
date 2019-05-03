#include "DistributedRenderBufferCompositor.h"
#include <GfxDriver/Drivers/GL/GLResourceManager.h>
#include <GfxDriver/Drivers/GL/OpenGLContext.h>
#include <GfxDriver/Drivers/GL/Resources/GLBufferLayout.h>
#include <GfxDriver/ShaderCompiler/ShaderManager.h>
#include "../Marks/BaseMark.h"
#include "../QueryRendererContext.h"
#include "QueryRenderSMAAPass.h"

#include <QueryRenderer/ResourceTracking.h>

#include <Shared/measure.h>

using namespace gl;
using ::GfxDriver::DeviceContext;
using ::GfxDriver::ShaderManager;
using ::GfxDriver::GL::GLInterleavedBufferLayout;
using ::GfxDriver::GL::GLInterleavedBufferLayoutShPtr;
using ::GfxDriver::GL::GLTexture2dSampleProps;
using ::GfxDriver::GL::OpenGLContext;

namespace QueryRenderer {

DistributedRenderBufferCompositor::DistributedRenderBufferCompositor(
    QueryFramebuffer& framebuffer,
    ShaderManager& shaderMgr)
    : _framebuffer(framebuffer)
    , _shaderMgr(shaderMgr)
    , _rgbaTextureArray(nullptr)
    , _id1ATexture(nullptr)
    , _id1BTexture(nullptr)
    , _id2Texture(nullptr)
    , _accumulationCpTextureArray(nullptr)
    , _accumulationTextureArray(nullptr)
    , _numSamples(framebuffer.getNumSamples()) {
  _initResources();
}

DistributedRenderBufferCompositor::~DistributedRenderBufferCompositor() {
  _destroyResources();
}

void DistributedRenderBufferCompositor::_initResources() {
  const auto& deviceContext = _framebuffer.getDeviceContext();

  DeviceContext::ContextGuard ctx_guard(&deviceContext, true);

  auto glContext = OpenGLContext::getGLFromDevice(deviceContext);
  auto& rsrcMgr = glContext->getResourceManager();

  std::string fragSrc(_shaderMgr.getTemplate("Rendering/distributedCompositor.frag"));
  _shader = rsrcMgr.createShader(
      _shaderMgr.getTemplate("Rendering/fullScreenTriangle.vert"), fragSrc);
  glContext->bindShader(_shader);

  // TODO(croot): automate the texture image unit binding
  auto last_texture_unit =
      _shader->setSamplerArrayTextureImageUnit("rgbaSamplerArray", GL_TEXTURE0);
  _shader->setSamplerTextureImageUnit("id1ASampler", last_texture_unit + 1);
  _shader->setSamplerTextureImageUnit("id1BSampler", last_texture_unit + 2);
  _shader->setSamplerTextureImageUnit("id2Sampler", last_texture_unit + 3);

  auto width = _framebuffer.getWidth();
  auto height = _framebuffer.getHeight();

  _rgbaTextureArray = rsrcMgr.createTexture2dArray(
      ResourceTrackingString("DistributedRenderBufferCompositor RGBA"),
      width,
      height,
      _numSamples,
      GL_RGBA8);
  _id1ATexture = QueryFramebuffer::createFboTexture2d(
      ResourceTrackingString("DistributedRenderBufferCompositor ID1A"),
      rsrcMgr,
      FboAttachment::ID1A,
      width,
      height,
      1);
  _id1BTexture = QueryFramebuffer::createFboTexture2d(
      ResourceTrackingString("DistributedRenderBufferCompositor ID1B"),
      rsrcMgr,
      FboAttachment::ID1B,
      width,
      height,
      1);
  _id2Texture = QueryFramebuffer::createFboTexture2d(
      ResourceTrackingString("DistributedRenderBufferCompositor ID2"),
      rsrcMgr,
      FboAttachment::ID2,
      width,
      height,
      1);
}

void DistributedRenderBufferCompositor::_destroyResources() {
  const auto& deviceContext = _framebuffer.getDeviceContext();
  auto glContext = OpenGLContext::getGLFromDevice(deviceContext);
  auto& rsrcMgr = glContext->getResourceManager();

  rsrcMgr.destroyTexture2dArray(_rgbaTextureArray);
  _rgbaTextureArray = nullptr;
  rsrcMgr.destroyTexture2d(_id1ATexture);
  _id1ATexture = nullptr;
  rsrcMgr.destroyTexture2d(_id1BTexture);
  _id1BTexture = nullptr;
  rsrcMgr.destroyTexture2d(_id2Texture);
  _id2Texture = nullptr;

  if (_accumulationCpTextureArray) {
    rsrcMgr.destroyTexture2dArray(_accumulationCpTextureArray);
    _accumulationCpTextureArray = nullptr;
  }
  if (_accumulationTextureArray) {
    rsrcMgr.destroyTexture2dArray(_accumulationTextureArray);
    _accumulationTextureArray = nullptr;
  }
}

const DeviceContext& DistributedRenderBufferCompositor::getDeviceContext() const {
  return _framebuffer.getDeviceContext();
}

size_t DistributedRenderBufferCompositor::getWidth() const {
  return (_rgbaTextureArray ? _rgbaTextureArray->getWidth() : 0);
}

size_t DistributedRenderBufferCompositor::getHeight() const {
  return (_rgbaTextureArray ? _rgbaTextureArray->getHeight() : 0);
}

void DistributedRenderBufferCompositor::resize(const size_t width, const size_t height) {
  _rgbaTextureArray->resize(width, height);
  _id1ATexture->resize(width, height);

  if (_id1BTexture) {
    _id1BTexture->resize(width, height);
  }

  _id2Texture->resize(width, height);

  // TODO(croot): do depth
}

void DistributedRenderBufferCompositor::_combineAccumulationLayers(
    const DeviceContext& deviceContext,
    const std::vector<RawRenderData>::const_iterator& startDataItr,
    const std::vector<RawRenderData>::const_iterator& endDataItr,
    const RawPassData& startAccumPassData,
    const int layerIdx) {
  auto width = startDataItr->width;
  auto height = startDataItr->height;
  auto accumData = startAccumPassData.getUncompressedAccumData(width, height);
  auto depth = accumData.size() / (width * height);

  auto glContext = OpenGLContext::getGLFromDevice(deviceContext);
  if (!_accumulationCpTextureArray) {
    auto& rsrcMgr = glContext->getResourceManager();

    _accumulationCpTextureArray = rsrcMgr.createTexture2dArray(
        ResourceTrackingString("DistributedRenderBufferCompositor AccumCp"),
        width,
        height,
        depth,
        GL_R32UI);
    _accumulationTextureArray = rsrcMgr.createTexture2dArray(
        ResourceTrackingString("DistributedRenderBufferCompositor Accum"),
        width,
        height,
        depth,
        GL_R32UI);

    _accumulatorShader = rsrcMgr.createShader(
        _shaderMgr.getTemplate("Rendering/fullScreenTriangle.vert"),
        _shaderMgr.getTemplate("Rendering/multiGpuCompositeAccumulator.frag"));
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
  const auto currHitTest = _framebuffer.doHitTest();
  const auto currDepthTest = _framebuffer.doDepthTest();
  _framebuffer.setHitTest(false);
  _framebuffer.setDepthTest(false);

  _framebuffer.bind();
  glContext->bindShader(_accumulatorShader);

  _accumulatorShader->setSamplerTextureImageUnit("accumulatorSampler", GL_TEXTURE0);
  _accumulatorShader->setSamplerAttribute("accumulatorSampler",
                                          _accumulationCpTextureArray);
  _accumulatorShader->setImageLoadStoreAttribute("inTxPixelCounter",
                                                 _accumulationTextureArray);
  _accumulatorShader->setUniformAttribute("numAccumTextures", depth);

  // NOTE: the blend equations should have been set in QueryRenderer
  glContext->enable(GL_BLEND);

  // no multisampling, so force-disable any sample shading
  const auto multisampleEnabled = glContext->getAttr<bool>(GL_MULTISAMPLE);

  glContext->setViewport(0, 0, width, height);

  glContext->drawFullscreenQuad();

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
    glContext->drawFullscreenQuad();
  }

  // TODO(croot): push/pop state
  glContext->setEnabled(GL_MULTISAMPLE, multisampleEnabled);

  // reset framebuffer hit/depth settings
  _framebuffer.setHitTest(currHitTest);
  _framebuffer.setDepthTest(currDepthTest);
}

void DistributedRenderBufferCompositor::render(
    QueryRendererContext& ctx,
    const std::vector<RawRenderData>& pixelData) {
  const auto& deviceContext = _framebuffer.getDeviceContext();
  auto glContext = OpenGLContext::getGLFromDevice(deviceContext);
  // TODO(scb): restore state?
  DeviceContext::ContextGuard ctx_guard(&deviceContext, false);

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

  auto& qrmPerGpuData = ctx.getRootGpuCache().getRootPerGpuData();
  auto qrmItr = qrmPerGpuData.find(deviceContext.getGpuId());
  CHECK(qrmItr != qrmPerGpuData.end());

  auto aaPassPtr = (*qrmItr)->getSMAAPassPtr();
  CHECK(aaPassPtr);

  auto aaFbo = (*qrmItr)->getAntiAliasingFramebuffer();
  auto rndrFbo = aaFbo->getGLFramebuffer();
  if (aaFbo == &_framebuffer) {
    // hijack the fbo from the anti-alias's separate muli-sample
    // framebuffer
    rndrFbo = aaPassPtr->getSeparateMSFBO();
  }

  _framebuffer.setHitTest(doHitTest);
  _framebuffer.setDepthTest(doDepthTest);
  _framebuffer.bind();
  glContext->enable(GL_BLEND);
  glContext->setBlendEquation(GL_FUNC_ADD);
  glContext->setBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
  glContext->setViewport(0, 0, width, height);
  glContext->setClearColor(0, 0, 0, 0);
  glContext->clearAll();
  glContext->disable(GL_DEPTH_TEST);

  glContext->bindShader(_shader);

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

              auto markConfigs = ctx.getMarkConfigsForPassIdx(i);
              CHECK(markConfigs.size() >= 1 && markConfigs[0]->hasAccumulator());
              auto scalePtr = markConfigs[0]->getAccumulatorScale();
              CHECK(scalePtr);
              auto accumRender = scalePtr->getAccumRender();
              CHECK(accumRender);
              accumRender->initGpuResources(ctx, true);
              accumRender->render(
                  glContext, deviceContext.getGpuId(), _accumulationTextureArray);

              // restore state that the accum render changed
              _framebuffer.setHitTest(doHitTest);
              _framebuffer.setDepthTest(doDepthTest);
              _framebuffer.bind();
              glContext->bindShader(_shader);
              _shader->setSubroutine("Compositor", "compositeAccumulatorIds");
            } else {
              _shader->setSubroutine("Compositor", "compositeColor");
            }
          }

          CHECK((!doHitTest ||
                 (!itr->second.rowIdsA.empty() && !itr->second.tableIds.empty())));

          if (!isAccumPass) {
            auto pixels = itr->second.getUncompressedPixels(width, height);
            CHECK(pixels);
            for (uint32_t sample_index = 0; sample_index < _numSamples; sample_index++) {
              unsigned char* sample_pixels =
                  pixels.get() + (width * height * 4 * sample_index);
              _rgbaTextureArray->uploadPixelsToBufferIndex(
                  width, height, GL_RGBA, GL_UNSIGNED_BYTE, sample_pixels, sample_index);
            }
            _shader->setSamplerAttribute("rgbaSamplerArray", _rgbaTextureArray);
          }

          if (doHitTest) {
            auto rowIds1AData = itr->second.getUncompressedRowIdsA(width, height);
            CHECK(rowIds1AData);
            _id1ATexture->uploadPixelsToTexture(
                width, height, GL_RED_INTEGER, GL_UNSIGNED_INT, rowIds1AData.get());
            _shader->setSamplerAttribute("id1ASampler", _id1ATexture);
            if (_id1BTexture) {
              auto rowIds1BData = itr->second.getUncompressedRowIdsB(width, height);
              CHECK(rowIds1BData);
              _id1BTexture->uploadPixelsToTexture(
                  width, height, GL_RED_INTEGER, GL_UNSIGNED_INT, rowIds1BData.get());
              _shader->setSamplerAttribute("id1BSampler", _id1BTexture);
              _shader->setUniformAttribute("useIdBSampler", (int)1);
            } else {
              _shader->setUniformAttribute("useIdBSampler", (int)0);
            }
            auto tableIdData = itr->second.getUncompressedTableIds(width, height);
            CHECK(tableIdData);
            _id2Texture->uploadPixelsToTexture(
                width, height, GL_RED_INTEGER, GL_INT, tableIdData.get());
            _shader->setSamplerAttribute("id2Sampler", _id2Texture);
          }

          if (doHitTest || !isAccumPass) {
            glContext->drawFullscreenQuad();
          }
        }
      }
    }
  }
  // TODO(croot): push/pop a state?
}

}  // namespace QueryRenderer
