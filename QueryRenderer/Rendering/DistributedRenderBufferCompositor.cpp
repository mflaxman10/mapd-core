#include "QueryRenderer/Rendering/DistributedRenderBufferCompositor.h"

#include "GfxDriver/Drivers/GL/OpenGLContext.h"
#include "GfxDriver/Pipeline/Material.h"
#include "GfxDriver/Pipeline/PipelineDescriptor.h"
#include "GfxDriver/Resources/BufferLayout.h"
#include "GfxDriver/Resources/Enums.h"
#include "GfxDriver/Resources/Pipeline.h"
#include "GfxDriver/Resources/ResourceManager.h"
#include "GfxDriver/ShaderCompiler/ShaderManager.h"
#include "GfxDriver/Types.h"
#include "QueryRenderer/Interface/Distributed/RawRenderPassData.h"
#include "QueryRenderer/Marks/BaseMark.h"
#include "QueryRenderer/QueryRendererContext.h"
#include "QueryRenderer/Rendering/AccumRenderer.h"
#include "QueryRenderer/Rendering/QueryRenderSMAAPass.h"
#include "QueryRenderer/ResourceTracking.h"
#include "Shared/measure.h"
#include "Shared/scope.h"

using namespace gl;
using ::gfx::DeviceContext;
using ::gfx::ImageUsageBits;
using ::gfx::InterleavedBufferLayout;
using ::gfx::InterleavedBufferLayoutShPtr;
using ::gfx::PixelFormat;
using ::gfx::ShaderManager;
using ::gfx::TextureSamplerState;
using ::gfx::GL::OpenGLContext;

// TODO(scb) Once we can count on glslang, use a header with defines
// for selection and make it sharable between with the shader and standard
// compositor which uses the same selection method
#define COMP_FUNC_COLOR_SELECTOR 0
#define COMP_FUNC_ID_SELECTOR 1

namespace QueryRenderer {

using ShaderBuilder = ::gfx::ShaderManager::Builder;

DistributedRenderBufferCompositor::DistributedRenderBufferCompositor(
    QueryFramebuffer& framebuffer)
    : _framebuffer(framebuffer)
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
  DeviceContext::ContextGuard ctx_guard(&getDeviceContext(), false);
  _destroyResources();
}

void DistributedRenderBufferCompositor::_initResources() {
  const auto& deviceContext = _framebuffer.getDeviceContext();

  DeviceContext::ContextGuard ctx_guard(&deviceContext, true);

  auto& rsrc_mgr = deviceContext.getResourceManager();
  auto& shader_mgr = rsrc_mgr.getShaderManager();

  auto accum_caches = shader_mgr.createCacheVectorFromTemplate(
      {{"Rendering/fullScreenTriangle.vert"},
       {"Rendering/multiGpuCompositeAccumulator.frag"}});

  _accumulatorMaterial = rsrc_mgr.createMaterial("Dist Comp Accum", accum_caches);

  auto caches = shader_mgr.createCacheVectorFromTemplate(
      {{"Rendering/fullScreenTriangle.vert"}, {"Rendering/distributedCompositor.frag"}});
  _compositorMaterial = rsrc_mgr.createMaterial("Dist Comp", caches);

  auto width = _framebuffer.getWidth();
  auto height = _framebuffer.getHeight();

  ImageUsageBits usage_bits =
      ImageUsageBits::kTransferDestBit | ImageUsageBits::kSampledBit;
  _rgbaTextureArray = rsrc_mgr.createTexture2dArray(
      ResourceTrackingString("DistributedRenderBufferCompositor RGBA"),
      width,
      height,
      _numSamples,
      PixelFormat::kRGBA8,
      1,
      usage_bits);
  _id1ATexture = QueryFramebuffer::createFboTexture2d(
      ResourceTrackingString("DistributedRenderBufferCompositor ID1A"),
      rsrc_mgr,
      FboAttachment::ID1A,
      width,
      height,
      1,
      usage_bits);
  _id1BTexture = QueryFramebuffer::createFboTexture2d(
      ResourceTrackingString("DistributedRenderBufferCompositor ID1B"),
      rsrc_mgr,
      FboAttachment::ID1B,
      width,
      height,
      1,
      usage_bits);
  _id2Texture = QueryFramebuffer::createFboTexture2d(
      ResourceTrackingString("DistributedRenderBufferCompositor ID2"),
      rsrc_mgr,
      FboAttachment::ID2,
      width,
      height,
      1,
      usage_bits);

  //
  // pipeline descriptors
  //

  if (!_compositorPipelineDescriptor) {
    CHECK(!_accumulatorPipelineDescriptor);
    _compositorPipelineDescriptor = std::make_unique<gfx::PipelineDescriptor>();
    _accumulatorPipelineDescriptor = std::make_unique<gfx::PipelineDescriptor>();
    CHECK(_compositorPipelineDescriptor);
    CHECK(_accumulatorPipelineDescriptor);
  }

  _compositorPipelineDescriptor->setEnableMultisample(true);

  // accumulator PD default
  //
  // pipelines
  //

  _compositorPipeline = rsrc_mgr.createPipeline("DistComp composite",
                                                _compositorPipelineDescriptor.get(),
                                                _compositorMaterial.get());

  _accumulatorPipeline = rsrc_mgr.createPipeline("DistComp accumulate",
                                                 _accumulatorPipelineDescriptor.get(),
                                                 _accumulatorMaterial.get());

  _initBaseCompositorMaterialBindingCache();
}

