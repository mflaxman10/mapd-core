#ifndef GFXDRIVER_FRAMEBUFFER_H_
#define GFXDRIVER_FRAMEBUFFER_H_

#include <GfxDriver/Enums.h>
#include <GfxDriver/Types.h>

#include <GfxDriver/Resources/Resource.h>

#include <map>
#include <vector>

namespace GfxDriver {

class Framebuffer : public Resource {
 public:
  enum class Attachment : uint8_t {
    kDepth,
    kStencil,
    kDepthStencil,
    kColor0,
    kColor1,
    kColor2,
    kColor3,
    kCOUNT
  };

  using AttachmentVector = std::vector<Attachment>;

  explicit Framebuffer(const DeviceContext& deviceCtx);
  ~Framebuffer() override;
  Framebuffer() = delete;

  virtual uint32_t getWidth() const = 0;
  virtual uint32_t getHeight() const = 0;
  virtual uint32_t getNumSamples() const = 0;

  virtual void resize(const uint32_t width, const uint32_t height) = 0;

  virtual AttachmentManager& getAttachmentManager() const = 0;

  virtual void activateEnabledAttachmentsForDrawing() = 0;

 protected:
  uint32_t _width;
  uint32_t _height;
  uint32_t _numSamples;

  virtual void _initResource() = 0;
};

std::string to_string(const Framebuffer::Attachment value);

};  // namespace GfxDriver

std::ostream& operator<<(std::ostream& os,
                         const GfxDriver::Framebuffer::Attachment value);

#endif  // GFXDRIVER_TEXTURE2D_H_
