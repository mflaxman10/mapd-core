#include "QueryRenderSMAAPass.h"

#include "textures/AreaTex.h"
#include "textures/SearchTex.h"

#include "../PngData.h"

#include <Rendering/Renderer/GL/GLProfiler.h>
#include <Rendering/Renderer/GL/GLRenderer.h>
#include <Rendering/Renderer/GL/GLResourceManager.h>
#include <Rendering/Renderer/GL/Resources/GLShader.h>
#include <Rendering/ShaderCompiler/Library.h>
#include <iostream>

using namespace gl;

namespace QueryRenderer {

QueryRenderSMAAPass::QueryRenderSMAAPass(::Rendering::RendererShPtr rendererPtr,
                                         const size_t width,
                                         const size_t height,
                                         const size_t numSamples,
                                         SMAA_QUALITY_PRESET qualityPreset,
                                         SMAA_EDGE_DETECTION_TYPE edgeDetectType)
    : _qualityPreset(qualityPreset)
    , _edgeDetectType(edgeDetectType)
    , _usePredication(false)
    , _useReprojection(false)
    , _numSamples(numSamples) {
  RUNTIME_EX_ASSERT(numSamples == 1 || numSamples == 2 || numSamples == 4,
                    "SMAA Anti-aliasing is currently only supported for 1, 2, or 4 "
                    "samples per-pixel, not " +
                        std::to_string(numSamples) + " samples.");
  _initializeRsrcs(width, height, rendererPtr);
}

QueryRenderSMAAPass::~QueryRenderSMAAPass() {}

::Rendering::RendererShPtr QueryRenderSMAAPass::getRendererShPtr() {
  CHECK(!_rendererPtr.expired());
  return _rendererPtr.lock();
}

::Rendering::GL::GLRenderer* QueryRenderSMAAPass::_getGLRenderer_deprecated() {
  auto rendererShPtr = getRendererShPtr();
  return dynamic_cast<::Rendering::GL::GLRenderer*>(rendererShPtr.get());
}

void QueryRenderSMAAPass::_initializeRsrcs(const size_t width,
                                           const size_t height,
                                           ::Rendering::RendererShPtr rendererPtr) {
  CHECK(rendererPtr);
  auto renderer = rendererPtr.get();
  // TODO(croot): restore active renderer state?
  ::Rendering::Renderer::ContextGuard ctx_guard(renderer, false);
  rendererPtr->queryDeviceCapability(Rendering::DeviceCapability::Int64VertexAttribs);

  _rendererPtr = rendererPtr;
  auto glRenderer = dynamic_cast<::Rendering::GL::GLRenderer*>(renderer);
  auto rsrcMgr = glRenderer->getResourceManager();

  auto samplingParams = ::Rendering::GL::Resources::GLTexture2dSampleProps(
      GL_LINEAR, GL_LINEAR, GL_CLAMP_TO_EDGE, GL_CLAMP_TO_EDGE);

  _edgeDetectionTex = rsrcMgr->createTexture2d(
      width, height, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, 1, samplingParams);
  _edgeDetectionFbo =
      rsrcMgr->createFramebuffer({{GL_COLOR_ATTACHMENT0, _edgeDetectionTex}});

  _blendingWeightTex = rsrcMgr->createTexture2d(
      width, height, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, 1, samplingParams);
  _blendingWeightFbo =
      rsrcMgr->createFramebuffer({{GL_COLOR_ATTACHMENT0, _blendingWeightTex}});

  if (_numSamples > 1) {
    ::Rendering::GL::Resources::GLFramebufferAttachmentMap attachments;
    for (size_t i = 0; i < _numSamples; ++i) {
      auto texturePtr = rsrcMgr->createTexture2d(
          width, height, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, 1, samplingParams);
      _separateMSTexs.push_back(texturePtr);
      attachments.insert({GL_COLOR_ATTACHMENT0 + i, texturePtr});
    }
    _separateMSFbo = rsrcMgr->createFramebuffer(attachments);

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

  const bool useInt64 = glRenderer->queryDeviceCapability(
      ::Rendering::DeviceCapability::Int64VertexAttribs);
  auto bufferLayout =
      std::make_shared<::Rendering::GL::Resources::GLInterleavedBufferLayout>(useInt64);

  bufferLayout->addAttribute<float, 2>("pos");
  bufferLayout->addAttribute<float, 2>("texcoord");
  _rectvbo = rsrcMgr->createVertexBuffer<float>({0.0,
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

  glRenderer->bindShader(_edgeDetectionShader);
  _vao = rsrcMgr->createVertexArray({{_rectvbo, {}}});

  _areaTex = rsrcMgr->createTexture2d(AREATEX_WIDTH,
                                      AREATEX_HEIGHT,
                                      GL_RG8,
                                      GL_RG,
                                      GL_UNSIGNED_BYTE,
                                      1,
                                      samplingParams,
                                      areaTexBytes);

  _searchTex = rsrcMgr->createTexture2d(SEARCHTEX_WIDTH,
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

void QueryRenderSMAAPass::_buildShaders(
    ::Rendering::GL::GLResourceManagerShPtr& rsrcMgr) {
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

  auto glRenderer = _getGLRenderer_deprecated();
  auto shaderLib = glRenderer->getShaderLibrary();
  std::string vertSrc = shaderLib->get("Rendering/SMAAPassThru.vert");

  {
    // build the edge detection shader first
    std::string edgeDetectPredefineStr = predefineStr;

    if (_usePredication) {
      edgeDetectPredefineStr += "#define SMAA_PREDICATION\n";
    }
    edgeDetectPredefineStr += "\n";

    std::string fragSrc = shaderLib->get("Rendering/SMAAEdgeDetection.frag");
    fragSrc.insert(0, edgeDetectPredefineStr);
    _edgeDetectionShader = rsrcMgr->createShader(vertSrc, fragSrc);
    glRenderer->bindShader(_edgeDetectionShader);

    _edgeDetectionShader->setSamplerTextureImageUnit("colorTex", GL_TEXTURE0);
  }

  {
    // build the blending weight calculation shader
    std::string blendPredefineStr = predefineStr;

    blendPredefineStr += "\n";

    std::string fragSrc = shaderLib->get("Rendering/SMAABlendingWeightCalculation.frag");
    fragSrc.insert(0, blendPredefineStr);
    _blendingWeightShader = rsrcMgr->createShader(vertSrc, fragSrc);
    glRenderer->bindShader(_blendingWeightShader);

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

    std::string fragSrc = shaderLib->get("Rendering/SMAANeighborhoodBlending.frag");
    fragSrc.insert(0, neighborPredefineStr);
    _neighborhoodBlendShader = rsrcMgr->createShader(vertSrc, fragSrc);
    glRenderer->bindShader(_neighborhoodBlendShader);

    _neighborhoodBlendShader->setSamplerTextureImageUnit("colorTex", GL_TEXTURE0);
    _neighborhoodBlendShader->setSamplerTextureImageUnit("blendTex", GL_TEXTURE1);
  }

  if (_numSamples > 1) {
    std::string fragSrc = shaderLib->get("Rendering/SMAASeparateMultiSample.frag");

    _separateMSShader = rsrcMgr->createShader(vertSrc, fragSrc);
    glRenderer->bindShader(_separateMSShader);
    _separateMSShader->setSamplerTextureImageUnit("colorTex", GL_TEXTURE0);
  }
}

void QueryRenderSMAAPass::setQuality(SMAA_QUALITY_PRESET quality) {
  if (quality != _qualityPreset) {
    // need to reset the shaders

    // TODO(croot): restore active renderer state?
    ::Rendering::Renderer::ContextGuard ctx_guard(getRendererShPtr().get(), false);

    auto rsrcMgr = _getGLRenderer_deprecated()->getResourceManager();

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

  auto glRenderer = _getGLRenderer_deprecated();
  auto rsrcMgr = glRenderer->getResourceManager();

  // rebuild the vbo -- this is done because we may only render within a subimage of the
  // full fbo in a multi-user environment. Therefore we should do the
  // NDC transform in the vertex shader to keep pixels in the right place.
  float fwidth = static_cast<float>(width);
  float fheight = static_cast<float>(height);
  const bool useInt64 = glRenderer->queryDeviceCapability(
      ::Rendering::DeviceCapability::Int64VertexAttribs);
  auto bufferLayout =
      std::make_shared<::Rendering::GL::Resources::GLInterleavedBufferLayout>(useInt64);
  bufferLayout->addAttribute<float, 2>("pos");
  bufferLayout->addAttribute<float, 2>("texcoord");
  _rectvbo = rsrcMgr->createVertexBuffer<float>({0.0,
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

  glRenderer->bindShader(_edgeDetectionShader);
  _vao->initialize({{_rectvbo, {}}});
}

void QueryRenderSMAAPass::runSeparateMSPass(
    size_t width,
    size_t height,
    ::Rendering::GL::GLRenderer* renderer,
    ::Rendering::GL::Resources::GLFramebufferShPtr& inputFbo) {
  RUNTIME_EX_ASSERT(
      inputFbo->getNumSamples() > 1 && inputFbo->getNumSamples() == _numSamples,
      "The input fbo needs to be multisampled and needs to have " +
          std::to_string(_numSamples) +
          " samples in order to run the separateMS pass. The input fbo has " +
          std::to_string(inputFbo->getNumSamples()) + " samples.");

  auto rendererPtr = getRendererShPtr();
  CHECK(renderer == rendererPtr.get() && inputFbo);

  CHECK(width <= inputFbo->getWidth() && width <= _separateMSFbo->getWidth() &&
        height <= inputFbo->getHeight() && height <= _separateMSFbo->getHeight())
      << "width: " << width << ", height: " << height << ", inputFbo: ["
      << inputFbo->getWidth() << ", " << inputFbo->getHeight() << "], SMAA fbos: ["
      << _separateMSFbo->getWidth() << ", " << _separateMSFbo->getHeight() << "]";

  auto inputRsrcTex = inputFbo->getAttachmentResource(GL_COLOR_ATTACHMENT0);
  RUNTIME_EX_ASSERT(
      inputRsrcTex && inputRsrcTex->getResourceType() ==
                          ::Rendering::GL::Resources::GLResourceType::TEXTURE_2D,
      "GL Resource at GL_COLOR_ATTACHMENT0 attachment in input framebuffer is not a 2D "
      "texture. It must be a 2D "
      "texture");

  auto fwidth = static_cast<float>(width);
  auto fheight = static_cast<float>(height);

  std::array<float, 4> viewportMetrics({1.0f / fwidth, 1.0f / fheight, fwidth, fheight});

  const auto blendEnabled = renderer->getAttr<bool>(GL_BLEND);
  const auto multisampleEnabled = renderer->getAttr<bool>(GL_MULTISAMPLE);
  renderer->disable(GL_BLEND);
  renderer->disable(GL_MULTISAMPLE);
  renderer->bindFramebuffer(_separateMSFbo,
                            ::Rendering::GL::Resources::FboBind::READ_AND_DRAW);
  renderer->clearAll();
  renderer->bindShader(_separateMSShader);
  renderer->bindVertexArray(_vao);
  _separateMSShader->setUniformAttribute<std::array<float, 4>>("SMAA_RT_METRICS",
                                                               viewportMetrics);
  _separateMSShader->setSamplerAttribute("colorTex", inputRsrcTex);
  renderer->drawVertexBuffers(GL_TRIANGLE_STRIP);

  // TODO(croot): push/pop state
  renderer->setEnabled(GL_BLEND, blendEnabled);
  renderer->setEnabled(GL_MULTISAMPLE, multisampleEnabled);
}

void QueryRenderSMAAPass::runPass(
    size_t width,
    size_t height,
    ::Rendering::GL::GLRenderer* renderer,
    ::Rendering::GL::Resources::GLFramebufferShPtr& inputFbo,
    ::Rendering::GL::Resources::GLFramebufferShPtr& outputFbo,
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

  auto rendererPtr = getRendererShPtr();
  CHECK(renderer == rendererPtr.get() && inputFbo && outputFbo);

  CHECK(width <= inputFbo->getWidth() && width <= outputFbo->getWidth() &&
        width <= _edgeDetectionFbo->getWidth() && height <= inputFbo->getHeight() &&
        height <= outputFbo->getHeight() && height <= _edgeDetectionFbo->getHeight())
      << "width: " << width << ", height: " << height << ", inputFbo: ["
      << inputFbo->getWidth() << ", " << inputFbo->getHeight() << "], outputFbo: ["
      << outputFbo->getWidth() << ", " << outputFbo->getHeight() << "], SMAA fbos: ["
      << _edgeDetectionFbo->getWidth() << ", " << _edgeDetectionFbo->getHeight() << "]";

  auto inputRsrcTex = inputFbo->getAttachmentResource(GL_COLOR_ATTACHMENT0);
  RUNTIME_EX_ASSERT(
      inputRsrcTex && inputRsrcTex->getResourceType() ==
                          ::Rendering::GL::Resources::GLResourceType::TEXTURE_2D,
      "GL Resource at GL_COLOR_ATTACHMENT0 attachment in input framebuffer is not a 2D "
      "texture. It must be a 2D "
      "texture");

  auto outputRsrcTex = outputFbo->getAttachmentResource(GL_COLOR_ATTACHMENT0);
  RUNTIME_EX_ASSERT(
      outputRsrcTex && outputRsrcTex->getResourceType() ==
                           ::Rendering::GL::Resources::GLResourceType::TEXTURE_2D,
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

  const auto currEnableBlend = renderer->getAttr<bool>(GL_BLEND);
  const auto currEnableDepth = renderer->getAttr<bool>(GL_DEPTH_TEST);
  const auto currClearColor = renderer->getAttrv<float, 4>(GL_COLOR_CLEAR_VALUE);
  const auto currBlendColor = renderer->getAttrv<float, 4>(GL_BLEND_COLOR);
  const auto currBlendEqRGB = renderer->getAttr<GLenum>(GL_BLEND_EQUATION_RGB);
  const auto currBlendEqAlpha = renderer->getAttr<GLenum>(GL_BLEND_EQUATION_ALPHA);
  const auto currSrcBlendRGB = renderer->getAttr<GLenum>(GL_BLEND_SRC_RGB);
  const auto currSrcBlendAlpha = renderer->getAttr<GLenum>(GL_BLEND_SRC_ALPHA);
  const auto currDstBlendRGB = renderer->getAttr<GLenum>(GL_BLEND_DST_RGB);
  const auto currDstBlendAlpha = renderer->getAttr<GLenum>(GL_BLEND_DST_ALPHA);
  const auto currOutputAttachments = outputFbo->getEnabledAttachments();

  // TODO(scb) restore state?
  ::Rendering::Renderer::ContextGuard ctx_guard(renderer, false);

  renderer->disable(GL_BLEND);
  renderer->disable(GL_DEPTH_TEST);
  renderer->setViewport(0, 0, width, height);
  renderer->setClearColor(0, 0, 0, 0);
  renderer->setBlendColor(0, 0, 0, 0);

  if (doMultisample) {
    renderer->bindFramebuffer(_separateMSFbo,
                              ::Rendering::GL::Resources::FboBind::READ_AND_DRAW);
    _separateMSFbo->activateEnabledAttachmentsForDrawing();
    renderer->clearAll();
    renderer->bindShader(_separateMSShader);
    renderer->bindVertexArray(_vao);
    _separateMSShader->setUniformAttribute<std::array<float, 4>>("SMAA_RT_METRICS",
                                                                 viewportMetrics);
    _separateMSShader->setSamplerAttribute("colorTex", inputRsrcTex);
    renderer->drawVertexBuffers(GL_TRIANGLE_STRIP);
  }

  for (size_t i = 0; i < inputFbo->getNumSamples(); ++i) {
    renderer->disable(GL_BLEND);
    inputRsrcTex = (_separateMSTexs.size() ? _separateMSTexs[i] : inputRsrcTex);

    // run the edge detection pass first
    // TODO(croot): use a stencil buffer here to use in
    // the second pass to improve performance a bit
    renderer->bindFramebuffer(_edgeDetectionFbo,
                              ::Rendering::GL::Resources::FboBind::READ_AND_DRAW);
    renderer->clearAll();

    renderer->bindShader(_edgeDetectionShader);
    renderer->bindVertexArray(_vao);

    _edgeDetectionShader->setUniformAttribute<std::array<float, 4>>("SMAA_RT_METRICS",
                                                                    viewportMetrics);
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

    renderer->drawVertexBuffers(GL_TRIANGLE_STRIP);

    // now run the blending weight calculation pass
    renderer->bindFramebuffer(_blendingWeightFbo,
                              ::Rendering::GL::Resources::FboBind::READ_AND_DRAW);
    renderer->clearAll();
    renderer->bindShader(_blendingWeightShader);
    renderer->bindVertexArray(_vao);

    _blendingWeightShader->setUniformAttribute<std::array<float, 4>>("SMAA_RT_METRICS",
                                                                     viewportMetrics);
    _blendingWeightShader->setUniformAttribute<std::array<float, 4>>(
        "FULL_SMAA_RT_METRICS", fullviewportMetrics);
    if (doMultisample) {
      _blendingWeightShader->setUniformAttribute<std::array<float, 4>>(
          "subsampleIndices", _subsampleIndices[i]);
    }
    _blendingWeightShader->setSamplerAttribute("edgeTex", _edgeDetectionTex);
    _blendingWeightShader->setSamplerAttribute("areaTex", _areaTex);
    _blendingWeightShader->setSamplerAttribute("searchTex", _searchTex);

    renderer->drawVertexBuffers(GL_TRIANGLE_STRIP);

    // now do the neighborhood blend pass
    renderer->bindFramebuffer(outputFbo,
                              ::Rendering::GL::Resources::FboBind::READ_AND_DRAW);

    // TODO(croot): restore attachments?
    outputFbo->setEnabledAttachments({GL_COLOR_ATTACHMENT0});
    outputFbo->activateEnabledAttachmentsForDrawing();

    renderer->bindShader(_neighborhoodBlendShader);
    renderer->bindVertexArray(_vao);

    if (i > 0) {
      renderer->enable(GL_BLEND);
      renderer->setBlendColor(0, 0, 0, 0.5);
      renderer->setBlendEquation(GL_FUNC_ADD);
      renderer->setBlendFunc(GL_CONSTANT_ALPHA, GL_ONE_MINUS_CONSTANT_ALPHA);
    } else {
      if (clearOutputFbo) {
        renderer->clearAll();
      } else {
        renderer->setEnabled(GL_BLEND, currEnableBlend);
        renderer->setBlendColor(currBlendColor);
        renderer->setBlendEquationSeparate(currBlendEqRGB, currBlendEqAlpha);
        renderer->setBlendFuncSeparate(
            currSrcBlendRGB, currDstBlendRGB, currSrcBlendAlpha, currDstBlendAlpha);
      }
    }

    _neighborhoodBlendShader->setUniformAttribute<std::array<float, 4>>("SMAA_RT_METRICS",
                                                                        viewportMetrics);
    _neighborhoodBlendShader->setUniformAttribute<std::array<float, 4>>(
        "FULL_SMAA_RT_METRICS", fullviewportMetrics);
    _neighborhoodBlendShader->setSamplerAttribute("colorTex", inputRsrcTex);
    _neighborhoodBlendShader->setSamplerAttribute("blendTex", _blendingWeightTex);

    renderer->drawVertexBuffers(GL_TRIANGLE_STRIP);
  }

  // TODO(croot): reset rendering state, use some kind of state stack.
  renderer->setEnabled(GL_BLEND, currEnableBlend);
  renderer->setEnabled(GL_DEPTH_TEST, currEnableDepth);
  renderer->setClearColor(currClearColor);
  renderer->setBlendColor(currBlendColor);
  renderer->setBlendEquationSeparate(currBlendEqRGB, currBlendEqAlpha);
  renderer->setBlendFuncSeparate(
      currSrcBlendRGB, currDstBlendRGB, currSrcBlendAlpha, currDstBlendAlpha);
  outputFbo->setEnabledAttachments(currOutputAttachments);
  // NOTE: althought the above call resets the active attachments, the user still needs
  // to call activateEnabledAttachmentsForDrawing() before the fbo's next use in a render
  // pass
}

}  // namespace QueryRenderer
