#ifndef QUERYRENDERER_QUERYRENDERSMAA_H_
#define QUERYRENDERER_QUERYRENDERSMAA_H_

#include <GfxDriver/Drivers/GL/Resources/Types.h>
#include <GfxDriver/Drivers/GL/Types.h>
#include <GfxDriver/ShaderCompiler/Types.h>
#include <vector>

namespace QueryRenderer {

class QueryRenderSMAAPass {
 public:
  enum class SMAA_QUALITY_PRESET { LOW = 0, MEDIUM, HIGH, ULTRA };
  enum class SMAA_EDGE_DETECTION_TYPE { LUMA = 0, COLOR, DEPTH };

  QueryRenderSMAAPass(
      const ::GfxDriver::DeviceContext& deviceContext,
      ::GfxDriver::ShaderCompiler::ShaderManager& shaderMgr,
      const size_t width,
      const size_t height,
      const size_t numSamples = 1,
      SMAA_QUALITY_PRESET qualityPreset = SMAA_QUALITY_PRESET::HIGH,
      SMAA_EDGE_DETECTION_TYPE edgeDetectType = SMAA_EDGE_DETECTION_TYPE::COLOR);
  ~QueryRenderSMAAPass();
  size_t getWidth() const;
  size_t getHeight() const;
  inline size_t getNumSamples() const { return _numSamples; }
  const std::vector<::GfxDriver::GL::GLTexture2dShPtr>& getSeparateMSTextures() const {
    return _separateMSTexs;
  }

  const ::GfxDriver::DeviceContext& getDeviceContext() const;

  void setQuality(SMAA_QUALITY_PRESET quality);
  SMAA_QUALITY_PRESET getQuality() const { return _qualityPreset; }

  void setEdgeDetectionType(SMAA_EDGE_DETECTION_TYPE edgeDetectType) {
    _edgeDetectType = edgeDetectType;
  }
  SMAA_EDGE_DETECTION_TYPE getEdgeDetectionType() const { return _edgeDetectType; }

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
  ::GfxDriver::ShaderCompiler::ShaderManager& _shaderMgr;

  ::GfxDriver::GL::GLTexture2dShPtr _edgeDetectionTex;
  ::GfxDriver::GL::GLFramebufferShPtr _edgeDetectionFbo;
  ::GfxDriver::GL::GLShaderShPtr _edgeDetectionShader;

  ::GfxDriver::GL::GLTexture2dShPtr _blendingWeightTex;
  ::GfxDriver::GL::GLFramebufferShPtr _blendingWeightFbo;
  ::GfxDriver::GL::GLShaderShPtr _blendingWeightShader;

  ::GfxDriver::GL::GLShaderShPtr _neighborhoodBlendShader;

  ::GfxDriver::GL::GLShaderShPtr _separateMSShader;
  ::GfxDriver::GL::GLFramebufferShPtr _separateMSFbo;
  std::vector<::GfxDriver::GL::GLTexture2dShPtr> _separateMSTexs;
  std::vector<std::array<float, 4>> _subsampleIndices;

  ::GfxDriver::GL::GLVertexBufferShPtr _rectvbo;
  ::GfxDriver::GL::GLVertexArrayShPtr _vao;

  ::GfxDriver::GL::GLTexture2dShPtr _areaTex;
  ::GfxDriver::GL::GLTexture2dShPtr _searchTex;

  SMAA_QUALITY_PRESET _qualityPreset;
  SMAA_EDGE_DETECTION_TYPE _edgeDetectType;

  bool _usePredication;   // TODO(croot)
  bool _useReprojection;  // TODO(croot)
  size_t _numSamples;

  void _initializeRsrcs(const size_t width, const size_t height);
  void _buildShaders(::GfxDriver::GL::GLResourceManager& rsrcMgr);
  ::GfxDriver::GL::OpenGLContext* _getOpenGLContext();
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_QUERYRENDERSMAA_H_
