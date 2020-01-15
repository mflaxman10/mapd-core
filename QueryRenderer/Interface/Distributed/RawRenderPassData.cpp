#include "QueryRenderer/Interface/Distributed/RawRenderPassData.h"

#include <cstring>

#include "Shared/Compressor.h"
#include "Shared/Logger.h"

#define LOG_COMPRESSOR_TIMES_AND_RATIO 0

#if LOG_COMPRESSOR_TIMES_AND_RATIO
#include <Shared/measure.h>
#endif

namespace QueryRenderer {

RawPassData::RawPassData(const int32_t width,
                         const int32_t height,
                         const int in_num_pixel_channels,
                         const int in_num_pixel_samples,
                         const std::shared_ptr<unsigned char>& in_pixels,
                         const IdBufferTuple& in_id_buffers)
    : num_pixel_channels(in_num_pixel_channels)
    , num_pixel_samples(in_num_pixel_samples)
    , accum_depth(0) {
  const auto num_pixels = width * height * in_num_pixel_channels * in_num_pixel_samples;

  const auto pixel_bytes = num_pixels * sizeof(unsigned char);
  pixels.resize(pixel_bytes);
  const auto compressor = BloscCompressor::getCompressor();
#if LOG_COMPRESSOR_TIMES_AND_RATIO
  float ratio;
  const auto time_to_compress = measure<>::execution([&]() {
#endif
    const auto updated_len = compressor->compressOrMemcpy(
        (uint8_t*)in_pixels.get(), (uint8_t*)&pixels[0], pixel_bytes, 0);
    pixels.resize(updated_len);
#if LOG_COMPRESSOR_TIMES_AND_RATIO
    ratio = (float)updated_len / (float)pixel_bytes;
  });
  LOG(INFO) << "Compress Pixels: " << time_to_compress << "ms, Ratio " << ratio;
#endif
  _initIdData(width, height, in_id_buffers);
}

RawPassData::RawPassData(const int32_t width,
                         const int32_t height,
                         const int32_t data_width,
                         const int32_t data_height,
                         const int32_t data_depth,
                         const std::vector<uint32_t>& in_accum_data,
                         const IdBufferTuple& in_id_buffers)
    : num_pixel_channels(0), num_pixel_samples(0), accum_depth(data_depth) {
  const auto num_ids = width * height * data_depth;
  const auto full_bytes = num_ids * sizeof(uint32_t);
  accum_data.resize(full_bytes);
  auto raw_in_data = &in_accum_data[0];

  if (width < data_width || height < data_height) {
    // have to compensate for extra pixels for each scanline
    // NOTE: This assumes the input in_accum_data is unused after this function.
    // TODO(croot): std::move the in_accum_data so the API is cleaner.
    for (int32_t z = 0, srcidx = 0, dstidx = 0; z < data_depth;
         ++z, srcidx = data_width * data_height * z) {
      for (int32_t i = 0; i < height; ++i, srcidx += data_width, dstidx += width) {
        std::memmove((void*)&raw_in_data[dstidx],
                     (void*)&raw_in_data[srcidx],
                     width * sizeof(uint32_t));
      }
    }
  }

  const auto compressor = BloscCompressor::getCompressor();
  auto updated_len =
      compressor->compressOrMemcpy((uint8_t*)raw_in_data, &accum_data[0], full_bytes, 0);

  accum_data.resize(updated_len);

  _initIdData(width, height, in_id_buffers);
}

void RawPassData::_initIdData(const int32_t width,
                              const int32_t height,
                              const IdBufferTuple& in_id_buffers) {
  const auto num_ids = width * height;
  const auto id_bytes = num_ids * sizeof(uint32_t);
  const auto compressor = BloscCompressor::getCompressor();
  auto in_row_ids_a = std::get<0>(in_id_buffers).get();
  auto in_row_ids_b = std::get<1>(in_id_buffers).get();
  auto in_table_ids = std::get<2>(in_id_buffers).get();
  if (in_row_ids_a) {
    rowids_a.resize(id_bytes);
    const auto compressedRowIdA_len =
        compressor->compressOrMemcpy((uint8_t*)in_row_ids_a, &rowids_a[0], id_bytes, 0);
    rowids_a.resize(compressedRowIdA_len);

    table_ids.resize(id_bytes);
    const auto compressedTableId_len =
        compressor->compressOrMemcpy((uint8_t*)in_table_ids, &table_ids[0], id_bytes, 0);
    table_ids.resize(compressedTableId_len);

    if (in_row_ids_b) {
      rowids_b.resize(id_bytes);
      const auto compressedRowIdsB_len =
          compressor->compressOrMemcpy((uint8_t*)in_row_ids_b, &rowids_b[0], id_bytes, 0);
      rowids_b.resize(compressedRowIdsB_len);
    } else {
      rowids_b.clear();
    }
  } else {
    rowids_a.clear();
    rowids_b.clear();
    table_ids.clear();
  }
}

std::unique_ptr<unsigned char[]> RawPassData::getUncompressedPixels(
    const int32_t width,
    const int32_t height) const {
  std::unique_ptr<unsigned char[]> data;

  if (!pixels.empty()) {
    const auto num_pixels = width * height * num_pixel_channels * num_pixel_samples;
    const auto pixel_bytes = num_pixels * sizeof(unsigned char);
    data.reset(new unsigned char[num_pixels]);
    auto obj_ptr = data.get();
    const auto compressor = BloscCompressor::getCompressor();
#if LOG_COMPRESSOR_TIMES_AND_RATIO
    const auto time_to_decompress = measure<>::execution([&]() {
#endif
      compressor->decompressOrMemcpy(
          (uint8_t*)&pixels[0], pixels.size(), (uint8_t*)&obj_ptr[0], pixel_bytes);
#if LOG_COMPRESSOR_TIMES_AND_RATIO
    });
    LOG(INFO) << "Decompress Pixels: " << time_to_decompress << "ms";
#endif
  }

  return data;
}

std::unique_ptr<uint32_t[]> RawPassData::getUncompressedRowIdsA(
    const int32_t width,
    const int32_t height) const {
  std::unique_ptr<uint32_t[]> data;

  if (!rowids_a.empty()) {
    const auto pxsz = width * height;
    const auto px_bytesz = pxsz * sizeof(uint32_t);
    data.reset(new uint32_t[pxsz]);
    auto obj_ptr = data.get();
    const auto compressor = BloscCompressor::getCompressor();
    compressor->decompressOrMemcpy(
        (uint8_t*)&rowids_a[0], rowids_a.size(), (uint8_t*)&obj_ptr[0], px_bytesz);
  }

  return data;
}

std::unique_ptr<uint32_t[]> RawPassData::getUncompressedRowIdsB(
    const int32_t width,
    const int32_t height) const {
  std::unique_ptr<uint32_t[]> data;

  if (!rowids_b.empty()) {
    const auto pxsz = width * height;
    const auto px_bytesz = pxsz * sizeof(uint32_t);
    data.reset(new uint32_t[pxsz]);
    auto obj_ptr = data.get();
    const auto compressor = BloscCompressor::getCompressor();
    compressor->decompressOrMemcpy(
        (uint8_t*)&rowids_b[0], rowids_b.size(), (uint8_t*)&obj_ptr[0], px_bytesz);
  }

  return data;
}

std::unique_ptr<int32_t[]> RawPassData::getUncompressedTableIds(
    const int32_t width,
    const int32_t height) const {
  std::unique_ptr<int32_t[]> data;

  if (!table_ids.empty()) {
    const auto pxsz = width * height;
    const auto px_bytesz = pxsz * sizeof(int32_t);
    data.reset(new int32_t[pxsz]);
    auto obj_ptr = data.get();
    const auto compressor = BloscCompressor::getCompressor();
    compressor->decompressOrMemcpy(
        (uint8_t*)&table_ids[0], table_ids.size(), (uint8_t*)&obj_ptr[0], px_bytesz);
  }

  return data;
}

std::vector<uint32_t> RawPassData::getUncompressedAccumData(const int32_t width,
                                                            const int32_t height) const {
  std::vector<uint32_t> data;
  if (!accum_data.empty()) {
    const auto compressor = BloscCompressor::getCompressor();
    // we don't know the depth of the accumulation data here, so we need to get the
    // decompressed size from the compressor
    size_t compressed_size{0}, decompressed_size{0}, block_size{0};
    compressor->getBloscBufferSizes(
        accum_data.data(), &compressed_size, &decompressed_size, &block_size);
    if (compressed_size) {
      CHECK_EQ(compressed_size, accum_data.size());
      CHECK_LT(compressed_size, decompressed_size);
      CHECK_EQ(decompressed_size % sizeof(uint32_t), 0u);
      data.resize(decompressed_size / sizeof(uint32_t));
      compressor->decompress(
          accum_data.data(), reinterpret_cast<uint8_t*>(data.data()), decompressed_size);
    } else {
      CHECK_EQ(accum_data.size() % sizeof(uint32_t), 0u);
      data.resize(accum_data.size() / sizeof(uint32_t));
      std::memcpy(data.data(), accum_data.data(), accum_data.size());
    }
  }
  return data;
}

}  // namespace QueryRenderer
