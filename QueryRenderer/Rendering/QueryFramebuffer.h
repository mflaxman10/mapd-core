#ifndef QUERYRENDERER_QUERYFRAMEBUFFER_H_
#define QUERYRENDERER_QUERYFRAMEBUFFER_H_

#include <GfxDriver/Drivers/GL/Resources/Enums.h>
#include <GfxDriver/Drivers/GL/Resources/Types.h>
#include <GfxDriver/Drivers/GL/Types.h>
#include <GfxDriver/Resources/AttachmentManager.h>
#include <GfxDriver/Resources/Framebuffer.h>
#include <glbinding/gl/types.h>
#include "Types.h"

namespace QueryRenderer {

using ::GfxDriver::AttachmentManager;
using ::GfxDriver::Framebuffer;
using ::GfxDriver::Texture2d;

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
  using RowIdPtr = std::shared_ptr<uint32_t>;
  using TableIdPtr = std::shared_ptr<int32_t>;
  using IdBufferTuple = std::tuple<RowIdPtr, RowIdPtr, TableIdPtr>;

  QueryFramebuffer(const ::GfxDriver::DeviceContext& deviceCtx,
                   int32_t width,
                   int32_t height,
                   bool doHitTest = false,
                   bool doDepthTest = false,
                   bool doStencil = false,
                   uint32_t numSamples = 1);

  QueryFramebuffer(QueryRenderCompositor* compositor,
                   const GfxDriver::DeviceContext& deviceCtx,
                   const bool* overrideDepth = nullptr,
                   const bool* overrideStencil = nullptr);
  ~QueryFramebuffer();

  void resize(int32_t width, int32_t height);

  void bind();

  std::shared_ptr<uint8_t> readColorBuffer(uint32_t startx = 0,
                                           uint32_t starty = 0,
                                           int32_t width = -1,
                                           int32_t height = -1);
  RowIdPtr readRowIdBuffer(const bool leastSignificantBits = true,
                           uint32_t startx = 0,
                           uint32_t starty = 0,
                           int32_t width = -1,
                           int32_t height = -1);
  TableIdPtr readTableIdBuffer(uint32_t startx = 0,
                               uint32_t starty = 0,
                               int32_t width = -1,
                               int32_t height = -1);
  IdBufferTuple readIdBuffers(int32_t width, int32_t height);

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

  const ::GfxDriver::DeviceContext& getDeviceContext();

  Framebuffer* getFramebuffer() const { return _fbo; }
  Texture2d* getTexture2d(FboAttachment texType) const;

  static ::GfxDriver::Texture2d* createFboTexture2d(
      const std::string& resourceTrackingString,
      ::GfxDriver::ResourceManager& rsrcMgr,
      FboAttachment texType,
      uint32_t width,
      uint32_t height,
      uint32_t numSamples);

 private:
  bool _defaultDoHitTest, _defaultDoDepthTest, _defaultDoStencil;
  bool _doHitTest, _doDepthTest, _doStencil;

  Texture2d* _rgbaTex;
  Texture2d* _idTex1A;
  Texture2d* _idTex1B;
  Texture2d* _idTex2;
  Texture2d* _depthTex;  // depth or depth+stencil
  Framebuffer* _fbo;
  AttachmentManager _attachmentMgr;

  void _init(const ::GfxDriver::DeviceContext& deviceContext,
             int32_t width,
             int32_t height,
             uint32_t numSamples);
  void _init(QueryRenderCompositor* compositor,
             const ::GfxDriver::DeviceContext& deviceContext);
  void _destroy();
  std::pair<Framebuffer::AttachmentVector, Framebuffer::AttachmentVector>
  _getEnabledDisabledAttachments() const;
};

using QueryFramebufferUqPtr = std::unique_ptr<QueryFramebuffer>;
using QueryFramebufferShPtr = std::shared_ptr<QueryFramebuffer>;
}  // namespace QueryRenderer

#endif  // QUERYRENDERER_QUERYFRAMEBUFFER_H_
