#include "QueryRenderer/Interface/Distributed/RawRenderData.h"

#include "Shared/Logger.h"

namespace QueryRenderer {

bool RawRenderData::isEmpty() const {
  if (passData.size() == 0 || width == 0 || height == 0) {
    return true;
  }
  for (auto& passDataItr : passData) {
    if (!passDataItr.second.isEmpty()) {
      return false;
    }
  }
  return true;
}

void RawRenderData::addEmptyRenderPass(const int passIdx,
                                       const int passWidth,
                                       const int passHeight) {
  CHECK(passData.find(passIdx) == passData.end())
      << "Pass index " << passIdx << " already exists.";
  CHECK(passWidth == width && passHeight == height);
  passData.emplace(std::piecewise_construct,
                   std::forward_as_tuple(passIdx),
                   std::forward_as_tuple(width, height));
}

void RawRenderData::addColorRenderPass(const int passIdx,
                                       const int passWidth,
                                       const int passHeight,
                                       const int numPixelChannels,
                                       const int numPixelSamples,
                                       const std::shared_ptr<unsigned char>& inPixels,
                                       const IdBufferTuple& idBuffers) {
  CHECK(passData.find(passIdx) == passData.end())
      << "Pass index " << passIdx << " already exists.";
  CHECK(passWidth == width && passHeight == height);
  passData.emplace(
      std::piecewise_construct,
      std::forward_as_tuple(passIdx),
      std::forward_as_tuple(
          width, height, numPixelChannels, numPixelSamples, inPixels, idBuffers));
}

void RawRenderData::addCompressedColorRenderPass(const int passIdx,
                                                 const int passWidth,
                                                 const int passHeight,
                                                 const int numPixelChannels,
                                                 const int numPixelSamples,
                                                 std::vector<uint8_t>&& pixels,
                                                 std::vector<uint8_t>&& rowIdsA,
                                                 std::vector<uint8_t>&& rowIdsB,
                                                 std::vector<uint8_t>&& tableIds) {
  CHECK(passData.find(passIdx) == passData.end())
      << "Pass index " << passIdx << " already exists.";
  CHECK(passWidth == width && passHeight == height);

  auto rtn = passData.emplace(std::piecewise_construct,
                              std::forward_as_tuple(passIdx),
                              std::forward_as_tuple(width,
                                                    height,
                                                    numPixelChannels,
                                                    numPixelSamples,
                                                    std::move(pixels),
                                                    std::move(rowIdsA),
                                                    std::move(rowIdsB),
                                                    std::move(tableIds)));

  CHECK(rtn.second);
}

void RawRenderData::addAccumulationRenderPass(const int passIdx,
                                              const int passWidth,
                                              const int passHeight,
                                              const int dataWidth,
                                              const int dataHeight,
                                              const int dataDepth,
                                              const std::vector<uint32_t>& inAccumData,
                                              const IdBufferTuple& idBuffers) {
  CHECK(passData.find(passIdx) == passData.end())
      << "Pass index " << passIdx << " already exists.";
  CHECK(passWidth == width && passHeight == height);
  passData.emplace(
      std::piecewise_construct,
      std::forward_as_tuple(passIdx),
      std::forward_as_tuple(
          width, height, dataWidth, dataHeight, dataDepth, inAccumData, idBuffers));
}

void RawRenderData::addCompressedAccumulationRenderPass(const int passIdx,
                                                        const int passWidth,
                                                        const int passHeight,
                                                        std::vector<uint8_t>&& accumData,
                                                        std::vector<uint8_t>&& rowIdsA,
                                                        std::vector<uint8_t>&& rowIdsB,
                                                        std::vector<uint8_t>&& tableIds) {
  CHECK(passData.find(passIdx) == passData.end())
      << "Pass index " << passIdx << " already exists.";
  CHECK(passWidth == width && passHeight == height);

  auto rtn = passData.emplace(std::piecewise_construct,
                              std::forward_as_tuple(passIdx),
                              std::forward_as_tuple(width,
                                                    height,
                                                    std::move(accumData),
                                                    std::move(rowIdsA),
                                                    std::move(rowIdsB),
                                                    std::move(tableIds)));

  CHECK(rtn.second);
}

size_t RawRenderData::getTotalCompressedBytes() const {
  size_t numBytes = 0;
  for (auto& itr : passData) {
    numBytes += itr.second.getCompressedBytes();
  }
  return numBytes;
}

}  // namespace QueryRenderer
