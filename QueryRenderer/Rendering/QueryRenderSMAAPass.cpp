#include "QueryRenderSMAAPass.h"

#include "textures/AreaTex.h"
#include "textures/SearchTex.h"

#include "../PngData.h"

#include <QueryRenderer/ResourceTracking.h>

#include <GfxDriver/Drivers/GL/GLProfiler.h>
#include <GfxDriver/Drivers/GL/OpenGLContext.h>
#include <GfxDriver/Drivers/GL/Resources/GLShader.h>
#include <GfxDriver/Enums.h>
#include <GfxDriver/Resources/ResourceManager.h>
#include <GfxDriver/ShaderCompiler/ShaderManager.h>

#include <iostream>

using namespace gl;

namespace QueryRenderer {

using ::GfxDriver::DeviceContext;
using ::GfxDriver::PixelFormat;
using ::GfxDriver::ResourceManager;
using ::GfxDriver::SamplerFilterMode;
using ::GfxDriver::SamplerMipmapMode;
using ::GfxDriver::SamplerWrapMode;
using ::GfxDriver::ShaderManager;
using ::GfxDriver::ShaderStage;
using ::GfxDriver::TextureSamplerState;
using ::GfxDriver::GL::OpenGLContext;
using ShaderBuilder = ::GfxDriver::ShaderManager::Builder;

namespace {
std::string get_edge_detect_function_name(
    QueryRenderSMAAPass::SMAAEdgeDetectionType type) {
  switch (type) {
    case QueryRenderSMAAPass::SMAAEdgeDetectionType::kLuma:
      return std::string("SMAALumaEdgeDetection");
    case QueryRenderSMAAPass::SMAAEdgeDetectionType::kColor:
      return std::string("SMAAColorEdgeDetection");
    case QueryRenderSMAAPass::SMAAEdgeDetectionType::kDepth:
      return std::string("SMAADepthEdgeDetection");
  }
  return std::string();
}
}  // namespace

QueryRenderSMAAPass::QueryRenderSMAAPass(const DeviceContext& deviceContext,
                                         ShaderManager& shaderMgr,
                                         const size_t width,
                                         const size_t height,
                                         const size_t numSamples,
                                         SMAAQualityPreset qualityPreset,
                                         SMAAEdgeDetectionType edgeDetectType)
    : _deviceContext(deviceContext)
    , _shaderMgr(shaderMgr)
    , _edgeDetectionTex(nullptr)
    , _blendingWeightTex(nullptr)
    , _areaTex(nullptr)
    , _searchTex(nullptr)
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

QueryRenderSMAAPass::~QueryRenderSMAAPass() {
  _destroyRsrcs();
}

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

  _edgeDetectionTex =
      rsrcMgr.createTexture2d(ResourceTrackingString("SMAA Edge Detection"),
                              width,
                              height,
                              PixelFormat::kRGBA8,
                              1,
                              TextureSamplerState(SamplerFilterMode::kLinear,
                                                  SamplerFilterMode::kLinear,
                                                  SamplerWrapMode::kClampEdge,
                                                  SamplerWrapMode::kClampEdge));
  _edgeDetectionAttachmentMgr.clear();
  _edgeDetectionAttachmentMgr.addAttachment(Framebuffer::Attachment::kColor0,
                                            _edgeDetectionTex);
  _edgeDetectionFbo =
      rsrcMgr.createFramebuffer("SMAA Edge Detection", _edgeDetectionAttachmentMgr);

  _blendingWeightTex =
      rsrcMgr.createTexture2d(ResourceTrackingString("SMAA Blending Weight"),
                              width,
                              height,
                              PixelFormat::kRGBA8,
                              1,
                              TextureSamplerState(SamplerFilterMode::kLinear,
                                                  SamplerFilterMode::kLinear,
                                                  SamplerWrapMode::kClampEdge,
                                                  SamplerWrapMode::kClampEdge));
  _blendingWeightAttachmentMgr.clear();
  _blendingWeightAttachmentMgr.addAttachment(Framebuffer::Attachment::kColor0,
                                             _blendingWeightTex);
  _blendingWeightFbo =
      rsrcMgr.createFramebuffer("SMAA Blending Weight", _blendingWeightAttachmentMgr);

