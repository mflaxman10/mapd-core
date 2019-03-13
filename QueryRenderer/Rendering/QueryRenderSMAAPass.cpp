#include "QueryRenderSMAAPass.h"

#include "textures/AreaTex.h"
#include "textures/SearchTex.h"

#include "../PngData.h"

#include <GfxDriver/Drivers/GL/GLProfiler.h>
#include <GfxDriver/Drivers/GL/GLResourceManager.h>
#include <GfxDriver/Drivers/GL/OpenGLContext.h>
#include <GfxDriver/Drivers/GL/Resources/GLShader.h>
#include <GfxDriver/ShaderCompiler/ShaderManager.h>
#include <iostream>

using namespace gl;

namespace QueryRenderer {

using ::GfxDriver::DeviceContext;
using ::GfxDriver::GL::GLResourceManager;
using ::GfxDriver::GL::OpenGLContext;
using ::GfxDriver::ShaderCompiler::ShaderManager;

QueryRenderSMAAPass::QueryRenderSMAAPass(const DeviceContext& deviceContext,
                                         ShaderManager& shaderMgr,
                                         const size_t width,
                                         const size_t height,
                                         const size_t numSamples,
                                         SMAA_QUALITY_PRESET qualityPreset,
                                         SMAA_EDGE_DETECTION_TYPE edgeDetectType)
    : _deviceContext(deviceContext)
    , _shaderMgr(shaderMgr)
    , _qualityPreset(qualityPreset)
    , _edgeDetectType(edgeDetectType)
    , _usePredication(false)
    , _useReprojection(false)
    , _numSamples(numSamples) {
  RUNTIME_EX_ASSERT(numSamples == 1 || numSamples == 2 || numSamples == 4,
                    "SMAA Anti-aliasing is currently only supported for 1, 2, or 4 "
                    "samples per-pixel, not " +
                        std::to_string(numSamples) + " samples.");
  _initializeRsrcs(width, height);
}

QueryRenderSMAAPass::~QueryRenderSMAAPass() {}

const DeviceContext& QueryRenderSMAAPass::getDeviceContext() const {
  return _deviceContext;
}

OpenGLContext* QueryRenderSMAAPass::_getOpenGLContext() {
  // Pulling this out is a substantial refactor. A vulkan version of the SMAA pass
  // will be so different from the GL version they probably can't really share any code
  // (scb).
  auto& dvcCtx = const_cast<DeviceContext&>(_deviceContext);
  return dynamic_cast<OpenGLContext*>(&dvcCtx);
}

void QueryRenderSMAAPass::_initializeRsrcs(const size_t width, const size_t height) {
  // TODO(croot): restore active renderer state?
  DeviceContext::ContextGuard ctx_guard(&_deviceContext, false);
  auto glContext = _getOpenGLContext();
  auto& rsrcMgr = glContext->getResourceManager();

  auto samplingParams = ::GfxDriver::GL::GLTexture2dSampleProps(
      GL_LINEAR, GL_LINEAR, GL_CLAMP_TO_EDGE, GL_CLAMP_TO_EDGE);

  _edgeDetectionTex = rsrcMgr.createTexture2d(
      width, height, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, 1, samplingParams);
  _edgeDetectionFbo =
      rsrcMgr.createFramebuffer({{GL_COLOR_ATTACHMENT0, _edgeDetectionTex}});

  _blendingWeightTex = rsrcMgr.createTexture2d(
      width, height, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, 1, samplingParams);
  _blendingWeightFbo =
      rsrcMgr.createFramebuffer({{GL_COLOR_ATTACHMENT0, _blendingWeightTex}});

  if (_numSamples > 1) {
    ::GfxDriver::GL::GLFramebufferAttachmentMap attachments;
    for (size_t i = 0; i < _numSamples; ++i) {
      auto texturePtr = rsrcMgr.createTexture2d(
          width, height, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, 1, samplingParams);
      _separateMSTexs.push_back(texturePtr);
      attachments.insert({GL_COLOR_ATTACHMENT0 + i, texturePtr});
    }
    _separateMSFbo = rsrcMgr.createFramebuffer(attachments);

    _subsampleIndices.resize(_numSamples);
    if (_numSamples == 2) {
      _subsampleIndices[0] = {1, 1, 1, 0};
      _subsampleIndices[1] = {2, 2, 2, 0};
    } else if (_numSamples == 4) {
      // TODO(croot): the following values are test indices for 4-samples
      // This may need some configuring yet
      _subsampleIndices[0] = {1, 1, 1, 0};
      _subsampleIndices[1] = {2, 1, 1, 0};
      _subsampleIndices[2] = {1, 2, 2, 0};
      _subsampleIndices[3] = {2, 2, 2, 0};
    }
  } else {
    _subsampleIndices.clear();
  }

  _buildShaders(rsrcMgr);

  float fwidth = static_cast<float>(width);
  float fheight = static_cast<float>(height);

  auto bufferLayout = std::make_shared<::GfxDriver::GL::GLInterleavedBufferLayout>();

  bufferLayout->addAttribute<float, 2>("pos");
  bufferLayout->addAttribute<float, 2>("texcoord");
  _rectvbo = rsrcMgr.createVertexBuffer<float>({0.0,
                                                0.0,
                                                0.0,
                                                0.0,
                                                fwidth,
                                                0.0,
                                                1.0,
                                                0.0,
                                                0.0,
                                                fheight,
                                                0.0,
                                                1.0,
                                                fwidth,
                                                fheight,
                                                1.0,
                                                1.0},
                                               bufferLayout);

  glContext->bindShader(_edgeDetectionShader);
  _vao = rsrcMgr.createVertexArray({{_rectvbo, {}}});

  _areaTex = rsrcMgr.createTexture2d(AREATEX_WIDTH,
                                     AREATEX_HEIGHT,
                                     GL_RG8,
                                     GL_RG,
                                     GL_UNSIGNED_BYTE,
                                     1,
                                     samplingParams,
                                     areaTexBytes);

  _searchTex = rsrcMgr.createTexture2d(SEARCHTEX_WIDTH,
                                       SEARCHTEX_HEIGHT,
                                       GL_R8,
                                       GL_RED,
                                       GL_UNSIGNED_BYTE,
                                       1,
                                       samplingParams,
                                       searchTexBytes);
}

size_t QueryRenderSMAAPass::getWidth() const {
  return _edgeDetectionFbo->getWidth();
}

size_t QueryRenderSMAAPass::getHeight() const {
  return _edgeDetectionFbo->getHeight();
}

void QueryRenderSMAAPass::_buildShaders(GLResourceManager& rsrcMgr) {
  // TODO(scb): with glslang we won't need to skip the version string as it does that for
  // us when building shader strings. For now just inject the version string manually
  // instead of using regex to find the insertion point.
  std::string predefineStr = "#version 450 core\n";
  predefineStr += "\n#define SMAA_PRESET_";
  switch (_qualityPreset) {
    case SMAA_QUALITY_PRESET::LOW:
      predefineStr += "LOW\n";
      break;
    case SMAA_QUALITY_PRESET::MEDIUM:
      predefineStr += "MEDIUM\n";
      break;
    case SMAA_QUALITY_PRESET::HIGH:
      predefineStr += "HIGH\n";
      break;
    case SMAA_QUALITY_PRESET::ULTRA:
      predefineStr += "ULTRA\n";
      break;
  }

  auto glContext = _getOpenGLContext();
  std::string vertSrc = _shaderMgr.getTemplate("Rendering/SMAAPassThru.vert");

  {
    // build the edge detection shader first
    std::string edgeDetectPredefineStr = predefineStr;

    if (_usePredication) {
      edgeDetectPredefineStr += "#define SMAA_PREDICATION\n";
    }
    edgeDetectPredefineStr += "\n";

    std::string fragSrc = _shaderMgr.getTemplate("Rendering/SMAAEdgeDetection.frag");
    fragSrc.insert(0, edgeDetectPredefineStr);
    _edgeDetectionShader = rsrcMgr.createShader(vertSrc, fragSrc);
    glContext->bindShader(_edgeDetectionShader);

    _edgeDetectionShader->setSamplerTextureImageUnit("colorTex", GL_TEXTURE0);
  }

  {
    // build the blending weight calculation shader
    std::string blendPredefineStr = predefineStr;

    blendPredefineStr += "\n";

    std::string fragSrc =
        _shaderMgr.getTemplate("Rendering/SMAABlendingWeightCalculation.frag");
    fragSrc.insert(0, blendPredefineStr);
    _blendingWeightShader = rsrcMgr.createShader(vertSrc, fragSrc);
    glContext->bindShader(_blendingWeightShader);

    _blendingWeightShader->setSamplerTextureImageUnit("edgeTex", GL_TEXTURE0);
    _blendingWeightShader->setSamplerTextureImageUnit("areaTex", GL_TEXTURE1);
    _blendingWeightShader->setSamplerTextureImageUnit("searchTex", GL_TEXTURE2);
  }

  {
    // build the neighborhood blending shader
    std::string neighborPredefineStr = predefineStr;

    if (_useReprojection) {
      neighborPredefineStr += "#define SMAA_REPROJECTION\n";
    }

    neighborPredefineStr += "\n";

    std::string fragSrc =
        _shaderMgr.getTemplate("Rendering/SMAANeighborhoodBlending.frag");
    fragSrc.insert(0, neighborPredefineStr);
    _neighborhoodBlendShader = rsrcMgr.createShader(vertSrc, fragSrc);
    glContext->bindShader(_neighborhoodBlendShader);

    _neighborhoodBlendShader->setSamplerTextureImageUnit("colorTex", GL_TEXTURE0);
    _neighborhoodBlendShader->setSamplerTextureImageUnit("blendTex", GL_TEXTURE1);
  }

  if (_numSamples > 1) {
    std::string fragSrc =
        _shaderMgr.getTemplate("Rendering/SMAASeparateMultiSample.frag");

    _separateMSShader = rsrcMgr.createShader(vertSrc, fragSrc);
    glContext->bindShader(_separateMSShader);
    _separateMSShader->setSamplerTextureImageUnit("colorTex", GL_TEXTURE0);
  }
}

void QueryRenderSMAAPass::setQuality(SMAA_QUALITY_PRESET quality) {
  if (quality != _qualityPreset) {
    // need to reset the shaders

    // TODO(croot): restore active renderer state?
    ::GfxDriver::DeviceContext::ContextGuard ctx_guard(&_deviceContext, false);
    auto& rsrcMgr = _getOpenGLContext()->getResourceManager();

    _qualityPreset = quality;
    _buildShaders(rsrcMgr);
  }
}

void QueryRenderSMAAPass::resize(size_t width, size_t height) {
  _edgeDetectionFbo->resize(width, height);
  _blendingWeightFbo->resize(width, height);
  if (_separateMSFbo) {
    _separateMSFbo->resize(width, height);
  }

  auto glContext = _getOpenGLContext();
  auto& rsrcMgr = glContext->getResourceManager();

  // rebuild the vbo -- this is done because we may only render within a subimage of the
  // full fbo in a multi-user environment. Therefore we should do the
  // NDC transform in the vertex shader to keep pixels in the right place.
  float fwidth = static_cast<float>(width);
  float fheight = static_cast<float>(height);
  auto bufferLayout = std::make_shared<::GfxDriver::GL::GLInterleavedBufferLayout>();
  bufferLayout->addAttribute<float, 2>("pos");
  bufferLayout->addAttribute<float, 2>("texcoord");
  _rectvbo = rsrcMgr.createVertexBuffer<float>({0.0,
                                                0.0,
                                                0.0,
                                                0.0,
                                                fwidth,
                                                0.0,
                                                1.0,
                                                0.0,
                                                0.0,
                                                fheight,
                                                0.0,
                                                1.0,
                                                fwidth,
                                                fheight,
                                                1.0,
                                                1.0},
                                               bufferLayout);

  glContext->bindShader(_edgeDetectionShader);
  _vao->initialize({{_rectvbo, {}}});
}

void QueryRenderSMAAPass::runSeparateMSPass(
    size_t width,
    size_t height,
    OpenGLContext* glContext,
    ::GfxDriver::GL::GLFramebufferShPtr& inputFbo) {
  RUNTIME_EX_ASSERT(
      inputFbo->getNumSamples() > 1 && inputFbo->getNumSamples() == _numSamples,
      "The input fbo needs to be multisampled and needs to have " +
          std::to_string(_numSamples) +
          " samples in order to run the separateMS pass. The input fbo has " +
          std::to_string(inputFbo->getNumSamples()) + " samples.");

  CHECK(glContext->getGpuId() == _deviceContext.getGpuId() && inputFbo);

  CHECK(width <= inputFbo->getWidth() && width <= _separateMSFbo->getWidth() &&
        height <= inputFbo->getHeight() && height <= _separateMSFbo->getHeight())
      << "width: " << width << ", height: " << height << ", inputFbo: ["
      << inputFbo->getWidth() << ", " << inputFbo->getHeight() << "], SMAA fbos: ["
      << _separateMSFbo->getWidth() << ", " << _separateMSFbo->getHeight() << "]";

  auto inputRsrcTex = inputFbo->getAttachmentResource(GL_COLOR_ATTACHMENT0);
  RUNTIME_EX_ASSERT(
      inputRsrcTex &&
          inputRsrcTex->getResourceType() == ::GfxDriver::GL::GLResourceType::TEXTURE_2D,
      "GL Resource at GL_COLOR_ATTACHMENT0 attachment in input framebuffer is not a 2D "
      "texture. It must be a 2D "
      "texture");

  auto fwidth = static_cast<float>(width);
  auto fheight = static_cast<float>(height);

  std::array<float, 4> viewportMetrics({1.0f / fwidth, 1.0f / fheight, fwidth, fheight});

  const auto blendEnabled = glContext->getAttr<bool>(GL_BLEND);
  const auto multisampleEnabled = glContext->getAttr<bool>(GL_MULTISAMPLE);
  glContext->disable(GL_BLEND);
  glContext->disable(GL_MULTISAMPLE);
  glContext->bindFramebuffer(_separateMSFbo, ::GfxDriver::GL::FboBind::READ_AND_DRAW);
  glContext->clearAll();
  glContext->bindShader(_separateMSShader);
  glContext->bindVertexArray(_vao);
  _separateMSShader->setUniformAttribute<std::array<float, 4>>("SMAA_RT_METRICS_vert",
                                                               viewportMetrics);
  _separateMSShader->setSamplerAttribute("colorTex", inputRsrcTex);
  glContext->drawVertexBuffers(GL_TRIANGLE_STRIP);

  // TODO(croot): push/pop state
  glContext->setEnabled(GL_BLEND, blendEnabled);
  glContext->setEnabled(GL_MULTISAMPLE, multisampleEnabled);
}

void QueryRenderSMAAPass::runPass(size_t width,
                                  size_t height,
                                  OpenGLContext* glContext,
                                  ::GfxDriver::GL::GLFramebufferShPtr& inputFbo,
                                  ::GfxDriver::GL::GLFramebufferShPtr& outputFbo,
                                  const bool clearOutputFbo) {
  GLRENDERER_PROFILE_GL(renderer->getProfiler(), "QueryRenderSMAAPass::runPass");

  RUNTIME_EX_ASSERT(
      inputFbo->getNumSamples() == _numSamples || inputFbo->getNumSamples() == 1,
      "SMAA Anti-aliasing is currently configured for " + std::to_string(_numSamples) +
          " samples per-pixel, but the input framebuffer has " +
          std::to_string(inputFbo->getNumSamples()) + " samples.");

  bool doMultisample = (inputFbo->getNumSamples() > 1);

  RUNTIME_EX_ASSERT(outputFbo->getNumSamples() == 1,
                    "The output framebuffer must be 1 sample per-pixel when rendering "
                    "SMAA Anti-aliasing. The output fbo has " +
                        std::to_string(outputFbo->getNumSamples()) + " samples.");

  CHECK(glContext->getGpuId() == _deviceContext.getGpuId() && inputFbo && outputFbo);

  CHECK(width <= inputFbo->getWidth() && width <= outputFbo->getWidth() &&
        width <= _edgeDetectionFbo->getWidth() && height <= inputFbo->getHeight() &&
        height <= outputFbo->getHeight() && height <= _edgeDetectionFbo->getHeight())
      << "width: " << width << ", height: " << height << ", inputFbo: ["
      << inputFbo->getWidth() << ", " << inputFbo->getHeight() << "], outputFbo: ["
      << outputFbo->getWidth() << ", " << outputFbo->getHeight() << "], SMAA fbos: ["
      << _edgeDetectionFbo->getWidth() << ", " << _edgeDetectionFbo->getHeight() << "]";

  auto inputRsrcTex = inputFbo->getAttachmentResource(GL_COLOR_ATTACHMENT0);
  RUNTIME_EX_ASSERT(
      inputRsrcTex &&
          inputRsrcTex->getResourceType() == ::GfxDriver::GL::GLResourceType::TEXTURE_2D,
      "GL Resource at GL_COLOR_ATTACHMENT0 attachment in input framebuffer is not a 2D "
      "texture. It must be a 2D "
      "texture");

  auto outputRsrcTex = outputFbo->getAttachmentResource(GL_COLOR_ATTACHMENT0);
  RUNTIME_EX_ASSERT(
      outputRsrcTex &&
          outputRsrcTex->getResourceType() == ::GfxDriver::GL::GLResourceType::TEXTURE_2D,
      "GL Resource at GL_COLOR_ATTACHMENT0 attachment in output framebuffer is not a 2D "
      "texture. It must be a 2D "
      "texture");

  auto fwidth = static_cast<float>(width);
  auto fheight = static_cast<float>(height);

  auto fullwidth = static_cast<float>(_edgeDetectionTex->getWidth());
  auto fullheight = static_cast<float>(_edgeDetectionTex->getHeight());

  std::array<float, 4> viewportMetrics({1.0f / fwidth, 1.0f / fheight, fwidth, fheight});
  std::array<float, 4> fullviewportMetrics(
      {1.0f / fullwidth, 1.0f / fullheight, fullwidth, fullheight});

  const auto currEnableBlend = glContext->getAttr<bool>(GL_BLEND);
  const auto currEnableDepth = glContext->getAttr<bool>(GL_DEPTH_TEST);
  const auto currClearColor = glContext->getAttrv<float, 4>(GL_COLOR_CLEAR_VALUE);
  const auto currBlendColor = glContext->getAttrv<float, 4>(GL_BLEND_COLOR);
  const auto currBlendEqRGB = glContext->getAttr<GLenum>(GL_BLEND_EQUATION_RGB);
  const auto currBlendEqAlpha = glContext->getAttr<GLenum>(GL_BLEND_EQUATION_ALPHA);
  const auto currSrcBlendRGB = glContext->getAttr<GLenum>(GL_BLEND_SRC_RGB);
  const auto currSrcBlendAlpha = glContext->getAttr<GLenum>(GL_BLEND_SRC_ALPHA);
  const auto currDstBlendRGB = glContext->getAttr<GLenum>(GL_BLEND_DST_RGB);
  const auto currDstBlendAlpha = glContext->getAttr<GLenum>(GL_BLEND_DST_ALPHA);
  const auto currOutputAttachments = outputFbo->getEnabledAttachments();

  // TODO(scb) restore state?
  ::GfxDriver::DeviceContext::ContextGuard ctx_guard(glContext, false);

  glContext->disable(GL_BLEND);
  glContext->disable(GL_DEPTH_TEST);
  glContext->setViewport(0, 0, width, height);
  glContext->setClearColor(0, 0, 0, 0);
  glContext->setBlendColor(0, 0, 0, 0);

  if (doMultisample) {
    glContext->bindFramebuffer(_separateMSFbo, ::GfxDriver::GL::FboBind::READ_AND_DRAW);
    _separateMSFbo->activateEnabledAttachmentsForDrawing();
    glContext->clearAll();
    glContext->bindShader(_separateMSShader);
    glContext->bindVertexArray(_vao);
    _separateMSShader->setUniformAttribute<std::array<float, 4>>("SMAA_RT_METRICS_vert",
                                                                 viewportMetrics);
    _separateMSShader->setSamplerAttribute("colorTex", inputRsrcTex);
    glContext->drawVertexBuffers(GL_TRIANGLE_STRIP);
  }

  for (size_t i = 0; i < inputFbo->getNumSamples(); ++i) {
    glContext->disable(GL_BLEND);
    inputRsrcTex = (_separateMSTexs.size() ? _separateMSTexs[i] : inputRsrcTex);

    // run the edge detection pass first
    // TODO(croot): use a stencil buffer here to use in
    // the second pass to improve performance a bit
    glContext->bindFramebuffer(_edgeDetectionFbo,
                               ::GfxDriver::GL::FboBind::READ_AND_DRAW);
    glContext->clearAll();

    glContext->bindShader(_edgeDetectionShader);
    glContext->bindVertexArray(_vao);

    _edgeDetectionShader->setUniformAttribute<std::array<float, 4>>("SMAA_RT_METRICS",
                                                                    viewportMetrics);
    _edgeDetectionShader->setUniformAttribute<std::array<float, 4>>(
        "SMAA_RT_METRICS_vert", viewportMetrics);
    _edgeDetectionShader->setUniformAttribute<std::array<float, 4>>(
        "FULL_SMAA_RT_METRICS", fullviewportMetrics);
    _edgeDetectionShader->setSamplerAttribute("colorTex", inputRsrcTex);

    switch (_edgeDetectType) {
      case SMAA_EDGE_DETECTION_TYPE::LUMA:
        _edgeDetectionShader->setSubroutine("detectEdges", "SMAALumaEdgeDetection");
        break;
      case SMAA_EDGE_DETECTION_TYPE::COLOR:
        _edgeDetectionShader->setSubroutine("detectEdges", "SMAAColorEdgeDetection");
        break;
      case SMAA_EDGE_DETECTION_TYPE::DEPTH:
        _edgeDetectionShader->setSubroutine("detectEdges", "SMAADepthEdgeDetection");
        break;
      default:
        THROW_RUNTIME_EX("Edge detection function for edge detect type " +
                         std::to_string(static_cast<int>(_edgeDetectType)) +
                         " is not supported yet.");
    }

    glContext->drawVertexBuffers(GL_TRIANGLE_STRIP);

    // now run the blending weight calculation pass
    glContext->bindFramebuffer(_blendingWeightFbo,
                               ::GfxDriver::GL::FboBind::READ_AND_DRAW);
    glContext->clearAll();
    glContext->bindShader(_blendingWeightShader);
    glContext->bindVertexArray(_vao);

    _blendingWeightShader->setUniformAttribute<std::array<float, 4>>("SMAA_RT_METRICS",
                                                                     viewportMetrics);
    _blendingWeightShader->setUniformAttribute<std::array<float, 4>>(
        "SMAA_RT_METRICS_vert", viewportMetrics);
    _blendingWeightShader->setUniformAttribute<std::array<float, 4>>(
        "FULL_SMAA_RT_METRICS", fullviewportMetrics);
    if (doMultisample) {
      _blendingWeightShader->setUniformAttribute<std::array<float, 4>>(
          "subsampleIndices", _subsampleIndices[i]);
    }
    _blendingWeightShader->setSamplerAttribute("edgeTex", _edgeDetectionTex);
    _blendingWeightShader->setSamplerAttribute("areaTex", _areaTex);
    _blendingWeightShader->setSamplerAttribute("searchTex", _searchTex);

    glContext->drawVertexBuffers(GL_TRIANGLE_STRIP);

    // now do the neighborhood blend pass
    glContext->bindFramebuffer(outputFbo, ::GfxDriver::GL::FboBind::READ_AND_DRAW);

    // TODO(croot): restore attachments?
    outputFbo->setEnabledAttachments({GL_COLOR_ATTACHMENT0});
    outputFbo->activateEnabledAttachmentsForDrawing();

    glContext->bindShader(_neighborhoodBlendShader);
    glContext->bindVertexArray(_vao);

    if (i > 0) {
      glContext->enable(GL_BLEND);
      glContext->setBlendColor(0, 0, 0, 0.5);
      glContext->setBlendEquation(GL_FUNC_ADD);
      glContext->setBlendFunc(GL_CONSTANT_ALPHA, GL_ONE_MINUS_CONSTANT_ALPHA);
    } else {
      if (clearOutputFbo) {
        glContext->clearAll();
      } else {
        glContext->setEnabled(GL_BLEND, currEnableBlend);
        glContext->setBlendColor(currBlendColor);
        glContext->setBlendEquationSeparate(currBlendEqRGB, currBlendEqAlpha);
        glContext->setBlendFuncSeparate(
            currSrcBlendRGB, currDstBlendRGB, currSrcBlendAlpha, currDstBlendAlpha);
      }
    }

    _neighborhoodBlendShader->setUniformAttribute<std::array<float, 4>>("SMAA_RT_METRICS",
                                                                        viewportMetrics);
    _neighborhoodBlendShader->setUniformAttribute<std::array<float, 4>>(
        "SMAA_RT_METRICS_vert", viewportMetrics);
    _neighborhoodBlendShader->setUniformAttribute<std::array<float, 4>>(
        "FULL_SMAA_RT_METRICS", fullviewportMetrics);
    _neighborhoodBlendShader->setSamplerAttribute("colorTex", inputRsrcTex);
    _neighborhoodBlendShader->setSamplerAttribute("blendTex", _blendingWeightTex);

    glContext->drawVertexBuffers(GL_TRIANGLE_STRIP);
  }

  // TODO(croot): reset rendering state, use some kind of state stack.
  glContext->setEnabled(GL_BLEND, currEnableBlend);
  glContext->setEnabled(GL_DEPTH_TEST, currEnableDepth);
  glContext->setClearColor(currClearColor);
  glContext->setBlendColor(currBlendColor);
  glContext->setBlendEquationSeparate(currBlendEqRGB, currBlendEqAlpha);
  glContext->setBlendFuncSeparate(
      currSrcBlendRGB, currDstBlendRGB, currSrcBlendAlpha, currDstBlendAlpha);
  outputFbo->setEnabledAttachments(currOutputAttachments);
  // NOTE: althought the above call resets the active attachments, the user still needs
  // to call activateEnabledAttachmentsForDrawing() before the fbo's next use in a render
  // pass
}

}  // namespace QueryRenderer
