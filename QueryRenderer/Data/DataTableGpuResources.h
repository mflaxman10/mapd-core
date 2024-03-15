#pragma once

#include "QueryRenderer/Data/BaseDataTableGpuResources.h"

#include "QueryRenderer/Data/Types.h"
#include "QueryRenderer/Interface/RenderQueryExecuteData.h"
#include "QueryRenderer/PerGpuData.h"

namespace QueryRenderer {

//
// class DataTablePerGpuData
//
// TODO(scb): rename to RowDataTablePerGpuData
class DataTablePerGpuData : public BasePerGpuData {
 public:
  QueryVertexBufferShPtr vbo;

  explicit DataTablePerGpuData(RootPerGpuData& root_data, QueryVertexBufferShPtr vbo)
      : BasePerGpuData(root_data), vbo(vbo) {}

  ~DataTablePerGpuData() override = default;
};

//
// class DataTableGpuResources
//
// GpuResources for unmodified row based result sets
// Used by point style renders
//
// TODO(scb): rename to RowDataTableGpuResources
class DataTableGpuResources : public BaseDataTableGpuResources<DataTablePerGpuData> {
 public:
  explicit DataTableGpuResources(DataInputFormat input_format)
      : BaseDataTableGpuResources(), input_format_{input_format} {}
  ~DataTableGpuResources() override = default;

  // Local methods
  void initGpuResourcesFromBuffers(const GlobalRenderContext& global_ctx,
                                   const QueryDataLayoutShPtr& layout);

  bool hasLayouts() const;
  QueryDataLayoutShPtr getDataLayout() const;

  bool updateOffsetBytesMap(const QueryDataLayoutShPtr& data_layout);
  void clearOffsetBytesMap();

 private:
  DataInputFormat input_format_;
  std::map<GpuId, size_t> curr_buf_offset_bytes_;
};

}  // namespace QueryRenderer
