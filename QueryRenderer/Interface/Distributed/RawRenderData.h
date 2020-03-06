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
                          const std::vector<std::byte>& pixels,
                          const IdBufferTuple& id_buffers);

  void addCompressedColorRenderPass(const int pass_idx,
                                    const int32_t pass_width,
                                    const int32_t pass_height,
                                    const int num_pixel_channels,
                                    const int num_pixel_samples,
                                    std::vector<std::byte>&& pixels,
                                    std::vector<std::byte>&& rowids_a,
                                    std::vector<std::byte>&& rowids_b,
                                    std::vector<std::byte>&& table_ids);

  void addAccumulationRenderPass(const int pass_idx,
                                 const int32_t pass_width,
                                 const int32_t pass_height,
                                 const int32_t data_width,
                                 const int32_t data_height,
                                 const int32_t data_depth,
                                 const AccumDataVector& accum_data,
                                 const IdBufferTuple& id_buffers);

  void addCompressedAccumulationRenderPass(const int pass_idx,
                                           const int32_t pass_width,
                                           const int32_t pass_height,
                                           const int32_t pass_depth,
                                           std::vector<std::byte>&& accum_data,
                                           std::vector<std::byte>&& rowids_a,
                                           std::vector<std::byte>&& rowids_b,
                                           std::vector<std::byte>&& table_ids);

  size_t getTotalCompressedBytes() const;
};

}  // namespace QueryRenderer
