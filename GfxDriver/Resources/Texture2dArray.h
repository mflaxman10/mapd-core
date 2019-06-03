#ifndef GFXDRIVER_TEXTURE2DARRAY_H_
#define GFXDRIVER_TEXTURE2DARRAY_H_

#include <GfxDriver/Enums.h>
#include <GfxDriver/Types.h>

#include <GfxDriver/Resources/Resource.h>

namespace GfxDriver {

class Texture2dArray : public Resource {
 public:
  explicit Texture2dArray(const DeviceContext& deviceCtx,
                          uint32_t width,
                          uint32_t height,
                          uint32_t depth,
                          PixelFormat pixelFormat,
                          uint32_t num_samples = 1,
                          TextureSamplerState samplerState = TextureSamplerState());
  ~Texture2dArray() override;
  Texture2dArray() = delete;

  uint32_t getWidth() const;
  uint32_t getHeight() const;
  uint32_t getDepth() const;
  PixelFormat getPixelFormat() const;
  uint32_t getNumSamples() const;
  const TextureSamplerState& getSamplerState() const;

  virtual void resize(const uint32_t depth) = 0;
  virtual void resize(const uint32_t width, const uint32_t height) = 0;
  virtual void resize(const uint32_t width,
                      const uint32_t height,
                      const uint32_t depth) = 0;
  virtual void clear(const PixelFormat pixelFormat, const void* pixelData = nullptr) = 0;
  virtual void clearRegion(const int32_t index,
                           const uint32_t startx,
                           const uint32_t starty,
                           const uint32_t width,
                           const uint32_t height,
                           const PixelFormat pixelFormat,
                           const void* pixelData = nullptr) = 0;
  virtual void setPixels(const uint32_t width,
                         const uint32_t height,
                         const uint32_t depth,
                         const PixelFormat pixelFormat,
                         const void* pixelData,
                         const uint32_t startx = 0,
                         const uint32_t starty = 0,
                         const uint32_t startz = 0) = 0;
  virtual void setPixelsAtIndex(const int32_t index,
                                const uint32_t width,
                                const uint32_t height,
                                const PixelFormat pixelFormat,
                                const void* pixelData,
                                const uint32_t startx = 0,
                                const uint32_t starty = 0) = 0;
  virtual void getPixels(const PixelFormat pixelFormat,
                         void* pixelData,
                         const uint64_t bufferSize) = 0;

 protected:
  uint32_t _width;
  uint32_t _height;
  uint32_t _depth;
  PixelFormat _pixelFormat;
  uint32_t _numSamples;
  TextureSamplerState _samplerState;

  virtual void _initResource() = 0;
};

};  // namespace GfxDriver

#endif  // GFXDRIVER_TEXTURE2DARRAY_H_
