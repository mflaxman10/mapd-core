#pragma once

#include <map>
#include <vector>

#include "QueryRenderer/Interface/Distributed/RawRenderPassData.h"
#include "QueryRenderer/Interface/RawBufferTypes.h"

namespace QueryRenderer {

struct RawRenderData {
  int width;
  int height;
  std::map<int, RawPassData> passData;

  RawRenderData() : width(0), height(0) {}
  RawRenderData(const int width, const int height) : width(width), height(height) {}

  bool isEmpty() const;

  void addEmptyRenderPass(const int passIdx, const int passWidth, const int passHeight);

  void addColorRenderPass(const int passIdx,
                          const int passWidth,
                          const int passHeight,
                          const int numPixelChannels,
                          const int numPixelSamples,
                          const std::shared_ptr<unsigned char>& inPixels,
                          const IdBufferTuple& idBuffers);

  void addCompressedColorRenderPass(const int passIdx,
                                    const int passWidth,
                                    const int passHeight,
                                    const int numPixelChannels,
                                    const int numPixelSamples,
                                    std::vector<uint8_t>&& pixels,
                                    std::vector<uint8_t>&& rowIdsA,
                                    std::vector<uint8_t>&& rowIdsB,
                                    std::vector<uint8_t>&& tableIds);

  void addAccumulationRenderPass(const int passIdx,
                                 const int passWidth,
                                 const int passHeight,
                                 const int dataWidth,
                                 const int dataHeight,
                                 const int dataDepth,
                                 const std::vector<uint32_t>& inAccumData,
                                 const IdBufferTuple& idBuffers);

  void addCompressedAccumulationRenderPass(const int passIdx,
                                           const int passWidth,
                                           const int passHeight,
                                           std::vector<uint8_t>&& accumData,
                                           std::vector<uint8_t>&& rowIdsA,
                                           std::vector<uint8_t>&& rowIdsB,
                                           std::vector<uint8_t>&& tableIds);

  size_t getTotalCompressedBytes() const;
};

}  // namespace QueryRenderer
