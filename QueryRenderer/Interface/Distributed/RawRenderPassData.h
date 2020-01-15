#pragma once

#include <cstdint>
#include <memory>
#include <vector>

#include "QueryRenderer/Interface/RawBufferTypes.h"

namespace QueryRenderer {

struct RawPassData {
  int num_pixel_channels;
  int num_pixel_samples;
  std::vector<uint8_t> pixels;
  std::vector<uint8_t> accum_data;
  std::vector<uint8_t> rowids_a;
  std::vector<uint8_t> rowids_b;
  std::vector<uint8_t> table_ids;
  int32_t accum_depth;

  explicit RawPassData(const int32_t width, const int32_t height)
      : num_pixel_channels(0), num_pixel_samples(0), accum_depth(0) {}

  explicit RawPassData(const int32_t width,
                       const int32_t height,
                       const int in_num_pixel_channels,
                       const int in_num_pixel_samples,
                       const std::shared_ptr<unsigned char>& in_pixels,
                       const IdBufferTuple& in_id_buffers);

  explicit RawPassData(const int32_t width,
                       const int32_t height,
                       const int in_num_pixel_channels,
                       const int in_num_pixel_samples,
                       const std::vector<uint8_t>&& in_pixels,
                       const std::vector<uint8_t>&& in_rowids_a,
                       const std::vector<uint8_t>&& in_rowids_b,
                       const std::vector<uint8_t>&& in_table_ids)
      : num_pixel_channels(in_num_pixel_channels)
      , num_pixel_samples(in_num_pixel_samples)
      , pixels(std::move(in_pixels))
      , rowids_a(std::move(in_rowids_a))
      , rowids_b(std::move(in_rowids_b))
      , table_ids(std::move(in_table_ids))
      , accum_depth(0) {}

  explicit RawPassData(const int32_t width,
                       const int32_t height,
                       const int32_t data_width,
                       const int32_t data_height,
                       const int32_t data_depth,
                       const std::vector<uint32_t>& in_accum_data,
                       const IdBufferTuple& in_id_buffers);

  explicit RawPassData(const int32_t width,
                       const int32_t height,
                       const int32_t in_accum_depth,
                       const std::vector<uint8_t>&& in_accum_data,
                       const std::vector<uint8_t>&& in_rowids_a,
                       const std::vector<uint8_t>&& in_rowids_b,
                       const std::vector<uint8_t>&& in_table_ids)
      : num_pixel_channels(0)
      , num_pixel_samples(0)
      , accum_data(std::move(in_accum_data))
      , rowids_a(std::move(in_rowids_a))
      , rowids_b(std::move(in_rowids_b))
      , table_ids(std::move(in_table_ids))
      , accum_depth(in_accum_depth) {}

  bool isEmpty() const { return pixels.size() == 0 && accum_data.size() == 0; }
  bool isAccumulationLayer() const { return accum_data.size() > 0; }

  std::unique_ptr<unsigned char[]> getUncompressedPixels(const int32_t width,
                                                         const int32_t height) const;
  std::unique_ptr<uint32_t[]> getUncompressedRowIdsA(const int32_t width,
                                                     const int32_t height) const;
  std::unique_ptr<uint32_t[]> getUncompressedRowIdsB(const int32_t width,
                                                     const int32_t height) const;
  std::unique_ptr<int32_t[]> getUncompressedTableIds(const int32_t width,
                                                     const int32_t height) const;
  std::vector<uint32_t> getUncompressedAccumData(const int32_t width,
                                                 const int32_t height) const;

  size_t getCompressedBytes() const {
    return (pixels.size() + rowids_a.size() + rowids_b.size() + table_ids.size() +
            accum_data.size()) *
           sizeof(uint8_t);
  }

 private:
  void _initIdData(const int32_t width,
                   const int32_t height,
                   const IdBufferTuple& in_id_buffers);
};

}  // namespace QueryRenderer
