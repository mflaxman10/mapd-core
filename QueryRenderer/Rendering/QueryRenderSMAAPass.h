#ifndef QUERYRENDERER_QUERYRENDERSMAA_H_
#define QUERYRENDERER_QUERYRENDERSMAA_H_

#include <Rendering/Renderer/GL/Resources/Types.h>
#include <Rendering/Renderer/GL/Types.h>
#include <vector>

namespace QueryRenderer {

class QueryRenderSMAAPass {
 public:
  enum class SMAA_QUALITY_PRESET { LOW = 0, MEDIUM, HIGH, ULTRA };
  enum class SMAA_EDGE_DETECTION_TYPE { LUMA = 0, COLOR, DEPTH };

  QueryRenderSMAAPass(
      ::Rendering::DeviceContextShPtr deviceContextPtr,
      const size_t width,
      const size_t height,
      const size_t numSamples = 1,
      SMAA_QUALITY_PRESET qualityPreset = SMAA_QUALITY_PRESET::HIGH,
      SMAA_EDGE_DETECTION_TYPE edgeDetectType = SMAA_EDGE_DETECTION_TYPE::COLOR);
  ~QueryRenderSMAAPass();

  size_t getWidth() const;
  size_t getHeight() const;
  inline size_t getNumSamples() const { return _numSamples; }
  const std::vector<::Rendering::GL::GLTexture2dShPtr>& getSeparateMSTextures() const {
    return _separateMSTexs;
  }

  ::Rendering::DeviceContextShPtr getDeviceContextShPtr() const;

  void setQuality(SMAA_QUALITY_PRESET quality);
  SMAA_QUALITY_PRESET getQuality() const { return _qualityPreset; }

  void setEdgeDetectionType(SMAA_EDGE_DETECTION_TYPE edgeDetectType) {
    _edgeDetectType = edgeDetectType;
  }
  SMAA_EDGE_DETECTION_TYPE getEdgeDetectionType() const { return _edgeDetectType; }

  void resize(size_t width, size_t height);

  void runPass(size_t width,
               size_t height,
               ::Rendering::GL::OpenGLContext* glContext,
               ::Rendering::GL::GLFramebufferShPtr& inputFbo,
               ::Rendering::GL::GLFramebufferShPtr& outputFbo,
               const bool clearOutputFbo = true);

  void runSeparateMSPass(size_t width,
                         size_t height,
                         ::Rendering::GL::OpenGLContext* glContext,
                         ::Rendering::GL::GLFramebufferShPtr& inputFbo);

  ::Rendering::GL::GLFramebufferShPtr getEdgeDetectionFBO() const {
    return _edgeDetectionFbo;
  }
  ::Rendering::GL::GLFramebufferShPtr getBlendingWeightFBO() const {
    return _blendingWeightFbo;
  }
  ::Rendering::GL::GLFramebufferShPtr getSeparateMSFBO() const { return _separateMSFbo; }

 private:
  ::Rendering::DeviceContextWkPtr _deviceContextPtr;

  ::Rendering::GL::GLTexture2dShPtr _edgeDetectionTex;
  ::Rendering::GL::GLFramebufferShPtr _edgeDetectionFbo;
  ::Rendering::GL::GLShaderShPtr _edgeDetectionShader;

  ::Rendering::GL::GLTexture2dShPtr _blendingWeightTex;
  ::Rendering::GL::GLFramebufferShPtr _blendingWeightFbo;
  ::Rendering::GL::GLShaderShPtr _blendingWeightShader;

  ::Rendering::GL::GLShaderShPtr _neighborhoodBlendShader;

  ::Rendering::GL::GLShaderShPtr _separateMSShader;
  ::Rendering::GL::GLFramebufferShPtr _separateMSFbo;
  std::vector<::Rendering::GL::GLTexture2dShPtr> _separateMSTexs;
  std::vector<std::array<float, 4>> _subsampleIndices;

  ::Rendering::GL::GLVertexBufferShPtr _rectvbo;
  ::Rendering::GL::GLVertexArrayShPtr _vao;

  ::Rendering::GL::GLTexture2dShPtr _areaTex;
  ::Rendering::GL::GLTexture2dShPtr _searchTex;

  SMAA_QUALITY_PRESET _qualityPreset;
  SMAA_EDGE_DETECTION_TYPE _edgeDetectType;

  bool _usePredication;   // TODO(croot)
  bool _useReprojection;  // TODO(croot)
  size_t _numSamples;

  void _initializeRsrcs(const size_t width,
                        const size_t height,
                        ::Rendering::DeviceContextShPtr deviceContextPtr);
  void _buildShaders(::Rendering::GL::GLResourceManagerShPtr& rsrcMgr);
  ::Rendering::GL::OpenGLContext* _getGLContext_deprecated();
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_QUERYRENDERSMAA_H_
