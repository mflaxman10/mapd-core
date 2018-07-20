#include "RenderQueryExecuteTypes.h"

#ifdef HAVE_BLOSC
#include <blosc.h>
#endif

#include <Shared/measure.h>

namespace QueryRenderer {

RawPassData::RawPassData(const int width,
                         const int height,
                         const int numChannels,
                         const std::shared_ptr<unsigned char>& inPixels,
                         const std::shared_ptr<uint32_t>& inRowIdsA,
                         const std::shared_ptr<uint32_t>& inRowIdsB,
                         const std::shared_ptr<int32_t>& inTableIds)
    : numChannels(numChannels) {
  auto pxsz = width * height * numChannels * sizeof(unsigned char);

#ifdef HAVE_BLOSC
  blosc_set_nthreads(numCompressThreads);  // how many threads?
  auto rcode = blosc_set_compressor(BLOSC_ZSTD_COMPNAME);
  RUNTIME_EX_ASSERT(
      rcode >= 0, "Cannot compress pixel data using " + std::string(BLOSC_ZSTD_COMPNAME));

  std::vector<uint8_t> tmppixels(pxsz);

  auto newsz = blosc_compress(
      5, 1, sizeof(unsigned char), pxsz, inPixels.get(), &tmppixels[0], pxsz);
  RUNTIME_EX_ASSERT(
      newsz >= 0,
      "Error compressing pixel data with blosc. Error code: " + std::to_string(newsz));
  pixels.resize(newsz);
  std::memcpy(&pixels[0], &tmppixels[0], newsz);

#else
  pixels.resize(width * height * numChannels);
  std::memcpy(&pixels[0], inPixels.get(), pxsz);
#endif

  _initIdData(width, height, inRowIdsA, inRowIdsB, inTableIds);
}

RawPassData::RawPassData(const int width,
                         const int height,
                         const int dataWidth,
                         const int dataHeight,
                         const int dataDepth,
                         const std::vector<uint32_t>& inAccumData,
                         const std::shared_ptr<uint32_t>& inRowIdsA,
                         const std::shared_ptr<uint32_t>& inRowIdsB,
                         const std::shared_ptr<int32_t>& inTableIds)
    : numChannels(0) {
  auto fullBytes = width * height * dataDepth * sizeof(uint32_t);
  accumData.resize(fullBytes);
  auto rawData = &accumData[0];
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

#ifdef HAVE_BLOSC
  blosc_set_nthreads(numCompressThreads);  // how many threads?
  auto rcode = blosc_set_compressor(BLOSC_ZSTD_COMPNAME);
  RUNTIME_EX_ASSERT(
      rcode >= 0, "Cannot compress pixel data using " + std::string(BLOSC_ZSTD_COMPNAME));

  auto newsz =
      blosc_compress(5, 1, sizeof(uint32_t), fullBytes, rawInData, rawData, fullBytes);
  RUNTIME_EX_ASSERT(
      newsz >= 0,
      "Error compressing pixel data with blosc. Error code: " + std::to_string(newsz));
  accumData.resize(newsz);
  accumData.shrink_to_fit();
#else
  std::memcpy(rawData, rawInData, fullBytes);
#endif

  _initIdData(width, height, inRowIdsA, inRowIdsB, inTableIds);
}

void RawPassData::_initIdData(const int width,
                              const int height,
                              const std::shared_ptr<uint32_t>& inRowIdsA,
                              const std::shared_ptr<uint32_t>& inRowIdsB,
                              const std::shared_ptr<int32_t>& inTableIds) {
  auto idsz = width * height * sizeof(int32_t);
  if (inRowIdsA) {
#ifdef HAVE_BLOSC
    std::vector<uint8_t> tmprowIdsA(idsz);
    std::vector<uint8_t> tmptableIds(idsz);
    auto newsz = blosc_compress(
        5, 1, sizeof(uint32_t), idsz, inRowIdsA.get(), &tmprowIdsA[0], idsz);
    RUNTIME_EX_ASSERT(newsz >= 0,
                      "Error compressing id1A pixel data with blosc. Error code: " +
                          std::to_string(newsz));
    rowIdsA.resize(newsz);
    std::memcpy(&rowIdsA[0], &tmprowIdsA[0], newsz);

    newsz = blosc_compress(
        5, 1, sizeof(int32_t), idsz, inTableIds.get(), &tmptableIds[0], idsz);
    RUNTIME_EX_ASSERT(newsz >= 0,
                      "Error compressing id1B pixel data with blosc. Error code: " +
                          std::to_string(newsz));
    tableIds.resize(newsz);
    std::memcpy(&tableIds[0], &tmptableIds[0], newsz);
#else
    rowIdsA.resize(width * height * 4);
    tableIds.resize(width * height * 4);
    std::memcpy(&rowIdsA[0], inRowIdsA.get(), idsz);
    std::memcpy(&tableIds[0], inTableIds.get(), idsz);
#endif

    if (inRowIdsB) {
#ifdef HAVE_BLOSC
      std::vector<uint8_t> tmprowIdsB(idsz);
      newsz = blosc_compress(
          5, 1, sizeof(uint32_t), idsz, inRowIdsB.get(), &tmprowIdsB[0], idsz);
      RUNTIME_EX_ASSERT(newsz >= 0,
                        "Error compressing id1B pixel data with blosc. Error code: " +
                            std::to_string(newsz));
      rowIdsB.resize(newsz);
      std::memcpy(&rowIdsB[0], &tmprowIdsB[0], newsz);
#else
      rowIdsB.resize(width * height * 4);
      std::memcpy(&rowIdsB[0], inRowIdsB.get(), idsz);
#endif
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
    const auto pxsz = width * height * numChannels;
    const auto px_bytesz = pxsz * sizeof(unsigned char);
    data.reset(new unsigned char[pxsz]);

#ifdef HAVE_BLOSC
    blosc_set_nthreads(numCompressThreads);
    blosc_decompress(&pixels[0], data.get(), px_bytesz);
#else
    std::memcpy(data.get(), &pixels[0], px_bytesz);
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

#ifdef HAVE_BLOSC
    blosc_set_nthreads(numCompressThreads);
    blosc_decompress(&rowIdsA[0], data.get(), px_bytesz);
#else
    std::memcpy(data.get(), &rowIdsA[0], px_bytesz);
#endif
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

#ifdef HAVE_BLOSC
    blosc_set_nthreads(numCompressThreads);
    blosc_decompress(&rowIdsB[0], data.get(), px_bytesz);
#else
    std::memcpy(data.get(), &rowIdsB[0], px_bytesz);
#endif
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

#ifdef HAVE_BLOSC
    blosc_set_nthreads(numCompressThreads);
    blosc_decompress(&tableIds[0], data.get(), px_bytesz);
#else
    std::memcpy(data.get(), &tableIds[0], px_bytesz);
#endif
  }

  return data;
}

std::vector<uint32_t> RawPassData::getUncompressedAccumData(const int width,
                                                            const int height) const {
  std::vector<uint32_t> data;

  if (!accumData.empty()) {
    auto accumLayerSz = width * height * sizeof(uint32_t);
#ifdef HAVE_BLOSC
    blosc_set_nthreads(numCompressThreads);

    size_t numBytesCompressed, numBytesUncompressed, blockSize;
    blosc_cbuffer_sizes(
        &accumData[0], &numBytesUncompressed, &numBytesCompressed, &blockSize);

    CHECK(numBytesUncompressed % accumLayerSz == 0);
    CHECK(numBytesUncompressed % sizeof(uint32_t) == 0);
    data.resize(numBytesUncompressed / sizeof(uint32_t));
    blosc_decompress(&accumData[0], &data[0], numBytesUncompressed);
#else
    CHECK(accumData.size() % accumLayerSz == 0);
    auto depth = accumData.size() / accumLayerSz;
    data.resize(width * height * depth);
    std::memcpy(&data[0], &accumData[0], accumData.size());
#endif
  }

  return data;
}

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
                                       const int numChannels,
                                       const std::shared_ptr<unsigned char>& inPixels,
                                       const std::shared_ptr<uint32_t>& inRowIdsA,
                                       const std::shared_ptr<uint32_t>& inRowIdsB,
                                       const std::shared_ptr<int32_t>& inTableIds) {
  CHECK(passData.find(passIdx) == passData.end())
      << "Pass index " << passIdx << " already exists.";
  CHECK(passWidth == width && passHeight == height);
  passData.emplace(
      std::piecewise_construct,
      std::forward_as_tuple(passIdx),
      std::forward_as_tuple(
          width, height, numChannels, inPixels, inRowIdsA, inRowIdsB, inTableIds));
}

void RawRenderData::addCompressedColorRenderPass(const int passIdx,
                                                 const int passWidth,
                                                 const int passHeight,
                                                 const int numChannels,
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
                                                    numChannels,
                                                    std::move(pixels),
                                                    std::move(rowIdsA),
                                                    std::move(rowIdsB),
                                                    std::move(tableIds)));

  CHECK(rtn.second);
}

void RawRenderData::addAccumulationRenderPass(
    const int passIdx,
    const int passWidth,
    const int passHeight,
    const int dataWidth,
    const int dataHeight,
    const int dataDepth,
    const std::vector<uint32_t>& inAccumData,
    const std::shared_ptr<uint32_t>& inRowIdsA,
    const std::shared_ptr<uint32_t>& inRowIdsB,
    const std::shared_ptr<int32_t>& inTableIds) {
  CHECK(passData.find(passIdx) == passData.end())
      << "Pass index " << passIdx << " already exists.";
  CHECK(passWidth == width && passHeight == height);
  passData.emplace(std::piecewise_construct,
                   std::forward_as_tuple(passIdx),
                   std::forward_as_tuple(width,
                                         height,
                                         dataWidth,
                                         dataHeight,
                                         dataDepth,
                                         inAccumData,
                                         inRowIdsA,
                                         inRowIdsB,
                                         inTableIds));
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

}  // namespace QueryRenderer
