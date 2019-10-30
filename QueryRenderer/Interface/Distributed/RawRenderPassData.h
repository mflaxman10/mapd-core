#pragma once

#include <cstdint>
#include <memory>
#include <vector>

#include "QueryRenderer/Interface/RawBufferTypes.h"

namespace QueryRenderer {

struct RawPassData {
  int numPixelChannels;
  int numPixelSamples;
  std::vector<uint8_t> pixels;
  std::vector<uint8_t> accumData;
  std::vector<uint8_t> rowIdsA;
  std::vector<uint8_t> rowIdsB;
  std::vector<uint8_t> tableIds;

  explicit RawPassData(const int width, const int height)
      : numPixelChannels(0), numPixelSamples(0) {}

  explicit RawPassData(const int width,
                       const int height,
                       const int numPixelChannels,
                       const int numPixelSamples,
                       const std::shared_ptr<unsigned char>& inPixels,
                       const IdBufferTuple& idBuffers);

  explicit RawPassData(const int width,
                       const int height,
                       const int numPixelChannels,
                       const int numPixelSamples,
                       const std::vector<uint8_t>&& inPixels,
                       const std::vector<uint8_t>&& inRowIdsA,
                       const std::vector<uint8_t>&& inRowIdsB,
                       const std::vector<uint8_t>&& inTableIds)
      : numPixelChannels(numPixelChannels)
      , numPixelSamples(numPixelSamples)
      , pixels(std::move(inPixels))
      , rowIdsA(std::move(inRowIdsA))
      , rowIdsB(std::move(inRowIdsB))
      , tableIds(std::move(inTableIds)) {}

  explicit RawPassData(const int width,
                       const int height,
                       const int dataWidth,
                       const int dataHeight,
                       const int dataDepth,
                       const std::vector<uint32_t>& inAccumData,
                       const IdBufferTuple& idBuffers);

  explicit RawPassData(const int width,
                       const int height,
                       const std::vector<uint8_t>&& inAccumData,
                       const std::vector<uint8_t>&& inRowIdsA,
                       const std::vector<uint8_t>&& inRowIdsB,
                       const std::vector<uint8_t>&& inTableIds)
      : numPixelChannels(0)
      , numPixelSamples(0)
      , accumData(std::move(inAccumData))
      , rowIdsA(std::move(inRowIdsA))
      , rowIdsB(std::move(inRowIdsB))
      , tableIds(std::move(inTableIds)) {}

  bool isEmpty() const { return pixels.size() == 0 && accumData.size() == 0; }
  bool isAccumulationLayer() const { return accumData.size() > 0; }

  std::unique_ptr<unsigned char[]> getUncompressedPixels(const int width,
                                                         const int height) const;
  std::unique_ptr<uint32_t[]> getUncompressedRowIdsA(const int width,
                                                     const int height) const;
  std::unique_ptr<uint32_t[]> getUncompressedRowIdsB(const int width,
                                                     const int height) const;
  std::unique_ptr<int32_t[]> getUncompressedTableIds(const int width,
                                                     const int height) const;
  std::vector<uint32_t> getUncompressedAccumData(const int width, const int height) const;

  size_t getCompressedBytes() const {
    return (pixels.size() + rowIdsA.size() + rowIdsB.size() + tableIds.size() +
            accumData.size()) *
           sizeof(uint8_t);
  }

 private:
  void _initIdData(const int width, const int height, const IdBufferTuple& idBuffers);
};

}  // namespace QueryRenderer
