#pragma once

#include <map>
#include <vector>

#include "QueryRenderer/Interface/Distributed/RawRenderPassData.h"
#include "QueryRenderer/Interface/RawBufferTypes.h"

namespace QueryRenderer {

struct RawRenderData {
  int32_t width;
  int32_t height;
  std::map<int, RawPassData> raw_pass_data;

  RawRenderData() : width(0), height(0) {}
  explicit RawRenderData(const int32_t width, const int32_t height)
      : width(width), height(height) {}

  bool isEmpty() const;

  void addEmptyRenderPass(const int pass_idx,
                          const int32_t pass_width,
                          const int32_t pass_height);

  void addColorRenderPass(const int pass_idx,
                          const int32_t pass_width,
                          const int32_t pass_height,
                          const int num_pixel_channels,
                          const int num_pixel_samples,
                          const std::shared_ptr<unsigned char>& pixels,
                          const IdBufferTuple& id_buffers);

  void addCompressedColorRenderPass(const int pass_idx,
                                    const int32_t pass_width,
                                    const int32_t pass_height,
                                    const int num_pixel_channels,
                                    const int num_pixel_samples,
                                    std::vector<uint8_t>&& pixels,
                                    std::vector<uint8_t>&& rowids_a,
                                    std::vector<uint8_t>&& rowids_b,
                                    std::vector<uint8_t>&& table_ids);

  void addAccumulationRenderPass(const int pass_idx,
                                 const int32_t pass_width,
                                 const int32_t pass_height,
                                 const int32_t data_width,
                                 const int32_t data_height,
                                 const int32_t data_depth,
                                 const std::vector<uint32_t>& accum_data,
                                 const IdBufferTuple& id_buffers);

  void addCompressedAccumulationRenderPass(const int pass_idx,
                                           const int32_t pass_width,
                                           const int32_t pass_height,
                                           const int32_t pass_depth,
                                           std::vector<uint8_t>&& accum_data,
                                           std::vector<uint8_t>&& rowids_a,
                                           std::vector<uint8_t>&& rowids_b,
                                           std::vector<uint8_t>&& table_ids);

  size_t getTotalCompressedBytes() const;
};

}  // namespace QueryRenderer
