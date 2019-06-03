#ifndef QUERYRENDERER_QUERYRENDERSMAA_H_
#define QUERYRENDERER_QUERYRENDERSMAA_H_

#include <GfxDriver/Drivers/GL/Resources/Types.h>
#include <GfxDriver/Drivers/GL/Types.h>
#include <GfxDriver/Resources/AttachmentManager.h>
#include <GfxDriver/ShaderCompiler/Types.h>
#include <vector>

namespace QueryRenderer {

using GfxDriver::AttachmentManager;
using GfxDriver::DeviceContext;
using GfxDriver::Framebuffer;
using GfxDriver::ShaderManager;
using GfxDriver::Texture2d;

class QueryRenderSMAAPass {
 public:
  enum class SMAAQualityPreset { kLow, kMedium, kHigh, kUltra };
  enum class SMAAEdgeDetectionType { kLuma, kColor, kDepth };

  QueryRenderSMAAPass(
      const DeviceContext& deviceContext,
      ShaderManager& shaderMgr,
      const size_t width,
      const size_t height,
      const size_t numSamples = 1,
      SMAAQualityPreset qualityPreset = SMAAQualityPreset::kHigh,
      SMAAEdgeDetectionType edgeDetectType = SMAAEdgeDetectionType::kColor);
  ~QueryRenderSMAAPass();
  size_t getWidth() const;
  size_t getHeight() const;
  inline size_t getNumSamples() const { return _numSamples; }
  const std::vector<Texture2d*>& getSeparateMSTextures() const { return _separateMSTexs; }

  const DeviceContext& getDeviceContext() const;

  void resize(size_t width, size_t height);

  void runPass(size_t width,
               size_t height,
               ::GfxDriver::GL::OpenGLContext* glContext,
               Framebuffer* inputFbo,
               Framebuffer* outputFbo,
               const bool clearOutputFbo = true);

  void runSeparateMSPass(size_t width,
                         size_t height,
                         ::GfxDriver::GL::OpenGLContext* glContext,
                         Framebuffer* inputFbo);

  Framebuffer* getEdgeDetectionFBO() const { return _edgeDetectionFbo; }
  Framebuffer* getBlendingWeightFBO() const { return _blendingWeightFbo; }
  Framebuffer* getSeparateMSFBO() const { return _separateMSFbo; }

 private:
  const DeviceContext& _deviceContext;
  ShaderManager& _shaderMgr;

  Texture2d* _edgeDetectionTex;
  Framebuffer* _edgeDetectionFbo;
  AttachmentManager _edgeDetectionAttachmentMgr;
  ::GfxDriver::GL::GLShaderShPtr _edgeDetectionShader;

  Texture2d* _blendingWeightTex;
  Framebuffer* _blendingWeightFbo;
  AttachmentManager _blendingWeightAttachmentMgr;
  ::GfxDriver::GL::GLShaderShPtr _blendingWeightShader;

  ::GfxDriver::GL::GLShaderShPtr _neighborhoodBlendShader;

  ::GfxDriver::GL::GLShaderShPtr _separateMSShader;
  Framebuffer* _separateMSFbo;
  AttachmentManager _separateMSAttachmentMgr;
  std::vector<Texture2d*> _separateMSTexs;
  std::vector<std::array<float, 4>> _subsampleIndices;

  Texture2d* _areaTex;
  Texture2d* _searchTex;

  SMAAQualityPreset _qualityPreset;
  SMAAEdgeDetectionType _edgeDetectType;

  bool _usePredication;   // TODO(croot)
  bool _useReprojection;  // TODO(croot)
  size_t _numSamples;

  void _initializeRsrcs(const size_t width, const size_t height);
  void _destroyRsrcs();
  void _buildShaders(::GfxDriver::ResourceManager& rsrcMgr);
  ::GfxDriver::GL::OpenGLContext* _getOpenGLContext();
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_QUERYRENDERSMAA_H_
