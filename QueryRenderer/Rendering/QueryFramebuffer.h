#ifndef QUERYRENDERER_QUERYFRAMEBUFFER_H_
#define QUERYRENDERER_QUERYFRAMEBUFFER_H_

#include <Rendering/Renderer/GL/Resources/Enums.h>
#include <Rendering/Renderer/GL/Resources/Types.h>
#include <Rendering/Renderer/GL/Types.h>
#include <glbinding/gl/types.h>
#include "Types.h"

namespace QueryRenderer {

class QueryRenderCompositor;

enum class FboAttachment : uint8_t {
  Color,
  ID1A,
  ID1B,
  ID2,
  Depth,
  Depth_And_Stencil,
  Max_Attachments = Depth_And_Stencil
};

///////////////////////////////////////////////////////////////////////
/**
 * QueryFramebuffer
 *  Class used for managing framebuffers for backend rendering of
 *  database queries.
 */

class QueryFramebuffer {
 public:
  QueryFramebuffer(::Rendering::DeviceContext* renderer,
                   int32_t width,
                   int32_t height,
                   bool doHitTest = false,
                   bool doDepthTest = false,
                   bool doStencil = false,
                   uint32_t numSamples = 1,
                   const bool useInt64Id = true);

  QueryFramebuffer(QueryRenderCompositor* compositor,
                   Rendering::DeviceContext* renderer,
                   const bool useInt64Id = true,
                   const bool* overrideDepth = nullptr,
                   const bool* overrideStencil = nullptr);
  ~QueryFramebuffer();

  void resize(int32_t width, int32_t height);

  void bindToDeviceContext(
      ::Rendering::DeviceContext* deviceContext,
      ::Rendering::GL::FboBind bindType = ::Rendering::GL::FboBind::READ_AND_DRAW);

  std::shared_ptr<uint8_t> readColorBuffer(uint32_t startx = 0,
                                           uint32_t starty = 0,
                                           int32_t width = -1,
                                           int32_t height = -1);
  std::shared_ptr<uint32_t> readRowIdBuffer(const bool leastSignificantBits = true,
                                            uint32_t startx = 0,
                                            uint32_t starty = 0,
                                            int32_t width = -1,
                                            int32_t height = -1);
  std::shared_ptr<int32_t> readTableIdBuffer(uint32_t startx = 0,
                                             uint32_t starty = 0,
                                             int32_t width = -1,
                                             int32_t height = -1);
  std::shared_ptr<float> readDepthBuffer(uint32_t startx = 0,
                                         uint32_t starty = 0,
                                         int32_t width = -1,
                                         int32_t height = -1);

  void blitToFramebuffer(QueryFramebuffer& dstFboPtr,
                         const uint32_t startx,
                         const uint32_t starty,
                         const uint32_t width,
                         const uint32_t height,
                         const bool doColor = true,
                         const bool doHit = true,
                         const bool doDepth = true);

  void copyRowIdBufferToPbo(QueryIdMapPixelBufferUIntShPtr& pbo,
                            const bool leastSignificantBits = true);
  void copyTableIdBufferToPbo(QueryIdMapPixelBufferIntShPtr& pbo);

  uint32_t getWidth() const;
  uint32_t getHeight() const;
  uint32_t getNumSamples() const;
  bool doHitTest() const { return _doHitTest; }
  bool doDepthTest() const { return _doDepthTest; }
  bool doStencil() const { return _doStencil; }

  void setHitTest(bool doHitTest);
  void setDepthTest(bool doDepthTest);

  ::Rendering::DeviceContext* getDeviceContext();

  ::Rendering::GL::GLFramebufferShPtr getGLFramebuffer() const { return _fbo; }
  ::Rendering::GL::GLTexture2dShPtr getGLTexture2d(FboAttachment texType) const;

  static ::Rendering::GL::GLTexture2dShPtr createFboTexture2d(
      ::Rendering::GL::GLResourceManagerShPtr& rsrcMgr,
      FboAttachment texType,
      uint32_t width,
      uint32_t height,
      uint32_t numSamples);

 private:
  bool _defaultDoHitTest, _defaultDoDepthTest, _defaultDoStencil;
  bool _doHitTest, _doDepthTest, _doStencil;

  ::Rendering::GL::GLTexture2dShPtr _rgbaTex;
  ::Rendering::GL::GLTexture2dShPtr _idTex1A;
  ::Rendering::GL::GLTexture2dShPtr _idTex1B;
  ::Rendering::GL::GLTexture2dShPtr _idTex2;
  ::Rendering::GL::GLTexture2dShPtr _depthTex;  // depth or depth+stencil
  ::Rendering::GL::GLFramebufferShPtr _fbo;

  void _init(::Rendering::DeviceContext* deviceContext,
             int32_t width,
             int32_t height,
             uint32_t numSamples,
             const bool useInt64Id);
  void _init(QueryRenderCompositor* compositor,
             ::Rendering::DeviceContext* deviceContext,
             const bool useInt64Id);
  std::pair<std::vector<gl::GLenum>, std::vector<gl::GLenum>>
  _getEnabledDisabledAttachments() const;
};

using QueryFramebufferUqPtr = std::unique_ptr<QueryFramebuffer>;
using QueryFramebufferShPtr = std::shared_ptr<QueryFramebuffer>;
}  // namespace QueryRenderer

#endif  // QUERYRENDERER_QUERYFRAMEBUFFER_H_