void DistributedRenderBufferCompositor::_destroyResources() {
  const auto& deviceContext = _framebuffer.getDeviceContext();
  DeviceContext::ContextGuard ctx_guard(&deviceContext, true);
  auto& rsrcMgr = deviceContext.getResourceManager();

  rsrcMgr.destroyTexture2dArray(std::move(_rgbaTextureArray));
  rsrcMgr.destroyTexture2d(std::move(_id1ATexture));
  rsrcMgr.destroyTexture2d(std::move(_id1BTexture));
  rsrcMgr.destroyTexture2d(std::move(_id2Texture));

  if (_accumulationCpTextureArray) {
    rsrcMgr.destroyTexture2dArray(std::move(_accumulationCpTextureArray));
  }
  if (_accumulationTextureArray) {
    rsrcMgr.destroyTexture2dArray(std::move(_accumulationTextureArray));
  }

  _compositorMaterial = nullptr;
  _accumulatorMaterial = nullptr;

  rsrcMgr.destroyPipeline(std::move(_compositorPipeline));
  rsrcMgr.destroyPipeline(std::move(_accumulatorPipeline));
  _compositorPipelineDescriptor = nullptr;
  _accumulatorPipeline = nullptr;
}

const DeviceContext& DistributedRenderBufferCompositor::getDeviceContext() const {
  return _framebuffer.getDeviceContext();
}

uint32_t DistributedRenderBufferCompositor::getWidth() const {
  return (_rgbaTextureArray ? _rgbaTextureArray->getWidth() : 0);
}

uint32_t DistributedRenderBufferCompositor::getHeight() const {
  return (_rgbaTextureArray ? _rgbaTextureArray->getHeight() : 0);
}

void DistributedRenderBufferCompositor::prepareRenderTargets(const uint32_t width,
                                                             const uint32_t height) {
  if ((width != getWidth()) || (height != getHeight())) {
    _rgbaTextureArray->resize(width, height);
    _id1ATexture->resize(width, height);

    if (_id1BTexture) {
      _id1BTexture->resize(width, height);
    }

    _id2Texture->resize(width, height);

    _initBaseCompositorMaterialBindingCache();
  }
}

void DistributedRenderBufferCompositor::_initBaseCompositorMaterialBindingCache() {
  _compositorMaterial->clearResourceBindingCache();
  _compositorMaterial->setSamplerAttribute("rgbaSamplerArray", *_rgbaTextureArray);
  _compositorMaterial->setSamplerAttribute("id1ASampler", *_id1ATexture);
  _compositorMaterial->setSamplerAttribute("id1BSampler", *_id1BTexture);
  _compositorMaterial->setSamplerAttribute("id2Sampler", *_id2Texture);
}

void DistributedRenderBufferCompositor::_initAccumMaterialBindingCache() {
  _accumulatorMaterial->clearResourceBindingCache();
  _accumulatorMaterial->setSamplerAttribute("accumulatorSampler",
                                            *_accumulationCpTextureArray);
  _accumulatorMaterial->setImageLoadStoreAttribute("inTxPixelCounter",
                                                   *_accumulationTextureArray);
}

