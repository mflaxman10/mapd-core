#ifndef QUERYRENDERER_QUERYRENDERSMAA_H_
#define QUERYRENDERER_QUERYRENDERSMAA_H_

#include <GfxDriver/Drivers/GL/Resources/Types.h>
#include <GfxDriver/Drivers/GL/Types.h>
#include <GfxDriver/ShaderCompiler/Types.h>
#include <vector>

namespace QueryRenderer {

class QueryRenderSMAAPass {
 public:
  enum class SMAAQualityPreset { kLow, kMedium, kHigh, kUltra };
  enum class SMAAEdgeDetectionType { kLuma, kColor, kDepth };

  QueryRenderSMAAPass(
      const ::GfxDriver::DeviceContext& deviceContext,
      ::GfxDriver::ShaderManager& shaderMgr,
      const size_t width,
      const size_t height,
      const size_t numSamples = 1,
      SMAAQualityPreset qualityPreset = SMAAQualityPreset::kHigh,
      SMAAEdgeDetectionType edgeDetectType = SMAAEdgeDetectionType::kColor);
  ~QueryRenderSMAAPass();
  size_t getWidth() const;
  size_t getHeight() const;
  inline size_t getNumSamples() const { return _numSamples; }
  const std::vector<::GfxDriver::GL::GLTexture2d*>& getSeparateMSTextures() const {
    return _separateMSTexs;
  }

  const ::GfxDriver::DeviceContext& getDeviceContext() const;

  void resize(size_t width, size_t height);

  void runPass(size_t width,
               size_t height,
               ::GfxDriver::GL::OpenGLContext* glContext,
               ::GfxDriver::GL::GLFramebufferShPtr& inputFbo,
               ::GfxDriver::GL::GLFramebufferShPtr& outputFbo,
               const bool clearOutputFbo = true);

  void runSeparateMSPass(size_t width,
                         size_t height,
                         ::GfxDriver::GL::OpenGLContext* glContext,
                         ::GfxDriver::GL::GLFramebufferShPtr& inputFbo);

  ::GfxDriver::GL::GLFramebufferShPtr getEdgeDetectionFBO() const {
    return _edgeDetectionFbo;
  }
  ::GfxDriver::GL::GLFramebufferShPtr getBlendingWeightFBO() const {
    return _blendingWeightFbo;
  }
  ::GfxDriver::GL::GLFramebufferShPtr getSeparateMSFBO() const { return _separateMSFbo; }

 private:
  const ::GfxDriver::DeviceContext& _deviceContext;
  ::GfxDriver::ShaderManager& _shaderMgr;

  ::GfxDriver::GL::GLTexture2d* _edgeDetectionTex;
  ::GfxDriver::GL::GLFramebufferShPtr _edgeDetectionFbo;
  ::GfxDriver::GL::GLShaderShPtr _edgeDetectionShader;

  ::GfxDriver::GL::GLTexture2d* _blendingWeightTex;
  ::GfxDriver::GL::GLFramebufferShPtr _blendingWeightFbo;
  ::GfxDriver::GL::GLShaderShPtr _blendingWeightShader;

  ::GfxDriver::GL::GLShaderShPtr _neighborhoodBlendShader;

  ::GfxDriver::GL::GLShaderShPtr _separateMSShader;
  ::GfxDriver::GL::GLFramebufferShPtr _separateMSFbo;
  std::vector<::GfxDriver::GL::GLTexture2d*> _separateMSTexs;
  std::vector<std::array<float, 4>> _subsampleIndices;

  ::GfxDriver::GL::GLTexture2d* _areaTex;
  ::GfxDriver::GL::GLTexture2d* _searchTex;

  SMAAQualityPreset _qualityPreset;
  SMAAEdgeDetectionType _edgeDetectType;

  bool _usePredication;   // TODO(croot)
  bool _useReprojection;  // TODO(croot)
  size_t _numSamples;

  void _initializeRsrcs(const size_t width, const size_t height);
  void _destroyRsrcs();
  void _buildShaders(::GfxDriver::GL::GLResourceManager& rsrcMgr);
  ::GfxDriver::GL::OpenGLContext* _getOpenGLContext();
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_QUERYRENDERSMAA_H_