  if (_numSamples > 1) {
    _separateMSAttachmentMgr.clear();
    for (size_t i = 0; i < _numSamples; ++i) {
      auto texturePtr =
          rsrcMgr.createTexture2d(ResourceTrackingString("SMAA Separate MS", i),
                                  width,
                                  height,
                                  PixelFormat::kRGBA8,
                                  1,
                                  TextureSamplerState(SamplerFilterMode::kLinear,
                                                      SamplerFilterMode::kLinear,
                                                      SamplerWrapMode::kClampEdge,
                                                      SamplerWrapMode::kClampEdge));
      _separateMSTexs.push_back(texturePtr);
      auto attachment = static_cast<Framebuffer::Attachment>(
          static_cast<int>(Framebuffer::Attachment::kColor0) + i);
      _separateMSAttachmentMgr.addAttachment(attachment, texturePtr);
    }
    _separateMSFbo =
        rsrcMgr.createFramebuffer("SMAA Separate MS", _separateMSAttachmentMgr);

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

  glContext->bindShader(_edgeDetectionShader);

  _areaTex = rsrcMgr.createTexture2d(ResourceTrackingString("SMAA Area"),
                                     AREATEX_WIDTH,
                                     AREATEX_HEIGHT,
                                     PixelFormat::kRG8,
                                     1,
                                     TextureSamplerState(SamplerFilterMode::kLinear,
                                                         SamplerFilterMode::kLinear,
                                                         SamplerWrapMode::kClampEdge,
                                                         SamplerWrapMode::kClampEdge),
                                     areaTexBytes);

  _searchTex = rsrcMgr.createTexture2d(ResourceTrackingString("SMAA Search"),
                                       SEARCHTEX_WIDTH,
                                       SEARCHTEX_HEIGHT,
                                       PixelFormat::kR8,
                                       1,
                                       TextureSamplerState(SamplerFilterMode::kLinear,
                                                           SamplerFilterMode::kLinear,
                                                           SamplerWrapMode::kClampEdge,
                                                           SamplerWrapMode::kClampEdge),
                                       searchTexBytes);
}

void QueryRenderSMAAPass::_destroyRsrcs() {
  auto& rsrcMgr = _deviceContext.getResourceManager();

  // destroy standalone textures
  rsrcMgr.destroyTexture2d(_areaTex);
  _areaTex = nullptr;
  rsrcMgr.destroyTexture2d(_searchTex);
  _searchTex = nullptr;

  // destroy FBOs
  rsrcMgr.destroyFramebuffer(_edgeDetectionFbo);
  _edgeDetectionFbo = nullptr;
  rsrcMgr.destroyFramebuffer(_blendingWeightFbo);
  _blendingWeightFbo = nullptr;
  if (_separateMSFbo) {
    rsrcMgr.destroyFramebuffer(_separateMSFbo);
    _separateMSFbo = nullptr;
  }

  // destroy FBO textures
  rsrcMgr.destroyTexture2d(_edgeDetectionTex);
  _edgeDetectionTex = nullptr;
  rsrcMgr.destroyTexture2d(_blendingWeightTex);
  _blendingWeightTex = nullptr;
  for (auto texPtr : _separateMSTexs) {
    rsrcMgr.destroyTexture2d(texPtr);
  }
  _separateMSTexs.clear();

  // other stuff
  _subsampleIndices.clear();
}

size_t QueryRenderSMAAPass::getWidth() const {
  return _edgeDetectionFbo->getWidth();
}

size_t QueryRenderSMAAPass::getHeight() const {
  return _edgeDetectionFbo->getHeight();
}

void QueryRenderSMAAPass::_buildShaders(ResourceManager& rsrcMgr) {
  std::string quality_preset_str = "\n#define SMAA_PRESET_";
  switch (_qualityPreset) {
    case SMAAQualityPreset::kLow:
      quality_preset_str += "LOW";
      break;
    case SMAAQualityPreset::kMedium:
      quality_preset_str += "MEDIUM";
      break;
    case SMAAQualityPreset::kHigh:
      quality_preset_str += "HIGH";
      break;
    case SMAAQualityPreset::kUltra:
      quality_preset_str += "ULTRA";
      break;
  }

  auto gl_context = _getOpenGLContext();
  auto const& shader_mgr = rsrcMgr.getShaderManager();
  {
    auto edge_detect_function = get_edge_detect_function_name(_edgeDetectType);

    // build the edge detection shader first
    auto builders = shader_mgr.createBuilderVector(
        {{"Rendering/SMAAPassThru.vert"},
         {"Rendering/SMAAEdgeDetection.frag",
          ShaderBuilder::Requires::kNothing,
          edge_detect_function}});  // custom entry point for spirv path

    builders[1]->addPreambleString(quality_preset_str);
    if (_usePredication) {
      builders[1]->addPreambleString("#define SMAA_PREDICATION");
    }

    if (!shader_mgr.isSpirvEnabled()) {
      builders[1]->addSubroutineBinding("detectEdges", edge_detect_function, true);
    }

    _edgeDetectionShader = rsrcMgr.createShader(builders);
    gl_context->bindShader(_edgeDetectionShader);

    _edgeDetectionShader->setSamplerTextureImageUnit("colorTex", GL_TEXTURE0);
  }

  {
    // build the blending weight calculation shader
    auto builders = shader_mgr.createBuilderVector(
        {{"Rendering/SMAAPassThru.vert"},
         {"Rendering/SMAABlendingWeightCalculation.frag"}});

    builders[1]->addPreambleString(quality_preset_str);
    _blendingWeightShader = rsrcMgr.createShader(builders);
    gl_context->bindShader(_blendingWeightShader);

    _blendingWeightShader->setSamplerTextureImageUnit("edgeTex", GL_TEXTURE0);
    _blendingWeightShader->setSamplerTextureImageUnit("areaTex", GL_TEXTURE1);
    _blendingWeightShader->setSamplerTextureImageUnit("searchTex", GL_TEXTURE2);
  }

  {
    // build the neighborhood blending shader
    auto builders = shader_mgr.createBuilderVector(
        {{"Rendering/SMAAPassThru.vert"}, {"Rendering/SMAANeighborhoodBlending.frag"}});

    builders[1]->addPreambleString(quality_preset_str);
    if (_useReprojection) {
      builders[1]->addPreambleString("#define SMAA_REPROJECTION");
    }

    _neighborhoodBlendShader = rsrcMgr.createShader(builders);
    gl_context->bindShader(_neighborhoodBlendShader);

    _neighborhoodBlendShader->setSamplerTextureImageUnit("colorTex", GL_TEXTURE0);
    _neighborhoodBlendShader->setSamplerTextureImageUnit("blendTex", GL_TEXTURE1);
  }

  if (_numSamples > 1) {
    auto builders = shader_mgr.createBuilderVector(
        {{"Rendering/SMAAPassThru.vert"}, {"Rendering/SMAASeparateMultiSample.frag"}});

    _separateMSShader = rsrcMgr.createShader(builders);
    gl_context->bindShader(_separateMSShader);
    _separateMSShader->setSamplerTextureImageUnit("colorTex", GL_TEXTURE0);
  }
}

void QueryRenderSMAAPass::resize(size_t width, size_t height) {
  _edgeDetectionFbo->resize(width, height);
  _blendingWeightFbo->resize(width, height);
  if (_separateMSFbo) {
    _separateMSFbo->resize(width, height);
  }

  // why is this done here?
  auto glContext = _getOpenGLContext();
  glContext->bindShader(_edgeDetectionShader);
}

void QueryRenderSMAAPass::runSeparateMSPass(size_t width,
                                            size_t height,
                                            OpenGLContext* glContext,
                                            Framebuffer* inputFbo) {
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

  auto inputRsrcTex = inputFbo->getAttachmentManager().getAttachmentTexture(
      Framebuffer::Attachment::kColor0);
  RUNTIME_EX_ASSERT(
      inputRsrcTex &&
          inputRsrcTex->getResourceType() == ::GfxDriver::ResourceType::kTexture2d,
      "GL Resource at GL_COLOR_ATTACHMENT0 attachment in input framebuffer is not a 2D "
      "texture. It must be a 2D "
      "texture");

  std::array<float, 2> viewportScaling({1.0f, 1.0f});

  const auto blendEnabled = glContext->getAttr<bool>(GL_BLEND);
  const auto multisampleEnabled = glContext->getAttr<bool>(GL_MULTISAMPLE);
  glContext->disable(GL_BLEND);
  glContext->disable(GL_MULTISAMPLE);
  glContext->bindFramebuffer(_separateMSFbo);
  glContext->clearAll();
  glContext->bindShader(_separateMSShader);
  _separateMSShader->setUniformAttribute<std::array<float, 2>>("VIEWPORT_SCALING",
                                                               viewportScaling);
  _separateMSShader->setSamplerAttribute("colorTex", inputRsrcTex);

  glContext->drawFullscreenQuad();

  // TODO(croot): push/pop state
  glContext->setEnabled(GL_BLEND, blendEnabled);
  glContext->setEnabled(GL_MULTISAMPLE, multisampleEnabled);
}

void QueryRenderSMAAPass::runPass(size_t width,
                                  size_t height,
                                  OpenGLContext* glContext,
                                  Framebuffer* inputFbo,
                                  Framebuffer* outputFbo,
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

  auto inputRsrcTex = inputFbo->getAttachmentManager().getAttachmentTexture(
      Framebuffer::Attachment::kColor0);
  RUNTIME_EX_ASSERT(
      inputRsrcTex &&
          inputRsrcTex->getResourceType() == ::GfxDriver::ResourceType::kTexture2d,
      "GL Resource at GL_COLOR_ATTACHMENT0 attachment in input framebuffer is not a 2D "
      "texture. It must be a 2D "
      "texture");

  auto outputRsrcTex = outputFbo->getAttachmentManager().getAttachmentTexture(
      Framebuffer::Attachment::kColor0);
  RUNTIME_EX_ASSERT(
      outputRsrcTex &&
          outputRsrcTex->getResourceType() == ::GfxDriver::ResourceType::kTexture2d,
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

  std::array<float, 2> viewportScaling({fullwidth / width, fullheight / height});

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
  const auto currOutputAttachments =
      outputFbo->getAttachmentManager().getEnabledAttachments();

  // TODO(scb) restore state?
  ::GfxDriver::DeviceContext::ContextGuard ctx_guard(glContext, false);

  glContext->disable(GL_BLEND);
  glContext->disable(GL_DEPTH_TEST);
  glContext->setViewport(0, 0, width, height);
  glContext->setClearColor(0, 0, 0, 0);
  glContext->setBlendColor(0, 0, 0, 0);

  if (doMultisample) {
    glContext->bindFramebuffer(_separateMSFbo);
    _separateMSFbo->activateEnabledAttachmentsForDrawing();
    glContext->clearAll();
    glContext->bindShader(_separateMSShader);
    _separateMSShader->setUniformAttribute<std::array<float, 2>>("VIEWPORT_SCALING",
                                                                 viewportScaling);
    _separateMSShader->setSamplerAttribute("colorTex", inputRsrcTex);
    glContext->drawFullscreenQuad();
  }

  for (size_t i = 0; i < inputFbo->getNumSamples(); ++i) {
    glContext->disable(GL_BLEND);
    inputRsrcTex = (_separateMSTexs.size() ? _separateMSTexs[i] : inputRsrcTex);

    // run the edge detection pass first
    // TODO(croot): use a stencil buffer here to use in
    // the second pass to improve performance a bit
    glContext->bindFramebuffer(_edgeDetectionFbo);
    glContext->clearAll();

    glContext->bindShader(_edgeDetectionShader);

    _edgeDetectionShader->setUniformAttribute<std::array<float, 4>>("SMAA_RT_METRICS",
                                                                    viewportMetrics);
    _edgeDetectionShader->setUniformAttribute<std::array<float, 4>>(
        "FULL_SMAA_RT_METRICS", fullviewportMetrics);
    _edgeDetectionShader->setUniformAttribute<std::array<float, 2>>("VIEWPORT_SCALING",
                                                                    viewportScaling);
    _edgeDetectionShader->setSamplerAttribute("colorTex", inputRsrcTex);

    glContext->drawFullscreenQuad();

    // now run the blending weight calculation pass
    glContext->bindFramebuffer(_blendingWeightFbo);
    glContext->clearAll();
    glContext->bindShader(_blendingWeightShader);

    _blendingWeightShader->setUniformAttribute<std::array<float, 4>>("SMAA_RT_METRICS",
                                                                     viewportMetrics);
    _blendingWeightShader->setUniformAttribute<std::array<float, 4>>(
        "FULL_SMAA_RT_METRICS", fullviewportMetrics);
    _blendingWeightShader->setUniformAttribute<std::array<float, 2>>("VIEWPORT_SCALING",
                                                                     viewportScaling);
    if (doMultisample) {
      _blendingWeightShader->setUniformAttribute<std::array<float, 4>>(
          "subsampleIndices", _subsampleIndices[i]);
    }
    _blendingWeightShader->setSamplerAttribute("edgeTex", _edgeDetectionTex);
    _blendingWeightShader->setSamplerAttribute("areaTex", _areaTex);
    _blendingWeightShader->setSamplerAttribute("searchTex", _searchTex);

    glContext->drawFullscreenQuad();

    // now do the neighborhood blend pass
    glContext->bindFramebuffer(outputFbo);

    // TODO(croot): restore attachments?
    outputFbo->getAttachmentManager().setEnabledAttachments(
        {Framebuffer::Attachment::kColor0});
    outputFbo->activateEnabledAttachmentsForDrawing();

    glContext->bindShader(_neighborhoodBlendShader);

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
        "FULL_SMAA_RT_METRICS", fullviewportMetrics);
    _neighborhoodBlendShader->setUniformAttribute<std::array<float, 2>>(
        "VIEWPORT_SCALING", viewportScaling);
    _neighborhoodBlendShader->setSamplerAttribute("colorTex", inputRsrcTex);
    _neighborhoodBlendShader->setSamplerAttribute("blendTex", _blendingWeightTex);

    glContext->drawFullscreenQuad();
  }

  // TODO(croot): reset rendering state, use some kind of state stack.
  glContext->setEnabled(GL_BLEND, currEnableBlend);
  glContext->setEnabled(GL_DEPTH_TEST, currEnableDepth);
  glContext->setClearColor(currClearColor);
  glContext->setBlendColor(currBlendColor);
  glContext->setBlendEquationSeparate(currBlendEqRGB, currBlendEqAlpha);
  glContext->setBlendFuncSeparate(
      currSrcBlendRGB, currDstBlendRGB, currSrcBlendAlpha, currDstBlendAlpha);
  outputFbo->getAttachmentManager().setEnabledAttachments(currOutputAttachments);
  // NOTE: althought the above call resets the active attachments, the user still needs
  // to call activateEnabledAttachmentsForDrawing() before the fbo's next use in a render
  // pass
}

}  // namespace QueryRenderer
