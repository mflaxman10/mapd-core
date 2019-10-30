#include "QueryRenderer/Interface/Distributed/RawRenderPassData.h"

#include <cstring>

#include "Shared/Compressor.h"
#include "Shared/Logger.h"

#define LOG_COMPRESSOR_TIMES_AND_RATIO 0

#if LOG_COMPRESSOR_TIMES_AND_RATIO
#include <Shared/measure.h>
#endif

namespace QueryRenderer {

RawPassData::RawPassData(const int width,
                         const int height,
                         const int numPixelChannels,
                         const int numPixelSamples,
                         const std::shared_ptr<unsigned char>& inPixels,
                         const IdBufferTuple& inIdBuffers)
    : numPixelChannels(numPixelChannels), numPixelSamples(numPixelSamples) {
  const auto numPixels = width * height * numPixelChannels * numPixelSamples;

  const auto pixelBytes = numPixels * sizeof(unsigned char);
  pixels.resize(pixelBytes);
  const auto compressor = BloscCompressor::getCompressor();
#if LOG_COMPRESSOR_TIMES_AND_RATIO
  float ratio;
  const auto time_to_compress = measure<>::execution([&]() {
#endif
    const auto updated_len = compressor->compressOrMemcpy(
        (uint8_t*)inPixels.get(), (uint8_t*)&pixels[0], pixelBytes, 0);
    pixels.resize(updated_len);
#if LOG_COMPRESSOR_TIMES_AND_RATIO
    ratio = (float)updated_len / (float)pixelBytes;
  });
  LOG(INFO) << "Compress Pixels: " << time_to_compress << "ms, Ratio " << ratio;
#endif
  _initIdData(width, height, inIdBuffers);
}

RawPassData::RawPassData(const int width,
                         const int height,
                         const int dataWidth,
                         const int dataHeight,
                         const int dataDepth,
                         const std::vector<uint32_t>& inAccumData,
                         const IdBufferTuple& inIdBuffers)
    : numPixelChannels(0), numPixelSamples(0) {
  const auto numIds = width * height * dataDepth;
  const auto fullBytes = numIds * sizeof(uint32_t);
  accumData.resize(fullBytes);
  auto rawInData = &inAccumData[0];

  if (width < dataWidth || height < dataHeight) {
    // have to compensate for extra pixels for each scanline
    // NOTE: This assumes the input inAccumData is unused after this function.
    // TODO(croot): std::move the inAccumData so the API is cleaner.
    for (int z = 0, srcidx = 0, dstidx = 0; z < dataDepth;
         ++z, srcidx = dataWidth * dataHeight * z) {
      for (int i = 0; i < height; ++i, srcidx += dataWidth, dstidx += width) {
        std::memmove((void*)&rawInData[dstidx],
                     (void*)&rawInData[srcidx],
                     width * sizeof(uint32_t));
      }
    }
  }

  const auto compressor = BloscCompressor::getCompressor();
  auto updated_len =
      compressor->compressOrMemcpy((uint8_t*)rawInData, &accumData[0], fullBytes, 0);

  accumData.resize(updated_len);

  _initIdData(width, height, inIdBuffers);
}

void RawPassData::_initIdData(const int width,
                              const int height,
                              const IdBufferTuple& inIdBuffers) {
  const auto numId = width * height;
  const auto idBytes = numId * sizeof(uint32_t);
  const auto compressor = BloscCompressor::getCompressor();
  auto in_row_ids_a = std::get<0>(inIdBuffers).get();
  auto in_row_ids_b = std::get<1>(inIdBuffers).get();
  auto in_table_ids = std::get<2>(inIdBuffers).get();
  if (in_row_ids_a) {
    rowIdsA.resize(idBytes);
    const auto compressedRowIdA_len =
        compressor->compressOrMemcpy((uint8_t*)in_row_ids_a, &rowIdsA[0], idBytes, 0);
    rowIdsA.resize(compressedRowIdA_len);

    tableIds.resize(idBytes);
    const auto compressedTableId_len =
        compressor->compressOrMemcpy((uint8_t*)in_table_ids, &tableIds[0], idBytes, 0);
    tableIds.resize(compressedTableId_len);

    if (in_row_ids_b) {
      rowIdsB.resize(idBytes);
      const auto compressedRowIdsB_len =
          compressor->compressOrMemcpy((uint8_t*)in_row_ids_b, &rowIdsB[0], idBytes, 0);
      rowIdsB.resize(compressedRowIdsB_len);
    } else {
      rowIdsB.clear();
    }
  } else {
    rowIdsA.clear();
    rowIdsB.clear();
    tableIds.clear();
  }
}

std::unique_ptr<unsigned char[]> RawPassData::getUncompressedPixels(
    const int width,
    const int height) const {
  std::unique_ptr<unsigned char[]> data;

  if (!pixels.empty()) {
    const auto numPixels = width * height * numPixelChannels * numPixelSamples;
    const auto pixelBytes = numPixels * sizeof(unsigned char);
    data.reset(new unsigned char[numPixels]);
    auto obj_ptr = data.get();
    const auto compressor = BloscCompressor::getCompressor();
#if LOG_COMPRESSOR_TIMES_AND_RATIO
    const auto time_to_decompress = measure<>::execution([&]() {
#endif
      compressor->decompressOrMemcpy(
          (uint8_t*)&pixels[0], pixels.size(), (uint8_t*)&obj_ptr[0], pixelBytes);
#if LOG_COMPRESSOR_TIMES_AND_RATIO
    });
    LOG(INFO) << "Decompress Pixels: " << time_to_decompress << "ms";
#endif
  }

  return data;
}

std::unique_ptr<uint32_t[]> RawPassData::getUncompressedRowIdsA(const int width,
                                                                const int height) const {
  std::unique_ptr<uint32_t[]> data;

  if (!rowIdsA.empty()) {
    const auto pxsz = width * height;
    const auto px_bytesz = pxsz * sizeof(uint32_t);
    data.reset(new uint32_t[pxsz]);
    auto obj_ptr = data.get();
    const auto compressor = BloscCompressor::getCompressor();
    compressor->decompressOrMemcpy(
        (uint8_t*)&rowIdsA[0], rowIdsA.size(), (uint8_t*)&obj_ptr[0], px_bytesz);
  }

  return data;
}

std::unique_ptr<uint32_t[]> RawPassData::getUncompressedRowIdsB(const int width,
                                                                const int height) const {
  std::unique_ptr<uint32_t[]> data;

  if (!rowIdsB.empty()) {
    const auto pxsz = width * height;
    const auto px_bytesz = pxsz * sizeof(uint32_t);
    data.reset(new uint32_t[pxsz]);
    auto obj_ptr = data.get();
    const auto compressor = BloscCompressor::getCompressor();
    compressor->decompressOrMemcpy(
        (uint8_t*)&rowIdsB[0], rowIdsB.size(), (uint8_t*)&obj_ptr[0], px_bytesz);
  }

  return data;
}

std::unique_ptr<int32_t[]> RawPassData::getUncompressedTableIds(const int width,
                                                                const int height) const {
  std::unique_ptr<int32_t[]> data;

  if (!tableIds.empty()) {
    const auto pxsz = width * height;
    const auto px_bytesz = pxsz * sizeof(int32_t);
    data.reset(new int32_t[pxsz]);
    auto obj_ptr = data.get();
    const auto compressor = BloscCompressor::getCompressor();
    compressor->decompressOrMemcpy(
        (uint8_t*)&tableIds[0], tableIds.size(), (uint8_t*)&obj_ptr[0], px_bytesz);
  }

  return data;
}

std::vector<uint32_t> RawPassData::getUncompressedAccumData(const int width,
                                                            const int height) const {
  std::vector<uint32_t> data;
  if (!accumData.empty()) {
    const auto compressor = BloscCompressor::getCompressor();
    // we don't know the depth of the accumulation data here, so we need to get the
    // decompressed size from the compressor
    size_t compressed_size, decompressed_size, block_size;
    compressor->getBloscBufferSizes(
        accumData.data(), &compressed_size, &decompressed_size, &block_size);
    if (compressed_size) {
      CHECK_EQ(compressed_size, accumData.size());
      CHECK_LT(compressed_size, decompressed_size);
      CHECK_EQ(decompressed_size % sizeof(uint32_t), 0u);
      data.resize(decompressed_size / sizeof(uint32_t));
      compressor->decompress(
          accumData.data(), reinterpret_cast<uint8_t*>(data.data()), decompressed_size);
    } else {
      CHECK_EQ(accumData.size() % sizeof(uint32_t), 0u);
      data.resize(accumData.size() / sizeof(uint32_t));
      std::memcpy(data.data(), accumData.data(), accumData.size());
    }
  }
  return data;
}

}  // namespace QueryRenderer