void DistributedRenderBufferCompositor::_combineAccumulationLayers(
    const DeviceContext& deviceContext,
    const std::vector<RawRenderData>::const_iterator& startDataItr,
    const std::vector<RawRenderData>::const_iterator& endDataItr,
    const RawPassData& startAccumPassData,
    const int layerIdx) {
  auto width = startDataItr->width;
  auto height = startDataItr->height;

  // need to find the max depth of all the layers contributing to this accumulation
  // to properly set the size of the texture array
  std::vector<const RawPassData*> all_accum_layers;
  int32_t max_depth{0};
  for (auto itr = startDataItr; itr != endDataItr; itr++) {
    auto passItr = itr->raw_pass_data.find(layerIdx);
    if (passItr == itr->raw_pass_data.end() || passItr->second.isEmpty()) {
      continue;
    }
    all_accum_layers.push_back(&passItr->second);
    max_depth = std::max(max_depth, all_accum_layers.back()->accum_depth);
  }

  auto glContext = OpenGLContext::getGLFromDevice(deviceContext);
  if (!_accumulationCpTextureArray) {
    auto& rsrcMgr = glContext->getResourceManager();

    _accumulationCpTextureArray = rsrcMgr.createTexture2dArray(
        ResourceTrackingString("DistributedRenderBufferCompositor AccumCp"),
        width,
        height,
        max_depth,
        PixelFormat::kR32UI,
        1,
        ImageUsageBits::kSampledBit | ImageUsageBits::kTransferDestBit);
    _accumulationTextureArray = rsrcMgr.createTexture2dArray(
        ResourceTrackingString("DistributedRenderBufferCompositor Accum"),
        width,
        height,
        max_depth,
        PixelFormat::kR32UI,
        1,
        ImageUsageBits::kStorageBit);
    _initAccumMaterialBindingCache();
  } else {
    if (static_cast<uint32_t>(width) > _accumulationCpTextureArray->getWidth() ||
        static_cast<uint32_t>(height) > _accumulationCpTextureArray->getHeight() ||
        static_cast<uint32_t>(max_depth) != _accumulationCpTextureArray->getDepth()) {
      _accumulationCpTextureArray->resize(width, height, max_depth);
      _accumulationTextureArray->resize(width, height, max_depth);
      _initAccumMaterialBindingCache();
    }
  }

  _accumulationTextureArray->clear(PixelFormat::kR32UI, nullptr);

  // deactivate writing to the id/depth buffers - do that by disabling hit/depth
  // on the fbo before binding
  const auto currHitTest = _framebuffer.doHitTest();
  const auto currDepthTest = _framebuffer.doDepthTest();

  ScopeGuard const reset_framebuffer = [&] {
    _framebuffer.setHitTest(currHitTest);
    _framebuffer.setDepthTest(currDepthTest);
  };

  ScopeGuard const reset_pipeline = [&] { glContext->unbindPipeline(); };

  _framebuffer.setHitTest(false);
  _framebuffer.setDepthTest(false);
  _framebuffer.bind();

  deviceContext.getCommandExecutor().setRenderArea(0, 0, width, height);

  glContext->bindPipeline(*_accumulatorPipeline);

  for (const auto& accum_layer_ptr : all_accum_layers) {
    _accumulatorMaterial->setUniformAttribute(
        "numAccumTextures", static_cast<int32_t>(accum_layer_ptr->accum_depth));
    _accumulationCpTextureArray->setPixels(
        width,
        height,
        accum_layer_ptr->accum_depth,
        PixelFormat::kR32UI,
        accum_layer_ptr->getUncompressedAccumData(width, height).data());

    glContext->drawFullscreenQuad();
  }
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
  int32_t width = 0, height = 0;

  std::array<int, 2> passIdxRange = {std::numeric_limits<int>::max(), -1};
  for (auto& bufferData : pixelData) {
    if (!bufferData.isEmpty()) {
      width = bufferData.width;
      height = bufferData.height;

      passIdxRange[0] =
          std::min(passIdxRange[0], bufferData.raw_pass_data.begin()->first);
      passIdxRange[1] =
          std::max(passIdxRange[1], bufferData.raw_pass_data.rbegin()->first);

      if (!doHitTest) {
        for (auto& passDataItr : bufferData.raw_pass_data) {
          if (!passDataItr.second.isEmpty() && passDataItr.second.rowids_a.size()) {
            doHitTest = true;
            break;
          }
        }
      }
    }
  }

  _framebuffer.setHitTest(doHitTest);
  _framebuffer.setDepthTest(doDepthTest);
  _framebuffer.bind();

  deviceContext.getCommandExecutor().setRenderArea(0, 0, width, height);
  glContext->clearAttachmentsToZero();

  for (int i = passIdxRange[0]; i <= passIdxRange[1]; i++) {
    bool passFound = false;
    bool isAccumPass = false;
    for (auto leafitr = pixelData.begin(); leafitr != pixelData.end(); leafitr++) {
      auto& bufferData = *leafitr;
      if (!bufferData.isEmpty()) {
        auto itr = bufferData.raw_pass_data.find(i);
        if (itr == bufferData.raw_pass_data.end()) {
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

              auto markConfigs = ctx.getMarkConfigsForPassIndex(i);
              CHECK(markConfigs.size() >= 1 && markConfigs[0]->hasAccumulator());
              auto scalePtr = markConfigs[0]->getAccumulatorScale();
              CHECK(scalePtr);
              auto scale_accum_render_state = scalePtr->getAccumRenderState();
              CHECK(scale_accum_render_state);
              scale_accum_render_state->initGpuResources(ctx, true);
              ctx.getGlobalContext().getAccumRenderer().render(
                  *scale_accum_render_state,
                  deviceContext,
                  _framebuffer,
                  width,
                  height,
                  _accumulationTextureArray.get());

              // restore state that the accum render changed
              _framebuffer.setHitTest(doHitTest);
              _framebuffer.setDepthTest(doDepthTest);
              _framebuffer.bind();

              _compositorMaterial->setUniformAttribute("functionSelector",
                                                       COMP_FUNC_ID_SELECTOR);
            } else {
              _compositorMaterial->setUniformAttribute("functionSelector",
                                                       COMP_FUNC_COLOR_SELECTOR);
            }
          }

          CHECK((!doHitTest ||
                 (!itr->second.rowids_a.empty() && !itr->second.table_ids.empty())));

          if (!isAccumPass) {
            auto pixels = itr->second.getUncompressedPixels(width, height);
            CHECK(pixels.size());
            for (uint32_t sample_index = 0; sample_index < _numSamples; sample_index++) {
              unsigned char* sample_pixels =
                  reinterpret_cast<unsigned char*>(pixels.data()) +
                  (width * height * 4 * sample_index);
              _rgbaTextureArray->setPixelsAtIndex(
                  sample_index, width, height, PixelFormat::kRGBA8, sample_pixels);
            }
          }

          if (doHitTest) {
            auto rowIds1AData = itr->second.getUncompressedRowIdsA(width, height);
            CHECK(rowIds1AData.size());
            _id1ATexture->setPixels(
                width, height, PixelFormat::kR32UI, rowIds1AData.data());
            if (_id1BTexture) {
              auto rowIds1BData = itr->second.getUncompressedRowIdsB(width, height);
              CHECK(rowIds1BData.size());
              _id1BTexture->setPixels(
                  width, height, PixelFormat::kR32UI, rowIds1BData.data());
              _compositorMaterial->setUniformAttribute("useIdBSampler",
                                                       static_cast<int32_t>(1));
            } else {
              _compositorMaterial->setUniformAttribute("useIdBSampler",
                                                       static_cast<int32_t>(0));
            }
            auto tableIdData = itr->second.getUncompressedTableIds(width, height);
            CHECK(tableIdData.size());
            _id2Texture->setPixels(width, height, PixelFormat::kR32I, tableIdData.data());
          }

          //
          // the actual render pass here
          //

          if (doHitTest || !isAccumPass) {
            ScopeGuard const reset_pipeline = [&] { glContext->unbindPipeline(); };

            glContext->bindPipeline(*_compositorPipeline);
            glContext->drawFullscreenQuad();
          }
        }
      }
    }
  }
}

}  // namespace QueryRenderer
