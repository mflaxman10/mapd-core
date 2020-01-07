/*
 * Copyright 2017 MapD Technologies, Inc.
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#include "../../Descriptors/RelAlgExecutionDescriptor.h"
#include "../../Execute.h"
#include "../../JsonAccessors.h"

#ifdef HAVE_RENDERING
#include <QueryRenderer/Cache/LineMgr.h>
#include <QueryRenderer/Cache/PolyMgr.h>
#include <QueryRenderer/Data/Utils.h>
#include <QueryRenderer/QueryDataLayout.h>
#include <QueryRenderer/QueryRenderManager.h>
#include <QueryRenderer/Utils/CudaUtils.h>
#include <QueryRenderer/Utils/ProfUtils.h>
#include <QueryRenderer/Utils/RapidJSONUtils.h>

#include <GfxDriver/Resources/ShaderBlockLayout.h>

#include <Shared/geosupport.h>
#include <Shared/scope.h>
#include <Shared/thread_count.h>
#include <Utils/ChunkAccessorTable.h>
#include <numeric>

#ifdef HAVE_CUDA
#include "ThrustLines.h"
#include "ThrustPolygons.h"
#endif

namespace {

#define DISABLE_MULTI_THREADING 0
#define DEBUG_RENDER_POLYGONS 0

static const int DefaultNumBytesPerColumnType = 8;
static const size_t kMinRowCountWorthMultiThreading = 5000;
constexpr char kRowIdColumnName[] = "rowid";

int get_rowid_idx(const std::vector<TargetMetaInfo>& targets) {
  for (size_t i = 0; i < targets.size(); ++i) {
    if (targets[i].get_resname() == kRowIdColumnName) {
      const auto& col_ti = targets[i].get_type_info();
      CHECK_EQ(kBIGINT, col_ti.get_type());
      return i;
    }
  }
  return -1;
}

struct RenderDataQueryResult {
  std::shared_ptr<::QueryRenderer::QueryDataLayout> render_data_layout;
  std::vector<unsigned int> target_column_indices;
  std::unique_ptr<char[]> data;
  const size_t num_data_bytes;
  const size_t align_bytes;
};

// TODO(alex): We can cache this template based on the row shape.
RenderDataQueryResult getRenderDataTemplate(
    const std::vector<TargetMetaInfo>& targets_meta,
    const std::vector<std::shared_ptr<Analyzer::TargetEntry>>& targets,
    const std::vector<unsigned int>& target_column_indices,
    const std::unordered_set<unsigned int>& target_column_indices_to_ignore,
    const size_t entry_count,
    const int rowid_idx,
    const bool is_projection_query,
    const bool allocate_local_row_data_buffer,
    const size_t additional_col_count = 0) {
  // the overall stride of the SSBO
  size_t align_bytes = 0;

  // TODO(croot): optionally add the rowid column
  // adding the rowid column automatically if it doesn't exist
  if (rowid_idx < 0) {
    align_bytes += DefaultNumBytesPerColumnType;
  }

  std::vector<::QueryRenderer::QueryDataLayout::AliasInfo> attr_info;

  std::function<std::pair<int, int>(const int)> getTableIdColIdFunc = [](const int idx) {
    return std::make_pair(-1, -1);
  };
  if (targets.size()) {
    getTableIdColIdFunc = [&targets_meta, &targets](const int idx) {
      const auto& te = targets[idx];
      const auto alias = te->get_resname();
      CHECK_EQ(alias, targets_meta[idx].get_resname());
      return QueryRenderer::QueryDataLayout::get_tableid_colid_from_target_expr(
          te->get_expr());
    };
  }

  std::vector<unsigned int> output_target_column_indices;

  for (auto i : target_column_indices) {
    // ignore this one?
    if (target_column_indices_to_ignore.find(i) !=
        target_column_indices_to_ignore.end()) {
      continue;
    }

    // name
    const auto alias = targets_meta[i].get_resname();

    // type
    if (static_cast<int>(i) == rowid_idx && !is_projection_query) {
      // Adding the row index of the results as our rowid in these cases, not the rowid of
      // the primary table
      attr_info.emplace_back(alias, SQLTypeInfo(kBIGINT, true), -1, -1);
    } else {
      int table_id, col_id;
      std::tie(table_id, col_id) = getTableIdColIdFunc(i);
      attr_info.emplace_back(alias, targets_meta[i].get_type_info(), table_id, col_id);
    }

    // keep this one
    output_target_column_indices.push_back(i);

    // add it to the stride
    // TODO(croot): support smaller types. This is straight forward
    // to do in a non in-situ data case, but in the in situ case, it appears
    // that all data is encoded into 8-byte chunks. Keeping this consistent
    // in both cases for now.
    align_bytes += DefaultNumBytesPerColumnType;
  }

  if (rowid_idx < 0) {
    attr_info.emplace_back(kRowIdColumnName, SQLTypeInfo(kBIGINT, true), -1, -1);
  }

  // For some rendering queries, we may want to pad the returned result with additional
  // values (e.g. duplicate vertices at the beginning and end of each line segment for
  // line strip rendering). additional_col_count allows us to pad the data buffer with
  // additional columns.
  if (additional_col_count > 0) {
    align_bytes += additional_col_count * DefaultNumBytesPerColumnType;
  }

  size_t num_data_bytes = entry_count * align_bytes;

  // setting the rendering/rowid data. Tightly packed at the front of each row
  // with extra padding at end to align with alignBytes.
  std::unique_ptr<char[]> raw_data;
  if (allocate_local_row_data_buffer) {
    raw_data.reset(new char[num_data_bytes]);
    std::memset(raw_data.get(), 0, num_data_bytes);
  }

  return {std::shared_ptr<::QueryRenderer::QueryDataLayout>(
              new ::QueryRenderer::QueryDataLayout(
                  std::move(attr_info),
                  ::QueryRenderer::QueryDataLayout::LayoutType::INTERLEAVED,
                  ::QueryRenderer::QueryDataLayout::query_sql_type_to_render_type)),
          output_target_column_indices,
          std::move(raw_data),
          num_data_bytes,
          align_bytes};
}

struct LineVertexBufferVisitor : public boost::static_visitor<double> {
  double operator()(const float& f) const { return static_cast<double>(f); }
  double operator()(const double& d) const { return d; }
  double operator()(const int64_t& i) const { return static_cast<double>(i); }
  double operator()(const NullableString& n) const {
    throw std::runtime_error(
        "Cannot convert NullableString to line vertex buffer data. Possible column "
        "validation failure.");
    return 0;
  }
};

struct GeoLineVertexBufferVisitor
    : public boost::static_visitor<std::shared_ptr<std::vector<double>>> {
  std::shared_ptr<std::vector<double>> operator()(const GeoPointTargetValue& tv) const {
    return tv.coords;
  }
  std::shared_ptr<std::vector<double>> operator()(
      const GeoLineStringTargetValue& tv) const {
    return tv.coords;
  }
  std::shared_ptr<std::vector<double>> operator()(const GeoPolyTargetValue& tv) const {
    throw std::runtime_error(
        "Cannot convert GeoPolyTargetValue to line vertex buffer data. Possible column "
        "validation failure.");
    return nullptr;
  }
  std::shared_ptr<std::vector<double>> operator()(
      const GeoMultiPolyTargetValue& tv) const {
    throw std::runtime_error(
        "Cannot convert GeoMultiPolyTargetValue to line vertex buffer data. Possible "
        "column validation failure.");
    return nullptr;
  }
};

void setLineVertexBufferDataEntry(
    const std::shared_ptr<std::vector<double>>& vertexDataShPtr,
    const ::QueryRenderer::SqlQueryLineJSONParser::LineVertexDataTemplate&
        vertexDataTemplate,
    const std::vector<TargetValue>& row,
    const std::vector<TargetMetaInfo>& targets,
    const size_t num_duplicate_entries) {
  CHECK_EQ(row.size(), targets.size());

  auto DataFromTargetValue = [](const ScalarTargetValue* scalar_tv) {
    return boost::apply_visitor(LineVertexBufferVisitor(), *scalar_tv);
  };
  auto GeoDataFromTargetValue = [](const GeoTargetValue* geo_tv) {
    return boost::apply_visitor(GeoLineVertexBufferVisitor(), *geo_tv);
  };

  int ctr = num_duplicate_entries - 1;
  size_t offset = vertexDataShPtr->size();
  for (auto col_idx : vertexDataTemplate.target_column_indices) {
    const auto tv = row[col_idx];
    // TODO(adb): Use a top-level visitor for reading the TargetValue type
    const ScalarTargetValue* scalar_tv = boost::get<ScalarTargetValue>(&tv);
    if (scalar_tv) {
      vertexDataShPtr->push_back(DataFromTargetValue(scalar_tv));
      if (ctr == 0) {
        for (size_t i = 0; i < num_duplicate_entries; i++) {
          vertexDataShPtr->push_back((*vertexDataShPtr)[offset + i]);
        }
      }
      ctr--;
      continue;
    }
    const auto geo_tv = boost::get<GeoTargetValue>(&tv);
    if (geo_tv) {
      const auto geo_coords_arr_ptr = GeoDataFromTargetValue(geo_tv);
      CHECK(geo_coords_arr_ptr);
      for (size_t i = 0; i < geo_coords_arr_ptr->size(); i++) {
        vertexDataShPtr->push_back((*geo_coords_arr_ptr)[i]);
        if (ctr == 0) {
          for (size_t j = 0; j < num_duplicate_entries; j++) {
            vertexDataShPtr->push_back((*vertexDataShPtr)[offset + j]);
          }
        }
        ctr--;
      }
      continue;
    }
    const auto array_tv = boost::get<ArrayTargetValue>(&tv);
    if (array_tv) {
      CHECK(array_tv->is_initialized());
      const auto& scalar_tv_vector = array_tv->get();
      for (const ScalarTargetValue scalar_tv : scalar_tv_vector) {
        vertexDataShPtr->push_back(DataFromTargetValue(&scalar_tv));
        if (ctr == 0) {
          for (size_t i = 0; i < num_duplicate_entries; i++) {
            vertexDataShPtr->push_back((*vertexDataShPtr)[offset + i]);
          }
        }
        ctr--;
      }
    }
  }
  // Duplicate the last num_duplicate_vertices vertices (in reverse order)
  // only if we added any, and if we did, we must have added AT LEAST that many
  if (vertexDataShPtr->size() > offset) {
    CHECK_GE(vertexDataShPtr->size() - offset, num_duplicate_entries);
    for (size_t i = 0; i < num_duplicate_entries; i++) {
      vertexDataShPtr->push_back(*(vertexDataShPtr->end() - num_duplicate_entries));
    }
  }
}

struct RenderDataEntryFunctor : public boost::static_visitor<char*> {
  RenderDataEntryFunctor(bool use_executor_rowidx,
                         const size_t& resultrow_entry_idx,
                         char* dataptr)
      : use_executor_rowidx_(use_executor_rowidx)
      , resultrow_entry_idx_(resultrow_entry_idx)
      , dataptr_(dataptr) {}

  char* operator()(const int64_t& i) const {
    if (use_executor_rowidx_) {
      std::memcpy(dataptr_, &i, sizeof(int64_t));
      return dataptr_ + sizeof(int64_t);
    } else {
      std::memcpy(
          dataptr_, &resultrow_entry_idx_, sizeof(decltype(resultrow_entry_idx_)));
      return dataptr_ + sizeof(decltype(resultrow_entry_idx_));
    }
  }

  char* operator()(const float& f) const {
    double d = static_cast<double>(f);
    std::memcpy(dataptr_, &d, sizeof(double));
    return dataptr_ + sizeof(double);
  }

  char* operator()(const double& d) const {
    std::memcpy(dataptr_, &d, sizeof(double));
    return dataptr_ + sizeof(double);
  }

  char* operator()(const NullableString& n) const {
    throw std::runtime_error(
        "Unable to copy a NullableString into a vertex or uniform/ssbo buffer. Possible "
        "column type mismatch.");
    return dataptr_;
  }

  bool use_executor_rowidx_;
  const size_t resultrow_entry_idx_;
  char* dataptr_;
};

void setRenderDataEntry(RenderDataQueryResult& render_data,
                        const std::vector<TargetValue>& row,
                        const std::vector<TargetMetaInfo>& targets,
                        const size_t rowidx,
                        const size_t resultrow_entry_idx,
                        const int rowid_idx,
                        const size_t align_bytes,
                        const bool is_projection_query) {
  CHECK_EQ(row.size(), targets.size());
  auto startoffset = rowidx * align_bytes;
  auto offset = startoffset;

  auto dataptr = render_data.data.get() + offset;
  for (auto col_idx : render_data.target_column_indices) {
    const auto tv = row[col_idx];
    const auto scalar_tv = boost::get<ScalarTargetValue>(&tv);
    if (!scalar_tv) {
      // array value, ignore, write zero to SSBO
      const int64_t zero = 0L;
      std::memcpy(dataptr, &zero, sizeof(int64_t));
      dataptr += sizeof(int64_t);
      continue;
    }
    // TODO(croot): get attr offset per row from the layout
    // and use here
    bool use_resultrow_rowidx =
        static_cast<int>(col_idx) == rowid_idx && !is_projection_query;
    const auto renderDataEntryFunctor =
        RenderDataEntryFunctor(!use_resultrow_rowidx, resultrow_entry_idx, dataptr);
    dataptr = boost::apply_visitor(renderDataEntryFunctor, *scalar_tv);
  }

  if (rowid_idx < 0) {
    std::memcpy(dataptr, &resultrow_entry_idx, sizeof(decltype(resultrow_entry_idx)));
    dataptr += sizeof(decltype(resultrow_entry_idx));
  }

  CHECK(offset - startoffset <= align_bytes);
}

StringDictionaryProxy* getStringDictProxyForRendering(
    const std::string& dict_enc_str_col,
    const Executor* executor,
    const std::shared_ptr<RowSetMemoryOwner>& exec_row_set_mem_owner,
    const ::QueryRenderer::QueryDataLayout* query_data_layout,
    const ResultSet* results,
    const std::shared_ptr<RowSetMemoryOwner>& input_row_set_mem_owner) {
  CHECK(query_data_layout);
  if (!query_data_layout->isKnownAlias(dict_enc_str_col)) {
    throw std::runtime_error("Cannot find the column alias \"" + dict_enc_str_col +
                             "\" in the render data layout map. Cannot get string ids.");
  }

  const auto& aliasInfo = query_data_layout->getAliasInfo(dict_enc_str_col);
  if (!aliasInfo.typeInfo.is_string() ||
      aliasInfo.typeInfo.get_compression() != kENCODING_DICT) {
    throw std::runtime_error(
        "The column alias \"" + dict_enc_str_col +
        "\" is not a dictionary-encoded string column. Cannot get string ids.");
  }
  const int dict_id = aliasInfo.typeInfo.get_comp_param();

  std::shared_ptr<RowSetMemoryOwner> row_set_mem_owner_to_use;
  if (results) {
    row_set_mem_owner_to_use = results->getRowSetMemOwner();
  }

  if (!row_set_mem_owner_to_use) {
    row_set_mem_owner_to_use = exec_row_set_mem_owner;
  }

  if (!row_set_mem_owner_to_use) {
    row_set_mem_owner_to_use = input_row_set_mem_owner;
  }

  if (!row_set_mem_owner_to_use) {
    throw std::runtime_error(
        "A RowSetMemoryOwner object is not defined which is required to retrieve the "
        "string dictionary proxy. Cannot "
        "get string ids for column alias \"" +
        dict_enc_str_col + "\".");
  }

  StringDictionaryProxy* sdp(nullptr);
  if (!dict_id) {
    sdp = row_set_mem_owner_to_use->getLiteralStringDictProxy();
  } else {
    sdp = executor->getStringDictionaryProxy(dict_id, row_set_mem_owner_to_use, false);
  }

  if (!sdp) {
    throw std::runtime_error("The string dictionary for dictionary id " +
                             std::to_string(dict_id) +
                             " is undefined. Cannot get string ids for column alias \"" +
                             dict_enc_str_col + "\".");
  }

  return sdp;
}

}  // namespace

#endif  // HAVE_RENDERING

std::shared_ptr<ResultSet> Executor::renderPointsInSitu(RenderInfo* render_query_data) {
#ifdef HAVE_RENDERING
  // we should only get here if we have in-situ data ready
  CHECK(render_query_data && render_query_data->hasInSituData());

  // capture the lock acquistion time
  auto clock_begin = timer_start();
  std::lock_guard<std::mutex> lock(execute_mutex_);
  ScopeGuard restore_metainfo_cache = [this] { clearMetaInfoCache(); };
  int64_t queue_time_ms = timer_stop(clock_begin);

  clock_begin = timer_start();

  std::vector<::QueryRenderer::QueryDataLayout::AliasInfo> attr_info;
  attr_info.emplace_back("key", SQLTypeInfo(kBIGINT, true), -1, -1);
  for (const auto te : render_query_data->targets) {
    const auto alias = te->get_resname();
    int table_id = -1, col_id = -1;
    const auto target_expr = te->get_expr();
    const auto& type_info = target_expr->get_type_info();
    std::tie(table_id, col_id) =
        QueryRenderer::QueryDataLayout::get_tableid_colid_from_target_expr(target_expr);
    attr_info.emplace_back(alias, type_info, table_id, col_id);
  }

  // TODO(alex): make it more general, only works for projection queries
  std::shared_ptr<::QueryRenderer::QueryDataLayout> query_data_layout(
      new ::QueryRenderer::QueryDataLayout(
          std::move(attr_info),
          ::QueryRenderer::QueryDataLayout::LayoutType::INTERLEAVED,
          ::QueryRenderer::QueryDataLayout::query_sql_type_to_render_type,
          EMPTY_KEY_64));

  render_query_data->setQueryVboLayout(query_data_layout);

  // this code moved here from render_vega because it's specific to in-situ points
  if (!render_query_data->useCudaBuffers()) {
    // copy the render allocator buffer to the GPU
    // speculative support for multi-GPU non-CUDA in-situ points
    for (size_t i = 0; i < render_query_data->render_allocator_map_ptr->size(); ++i) {
      auto render_allocator =
          render_query_data->render_allocator_map_ptr->getRenderAllocator(i);
      // only GPUs that have data
      if (render_allocator->getAllocatedSize()) {
        auto ptr =
            render_allocator->getBasePtr() + render_allocator->getCurrentChunkOffset();
        render_query_data->render_allocator_map_ptr->bufferData(
            ptr, render_allocator->getCurrentChunkSize(), i);
      }
    }
  }
  render_query_data->render_allocator_map_ptr->setDataLayout(query_data_layout);

  int64_t render_time_ms = timer_stop(clock_begin);
  return std::make_shared<ResultSet>(queue_time_ms, render_time_ms, row_set_mem_owner_);
#else
  CHECK(false);
  return nullptr;
#endif  // HAVE_RENDERING
}

#ifdef HAVE_RENDERING
template <typename T>
void ExecutorProcessVector(const std::vector<T>& data,
                           std::function<void(const T&, const size_t)> do_work) {
  const auto entry_count = data.size();
  if (!DISABLE_MULTI_THREADING && entry_count > kMinRowCountWorthMultiThreading) {
    const size_t worker_count = cpu_threads();
    std::vector<std::future<void>> threads;
    for (size_t i = 0,
                start_entry = 0,
                stride = (entry_count + worker_count - 1) / worker_count;
         i < worker_count && start_entry < entry_count;
         ++i, start_entry += stride) {
      const auto end_entry = std::min(start_entry + stride, entry_count);
      threads.push_back(std::async(
          std::launch::async,
          [&data, &do_work](const size_t start, const size_t end) {
            for (size_t i = start; i < end; ++i) {
              do_work(data[i], i);
            }
          },
          start_entry,
          end_entry));
    }
    for (auto& child : threads) {
      child.get();
    }
  } else {
    for (size_t i = 0; i < entry_count; ++i) {
      do_work(data[i], i);
    }
  }
}

size_t ExecutorProcessResultRows(
    const ResultSet& rows,
    std::function<void(std::vector<TargetValue>&&, const size_t, const size_t)> do_work) {
  size_t entry_count = rows.entryCount();
  if (!DISABLE_MULTI_THREADING && !rows.isTruncated() &&
      entry_count > kMinRowCountWorthMultiThreading) {
    const size_t worker_count = cpu_threads();
    std::vector<std::future<void>> threads;
    std::atomic<size_t> row_idx{0};
    for (size_t i = 0,
                start_entry = 0,
                stride = (entry_count + worker_count - 1) / worker_count;
         i < worker_count && start_entry < entry_count;
         ++i, start_entry += stride) {
      const auto end_entry = std::min(start_entry + stride, entry_count);
      threads.push_back(std::async(
          std::launch::async,
          [&rows, &do_work, &row_idx](const size_t start, const size_t end) {
            for (size_t i = start; i < end; ++i) {
              auto crt_row = rows.getRowAtNoTranslations(i);
              if (!crt_row.empty()) {
                do_work(std::move(crt_row), row_idx.fetch_add(1), i);
              }
            }
          },
          start_entry,
          end_entry));
    }
    for (auto& child : threads) {
      child.get();
    }
    return row_idx.load();
  } else {
    size_t row_idx = 0;
    rows.moveToBegin();
    while (true) {
      auto crt_row = rows.getNextRow(false, false);
      if (crt_row.empty()) {
        break;
      }
      do_work(std::move(crt_row), row_idx, rows.getCurrentRowBufferIndex());
      row_idx++;
    }
    return row_idx;
  }
}

template <typename ThreadState, typename... Args>
size_t ExecutorProcessResultRows(
    const ResultSet& rows,
    std::function<
        void(ThreadState& state, std::vector<TargetValue>&&, const size_t, const size_t)>
        do_work,
    std::function<void(std::vector<ThreadState>&)> do_reduction,
    Args&... Fargs) {
  std::vector<ThreadState> thread_states;
  size_t entry_count = rows.entryCount();
  size_t row_count{0};
  if (!DISABLE_MULTI_THREADING && !rows.isTruncated() &&
      entry_count > kMinRowCountWorthMultiThreading) {
    const size_t worker_count = cpu_threads();
    std::vector<std::future<void>> threads;
    std::atomic<size_t> row_idx{0};

    std::vector<std::pair<size_t, size_t>> thread_ranges;

    // run an init step first
    for (size_t i = 0,
                start_entry = 0,
                stride = (entry_count + worker_count - 1) / worker_count;
         i < worker_count && start_entry < entry_count;
         ++i, start_entry += stride) {
      const auto end_entry = std::min(start_entry + stride, entry_count);
      thread_ranges.emplace_back(start_entry, end_entry);
      thread_states.emplace_back(start_entry, end_entry, Fargs...);
    }

    // now launch the threads
    for (size_t i = 0; i < thread_ranges.size(); ++i) {
      threads.push_back(std::async(
          std::launch::async,
          [&](const size_t start, const size_t end, const size_t thread_idx) {
            for (size_t i = start; i < end; ++i) {
              auto crt_row = rows.getRowAtNoTranslations(i);
              if (!crt_row.empty()) {
                do_work(thread_states[thread_idx],
                        std::move(crt_row),
                        row_idx.fetch_add(1),
                        i);
              }
            }
          },
          thread_ranges[i].first,
          thread_ranges[i].second,
          i));
    }
    for (auto& child : threads) {
      child.get();
    }
    row_count = row_idx.load();
  } else {
    thread_states.emplace_back(0, entry_count, Fargs...);
    auto& thread_state = thread_states.back();

    rows.moveToBegin();
    while (true) {
      auto crt_row = rows.getNextRow(false, false);
      if (crt_row.empty()) {
        break;
      }
      do_work(
          thread_state, std::move(crt_row), row_count, rows.getCurrentRowBufferIndex());
      row_count++;
    }
  }
  if (do_reduction) {
    do_reduction(thread_states);
  }
  return row_count;
}
#endif  // 0

#ifdef HAVE_RENDERING
void ExecutorProcessAllRows(size_t row_count, std::function<void(const size_t)> do_work) {
  if (!DISABLE_MULTI_THREADING && row_count > kMinRowCountWorthMultiThreading) {
    const size_t worker_count = cpu_threads();
    std::vector<std::future<void>> threads;
    for (size_t i = 0,
                start_entry = 0,
                stride = (row_count + worker_count - 1) / worker_count;
         i < worker_count && start_entry < row_count;
         ++i, start_entry += stride) {
      const auto end_entry = std::min(start_entry + stride, row_count);
      threads.push_back(std::async(
          std::launch::async,
          [&do_work](const size_t start, const size_t end) {
            for (size_t i = start; i < end; ++i) {
              do_work(i);
            }
          },
          start_entry,
          end_entry));
    }
    for (auto& child : threads) {
      child.get();
    }
  } else {
    for (size_t i = 0; i < row_count; i++) {
      do_work(i);
    }
  }
}
#endif  // HAVE_RENDERING

std::shared_ptr<ResultSet> Executor::renderLinesNonInSitu(
    const std::string& queryStr,
    const ExecutionResult& results,
    const Catalog_Namespace::SessionInfo& session,
    const int render_widget_id,
    const ::QueryRenderer::JSONLocation* data_loc,
    RenderInfo* render_query_data) {
#ifdef HAVE_RENDERING
  CHECK(render_query_data);
  // capture the lock acquistion time
  auto clock_begin = timer_start();

  std::lock_guard<std::mutex> lock(execute_mutex_);
  ScopeGuard restore_metainfo_cache = [this] { clearMetaInfoCache(); };
  int64_t queue_time_ms = timer_stop(clock_begin);
  clock_begin = timer_start();
  const auto session_id = session.get_session_id();

  // TODO(croot): do something more sophisticated (avail mem, etc.) to determine
  // which gpu to use
  const int gpu_idx = 0;

  const auto& rows = results.getRows();
  rows->setGeoReturnType(ResultSet::GeoReturnType::GeoTargetValue);
  const auto entry_count = rows->entryCount();
  const auto row_count = rows->rowCount(entry_count > kMinRowCountWorthMultiThreading);

  const auto& resultTargets = results.getTargetsMeta();
  const auto rowid_idx = get_rowid_idx(resultTargets);

  CHECK(data_loc && data_loc->isValid());
  const auto name_loc =
      data_loc->getMember(::QueryRenderer::JSONSchema_v1::Data::kNameProp);
  CHECK(name_loc.isValid() && name_loc.isString());
  std::string vega_data_table_name = name_loc.getString();

  // TODO(adb): Determine whether or not to use indices based on the vega specification
  bool use_index_buffer = false;

  ::QueryRenderer::SqlQueryLineJSONParser::QueryColumnInfoMap query_column_info_map;
  unsigned int query_column_index_ctr = 0;
  for (const auto& target : resultTargets) {
    const auto type_info = target.get_type_info();
    if (type_info.is_array() &&
        !(type_info.get_subtype() == kFLOAT || type_info.get_subtype() == kDOUBLE)) {
      const auto msg =
          std::string("Unable to complete line rendering request. Array column " +
                      target.get_resname() + " is not of type `float` or `double`.");
      LOG(ERROR) << msg;
      throw std::runtime_error(msg);
    }
    if (type_info.is_geometry() &&
        !(type_info.get_type() == kLINESTRING || type_info.get_type() == kPOINT)) {
      const auto msg =
          std::string("Unable to complete line rendering request. Geo column " +
                      target.get_resname() + " (" + type_info.get_type_name() +
                      ") is not of type `kLINESTRING` or `kPOINT`.");
      LOG(ERROR) << msg;
      throw std::runtime_error(msg);
    }
    query_column_info_map.insert(
        std::make_pair(target.get_resname(),
                       std::make_pair(query_column_index_ctr, type_info.get_type())));
    query_column_index_ctr++;
  }

  // Parse vega specification to get vertex layout and indices of vertex columns in
  // query
  CHECK(data_loc->hasMember(::QueryRenderer::JSONSchema_v1::Data::kFormatProp));
  auto vertex_layout =
      ::QueryRenderer::SqlQueryLineJSONParser::SetVertexLayout(*data_loc);
  const auto lineVertexQueryTargets =
      ::QueryRenderer::SqlQueryLineJSONParser::SetVertexQueryTargets(
          *data_loc, query_column_info_map, vertex_layout);

  // Populate data query indices
  std::vector<unsigned int> data_query_indices;
  std::set<unsigned int> vertex_query_col_index_set(
      lineVertexQueryTargets.primary_vertex_query_indices.begin(),
      lineVertexQueryTargets.primary_vertex_query_indices.end());
  vertex_query_col_index_set.insert(
      lineVertexQueryTargets.secondary_vertex_query_indices.begin(),
      lineVertexQueryTargets.secondary_vertex_query_indices.end());
  for (unsigned int i = 0; i < resultTargets.size(); i++) {
    auto itr = vertex_query_col_index_set.find(i);
    if (itr == vertex_query_col_index_set.end()) {
      data_query_indices.push_back(i);
    }
  }

  std::vector<::QueryRenderer::SqlQueryLineJSONParser::LineDrawBufferData>
      lineDrawBufferDataVec;

  std::pair<::QueryRenderer::SqlQueryLineJSONParser::LineVertexDataTemplate,
            ::QueryRenderer::SqlQueryLineJSONParser::LineVertexDataTemplate>
      vertexDataTemplate{{lineVertexQueryTargets.primary_vertex_query_indices,
                          2 * DefaultNumBytesPerColumnType},
                         {lineVertexQueryTargets.secondary_vertex_query_indices,
                          2 * DefaultNumBytesPerColumnType}};

  // Since all polygon queries will be cached, we'll set is_projection_query to false so
  // that the row index of the resulting result set will be used as the hit-test index.
  // So forcing all is_projection_query arguments to false
  const bool is_projection_query = false;
  auto data_query_result = getRenderDataTemplate(resultTargets,
                                                 render_query_data->targets,
                                                 data_query_indices,
                                                 {},
                                                 row_count,
                                                 rowid_idx,
                                                 is_projection_query,
                                                 true);  // allocate local row data buffer

  std::vector<::GfxDriver::GL::IndirectDrawVertexData> indvboData(row_count);
  std::vector<::GfxDriver::GL::IndirectDrawIndexData> indiboData;
  if (use_index_buffer) {
    indiboData.resize(row_count);
  }

  const auto do_work = [rowid_idx,
                        &resultTargets,
                        &data_query_result,
                        &indvboData,
                        &indiboData,
                        &vertexDataTemplate,
                        vertex_layout,
                        use_index_buffer](
                           const std::vector<TargetValue>& crt_row,
                           const size_t row_idx,
                           const size_t resultrow_entry_idx,
                           size_t& vertex_ctr,
                           ::QueryRenderer::SqlQueryLineJSONParser::LineDrawBufferData&
                               lineDrawBufferData) {
    if (vertex_layout == ::QueryRenderer::QueryDataLayout::LayoutType::SEQUENTIAL) {
      setLineVertexBufferDataEntry(lineDrawBufferData.primary_vertices_ptr,
                                   vertexDataTemplate.first,
                                   crt_row,
                                   resultTargets,
                                   /*num_duplicate_entries=*/1);

      setLineVertexBufferDataEntry(lineDrawBufferData.secondary_vertices_ptr,
                                   vertexDataTemplate.second,
                                   crt_row,
                                   resultTargets,
                                   /*num_duplicate_entries=*/1);
    } else {
      setLineVertexBufferDataEntry(lineDrawBufferData.primary_vertices_ptr,
                                   vertexDataTemplate.first,
                                   crt_row,
                                   resultTargets,
                                   /*num_duplicate_entries=*/2);
    }

    setRenderDataEntry(data_query_result,
                       crt_row,
                       resultTargets,
                       row_idx,
                       resultrow_entry_idx,
                       rowid_idx,
                       data_query_result.align_bytes,
                       is_projection_query);

    const auto numVerts = (lineDrawBufferData.primary_vertices_ptr->size() +
                           lineDrawBufferData.secondary_vertices_ptr->size()) /
                              2 -
                          vertex_ctr;
    indvboData[row_idx] = ::GfxDriver::GL::IndirectDrawVertexData(numVerts, -1);

    if (use_index_buffer) {
      // TODO(adb): support indices and indirect draw index buffer
      indiboData[row_idx] = ::GfxDriver::GL::IndirectDrawIndexData();
    }

    vertex_ctr += numVerts;
  };

  if (!DISABLE_MULTI_THREADING && !rows->isTruncated() &&
      entry_count > kMinRowCountWorthMultiThreading) {
    const size_t worker_count = cpu_threads();
    std::vector<size_t> worker_vertex_counts(worker_count, 0);
    std::vector<std::vector<size_t>> worker_rowid_assignment(worker_count);
    size_t approx_count_per_worker = row_count / worker_count;
    {
      // Since the workload can exhibit high skew, each thread returns a measure of
      // whether or not work was done along with the parsed draw buffer data. This
      // approach avoids extra cuMemCpy calls later.
      std::vector<std::future<
          std::pair<bool, ::QueryRenderer::SqlQueryLineJSONParser::LineDrawBufferData>>>
          buffer_threads;
      std::atomic<size_t> row_idx{0};
      for (size_t i = 0,
                  start_entry = 0,
                  stride = (entry_count + worker_count - 1) / worker_count;
           i < worker_count && start_entry < entry_count;
           ++i, start_entry += stride) {
        const auto end_entry = std::min(start_entry + stride, entry_count);
        buffer_threads.push_back(std::async(
            std::launch::async,
            [&rows,
             &do_work,
             &lineVertexQueryTargets,
             &worker_vertex_counts,
             &worker_rowid_assignment,
             &row_idx,
             &approx_count_per_worker](
                const size_t start, const size_t end, const size_t worker_idx) {
              worker_rowid_assignment[worker_idx].reserve(approx_count_per_worker);

              ::QueryRenderer::SqlQueryLineJSONParser::LineDrawBufferData
                  lineDrawBufferData;
              lineDrawBufferData.primary_vertices_ptr =
                  std::make_shared<std::vector<double>>();
              lineDrawBufferData.primary_vertices_ptr->reserve(
                  approx_count_per_worker *
                  lineVertexQueryTargets.primary_vertex_query_indices.size());

              lineDrawBufferData.secondary_vertices_ptr =
                  std::make_shared<std::vector<double>>();
              lineDrawBufferData.secondary_vertices_ptr->reserve(
                  approx_count_per_worker *
                  lineVertexQueryTargets.secondary_vertex_query_indices.size());
              for (size_t i = start; i < end; ++i) {
                const auto crt_row = rows->getRowAtNoTranslations(i);
                if (!crt_row.empty()) {
                  size_t cur_row_idx = row_idx.fetch_add(1);
                  worker_rowid_assignment[worker_idx].push_back(cur_row_idx);
                  do_work(crt_row,
                          cur_row_idx,
                          i,
                          worker_vertex_counts[worker_idx],
                          lineDrawBufferData);
                }
              }

              if ((lineDrawBufferData.primary_vertices_ptr->size() == 0) &&
                  (lineDrawBufferData.secondary_vertices_ptr->size() == 0)) {
                return std::make_pair(
                    false, ::QueryRenderer::SqlQueryLineJSONParser::LineDrawBufferData{});
              }
              return std::make_pair(true, lineDrawBufferData);
            },
            start_entry,
            end_entry,
            i));
      }
      lineDrawBufferDataVec.reserve(worker_count);

      for (auto& child : buffer_threads) {
        const auto& ret = child.get();
        if (ret.first) {
          lineDrawBufferDataVec.push_back(ret.second);
        }
      }
    }

    // Now properly set the indvbo / indibo vertex counts in a second pass
    {
      std::vector<std::future<void>> buffer_threads;
      for (size_t i = 0; i < worker_count; i++) {
        buffer_threads.push_back(std::async(
            std::launch::async,
            [&indvboData, &worker_rowid_assignment, &worker_vertex_counts](
                const size_t worker_idx) {
              // vertex_ctr_offset is the number of vertices processed by all
              // other workers that came before this one
              size_t vertex_ctr_offset = 0;
              for (size_t i = 0; i < worker_idx; i++) {
                vertex_ctr_offset += worker_vertex_counts[i];
              }

              for (const auto& row_idx : worker_rowid_assignment[worker_idx]) {
                indvboData[row_idx].firstIndex = vertex_ctr_offset;
                vertex_ctr_offset += indvboData[row_idx].count;
              }
            },
            i));
      }

      for (auto& child : buffer_threads) {
        child.get();
      }
    }
  } else {
    lineDrawBufferDataVec.emplace_back();
    auto& lineDrawBufferData = lineDrawBufferDataVec[0];
    lineDrawBufferData.primary_vertices_ptr = std::make_shared<std::vector<double>>();
    lineDrawBufferData.primary_vertices_ptr->reserve(
        row_count * lineVertexQueryTargets.primary_vertex_query_indices.size());

    lineDrawBufferData.secondary_vertices_ptr = std::make_shared<std::vector<double>>();
    lineDrawBufferData.secondary_vertices_ptr->reserve(
        row_count * lineVertexQueryTargets.secondary_vertex_query_indices.size());
    size_t row_idx = 0;
    size_t vertex_ctr = 0;
    rows->moveToBegin();
    while (true) {
      const auto crt_row = rows->getNextRow(false, false);
      if (crt_row.empty()) {
        break;
      }
      do_work(crt_row,
              row_idx,
              rows->getCurrentRowBufferIndex(),
              vertex_ctr,
              lineDrawBufferData);
      indvboData[row_idx].firstIndex = vertex_ctr - indvboData[row_idx].count;

      row_idx++;
    }
  }

  // If the buffer layout is interleaved, secondaryVertexData.data will be size 0
  size_t num_vertex_bytes = 0;
  for (const auto& workerVertexIndexData : lineDrawBufferDataVec) {
    num_vertex_bytes += (workerVertexIndexData.primary_vertices_ptr->size() +
                         workerVertexIndexData.secondary_vertices_ptr->size()) *
                        DefaultNumBytesPerColumnType;
  }

  ::QueryRenderer::LineTableByteData lineByteData(
      {num_vertex_bytes,
       0,
       data_query_result.num_data_bytes,
       row_count * sizeof(::GfxDriver::GL::IndirectDrawVertexData),
       use_index_buffer ? row_count * sizeof(::GfxDriver::GL::IndirectDrawIndexData)
                        : 0});

  std::shared_ptr<::QueryRenderer::QueryDataLayout> vertLayout(
      new ::QueryRenderer::QueryDataLayout(
          {::QueryRenderer::QueryDataLayout::AliasInfo("x", SQLTypeInfo(kDOUBLE, true)),
           ::QueryRenderer::QueryDataLayout::AliasInfo("y", SQLTypeInfo(kDOUBLE, true))},
          vertex_layout));

  auto& line_mgr = render_manager_->getLineMgr();
  line_mgr.bufferLineData(vega_data_table_name,
                          lineDrawBufferDataVec,
                          vertex_layout,
                          data_query_result.data,
                          data_query_result.num_data_bytes,
                          lineByteData,
                          indvboData,
                          indiboData,
                          data_query_result.render_data_layout,
                          vertLayout,
                          use_index_buffer,
                          DefaultNumBytesPerColumnType,
                          gpu_idx);

  render_query_data->setQueryVboLayout(vertLayout);
  render_query_data->setQuerySsboLayout(data_query_result.render_data_layout);

  int64_t render_time_ms = timer_stop(clock_begin);
  return std::make_shared<ResultSet>(queue_time_ms, render_time_ms, row_set_mem_owner_);
#else   // !HAVE_RENDERING
  CHECK(false);
  return nullptr;
#endif  // HAVE_RENDERING
}

#ifdef HAVE_RENDERING
namespace {
void renderLegacyPolygonsNonInsitu(QueryRenderer::PolyMgr& poly_mgr,
                                   const std::string& queryStr,
                                   const std::shared_ptr<ResultSet>& rows,
                                   const Catalog_Namespace::SessionInfo& session,
                                   const ::QueryRenderer::JSONLocation& data_loc,
                                   RenderInfo& render_query_data,
                                   const std::string& poly_table_name,
                                   const std::vector<TargetMetaInfo>& resultTargets,
                                   const int rowid_idx) {
  if (rowid_idx < 0) {
    throw std::runtime_error("Failed to find 'rowid' in poly query result");
  }

  // which GPU are we rendering on?
  const int gpuId = poly_mgr.getPolyCacheGpuIdx(poly_table_name);

  // the poly column prefix
  // default, but override from Vega
  std::string poly_column_prefix = OMNISCI_GEO_PREFIX;
  const auto geo_col_loc =
      data_loc.getMember(QueryRenderer::JSONSchema_v1::Data::kGeoColumnProp);
  if (geo_col_loc.isValid()) {
    RUNTIME_EX_ASSERT(
        geo_col_loc.isString(),
        QueryRenderer::RapidJSONUtils::createJsonParseError(
            geo_col_loc,
            "\"" + std::string(QueryRenderer::JSONSchema_v1::Data::kGeoColumnProp) +
                "\" must be a string"));
    poly_column_prefix = geo_col_loc.getString();
  }
  if (poly_column_prefix.size() == 0) {
    throw std::runtime_error("Invalid poly_column_prefix");
  }

  // initialize the poly rendering data
  const auto& cat = session.getCatalog();
  const auto td = cat.getMetadataForTable(poly_table_name);
  if (!td) {
    throw std::runtime_error("Failed to access table '" + poly_table_name + "'");
  }

  // check that we have the specified geo column
  auto cd_geo = cat.getMetadataForColumn(td->tableId, poly_column_prefix);
  if (!cd_geo) {
    // Try the legacy geo prefix
    if (poly_column_prefix == OMNISCI_GEO_PREFIX) {
      cd_geo = cat.getMetadataForColumn(td->tableId, LEGACY_GEO_PREFIX);
      if (cd_geo) {
        poly_column_prefix = LEGACY_GEO_PREFIX;
      }
    }
    if (!cd_geo) {
      throw std::runtime_error("Failed to find geo column '" + poly_column_prefix +
                               "' in table '" + poly_table_name + "'");
    }
  }

  // ...and that it's of a poly type
  if (!IS_GEO_POLY(cd_geo->columnType.get_type())) {
    throw std::runtime_error("Geo column '" + poly_column_prefix + "' in table '" +
                             poly_table_name +
                             "' is not of type POLYGON or MULTIPOLYGON");
  }

  // determine if the coords column is compressed
  // we only support uncompressed and compressed(32) for now
  // @TODO support more
  EncodingType coords_encoding = cd_geo->columnType.get_compression();
  int coords_comp_param = cd_geo->columnType.get_comp_param();
  if (!(coords_encoding == kENCODING_NONE ||
        (coords_encoding == kENCODING_GEOINT && coords_comp_param == 32))) {
    throw std::runtime_error(
        "Geo column '" + poly_column_prefix + "' in table '" + poly_table_name +
        "' has unsupported compression type (must be 'NONE' or 'COMPRESSED(32)')");
  }

  // TODO(croot): WHAT TO DO WITH THIS??
  // how many entries and rows in the result?
  // it is tolerable for row_count to be zero
  // in that case, we just build an empty cache entry
  // this is the same behaviour as before
  const auto entry_count = rows->entryCount();
  const bool force_parallel = entry_count > kMinRowCountWorthMultiThreading;
  const auto row_count = rows->rowCount(force_parallel);

  // get accessor table
  auto chunkAccessorTable = getChunkAccessorTable(cat,
                                                  td,
                                                  {poly_column_prefix + "_coords",
                                                   poly_column_prefix + "_bounds",
                                                   poly_column_prefix + "_ring_sizes",
                                                   poly_column_prefix + "_render_group"});
  const auto table_count = std::get<0>(chunkAccessorTable.back());
  static const int kCOORDS_CHUNK_ITER_INDEX = 0;
  static const int kBOUNDS_CHUNK_ITER_INDEX = 1;
  static const int kRING_SIZES_CHUNK_ITER_INDEX = 2;
  static const int kRENDER_GROUP_CHUNK_ITER_INDEX = 3;

  // validate counts
  if (table_count < 1) {
    throw std::runtime_error("Table '" + poly_table_name + "' has no rows");
  }
  if (row_count > table_count) {
    throw std::runtime_error("Result Set has more rows than Table '" + poly_table_name +
                             "'");
  }

  //
  // do we need to do a full build for this table (including the vertex buffer)
  // or just a partial build for a new query on the same table (just render data)
  //

  // stuff that needs to go in the cache
  // these arrays will stay empty if we are not doing a full build
  std::vector<double> vertexData;
  std::vector<size_t> firstVertPerRow;

  bool bHaveNewVertexData = false;

  if (!poly_mgr.hasPolyTableGpuCache(poly_table_name, gpuId)) {
    //
    // nothing for this table and GPU in the cache
    // do full build
    //

    START_RENDERER_TIMER(vertex_build_timer);

    //
    // capture vertex info
    //

#if DEBUG_RENDER_POLYGONS
    std::vector<int> DEBUG_numVertsPerRow;
    std::vector<int> DEBUG_numPolysPerRow;
#endif

    // safely size this
    try {
      firstVertPerRow.resize(table_count);
#if DEBUG_RENDER_POLYGONS
      DEBUG_numVertsPerRow.resize(table_count);
      DEBUG_numPolysPerRow.resize(table_count);
#endif
    } catch (const std::exception& e) {
      throw std::runtime_error(
          "Insufficient CPU memory to build poly render cache (vertex info)");
    }

    // worker lambda
    const auto do_work_capture_vertex_info = [&chunkAccessorTable,
#if DEBUG_RENDER_POLYGONS
                                              &firstVertPerRow,
                                              &DEBUG_numVertsPerRow,
                                              &DEBUG_numPolysPerRow](const size_t rowid)
#else
                                              &firstVertPerRow](const size_t rowid)
#endif
    {
      ArrayDatum ad;
      VarlenDatum vd;
      bool is_end;

      // get ChunkIters and fragment row offset
      size_t rowOffset = 0;
      auto& chunkIters = getChunkItersAndRowOffset(chunkAccessorTable, rowid, rowOffset);
      auto& ringSizesChunkIter = chunkIters[kRING_SIZES_CHUNK_ITER_INDEX];

      // get ring_sizes
      ChunkIter_get_nth(&ringSizesChunkIter, rowid - rowOffset, &ad, &is_end);
      CHECK(!is_end);
      CHECK(ad.pointer);
      int numRingSizes = (int)(ad.length / sizeof(uint32_t));
      CHECK_GE(numRingSizes, 0);
      uint32_t* ringSizes = reinterpret_cast<uint32_t*>(ad.pointer);

      // compute total number of verts
      int numVerts = 0;
      if (numRingSizes > 0) {
        // raw verts
        for (int i = 0; i < numRingSizes; i++) {
          numVerts += (int)ringSizes[i];
        }
        // repeats (first three of each ring)
        numVerts += (numRingSizes * 3);
        // separators (between rings, but not at the end)
        numVerts += (numRingSizes - 1);
        // bounds
        numVerts += 4;
      }

      // store
      firstVertPerRow[rowid] = numVerts;
#if DEBUG_RENDER_POLYGONS
      DEBUG_numVertsPerRow[rowid] = numVerts;
      DEBUG_numPolysPerRow[rowid] = numRingSizes;
#endif
    };

    // run it
    START_RENDERER_TIMER(capture_vertex_info_timer);
    ExecutorProcessAllRows(table_count, do_work_capture_vertex_info);
    STOP_RENDERER_TIMER(
        capture_vertex_info_timer, nullptr, INFO, "    capture vertex info");

#if DEBUG_RENDER_POLYGONS
    int DEBUG_vertSum = 0, DEBUG_polySum = 0;
    for (size_t i = 0; i < table_count; i++) {
      LOG(INFO) << "Table Row " << std::setfill(' ') << std::setw(2) << i << ": verts "
                << std::setw(5) << DEBUG_vertSum << " for " << std::setw(4)
                << DEBUG_numVertsPerRow[i] << ", polys " << std::setw(3) << DEBUG_polySum
                << " for " << std::setw(2) << DEBUG_numPolysPerRow[i];
      DEBUG_vertSum += DEBUG_numVertsPerRow[i];
      DEBUG_polySum += DEBUG_numPolysPerRow[i];
    }
#endif

    //
    // finalize the firstVertPerRow prefix sums and count the total verts
    // this cannot easily be multi-threaded
    //

    START_RENDERER_TIMER(compute_vert_prefix_sums_timer);
    size_t vert_count = 0;
    for (size_t i = 0; i < table_count; i++) {
      size_t new_vert_count = vert_count + firstVertPerRow[i];
      firstVertPerRow[i] = vert_count;
      vert_count = new_vert_count;
    }
    STOP_RENDERER_TIMER(
        compute_vert_prefix_sums_timer, nullptr, INFO, "    compute vert prefix sums");

    //
    // now build the vertex buffer
    //

    // allocate the buffer
    try {
      vertexData.resize(vert_count * 2);
    } catch (const std::exception& e) {
      throw std::runtime_error(
          "Insufficient CPU memory to build poly render cache (vertex buffer)");
    }

    // worker lambda
    const auto do_work_build_vertices_for_row = [&chunkAccessorTable,
                                                 &firstVertPerRow,
                                                 &vertexData,
                                                 &vert_count,
                                                 coords_encoding](const size_t rowid) {
      ArrayDatum ad;
      VarlenDatum vd;
      bool is_end;

      // get ChunkIters and fragment row offset
      size_t rowOffset = 0;
      auto& chunkIters = getChunkItersAndRowOffset(chunkAccessorTable, rowid, rowOffset);
      auto& coordsChunkIter = chunkIters[kCOORDS_CHUNK_ITER_INDEX];
      auto& boundsChunkIter = chunkIters[kBOUNDS_CHUNK_ITER_INDEX];
      auto& ringSizesChunkIter = chunkIters[kRING_SIZES_CHUNK_ITER_INDEX];

      // get coords
      ChunkIter_get_nth(&coordsChunkIter, rowid - rowOffset, &ad, &is_end);
      CHECK(!is_end);
      CHECK(ad.pointer);
      int numCoords = 0;
      int32_t* coords_compressed = nullptr;
      double* coords_uncompressed = nullptr;
      if (coords_encoding == kENCODING_GEOINT) {
        numCoords = (int)(ad.length / sizeof(int32_t));
        CHECK_GE(numCoords, 0);
        coords_compressed = reinterpret_cast<int32_t*>(ad.pointer);
      } else {
        numCoords = (int)(ad.length / sizeof(double));
        CHECK_GE(numCoords, 0);
        coords_uncompressed = reinterpret_cast<double*>(ad.pointer);
      }

      // get bounds
      ChunkIter_get_nth(&boundsChunkIter, rowid - rowOffset, &ad, &is_end);
      CHECK(!is_end);
      CHECK(ad.pointer);
      int numBounds = (int)(ad.length / sizeof(double));
      CHECK_EQ(numBounds, 4);
      double* bounds = reinterpret_cast<double*>(ad.pointer);

      // get ring_sizes
      ChunkIter_get_nth(&ringSizesChunkIter, rowid - rowOffset, &ad, &is_end);
      CHECK(!is_end);
      CHECK(ad.pointer);
      int numRingSizes = (int)(ad.length / sizeof(uint32_t));
      CHECK_GE(numRingSizes, 0);
      uint32_t* ringSizes = reinterpret_cast<uint32_t*>(ad.pointer);

      // empty?
      if (numRingSizes == 0) {
        CHECK_EQ(numCoords, 0);
        return;
      }

      // copy coords and bounds to verts
      size_t vertexDataIndex = firstVertPerRow[rowid] * 2;
      int coordsRingStart = 0;
      int lastRing = numRingSizes - 1;
      if (coords_encoding == kENCODING_GEOINT) {
        // unpack compressed coords
        for (int i = 0; i < numRingSizes; i++) {
          // ring
          for (int j = 0, k = coordsRingStart; j < (int)ringSizes[i]; j++) {
            int32_t xc = coords_compressed[k++];
            int32_t yc = coords_compressed[k++];
            double x = (180.0 / double(INT32_MAX)) * double(xc);
            double y = (90.0 / double(INT32_MAX)) * double(yc);
            vertexData[vertexDataIndex++] = x;
            vertexData[vertexDataIndex++] = y;
          }
          // repeats
          for (int j = 0, k = coordsRingStart; j < 3; j++) {
            int32_t xc = coords_compressed[k++];
            int32_t yc = coords_compressed[k++];
            double x = (180.0 / double(INT32_MAX)) * double(xc);
            double y = (90.0 / double(INT32_MAX)) * double(yc);
            vertexData[vertexDataIndex++] = x;
            vertexData[vertexDataIndex++] = y;
          }
          // separator (between rings only)
          if (i < lastRing) {
            vertexData[vertexDataIndex++] = -DBL_MAX;
            vertexData[vertexDataIndex++] = -DBL_MAX;
          }
          // next ring
          coordsRingStart += ringSizes[i] * 2;
        }
      } else {
        // unpack uncompressed coords
        for (int i = 0; i < numRingSizes; i++) {
          // ring
          for (int j = 0, k = coordsRingStart; j < (int)ringSizes[i]; j++) {
            double x = coords_uncompressed[k++];
            double y = coords_uncompressed[k++];
            vertexData[vertexDataIndex++] = x;
            vertexData[vertexDataIndex++] = y;
          }
          // repeats
          for (int j = 0, k = coordsRingStart; j < 3; j++) {
            double x = coords_uncompressed[k++];
            double y = coords_uncompressed[k++];
            vertexData[vertexDataIndex++] = x;
            vertexData[vertexDataIndex++] = y;
          }
          // separator (between rings only)
          if (i < lastRing) {
            vertexData[vertexDataIndex++] = -DBL_MAX;
            vertexData[vertexDataIndex++] = -DBL_MAX;
          }
          // next ring
          coordsRingStart += ringSizes[i] * 2;
        }
      }
      // bounds
      double minX = bounds[0];
      double minY = bounds[1];
      double maxX = bounds[2];
      double maxY = bounds[3];
      vertexData[vertexDataIndex++] = minX;  // LL
      vertexData[vertexDataIndex++] = minY;
      vertexData[vertexDataIndex++] = minX;  // UL
      vertexData[vertexDataIndex++] = maxY;
      vertexData[vertexDataIndex++] = maxX;  // UR
      vertexData[vertexDataIndex++] = maxY;
      vertexData[vertexDataIndex++] = maxX;  // LR
      vertexData[vertexDataIndex++] = minY;
      CHECK_LE(vertexDataIndex, vert_count * 2);
    };

    // run it
    START_RENDERER_TIMER(build_vertices_timer);
    ExecutorProcessAllRows(table_count, do_work_build_vertices_for_row);
    STOP_RENDERER_TIMER(build_vertices_timer, nullptr, INFO, "    build vertices");

    // stop vertex build timer
    STOP_RENDERER_TIMER(vertex_build_timer, nullptr, INFO, "  total vertex build");

    // we must create a new cache entry
    bHaveNewVertexData = true;
  }

  //
  // per-table work is done
  // now do per-query work
  //

  //
  // NOTE:
  //
  // The ExecutorProcessResultRows function provides unique but NOT deterministic
  // values for row_idx for a given row when operating in multi-threaded mode
  //
  // This means that if you use it for more than one pass (as we need to do) then
  // you cannot use row_idx in the later pass(es) to index any data you built
  // against row_idx in the first pass!
  //
  // The only deterministic value passed to the worker lambda is the entry index,
  // which does not skip empty rows. Hence, we capture entry_index in the first
  // pass, so we can build a mapping from that to the sortede output order.
  //

  // start timer
  START_RENDERER_TIMER(rendering_data_build_timer);

  //
  // capture row info
  // this is data for each REAL (non-empty) result row
  // there are row_count of these
  //
  // firstPoly and numPolys could be the same field
  // since we can write the prefix sum back to it but
  // keep them separate for now in case we need both
  //

  struct RowInfo {
    size_t rowid;
    size_t entry_idx;
    size_t firstPoly;
    int numPolys;
    int renderGroup;
    RowInfo() : rowid(0), entry_idx(0), firstPoly(0), numPolys(0), renderGroup(INT_MAX) {}
    static bool by_render_group_then_by_rowid(const RowInfo& a, const RowInfo& b) {
      // we want invalid (-1) to sort to the end not the beginning
      int rga = (a.renderGroup < 0) ? INT_MAX : a.renderGroup;
      int rgb = (b.renderGroup < 0) ? INT_MAX : b.renderGroup;
      if (rga == rgb) {
        return a.rowid < b.rowid;
      }
      return rga < rgb;
    }
  };

  // make and safely size these
  std::vector<RowInfo> rowInfo;
  try {
    rowInfo.resize(row_count);
  } catch (const std::exception& e) {
    throw std::runtime_error(
        "Insufficient CPU memory to build poly render cache (row info)");
  }

  // worker lambda
  const auto do_work_capture_row_info = [&rowid_idx, &chunkAccessorTable, &rowInfo](
                                            const std::vector<TargetValue>& crt_row,
                                            const size_t row_idx,
                                            const size_t entry_idx) {
    const auto tv = crt_row[rowid_idx];
    const auto scalar_tv = boost::get<ScalarTargetValue>(&tv);
    const auto rowid_ptr = boost::get<int64_t>(scalar_tv);
    CHECK(rowid_ptr);
    const auto rowid = *rowid_ptr;

    ArrayDatum ad;
    VarlenDatum vd;
    bool is_end;

    // get ChunkIters and fragment row offset
    size_t rowOffset = 0;
    auto& chunkIters = getChunkItersAndRowOffset(chunkAccessorTable, rowid, rowOffset);
    auto& ringSizesChunkIter = chunkIters[kRING_SIZES_CHUNK_ITER_INDEX];
    auto& renderGroupChunkIter = chunkIters[kRENDER_GROUP_CHUNK_ITER_INDEX];

    // get render_group (if valid, otherwise default to zero)
    int renderGroup = 0;
    if (renderGroupChunkIter.num_elems > 0) {
      ChunkIter_get_nth(&renderGroupChunkIter, rowid - rowOffset, false, &vd, &is_end);
      CHECK(!is_end);
      renderGroup = *reinterpret_cast<int32_t*>(vd.pointer);
    }

    // get ring_sizes
    ChunkIter_get_nth(&ringSizesChunkIter, rowid - rowOffset, &ad, &is_end);
    CHECK(!is_end);
    CHECK(ad.pointer);
    int numRingSizes = (int)(ad.length / sizeof(uint32_t));
    CHECK_GE(numRingSizes, 0);

    // store row data
    RowInfo& ri = rowInfo[row_idx];
    ri.rowid = rowid;
    ri.entry_idx = entry_idx;
    ri.renderGroup = renderGroup;
    ri.numPolys = numRingSizes;
    ri.firstPoly = 0;
  };

  // run it
  START_RENDERER_TIMER(capture_row_info_timer);
  ExecutorProcessResultRows(*rows, do_work_capture_row_info);
  STOP_RENDERER_TIMER(capture_row_info_timer, nullptr, INFO, "    capture row info");

  //
  // now sort row info by render group and rowid (which will be render order)
  // this cannot easily be multi-threaded
  //

#if DEBUG_RENDER_POLYGONS
  LOG(INFO) << "BEFORE SORT";
  for (size_t i = 0; i < row_count; i++) {
    const RowInfo& ri = rowInfo[i];
    LOG(INFO) << "  Row " << std::setfill(' ') << std::setw(2) << i << ": rowid "
              << std::setw(2) << ri.rowid << ", entry_idx " << std::setw(2)
              << ri.entry_idx << ", firstPoly " << std::setw(3) << ri.firstPoly
              << ", renderGroup " << std::setw(1) << ri.renderGroup;
  }
#endif

  START_RENDERER_TIMER(sort_row_info_timer);
  std::sort(rowInfo.begin(), rowInfo.end(), RowInfo::by_render_group_then_by_rowid);
  STOP_RENDERER_TIMER(sort_row_info_timer, nullptr, INFO, "    sort row info");

  //
  // finalize prefix sum of polys and count total polys
  // this cannot easily be multi-threaded
  //

  START_RENDERER_TIMER(compute_poly_prefix_sums_timer);
  size_t poly_count = 0;
  for (size_t i = 0; i < row_count; i++) {
    RowInfo& ri = rowInfo[i];
    ri.firstPoly = poly_count;
    poly_count += ri.numPolys;
  }
  STOP_RENDERER_TIMER(
      compute_poly_prefix_sums_timer, nullptr, INFO, "    compute poly prefix sums");

  //
  // build the reverse mapping of entry_idx to output order
  //

  std::vector<size_t> entryIdxToOutputIdx;
  try {
    entryIdxToOutputIdx.resize(entry_count, 0);
  } catch (const std::exception& e) {
    throw std::runtime_error(
        "Insufficient CPU memory to build poly render cache (entry index map)");
  }

  for (size_t i = 0; i < row_count; i++) {
    entryIdxToOutputIdx[rowInfo[i].entry_idx] = i;
  }

#if DEBUG_RENDER_POLYGONS
  LOG(INFO) << "AFTER SORT";
  for (size_t i = 0; i < row_count; i++) {
    const RowInfo& ri = rowInfo[i];
    LOG(INFO) << "  Row " << std::setfill(' ') << std::setw(2) << i << ": rowid "
              << std::setw(2) << ri.rowid << ", entry_idx " << std::setw(2)
              << ri.entry_idx << ", firstPoly " << std::setw(3) << ri.firstPoly
              << ", renderGroup " << std::setw(1) << ri.renderGroup;
  }
  LOG(INFO) << "MAPPING";
  for (size_t i = 0; i < entry_count; i++) {
    LOG(INFO) << "  Entry " << std::setfill(' ') << std::setw(3) << i
              << " maps to output " << entryIdxToOutputIdx[i];
  }
#endif

  //
  // capture number of rows and polys per render group
  // set insertion might not be that fast
  // @TODO simon.eves multi-thread this
  // ideally combine it with RowInfo build
  // also find a place to typedef the map type (ugh)
  //

  auto rowsAndPolysPerRenderGroup =
      std::make_unique<::QueryRenderer::RowsAndPolysPerRenderGroup>();

  START_RENDERER_TIMER(count_rows_polys_per_render_group_timer);
  for (size_t i = 0; i < row_count; i++) {
    const RowInfo& ri = rowInfo[i];
    if (ri.renderGroup < 0) {
      continue;
    }
    auto it = rowsAndPolysPerRenderGroup->find(ri.renderGroup);
    if (it != rowsAndPolysPerRenderGroup->end()) {
      it->second.first++;
      it->second.second += ri.numPolys;
    } else {
      (*rowsAndPolysPerRenderGroup)[ri.renderGroup] = {1, ri.numPolys};
    }
  }
  STOP_RENDERER_TIMER(count_rows_polys_per_render_group_timer,
                      nullptr,
                      INFO,
                      "    count rows/polys per render group");

  // allocate rendering data
  std::vector<::GfxDriver::GL::IndirectDrawVertexData> lineDrawData(row_count);
  std::vector<::GfxDriver::GL::IndirectDrawVertexData> polyDrawData(poly_count);
  std::vector<::GfxDriver::GL::IndirectDrawVertexData> boundsDrawData(row_count);

  // the target column indices we need
  std::vector<unsigned int> target_column_indices(resultTargets.size());
  std::iota(target_column_indices.begin(), target_column_indices.end(), 0);

  // capture target column indices for any physical poly columns
  // so we can tell getRenderDataTemplate() to ignore them
  // this avoids a CHECK fail when switching between in-situ and
  // non-in-situ polys with the same SQL (likely only during dev)
  std::unordered_set<unsigned int> physical_column_target_indices_to_ignore;
  for (unsigned int i = 0; i < resultTargets.size(); i++) {
    const std::string& tn = resultTargets[i].get_resname();
    if (tn == poly_column_prefix + "_coords" ||
        tn == poly_column_prefix + "_ring_sizes" ||
        tn == poly_column_prefix + "_render_group" ||
        tn == poly_column_prefix + "_bounds") {
      physical_column_target_indices_to_ignore.insert(i);
    }
  }

  // Since all polygon queries will be cached, we'll set is_projection_query to false
  // so that the row index of the resulting result set will be used as the hit-test
  // index. So forcing all is_projection_query arguments to false
  const bool is_projection_query = false;

  // get destination for per-row shading data
  auto data_query_result = getRenderDataTemplate(resultTargets,
                                                 render_query_data.targets,
                                                 target_column_indices,
                                                 physical_column_target_indices_to_ignore,
                                                 row_count,
                                                 rowid_idx,
                                                 is_projection_query,
                                                 true);  // allocate local row data buffer

  // which first vert per row info to use?
  const ::QueryRenderer::FirstVertPerRow* firstVertPerRowPtr = nullptr;
  if (bHaveNewVertexData) {
    // use the one we just built but haven't cached yet
    firstVertPerRowPtr = &firstVertPerRow;
  } else {
    // use the one already cached for this table & GPU
    // @TODO this should be only per table, not per table/query
    firstVertPerRowPtr =
        &(poly_mgr.getPolyTableCacheFirstVertPerRow(poly_table_name, gpuId));
  }
  CHECK(firstVertPerRowPtr);
  CHECK(firstVertPerRowPtr->size() == table_count);

  // worker lambda
  const auto do_work_build_render_data_for_row =
      [&rowid_idx,
       &rowInfo,
       &chunkAccessorTable,
       &firstVertPerRowPtr,
       &lineDrawData,
       &boundsDrawData,
       &polyDrawData,
       &data_query_result,
       &resultTargets,
       &row_count,
       &poly_count,
       &entryIdxToOutputIdx](const std::vector<TargetValue>& crt_row,
                             const size_t row_idx,
                             const size_t entry_idx) {
        const auto tv = crt_row[rowid_idx];
        const auto scalar_tv = boost::get<ScalarTargetValue>(&tv);
        const auto rowid_ptr = boost::get<int64_t>(scalar_tv);
        CHECK(rowid_ptr);
        const auto rowid = *rowid_ptr;

        ArrayDatum ad;
        VarlenDatum vd;
        bool is_end;

        // get ChunkIters and fragment row offset
        size_t rowOffset = 0;
        auto& chunkIters =
            getChunkItersAndRowOffset(chunkAccessorTable, rowid, rowOffset);
        auto& ringSizesChunkIter = chunkIters[kRING_SIZES_CHUNK_ITER_INDEX];

        // get ring_sizes
        ChunkIter_get_nth(&ringSizesChunkIter, rowid - rowOffset, &ad, &is_end);
        CHECK(!is_end);
        CHECK(ad.pointer);
        int numRingSizes = (int)(ad.length / sizeof(uint32_t));
        CHECK_GE(numRingSizes, 0);
        uint32_t* ringSizes = reinterpret_cast<uint32_t*>(ad.pointer);

        // compute total number of verts (again)
        int numVerts = 0;
        if (numRingSizes > 0) {
          // raw verts
          for (int i = 0; i < numRingSizes; i++) {
            numVerts += (int)ringSizes[i];
          }
          // repeats (first three of each ring)
          numVerts += (numRingSizes * 3);
          // separators (between rings, but not at the end)
          numVerts += (numRingSizes - 1);
          // bounds
          numVerts += 4;
        }

        // entry index to output index remap
        size_t output_row_idx = entryIdxToOutputIdx[entry_idx];
        CHECK_LT(output_row_idx, row_count);

        // first vertex for this row?
        CHECK_LT(static_cast<size_t>(rowid), firstVertPerRowPtr->size());
        size_t first_vert_idx = firstVertPerRowPtr->at(rowid);

        // first poly slot for this row?
        size_t first_poly_idx = rowInfo[output_row_idx].firstPoly;

#if DEBUG_RENDER_POLYGONS && DISABLE_MULTI_THREADING
        int rg = rowInfo[output_row_idx].renderGroup;
        LOG(INFO) << "ridx " << row_idx << ", eidx " << entry_idx << ", rowid " << rowid
                  << ", fvi " << first_vert_idx << ", nv " << numVerts << ", fpi "
                  << first_poly_idx << ", np " << numRingSizes << ", rg " << rg;
#endif

        if (numRingSizes > 0) {
          // write line draw data (all but the bounds)
          lineDrawData[output_row_idx].set(numVerts - 4, first_vert_idx);
          // write bounds draw data (just the bounds)
          boundsDrawData[output_row_idx].set(4, first_vert_idx + numVerts - 4);
        } else {
          // write empty line draw data
          lineDrawData[output_row_idx].set(0, 0, 0);
          // write empty bounds draw data
          boundsDrawData[output_row_idx].set(0, 0, 0);
        }

        // write poly draw data
        for (int i = 0; i < numRingSizes; i++) {
          // this poly
          CHECK_LT(first_poly_idx, poly_count);
          polyDrawData[first_poly_idx++].set(ringSizes[i], first_vert_idx);
          // step
          first_vert_idx += ringSizes[i];
          // skip repeats and separator
          first_vert_idx += 4;
        }

        // get and write shading data
        setRenderDataEntry(data_query_result,
                           crt_row,
                           resultTargets,
                           output_row_idx,
                           entry_idx,
                           rowid_idx,
                           data_query_result.align_bytes,
                           is_projection_query);
      };

  // run it
  START_RENDERER_TIMER(build_rendering_data_timer);
  ExecutorProcessResultRows(*rows, do_work_build_render_data_for_row);
  STOP_RENDERER_TIMER(
      build_rendering_data_timer, nullptr, INFO, "    build rendering data");

  // stop timer
  STOP_RENDERER_TIMER(
      rendering_data_build_timer, nullptr, INFO, "  total rendering data build");

  // start timer
  START_RENDERER_TIMER(cache_create_or_update_timer);

  // build a struct specifying the number of bytes needed for each buffer used
  // for poly rendering:
  // 1) vertex buffer (if we have new data)
  // 2) line draw struct (for strokes/outlines)
  // 3) poly draw struct (for filled polys)
  // 4) bounds draw struct (for filled polys)
  // 5) extra rendering data / rowids
  ::QueryRenderer::PolyTableByteData polyByteData(
      {-1,  // default to keeping existing per-table cache
       static_cast<ssize_t>(lineDrawData.size() *
                            sizeof(::GfxDriver::GL::IndirectDrawVertexData)),
       static_cast<ssize_t>(polyDrawData.size() *
                            sizeof(::GfxDriver::GL::IndirectDrawVertexData)),
       static_cast<ssize_t>(boundsDrawData.size() *
                            sizeof(::GfxDriver::GL::IndirectDrawVertexData)),
       static_cast<ssize_t>(data_query_result.num_data_bytes)});

  if (bHaveNewVertexData) {
    //
    // all-new data
    //

    START_RENDERER_TIMER(cache_create_timer);

    // populate this so the vertex data is replaced too
    polyByteData.numVertBytes = static_cast<ssize_t>(vertexData.size() * sizeof(double));

    // vertex data layout
    std::shared_ptr<::QueryRenderer::QueryDataLayout> vertLayout(
        new ::QueryRenderer::QueryDataLayout(
            {::QueryRenderer::QueryDataLayout::AliasInfo("x", SQLTypeInfo(kDOUBLE, true)),
             ::QueryRenderer::QueryDataLayout::AliasInfo("y",
                                                         SQLTypeInfo(kDOUBLE, true))}));

    // create the cache
    poly_mgr.createPolyTableCache(poly_table_name,
                                  queryStr,
                                  rows,
                                  render_query_data.row_set_mem_owner,
                                  render_query_data.couldRunInSitu(),
                                  gpuId,
                                  polyByteData,
                                  vertLayout,
                                  true);

    // attach these also (separate API now to support in-situ mode where all this
    // happens in a different order)
    poly_mgr.setPolyTableCacheRowsAndPolysPerRenderGroup(
        poly_table_name, queryStr, gpuId, std::move(rowsAndPolysPerRenderGroup));
    poly_mgr.setPolyTableCacheFirstVertPerRow(
        poly_table_name,
        gpuId,
        std::move(firstVertPerRow));  // firstVertPerRow emptied by this

    // set this
    render_query_data.setQueryVboLayout(vertLayout);

    STOP_RENDERER_TIMER(cache_create_timer, nullptr, INFO, "    cache create");

    START_RENDERER_TIMER(vertex_data_push_timer);
    poly_mgr.bufferPolyTableCacheVertexData(
        poly_table_name, queryStr, gpuId, vertexData, polyByteData.numVertBytes);
    STOP_RENDERER_TIMER(vertex_data_push_timer, nullptr, INFO, "    vertex data push");

  } else {
    START_RENDERER_TIMER(cache_update_timer);
    poly_mgr.updatePolyTableCache(poly_table_name,
                                  queryStr,
                                  rows,
                                  render_query_data.row_set_mem_owner,
                                  render_query_data.couldRunInSitu(),
                                  gpuId,
                                  polyByteData,
                                  nullptr,
                                  true);
    poly_mgr.setPolyTableCacheRowsAndPolysPerRenderGroup(
        poly_table_name, queryStr, gpuId, std::move(rowsAndPolysPerRenderGroup));
    STOP_RENDERER_TIMER(cache_update_timer, nullptr, INFO, "    cache update");

    auto cachedLayoutInfo =
        poly_mgr.getPolyTableCacheLayoutInfo(poly_table_name, queryStr);
    CHECK(cachedLayoutInfo.vboLayout);
    render_query_data.setQueryVboLayout(cachedLayoutInfo.vboLayout);
  }

  START_RENDERER_TIMER(rendering_data_push_timer);
  poly_mgr.bufferPolyTableCacheDrawData(poly_table_name,
                                        queryStr,
                                        gpuId,
                                        lineDrawData,
                                        polyDrawData,
                                        boundsDrawData,
                                        polyByteData);
  poly_mgr.bufferPolyTableCachePerRowData(poly_table_name,
                                          queryStr,
                                          gpuId,
                                          data_query_result.data,
                                          polyByteData.numDataBytes);
  STOP_RENDERER_TIMER(
      rendering_data_push_timer, nullptr, INFO, "    rendering data push");

  // unmap any buffers that may have been mapped to CUDA
  poly_mgr.releasePolyTableCacheForRendering(
      poly_table_name, queryStr, gpuId, data_query_result.render_data_layout);

  // update the render query data
  render_query_data.setInSituDataIfUnset(false);
  render_query_data.setQuerySsboLayout(data_query_result.render_data_layout);

  STOP_RENDERER_TIMER(
      cache_create_or_update_timer, nullptr, INFO, "  total cache create/update");
}

enum DependentColumns { XMIN = 0, XMAX, YMIN, YMAX, RENDER_GROUP, MAX_DEPENDENCIES };
using DependentIdxArray = std::array<int, DependentColumns::MAX_DEPENDENCIES>;

template <class T>
struct is_poly_target_value
    : std::integral_constant<
          bool,
          std::is_same<GeoPolyTargetValue, typename std::remove_cv<T>::type>::value ||
              std::is_same<GeoMultiPolyTargetValue,
                           typename std::remove_cv<T>::type>::value> {};

class PolyDataVisitor : public ::boost::static_visitor<>, public ::boost::noncopyable {
 public:
  explicit PolyDataVisitor(std::vector<TargetValue>&& target_vals,
                           const size_t entry_idx,
                           const int polygeo_idx,
                           const DependentIdxArray& poly_deps_idxs)
      : row_target_vals_(std::move(target_vals))
      , entry_idx_(entry_idx)
      , render_group_(INT_MAX) {
    auto& tv = row_target_vals_[polygeo_idx];
    const auto geo_tv = ::boost::get<GeoTargetValue>(&tv);
    CHECK(geo_tv);
    ::boost::apply_visitor(*this, *geo_tv);
    const auto& ring_sizes = getRingSizes();

    // compute total number of verts
    num_verts_ = std::accumulate(ring_sizes.begin(), ring_sizes.end(), 0);
    if (num_verts_) {
      // repeats (first three of each ring)
      num_verts_ += (ring_sizes.size() * 3);
      // separators (between rings, but not at the end)
      num_verts_ += (ring_sizes.size() - 1);
      // bounds
      num_verts_ += 4;
    }

    // extract from xmin/max ymin/max
    bounds_[DependentColumns::XMIN] = extractPolyDataFromTargetValue<double>(
        row_target_vals_[poly_deps_idxs[DependentColumns::XMIN]]);
    bounds_[DependentColumns::XMAX] = extractPolyDataFromTargetValue<double>(
        row_target_vals_[poly_deps_idxs[DependentColumns::XMAX]]);
    bounds_[DependentColumns::YMIN] = extractPolyDataFromTargetValue<double>(
        row_target_vals_[poly_deps_idxs[DependentColumns::YMIN]]);
    bounds_[DependentColumns::YMAX] = extractPolyDataFromTargetValue<double>(
        row_target_vals_[poly_deps_idxs[DependentColumns::YMAX]]);

    render_group_ = extractPolyDataFromTargetValue<int64_t>(
        row_target_vals_[poly_deps_idxs[DependentColumns::RENDER_GROUP]]);
  }

  template <typename T,
            typename std::enable_if<is_poly_target_value<T>::value>::type* = nullptr>
  void operator()(T& poly_tv) const {
    // get ring_sizes
    CHECK(poly_tv.ring_sizes);
    CHECK(poly_tv.coords);

    coords_ = poly_tv.coords;
    ring_sizes_ = poly_tv.ring_sizes;
  }

  template <typename T,
            typename std::enable_if<!is_poly_target_value<T>::value>::type* = nullptr>
  void operator()(T& other_geo_tv) const {
    CHECK(false) << typeid(T).name();
  }

  inline const std::vector<double>& getCoords() const {
    CHECK(coords_);
    return *coords_;
  }
  inline const std::vector<int32_t>& getRingSizes() const {
    CHECK(ring_sizes_);
    return *ring_sizes_;
  }

  inline size_t getEntryIdx() const { return entry_idx_; }
  inline size_t getNumVerts() const { return num_verts_; }
  inline size_t getNumPolys() const { return ring_sizes_ ? ring_sizes_->size() : 0; }
  inline const std::array<double, 4>& getBoundsRef() const { return bounds_; }
  inline int64_t getRenderGroup() const { return render_group_; }
  inline std::vector<TargetValue>& getTargetValuesRef() { return row_target_vals_; }

  static bool by_render_group_then_by_entryidx(
      const std::unique_ptr<PolyDataVisitor>& a,
      const std::unique_ptr<PolyDataVisitor>& b) {
    // we want invalid (-1) to sort to the end not the beginning
    int rga = (a->getRenderGroup() < 0) ? INT_MAX : a->getRenderGroup();
    int rgb = (b->getRenderGroup() < 0) ? INT_MAX : b->getRenderGroup();
    if (rga == rgb) {
      return a->getEntryIdx() < b->getEntryIdx();
    }
    return rga < rgb;
  }

 private:
  template <typename T>
  static T extractPolyDataFromTargetValue(const TargetValue& tv) {
    auto scalarv = ::boost::get<ScalarTargetValue>(&tv);
    CHECK(scalarv) << "Cannot extract bounds from tv - expected a ScalarTargetValue";
    auto boundsv = ::boost::get<T>(scalarv);
    CHECK(boundsv);
    return *boundsv;
  }

  std::vector<TargetValue> row_target_vals_;
  const size_t entry_idx_;
  mutable std::shared_ptr<std::vector<double>> coords_;
  mutable std::shared_ptr<std::vector<int32_t>> ring_sizes_;
  size_t num_verts_;
  std::array<double, 4> bounds_;
  int64_t render_group_;
};

template <class T>
struct is_poly_target_value_ptr
    : std::integral_constant<
          bool,
          std::is_same<GeoPolyTargetValuePtr, typename std::remove_cv<T>::type>::value ||
              std::is_same<GeoMultiPolyTargetValuePtr,
                           typename std::remove_cv<T>::type>::value> {};

/**
 * Handles per-row visitation of geo target values from results sets when the geo return
 * type is set to GeoTargetValueGpuPtr or GeoTargetValuePtr. In both of these modes, any
 * geo data is returned as pointers to the original buffer data and not materialized
 * coordinates. This visitor maintains those pointers to be populated into buffers at a
 * later point.
 */
class PolyPtrVisitor : public ::boost::static_visitor<>, public ::boost::noncopyable {
 public:
  /**
   * @param target_vals Array of target values for all the used columns in a result set.
   * @param entry_idx The entry index in the result set for the current row.
   * @param polygeo_idx The index in the target_vals array for the geo column to be
   *                    rendered.
   * @param coord_byte_sz The byte size for the geo coordinates in the geo column to be
   *                      rendered. If compressed - 4 bytes, otherwise 8.
   * @param poly_deps_idxs An array of indices in the target_vals for the extra dependent
   *                       poly data. As of 05/28/19 that data consists of bounds and
   *                       render group data.
   */
  explicit PolyPtrVisitor(std::vector<TargetValue>&& target_vals,
                          const size_t entry_idx,
                          const int polygeo_idx,
                          const int coord_byte_sz,
                          const DependentIdxArray& poly_deps_idxs)
      : row_target_vals_(std::move(target_vals))
      , entry_idx_(entry_idx)
      , coord_byte_sz_(coord_byte_sz)
      , render_group_(INT_MAX) {
    auto& tv = row_target_vals_[polygeo_idx];
    const auto geo_tv = ::boost::get<GeoTargetValuePtr>(&tv);
    CHECK(geo_tv);
    ::boost::apply_visitor(*this, *geo_tv);

    // extract from xmin/max ymin/max
    bounds_[DependentColumns::XMIN] = extractPolyDataFromTargetValue<double>(
        row_target_vals_[poly_deps_idxs[DependentColumns::XMIN]]);
    bounds_[DependentColumns::XMAX] = extractPolyDataFromTargetValue<double>(
        row_target_vals_[poly_deps_idxs[DependentColumns::XMAX]]);
    bounds_[DependentColumns::YMIN] = extractPolyDataFromTargetValue<double>(
        row_target_vals_[poly_deps_idxs[DependentColumns::YMIN]]);
    bounds_[DependentColumns::YMAX] = extractPolyDataFromTargetValue<double>(
        row_target_vals_[poly_deps_idxs[DependentColumns::YMAX]]);

    render_group_ = extractPolyDataFromTargetValue<int64_t>(
        row_target_vals_[poly_deps_idxs[DependentColumns::RENDER_GROUP]]);
  }

  /**
   * @brief Operator called when boost::apply_vistor is performed. Extracts the geo
   * pointers from the target value.
   */
  template <typename T,
            typename std::enable_if<is_poly_target_value_ptr<T>::value>::type* = nullptr>
  void operator()(T& poly_tv) {
    // // get ring_sizes
    CHECK(poly_tv.ring_sizes_data);
    CHECK(poly_tv.coords_data);

    // assumes the target value being accessed won't be touched again. Anything requiring
    // access to the geo data should use the APIs on this visitor object
    coords_ = std::move(poly_tv.coords_data);
    ring_sizes_ = std::move(poly_tv.ring_sizes_data);
  }

  template <typename T,
            typename std::enable_if<!is_poly_target_value_ptr<T>::value>::type* = nullptr>
  void operator()(T& other_geo_tv) {
    CHECK(false) << typeid(T).name();
  }

  inline const int8_t* getCoordsPtr() const { return coords_->pointer; }
  inline size_t getNumCoords() const {
    // checks that there is valid data in both the rings and coords.
    // If the rings is invalid, we'll force no coords.
    return ring_sizes_->length ? coords_->length / coord_byte_sz_ : 0;
  }
  inline const int8_t* getRingSizesPtr() const { return ring_sizes_->pointer; }
  inline const int32_t* getRingSizes() const {
    return reinterpret_cast<int32_t*>(ring_sizes_->pointer);
  }
  inline size_t getNumRingSizes() const {
    // checks that there is valid data in both the rings and coords.
    // If the coords is invalid, we'll force no rings.
    return coords_->length ? ring_sizes_->length / sizeof(int32_t) : 0;
  }

  inline size_t getEntryIdx() const { return entry_idx_; }
  inline const std::array<double, 4>& getBoundsRef() const { return bounds_; }
  inline int64_t getRenderGroup() const { return render_group_; }
  inline const std::vector<TargetValue>& getTargetValuesRef() const {
    return row_target_vals_;
  }

 private:
  template <typename T>
  static T extractPolyDataFromTargetValue(const TargetValue& tv) {
    auto scalarv = ::boost::get<ScalarTargetValue>(&tv);
    CHECK(scalarv) << "Cannot extract bounds from tv - expected a ScalarTargetValue";
    auto boundsv = ::boost::get<T>(scalarv);
    CHECK(boundsv);
    return *boundsv;
  }

  std::vector<TargetValue> row_target_vals_;
  const size_t entry_idx_;
  const int coord_byte_sz_;
  std::shared_ptr<VarlenDatum> coords_;
  std::shared_ptr<VarlenDatum> ring_sizes_;
  std::array<double, 4> bounds_;
  int64_t render_group_;
};

/**
 * @brief Maintains the visitation state per thread when iterating through a polygon
 * result set.
 */
struct PolyResultSetThreadState {
  /**
   * @param in_start_idx Start entry index of the result set this thread visits.
   * @param in_end_idx End entry index of the result set this thread visits.
   */
  PolyResultSetThreadState(const size_t in_start_idx, const size_t in_end_idx)
      : start_idx(in_start_idx)
      , end_idx(in_end_idx)
      , coords_count(0)
      , rings_count(0)
      , gpu_idx(-1)
      , coords_offset(0)
      , rings_offset(0)
      , row_offset(0) {}

  const size_t start_idx;  // start idx of the result set for this thread block
  const size_t end_idx;    // end idx of the result set

  size_t coords_count;  // total poly coords in this thread block
  size_t rings_count;   // total rings in this thread block

  int gpu_idx;           // gpu idx configured for this thread block
  size_t coords_offset;  // an offset into the final full coord array where this
                         // thread-block's coord data will begin
  size_t rings_offset;   // an offset into the final rings array where this thread block's
                         // ring data will begin
  size_t row_offset;     // an offset into the final query-output-buffer array where this
                         // thread block's ssbo data will begin

  std::map<size_t, size_t>
      visited_rows;  // the result set row indices this thread-block visited

  /*
   * @brief Adds a visited row with poly data to this thread-block
   */
  void addRow(const size_t row_idx,
              const size_t entry_idx,
              const PolyPtrVisitor& poly_row) {
    auto curr_num_coords = poly_row.getNumCoords();
    auto curr_num_rings = poly_row.getNumRingSizes();
    // only add the row if it has renderable data
    if (curr_num_coords > 0 && curr_num_rings > 0) {
      coords_count += curr_num_coords;
      rings_count += curr_num_rings;
      visited_rows.emplace(std::make_pair(row_idx, entry_idx));
    }
  }

  /**
   * @brief Returns the number of rows visited by this thread-block
   */
  inline size_t rowCount() const { return visited_rows.size(); }
};

/**
 * @brief A baseline struct for visiting ScalarTargetValue boost::variant objects.
 * Only operates on the arithmetic values of ScalarTargetValue objects.
 */
struct QueryOutputBufferDataVisitor : ::boost::static_visitor<> {
  QueryOutputBufferDataVisitor(uint8_t* data_ptr) : curr_data_ptr(data_ptr) {}

  uint8_t* curr_data_ptr;

  template <typename T,
            typename std::enable_if<std::is_arithmetic<T>::value>::type* = nullptr>
  void operator()(const T& scalar) {
    // TODO(croot): handle this with specializations or additial compile-time const-expr
    // or something
    constexpr auto type_sz =
        sizeof(typename std::remove_cv<typename std::remove_reference<T>::type>::type);
    static_assert(type_sz == 8 || type_sz == 4, "Requires a type size of 8 or 4");
    auto data_ptr = reinterpret_cast<T*>(curr_data_ptr + (type_sz == 8 ? 0 : 4));
    *data_ptr = scalar;
    curr_data_ptr += type_sz;
  }

  template <typename T,
            typename std::enable_if<!std::is_arithmetic<T>::value>::type* = nullptr>
  void operator()(T& scalar) {
    CHECK(false) << typeid(T).name();
  }
};

/**
 * Template specialization for floats which currently need to be converted to a double.
 */
template <>
void QueryOutputBufferDataVisitor::operator()<float>(const float& scalar) {
  auto data_ptr = reinterpret_cast<double*>(curr_data_ptr);
  *data_ptr = static_cast<double>(scalar);
  curr_data_ptr += sizeof(double);
}

#ifdef HAVE_CUDA
/**
 * @brief Maintains the per-gpu state of polygonal data used to build render buffers.
 * Maintains the per-gpu state of the data used to build polygon render buffers.
 * This polygonal data is usually built while iterating a result set.
 * Post collection of the data, the render buffers can be initialized with a series of
 * methods that allocate the buffers, run thrust operations to populate the buffers from
 * the initial data, and then release the buffers for rendering.
 *
 * The initial data built before the thrust operations has a pre-defined layout, which
 * looks like the following:
 *
 * [Query-output-buffer (qob)][bounds per row][coords per row][rings per row]
 *
 * And the layout of the QOB looks like the following:
 *
 * [--8bytes--] [--8bytes] [--8bytes--][--8bytes--] [--8bytes--][...8bytes per attr...]
 * [Coords Ptr][Bounds Ptr][PRings Ptr] [# PRings] [RenderGroup]  [Rest of the attrs]
 *
 * Coords ptr: byte offset into the coords data for this row
 * Bounds ptr: byte offset into the bounds data for this row
 * PRings ptr: byte offset into the rings data for this row
 * # PRings:   Number of poly rings for this row. The number of vertices/coords from this
 *             row can be derived from the rings.
 * RenderGroup: The render group stored for this row.
 */
class PolyResultBufferInfo {
 public:
  //
  // Geo slot info
  //

  // total # of 8-byte slots for geo-related data in the qob, see above layout
  constexpr static int num_qob_geo_slots = 5;

  // the byte stride of the geo-related slots in the qob - 5 slots, 8 bytes/slot
  constexpr static int qob_geo_stride = num_qob_geo_slots * DefaultNumBytesPerColumnType;

  // 1st geo slot - coords offset per row
  constexpr static int qob_geo_coords_slot = 0;
  constexpr static int qob_geo_coords_slot_offset =
      DefaultNumBytesPerColumnType * qob_geo_coords_slot;

  // 2nd geo slot - bounds offset per row
  constexpr static int qob_geo_bounds_slot = 1;
  constexpr static int qob_geo_bounds_slot_offset =
      DefaultNumBytesPerColumnType * qob_geo_bounds_slot;

  // 3rd geo slot - rings offset per row
  constexpr static int qob_geo_rings_slot = 2;
  constexpr static int qob_geo_rings_slot_offset =
      DefaultNumBytesPerColumnType * qob_geo_rings_slot;

  // 4th geo slot - # rings for the row
  constexpr static int qob_geo_num_rings_slot = 3;
  constexpr static int qob_geo_num_rings_slot_offset =
      DefaultNumBytesPerColumnType * qob_geo_num_rings_slot;

  // 5th geo slot - render group for the row
  constexpr static int qob_geo_render_grp_slot = 4;
  constexpr static int qob_geo_render_grp_slot_offset =
      DefaultNumBytesPerColumnType * qob_geo_render_grp_slot;

  const int gpu_idx;

  // sums for coords, rings, and rows in these buffers
  uint64_t gpu_coord_count{0};
  uint64_t gpu_ring_count{0};
  uint64_t gpu_row_count{0};

  /**
   * @param in_render_manager Render manager reference
   * @param vega_data_table_name The source polygon data table name. Used to grab the
   * right buffers at a later time in the render loop.
   * @param in_gpu_idx Gpu index for these buffers.
   * @param in_qob_stride Full byte stride for the query output buffer.
   * @param is_geo_data_on_device If true, the geo data from the result set is currently
   *                              on the gpu. In this case we can avoid doing any internal
   *                              buffer magic and just keep that data on the gpu and
   *                              access it later.
   * @param coord_byte_sz Byte size of the coordinate data. If compressed, this is 4,
   *                      otherwise 8.
   */
  explicit PolyResultBufferInfo(QueryRenderer::QueryRenderManager& in_render_manager,
                                const std::string& in_vega_data_table_name,
                                const int in_gpu_idx,
                                const size_t in_qob_stride,
                                const bool is_geo_data_on_device,
                                const int coord_byte_sz)
      : gpu_idx(in_gpu_idx)
      , render_manager(in_render_manager)
      , vega_data_table_name(in_vega_data_table_name)
      , qob_stride(in_qob_stride)
      , _is_geo_data_on_device(is_geo_data_on_device)
      , _coord_byte_sz(coord_byte_sz) {}

  ~PolyResultBufferInfo() {
    if (render_allocator) {
      // If we have a render allocator, it means we allocated something on it, so mark it
      // complete.
      render_allocator->markChunkComplete();
    }
  }

  /**
   * Allocates the initial data block for this gpu. Should be called after all the data
   * has been collected. Should also be called on the main thread.
   *
   * This is not thread safe.
   */
  void initializeBufferAndOffsets() {
    // be sure to byte align to 8 bytes. This is necessary in case the render allocator
    // buffer is used for other layers in a multi-layer render. Keeping it 8-byte aligned
    // will avoid misaligned address errors. See: https://jira.omnisci.com/browse/BE-3669
    auto qob_bytes = gpu_row_count * qob_stride;  // QOB
    qob_bytes += qob_bytes % 8;

    uint64_t bounds_bytes{0}, coords_bytes{0}, rings_bytes{0};

    // bounds. NOTE: this will always be 8-byte aligned as long as it's stored as doubles.
    // If that were to change, we'll need to adjust the size for 8-byte alignment.
    bounds_bytes = gpu_row_count * 4 * sizeof(double);

    if (!_is_geo_data_on_device) {
      // if geo data is not on the gpu, then we need to build up the coordinate/rings
      // buffers to bus to gpu.
      coords_bytes = gpu_coord_count * _coord_byte_sz;  // coords
      coords_bytes += coords_bytes % 8;

      rings_bytes = gpu_ring_count * sizeof(int32_t);  // rings
      rings_bytes += rings_bytes % 8;
    }

    bounds_buffer_ptr_offset = qob_bytes;
    coords_buffer_ptr_offset = bounds_buffer_ptr_offset + bounds_bytes;
    rings_buffer_ptr_offset = coords_buffer_ptr_offset + coords_bytes;

    // all together now
    all_data.resize(qob_bytes + bounds_bytes + coords_bytes + rings_bytes, 0);

    CHECK_EQ(all_data.size() % 8, 0u);
  }

  static inline void applyBoundsPtr(uint8_t* row_data_ptr, const size_t bounds_idx) {
    // add the bounds buffer offset to the QOB
    // TODO(croot): can the bounds data be sitting on the device to retrieve? Could we
    // use the "OmniSci_Geo_PolyBoundsPtr" extension function to force that?
    auto bounds_offset_ptr =
        reinterpret_cast<int64_t*>(row_data_ptr + qob_geo_bounds_slot_offset);
    *bounds_offset_ptr = static_cast<int64_t>(
        bounds_idx * sizeof(std::remove_pointer_t<decltype(PolyBufferPtrs::bounds)>));
  }

  static inline void applyCoordsPtrOnDevice(uint8_t* row_data_ptr,
                                            const PolyPtrVisitor& poly_row) {
    // adds the device ptr where the coords for a particular row can be accessed.

    // in this case, the geo data is already sitting on the device, so what we
    // received from the result set is the actual device ptr, so just use that.
    auto coords_offset_ptr =
        reinterpret_cast<int64_t*>(row_data_ptr + qob_geo_coords_slot_offset);
    *coords_offset_ptr = reinterpret_cast<int64_t>(poly_row.getCoordsPtr());
  }

  static inline void applyCoordsPtr(uint8_t* row_data_ptr,
                                    const size_t coords_idx,
                                    const int coord_byte_sz) {
    // add the coords buffer offset to the QOB
    auto coords_offset_ptr =
        reinterpret_cast<int64_t*>(row_data_ptr + qob_geo_coords_slot_offset);
    *coords_offset_ptr = static_cast<int64_t>(coords_idx * coord_byte_sz);
  }

  static inline void applyRingSizesPtrOnDevice(uint8_t* row_data_ptr,
                                               const PolyPtrVisitor& poly_row) {
    // adds the device ptr where the rings for a particular row can be accessed.

    // in this case, the geo data is already sitting on the device, so what we received
    // from the result set is the actual device ptr for the rings, so we can just use
    // that.
    auto rings_offset_ptr =
        reinterpret_cast<int64_t*>(row_data_ptr + qob_geo_rings_slot_offset);
    *rings_offset_ptr = reinterpret_cast<int64_t>(poly_row.getRingSizesPtr());
  }

  static inline void applyRingSizesPtr(uint8_t* row_data_ptr, const size_t rings_idx) {
    // add the rings buffer offset to the QOB
    auto rings_offset_ptr =
        reinterpret_cast<int64_t*>(row_data_ptr + qob_geo_rings_slot_offset);
    *rings_offset_ptr = static_cast<int64_t>(
        rings_idx * sizeof(std::remove_pointer_t<decltype(PolyBufferPtrs::ring_sizes)>));
  }

  static inline void applyNumRings(uint8_t* row_data_ptr,
                                   const PolyPtrVisitor& poly_row) {
    // add the # of rings to the QOB
    auto num_rings_ptr =
        reinterpret_cast<int64_t*>(row_data_ptr + qob_geo_num_rings_slot_offset);
    *num_rings_ptr = static_cast<int64_t>(poly_row.getNumRingSizes());
  }

  static inline void applyRenderGroup(uint8_t* row_data_ptr,
                                      const PolyPtrVisitor& poly_row) {
    // and add the render group to the QOB
    auto render_grp_ptr =
        reinterpret_cast<int64_t*>(row_data_ptr + qob_geo_render_grp_slot_offset);
    *render_grp_ptr = static_cast<int64_t>(poly_row.getRenderGroup());
  }

  static inline void applyResultSetColumns(
      uint8_t* row_data_ptr,
      const PolyPtrVisitor& poly_row,
      const std::unordered_set<int>& ssbo_col_idxs,
      const std::vector<TargetMetaInfo>& result_targets,
      const size_t entry_idx,
      const bool add_rowid) {
    // add the additional column data from the row to the QOB
    auto& target_values = poly_row.getTargetValuesRef();
    QueryOutputBufferDataVisitor visitor(row_data_ptr + qob_geo_stride);
    for (auto col_idx : ssbo_col_idxs) {
      auto col_target = result_targets[col_idx];
      auto& col_tv = target_values[col_idx];
      auto scalar_tv = ::boost::get<ScalarTargetValue>(&col_tv);
      if (!scalar_tv) {
        throw new std::runtime_error(
            "Only scalar target values are currently supported in poly rendering. "
            "Column \"" +
            col_target.get_resname() + "\" is of type " +
            col_target.get_type_info().get_type_name());
      }

      ::boost::apply_visitor(visitor, *scalar_tv);
    }

    if (add_rowid) {
      auto rowid_ptr = reinterpret_cast<int64_t*>(visitor.curr_data_ptr);
      *rowid_ptr = static_cast<int64_t>(entry_idx);
    }
  }

  static inline void applyBoundsData(double* bounds,
                                     const PolyPtrVisitor& poly_row,
                                     size_t& bounds_idx) {
    // Adds the bounds data.
    // NOTE: ThrustPolygons::CopyAndTransformVertexAndBoundsDataFunctor()
    // expects xmin, ymin, xmax, ymax, as that's the form the bounds are stored by
    // query engine
    const auto& row_bounds = poly_row.getBoundsRef();
    bounds[bounds_idx++] = row_bounds[DependentColumns::XMIN];
    bounds[bounds_idx++] = row_bounds[DependentColumns::YMIN];
    bounds[bounds_idx++] = row_bounds[DependentColumns::XMAX];
    bounds[bounds_idx++] = row_bounds[DependentColumns::YMAX];
  }

  template <typename T>
  static inline void applyCoordsData(int8_t* coords,
                                     const PolyPtrVisitor& poly_row,
                                     size_t& coords_idx) {
    // Add the coords, either compressed or uncompressed
    const auto output_coords = reinterpret_cast<T*>(coords);
    const auto row_coords = reinterpret_cast<const T*>(poly_row.getCoordsPtr());
    const auto num_coords = poly_row.getNumCoords();
    for (size_t i = 0; i < num_coords; ++i) {
      output_coords[coords_idx++] = row_coords[i];
    }
  }

  static inline void applyRingSizesData(int32_t* ring_sizes,
                                        const PolyPtrVisitor& poly_row,
                                        size_t& rings_idx) {
    // Add the rings
    const auto row_rings = poly_row.getRingSizes();
    const auto num_rings = poly_row.getNumRingSizes();
    for (size_t i = 0; i < num_rings; ++i) {
      ring_sizes[rings_idx++] = row_rings[i];
    }
  }

  /**
   * @brief applys the per-row data for each thread-state to the render buffers to be
   * bussed to a device for later handling.
   * @param state Thread state holding results from a poly render query.
   * @param poly_row_data The full vector of all visited rows from the query.
   * @param ssbo_col_idxs The indices of all the columns from the query that will go to
   *                      the ssbo.
   * @param result_targets A vector of all the meta info for the resuling columns of the
   *                       query.
   * @param add_rowid If true, a "rowid" column will be automatically added to the ssbo
   *                  data at the end. This will be the entry_idx of the result set where
   *                  this row was extracted.
   */
  void applyThreadStateData(
      const PolyResultSetThreadState& state,
      const std::vector<std::unique_ptr<PolyPtrVisitor>>& poly_row_data,
      const std::unordered_set<int>& ssbo_col_idxs,
      const std::vector<TargetMetaInfo>& result_targets,
      const bool add_rowid) {
    if (!all_data.size()) {
      // empty data on this gpu, so early out.
      return;
    }

    // get the buffer ptrs for the qob, bounds, coords, and rings
    auto buffer_ptrs = _getBufferPtrs();

    size_t coords_idx{state.coords_offset};   // current coords index
    size_t bounds_idx{state.row_offset * 4};  // current bounds index
    size_t rings_idx{state.rings_offset};     // current rings index

    // qob pointer for this row
    uint8_t* row_data_ptr = buffer_ptrs.qob + state.row_offset * qob_stride;

    // Add the row data for every visited row by the thread.
    if (_is_geo_data_on_device) {
      // If the poly geo data is already on the device, then we only need to add the
      // coords/rings ptrs and not worry about bussing any of the actual coords/rings data
      for (auto& row_info : state.visited_rows) {
        size_t row_idx, entry_idx;
        std::tie(row_idx, entry_idx) = row_info;
        const auto& poly_row = *poly_row_data[row_idx];

        applyBoundsPtr(row_data_ptr, bounds_idx);
        applyCoordsPtrOnDevice(row_data_ptr, poly_row);
        applyRingSizesPtrOnDevice(row_data_ptr, poly_row);
        applyNumRings(row_data_ptr, poly_row);
        applyRenderGroup(row_data_ptr, poly_row);
        applyResultSetColumns(
            row_data_ptr, poly_row, ssbo_col_idxs, result_targets, entry_idx, add_rowid);

        // Apply bounds only to the buffers. Coords/rings are already on the device.
        applyBoundsData(buffer_ptrs.bounds, poly_row, bounds_idx);

        row_data_ptr += qob_stride;
      }
    } else {
      // poly geo data is on cpu, so we need to build out the coords/poly buffers to be
      // bussed to gpu for render processing.

      // support GEOINT compressed and uncompressed geo data.
      CHECK(_coord_byte_sz == 8 || _coord_byte_sz == 4) << _coord_byte_sz;
      auto apply_coords_func =
          _coord_byte_sz == 8 ? applyCoordsData<double> : applyCoordsData<int32_t>;
      for (auto& row_info : state.visited_rows) {
        size_t row_idx, entry_idx;
        std::tie(row_idx, entry_idx) = row_info;
        const auto& poly_row = *poly_row_data[row_idx];

        applyBoundsPtr(row_data_ptr, bounds_idx);
        applyCoordsPtr(row_data_ptr, coords_idx, _coord_byte_sz);
        applyRingSizesPtr(row_data_ptr, rings_idx);
        applyNumRings(row_data_ptr, poly_row);
        applyRenderGroup(row_data_ptr, poly_row);

        applyResultSetColumns(
            row_data_ptr, poly_row, ssbo_col_idxs, result_targets, entry_idx, add_rowid);

        // apply bounds, coords, and rings to the buffers.
        applyBoundsData(buffer_ptrs.bounds, poly_row, bounds_idx);
        apply_coords_func(buffer_ptrs.coords, poly_row, coords_idx);
        applyRingSizesData(buffer_ptrs.ring_sizes, poly_row, rings_idx);

        row_data_ptr += qob_stride;
      }
    }
  }

  /**
   * Initializes the render allocator for this gpu and busses the buffer memory to the
   * device. Should be called after applyThreadStateData()
   *
   * This is thread safe.
   */
  void initializeRenderAllocator(RenderAllocatorMap& render_allocator_map) {
    if (all_data.size()) {
      CHECK(!render_allocator);
      render_allocator = render_allocator_map.getRenderAllocator(gpu_idx);
      CHECK(render_allocator);
      auto data_sz = all_data.size();
      render_allocator->alloc(data_sz);
      render_allocator_map.bufferData(
          reinterpret_cast<int8_t*>(all_data.data()), data_sz, gpu_idx);

      qob_base_ptr =
          render_allocator->getBasePtr() + render_allocator->getCurrentChunkOffset();
    }
  }

  /**
   * Runs the first thrust stage. This stage is ultimately used to determine the size of
   * the render buffers that should be allocated. Should be called after
   * initializeRenderAllocator().
   *
   * This is thread safe.
   */
  void runThrustStage1() {
    if (qob_base_ptr) {
      pdc.ConvertStage1(
          gpu_row_count,
          qob_base_ptr,
          qob_stride,
          qob_geo_rings_slot,
          qob_geo_render_grp_slot,
          stage1_row_count,
          stage1_vert_count,
          stage1_poly_count,
          _is_geo_data_on_device
              ? nullptr
              : qob_base_ptr + rings_buffer_ptr_offset);  // only adds rings offset if
                                                          // data is not already on device
    }
  }

  /**
   * Allocates the render buffers for the poly data. This should be called after
   * runThrustStage1.
   *
   * This is not thread safe until a render_manager lock is removed.
   */
  void initializePolyRenderBuffers(const size_t ssbo_align_bytes) {
    // should be run after stage 1 and before stage 2 and run on the main thread (for
    // now)

    if (qob_base_ptr && stage1_vert_count && stage1_row_count && stage1_poly_count) {
      // allocate cache buffers now that we know what size they need to be
      ::QueryRenderer::PolyTableByteData polyByteData(
          // allocate space for uncompressed verts. If verts are compressed, they will be
          // uncompressed in the 2nd thrust stage
          {static_cast<ssize_t>(stage1_vert_count * sizeof(double) * 2),
           static_cast<ssize_t>(stage1_row_count *
                                sizeof(::GfxDriver::GL::IndirectDrawVertexData)),
           static_cast<ssize_t>(stage1_poly_count *
                                sizeof(::GfxDriver::GL::IndirectDrawVertexData)),
           static_cast<ssize_t>(stage1_row_count *
                                sizeof(::GfxDriver::GL::IndirectDrawVertexData)),
           static_cast<ssize_t>(ssbo_align_bytes * stage1_row_count)});

      // create the in-situ buffers
      auto& poly_mgr = render_manager.getPolyMgr();
      buffer_ptrs = poly_mgr.createPolyTableInSituBuffers(
          vega_data_table_name, gpu_idx, polyByteData);

      // switch the buffers we just created to CUDA mode and get their handles
      cuda_handles = poly_mgr.getPolyTableInSituBuffersCudaHandles(buffer_ptrs, gpu_idx);
    }
  }

  /**
   * Runs the second thrust stage. This transforms the original polygonal data to
   * renderable form and stores it in the render buffers initialized from
   * initializePolyRenderBuffers().
   *
   * This is thread safe
   */
  void runThrustStage2(
      const std::vector<uint32_t>& per_row_data_buffer_col_idxs,
      const std::vector<uint32_t>& per_row_data_ssbo_offsets,
      const std::vector<::GfxDriver::BufferAttrType>& per_row_data_buffer_col_types,
      const size_t ssbo_align_bytes,
      const EncodingType geo_enc_type) {
    if (qob_base_ptr && stage1_vert_count && stage1_row_count && stage1_poly_count) {
      // outputs of thrust buffer builder stage 2
      std::vector<uint32_t> active_render_groups;
      std::vector<uint32_t> num_rows_per_active_render_group;
      std::vector<uint32_t> num_polys_per_active_render_group;

      // run stage 2
      // @TODO simplify argument list with structs
      if (_is_geo_data_on_device) {
        pdc.ConvertStage2(stage1_row_count,
                          qob_base_ptr,
                          qob_stride,
                          qob_geo_coords_slot,
                          qob_geo_rings_slot,
                          qob_geo_bounds_slot,
                          ::QueryEngine::Rendering::thrust::TransformMode::kPassThrough,
                          geo_enc_type,
                          per_row_data_buffer_col_idxs,
                          per_row_data_ssbo_offsets,
                          per_row_data_buffer_col_types,
                          ssbo_align_bytes,
                          cuda_handles,
                          active_render_groups,
                          num_rows_per_active_render_group,
                          num_polys_per_active_render_group,
                          qob_base_ptr + bounds_buffer_ptr_offset,
                          nullptr,
                          nullptr);
      } else {
        pdc.ConvertStage2(stage1_row_count,
                          qob_base_ptr,
                          qob_stride,
                          qob_geo_coords_slot,
                          qob_geo_rings_slot,
                          qob_geo_bounds_slot,
                          ::QueryEngine::Rendering::thrust::TransformMode::kPassThrough,
                          geo_enc_type,
                          per_row_data_buffer_col_idxs,
                          per_row_data_ssbo_offsets,
                          per_row_data_buffer_col_types,
                          ssbo_align_bytes,
                          cuda_handles,
                          active_render_groups,
                          num_rows_per_active_render_group,
                          num_polys_per_active_render_group,
                          qob_base_ptr + bounds_buffer_ptr_offset,
                          qob_base_ptr + coords_buffer_ptr_offset,
                          qob_base_ptr + rings_buffer_ptr_offset);
      }

      // build map of rows and polys per render group
      // PolyMark::draw needs this to break up the draw sequence
      rows_polys_per_render_grp =
          std::make_unique<::QueryRenderer::RowsAndPolysPerRenderGroup>();
      for (size_t i = 0; i < active_render_groups.size(); i++) {
        uint32_t rg = active_render_groups[i];
        uint32_t nr = num_rows_per_active_render_group[i];
        uint32_t np = num_polys_per_active_render_group[i];
        CHECK(nr > 0 && np > 0);
        (*rows_polys_per_render_grp)[rg] = std::make_pair(nr, np);
      }
    }
  }

  /**
   * Releases the poly render buffers for rendering - unmaps from cuda->opengl/vulkan
   * This should be called after runThrustStage2().
   *
   * This is not thread safe until locks in QueryRenderManager are cleaned up.
   */
  void releasePolyRenderBuffers(
      std::shared_ptr<::QueryRenderer::QueryDataLayout> vert_layout,
      std::shared_ptr<::QueryRenderer::QueryDataLayout> ssbo_layout) {
    if (qob_base_ptr) {
      auto& poly_mgr = render_manager.getPolyMgr();
      if (rows_polys_per_render_grp) {
        // attach this also
        poly_mgr.setPolyTableInSituBuffersRowsAndPolysPerRenderGroup(
            vega_data_table_name, gpu_idx, std::move(rows_polys_per_render_grp));
      }

      // map buffers back to GL for rendering
      poly_mgr.releasePolyTableInSituBuffersForRendering(
          buffer_ptrs, gpu_idx, vert_layout, ssbo_layout);
    }
  }

 private:
  // FIXME(scb): This aliases the PolyBufferPtrs declared in PerGpuData.h
  struct PolyBufferPtrs {
    uint8_t* qob;
    double* bounds;
    int8_t* coords;  // coords, will be casted later on to handle compressed/uncompressed
    int32_t* ring_sizes;
  };
  /**
   * Gets the buffer ptrs for all the sections - qob, bounds, coords, rings
   */
  PolyBufferPtrs _getBufferPtrs() {
    auto qob = all_data.data();
    return PolyBufferPtrs{
        qob,
        reinterpret_cast<double*>(qob + bounds_buffer_ptr_offset),   // bounds
        reinterpret_cast<int8_t*>(qob + coords_buffer_ptr_offset),   // uncasted coords
        reinterpret_cast<int32_t*>(qob + rings_buffer_ptr_offset)};  // rings
  }

  QueryRenderer::QueryRenderManager& render_manager;
  const std::string& vega_data_table_name;
  const size_t qob_stride;
  const bool _is_geo_data_on_device;
  const int _coord_byte_sz;

  // Render allocator the data here will be bussed to.
  RenderAllocator* render_allocator{nullptr};

  // the start pointer of the buffered data from the render allocator
  int8_t* qob_base_ptr{nullptr};

  // functional object for running the thrust polygon conversions.
  ::QueryEngine::Rendering::thrust::PolygonDataConverter pdc;

  // the render buffer ptrs
  QueryRenderer::PolyBufferPtrs buffer_ptrs;

  // the cuda handles for the above render buffers - needed for thrust
  QueryRenderer::PolyCudaHandles cuda_handles;

  // stores the number of rows and polygons per render group
  QueryRenderer::RowsAndPolysPerRenderGroupUqPtr rows_polys_per_render_grp;

  // outputs of thrust buffer build stage 1:

  // number of non-empty rows
  uint32_t stage1_row_count = 0;
  // total number of verts across all non-empty rows
  uint32_t stage1_vert_count = 0;
  // total number of polys (rings) across all non-empty rows
  uint32_t stage1_poly_count = 0;

  // byte offset to start of bounds data
  uint64_t bounds_buffer_ptr_offset{0};

  // byte offset to start of coords data
  uint64_t coords_buffer_ptr_offset{0};

  // byte offset to start of rings data
  uint64_t rings_buffer_ptr_offset{0};

  std::vector<uint8_t> all_data;  // byte vector containing all data, includes ssbo
                                  // data, coords bytes, bounds bytes, and rings bytes
};                                // namespace
#endif                            // HAVE_CUDA

/**
 * @brief Runs a multi-threaded operation over a container. All the elements of the
 * container are equally distributed over the total number of threads available.
 * @param first Container iterator to start multi-threaded iteration from.
 * @param last Container iterator to end iteration at.
 * @param f Unary function to apply to every element in the container between first and
 *          last.
 */
template <class InputIt, class UnaryFunction>
inline void multithread_container(InputIt first, InputIt last, UnaryFunction f) {
  const size_t num_elems = std::distance(first, last);
  if (!DISABLE_MULTI_THREADING && num_elems > 1) {
    const auto worker_count = static_cast<size_t>(cpu_threads());
    const auto elems_per_thread = num_elems / worker_count;
    auto remainder = static_cast<int64_t>(num_elems % worker_count);
    std::vector<std::future<void>> threads;

    // now launch the threads
    size_t elem_diff = elems_per_thread + (remainder > 0 ? 1 : 0);
    while (first != last && elem_diff > 0) {
      auto last_thread_item = first;
      for (size_t i = 0; i < elem_diff; ++i) {
        // need to find the end itr for this thread using this approach in order to
        // support LegacyForwardIterator containers, which don't support the '+=' operator
        ++last_thread_item;
      }
      threads.push_back(std::async(
          std::launch::async,
          [&](InputIt curr_item, InputIt end_item) {
            for (; curr_item != end_item; ++curr_item) {
              f(&(*curr_item));
            }
          },
          first,
          last_thread_item));
      if (remainder == 1) {
        // we've used up all of the remainder, so use the evenly-divided
        // count the rest of the way
        --elem_diff;
      }
      --remainder;
      first = last_thread_item;
    }

    for (auto& child : threads) {
      child.get();
    }
  } else {
    for (; first != last; ++first) {
      f(&(*first));
    }
  }
}

/**
 * @brief Builds polygon render buffers from a non-insitu query.
 * Builds polygon render buffers from a non-insitu query result set.
 * @param render_manager Render manager singleton.
 * @param query_str Sql query run non-insitu.
 * @param rows The result set from running the query.
 * @param session Current session.
 * @param data_loc The json location for the data block in the vega that defined the
 * query.
 * @param render_query_data The render info object that was passed thru the query
 * engine. Contains useful metadata about the query execution and result.
 * @param result_targets The target meta info for the resulting columns of the result
 * set.
 * @param polygeo_idx The result_targets index of the location of the polygon data
 * column to be rendered.
 * @param rowid_idx The result_targets index of the rowid column, if it exists.
 */
void renderResultPolygonsNonInsitu(::QueryRenderer::QueryRenderManager& render_manager,
                                   const std::string& query_str,
                                   const std::shared_ptr<ResultSet>& rows,
                                   const Catalog_Namespace::SessionInfo& session,
                                   const ::QueryRenderer::JSONLocation& data_loc,
                                   RenderInfo& render_query_data,
                                   const std::vector<TargetMetaInfo>& result_targets,
                                   const int polygeo_idx,
                                   const int rowid_idx) {
#ifdef HAVE_CUDA
  CHECK_GE(polygeo_idx, 0);
  CHECK_LE(static_cast<size_t>(polygeo_idx), result_targets.size());

  // Get the name of the vega data block. This is used as a key in a map to store the
  // poly render buffers in the end.
  const auto name_loc =
      data_loc.getMember(::QueryRenderer::JSONSchema_v1::Data::kNameProp);
  const std::string vega_data_table_name = name_loc.getString();

  // set the appropriate poly return type from the result set. Setting to GpuPtr here to
  // indicate that if any of the geo data is still sitting on gpu to be fetched, leave it
  // there on the gpu, and just return the device pts
  // TODO(croot): Look into direct-memory-access fetching rather than going thru
  // boost::variant
  rows->setGeoReturnType(ResultSet::GeoReturnType::GeoTargetValueGpuPtr);

  // TODO(croot): dynamically handle hit-testing enabling in the vega rather than always
  // adding rowid
  const bool add_rowid = rowid_idx < 0;

  // Capture target column indices for any physical poly columns we need for rendering.
  // These will also be used to tell getRenderDataTemplate() to ignore them when
  // building out the ssbo.
  // TODO(croot): handle the hard coded suffixes better
  const auto poly_column_prefix = result_targets[polygeo_idx].get_resname();
  std::unordered_set<int> ssbo_col_idxs;
  std::unordered_set<unsigned int> physical_column_target_indices_to_ignore{
      static_cast<unsigned int>(polygeo_idx)};
  DependentIdxArray dependent_idxs;
  dependent_idxs.fill(-1);
  std::map<std::string, int> dependent_render_cols = {
      {poly_column_prefix + "_render_group", DependentColumns::RENDER_GROUP},
      {poly_column_prefix + "_xmin", DependentColumns::XMIN},
      {poly_column_prefix + "_xmax", DependentColumns::XMAX},
      {poly_column_prefix + "_ymin", DependentColumns::YMIN},
      {poly_column_prefix + "_ymax", DependentColumns::YMAX}};

  for (int i = 0; i < static_cast<int>(result_targets.size()); i++) {
    const std::string& tn = result_targets[i].get_resname();
    auto itr = dependent_render_cols.find(tn);
    if (itr != dependent_render_cols.end()) {
      physical_column_target_indices_to_ignore.emplace(i);
      dependent_idxs[itr->second] = i;
    } else if (i != polygeo_idx) {
      ssbo_col_idxs.insert(i);
    }
  }
  for (size_t i = 0; i < dependent_idxs.size(); ++i) {
    if (dependent_idxs[i] < 0) {
      throw std::runtime_error("Poly render-dependent column \"" + std::to_string(i) +
                               "\" not found");
    }
  }

  // the target column indices we need
  std::vector<unsigned int> target_column_indices(result_targets.size());
  std::iota(target_column_indices.begin(), target_column_indices.end(), 0);

  // Build out the template for the ssbo buffer.
  auto data_query_result =
      getRenderDataTemplate(result_targets,
                            render_query_data.targets,
                            target_column_indices,
                            physical_column_target_indices_to_ignore,
                            0,
                            rowid_idx,
                            false,
                            false);  // do not allocate a local buffer to place the data
  auto pSSBOLayout = data_query_result.render_data_layout->convertToSSBOLayout();
  CHECK(pSSBOLayout);

  // vertex data layout.
  std::shared_ptr<::QueryRenderer::QueryDataLayout> vertLayout(
      new ::QueryRenderer::QueryDataLayout(
          {::QueryRenderer::QueryDataLayout::AliasInfo("x", SQLTypeInfo(kDOUBLE, true)),
           ::QueryRenderer::QueryDataLayout::AliasInfo("y",
                                                       SQLTypeInfo(kDOUBLE, true))}));

  // the simple data we need to pass to Stage 2 of the thrust process to describe the
  // SSBO We need the output ssbo index slot, the byte offset into the ssbo, and the
  // attr type.
  std::vector<uint32_t> per_row_data_buffer_col_idxs;
  std::vector<uint32_t> per_row_data_ssbo_offsets;
  std::vector<::GfxDriver::BufferAttrType> per_row_data_buffer_col_types;
  uint32_t curr_buf_idx = PolyResultBufferInfo::num_qob_geo_slots;
  const auto addSsboMetaData = [&](const std::string& name) {
    auto offset = pSSBOLayout->getAttributeByteOffset(name);
    auto gl_buffer_attr_type = pSSBOLayout->getAttributeType(name);
    per_row_data_buffer_col_idxs.push_back(curr_buf_idx++);
    per_row_data_ssbo_offsets.push_back(offset);
    switch (gl_buffer_attr_type) {
      case ::GfxDriver::BufferAttrType::kInt:
      case ::GfxDriver::BufferAttrType::kUint:
      case ::GfxDriver::BufferAttrType::kInt64:
      case ::GfxDriver::BufferAttrType::kUint64:
      case ::GfxDriver::BufferAttrType::kFloat:
      case ::GfxDriver::BufferAttrType::kDouble:
        per_row_data_buffer_col_types.push_back(gl_buffer_attr_type);
        break;
      default:
        // @TODO simon.eves
        // do we need to support any other types?
        throw std::runtime_error(
            "Internal Error: In-Situ Geo SSBO has unsupported attr '" + name +
            "' of type " + to_string(gl_buffer_attr_type));
    }
  };

  // then the other attrs in buffer_col_idx order (implicit from being a std::set)
  for (auto idx : ssbo_col_idxs) {
    addSsboMetaData(result_targets[idx].get_resname());
  }
  if (add_rowid) {
    addSsboMetaData("rowid");
  }

  // now we know how many actual buffer columns, we can compute the overall stride
  uint32_t query_output_buffer_stride =
      (ssbo_col_idxs.size() + (add_rowid ? 1 : 0)) * DefaultNumBytesPerColumnType +
      PolyResultBufferInfo::qob_geo_stride;

  // build out the initial vector that stores the per-row data from the result set
  const auto entry_count = rows->entryCount();
  std::vector<std::unique_ptr<PolyPtrVisitor>> poly_row_data(entry_count);

  // check whether we may be gathering geo data that is already on the gpu. In this case
  // we can avoid fetching the data from gpu, and re-bussing, and instead, render
  // directly from that data already on gpu. NOTE: As of 05/23/2019 the result set only
  // holds onto this data on a single gpu. If that ever changes, we'll need to adjust
  // this logic.
  // TODO(croot): If the geo data sitting on gpu is large, we may want to consider
  // re-distributing that across all avalable gpus.
  auto is_geo_data_on_device = rows->isGeoColOnGpu(polygeo_idx);
  const auto result_device_id = rows->getDeviceId();

  if (is_geo_data_on_device && result_device_id != 0) {
    // this is a fail safe in the event that the device_id is not 0. If the device_id is >
    // 0, illegal memory access crashes occur in stage2 of the thrust poly building code.
    // Initial debugging seems to point to a GL->cuda device pairing issue or initialize
    // steps that fail if not on the first device. Stage 1 works fine, which means the
    // data in the QOB on the render allocator and the result-set data on the gpu is fine.
    // It crashes in stage2 when writing to buffers allocated from GL. If the server is
    // forced to be only single-gpu, or the device_id = 0, then this all works fine.
    // Here's an example query using the default render test data that triggers a
    // device_id > 0 with a multi-gpu-configured server:
    //
    // SELECT contributor_state   AS key0,
    //        Sum(amount)         AS color,
    //        Sample(omnisci_geo) AS omnisci_geo
    // FROM   contributions,
    //        us_states
    // WHERE  ( contributions.contributor_state = us_states.stusps )
    //        AND ( us_states.stusps = 'WY' )
    // GROUP  BY key0;
    //
    // It's only when the device_id != 0 that this issue is hit.
    // Until that is resolved, forcing the data off gpu by setting the geo return type to
    // GeoTargetValuePtr.
    //
    // NOTE: forcing this can be a big bottleneck for large poly tables as the data is
    // fetched off gpu row-by-row.
    //
    // TODO(croot): remove this when resolved.
    is_geo_data_on_device = false;
    rows->setGeoReturnType(ResultSet::GeoReturnType::GeoTargetValuePtr);
  }

  // get the CUDA contexts and num gpus. This will be used later in building the buffers
  auto& cuda_device_contexts = render_manager.getCudaMgr()->getDeviceContexts();

  // get num gpus to use. If geo data is already on a device, then forcing number of gpus
  // to 1 as the result set only supports single-device pairing.
  const auto num_gpus = is_geo_data_on_device ? 1 : cuda_device_contexts.size();

  // a gpu idx -> poly data map
  std::unordered_map<int, PolyResultBufferInfo> gpu_idx_to_poly_data_map;
  // NOTE: in distributed, when geo data is serialized on the leaves to be sent to the
  // aggregator, compression is lost. To handle this case, we need to grab the geo type
  // from the result set which knows of this state.
  const auto& geo_col_sql_type = result_targets[polygeo_idx].get_type_info();

  CHECK(geo_col_sql_type.get_compression() == EncodingType::kENCODING_GEOINT ||
        geo_col_sql_type.get_compression() == EncodingType::kENCODING_NONE)
      << "Only supports uncompressed, or geo-int compressed geo data";
  CHECK_EQ(geo_col_sql_type.get_comp_param() % 8, 0);
  CHECK(geo_col_sql_type.get_comp_param() == 32 ||
        geo_col_sql_type.get_comp_param() == 64)
      << "Expecting geo data of size 4 or 8 bytes";
  const auto num_coord_bytes = geo_col_sql_type.get_comp_param() / 8;

  // per-thread callback for capturing a row from the result set
  const auto do_thread_state_capture_row_data =
      [&](PolyResultSetThreadState& thread_state,
          std::vector<TargetValue>&& crt_row,
          const size_t row_idx,
          const size_t entry_idx) {
        poly_row_data[row_idx] = std::make_unique<PolyPtrVisitor>(
            std::move(crt_row), entry_idx, polygeo_idx, num_coord_bytes, dependent_idxs);
        thread_state.addRow(row_idx, entry_idx, *poly_row_data[row_idx]);
      };

  // callback to reduce all the thread states built in the per-thread callback
  const auto do_thread_state_reduction =
      [&](std::vector<PolyResultSetThreadState>& thread_states) {
        const int states_per_gpu =
            num_gpus > thread_states.size()
                // all thread states on a single-gpu - TODO(croot): should this be 1
                // thread-state per gpu yet?
                ? static_cast<int>(thread_states.size())
                // divide thread states across all available gpus
                : static_cast<int>(thread_states.size() / num_gpus);

        // set state_gpu_cnt = states_per_gpu + 1 to force an initialization step the
        // first time thru the for loop below
        int state_gpu_cnt{static_cast<int>(states_per_gpu) + 1};
        int gpu_idx{-1};

        // curr_stats = undefined. Don't touch until it is properly initialized in the for
        // loop
        PolyResultBufferInfo* curr_stats{nullptr};

        // assign the thread-states to a gpu, and build up the per-gpu stats to assist
        // with building the buffers
        for (auto& thread_state : thread_states) {
          if (state_gpu_cnt > states_per_gpu) {
            gpu_idx = is_geo_data_on_device ? result_device_id : (gpu_idx + 1) % num_gpus;

            // now curr_stats is defined
            curr_stats = &gpu_idx_to_poly_data_map
                              .emplace(std::piecewise_construct,
                                       std::forward_as_tuple(gpu_idx),
                                       std::forward_as_tuple(render_manager,
                                                             vega_data_table_name,
                                                             gpu_idx,
                                                             query_output_buffer_stride,
                                                             is_geo_data_on_device,
                                                             num_coord_bytes))
                              .first->second;

            state_gpu_cnt = 0;  // reset
          }
          CHECK(curr_stats);
          CHECK_EQ(thread_state.gpu_idx, -1);
          thread_state.gpu_idx = gpu_idx;
          thread_state.coords_offset = curr_stats->gpu_coord_count;
          thread_state.rings_offset = curr_stats->gpu_ring_count;
          thread_state.row_offset = curr_stats->gpu_row_count;

          curr_stats->gpu_coord_count += thread_state.coords_count;
          curr_stats->gpu_ring_count += thread_state.rings_count;
          curr_stats->gpu_row_count += thread_state.rowCount();

          state_gpu_cnt++;
        }

        // need to initialize the per-gpu buffers. This needs to be done in the main
        // thread to avoid memory contention seg-faults.
        for (auto& item : gpu_idx_to_poly_data_map) {
          item.second.initializeBufferAndOffsets();
        }

        multithread_container(
            thread_states.begin(),
            thread_states.end(),
            [&](const PolyResultSetThreadState* thread_state) {
              auto itr = gpu_idx_to_poly_data_map.find(thread_state->gpu_idx);
              CHECK(itr != gpu_idx_to_poly_data_map.end());
              itr->second.applyThreadStateData(
                  *thread_state, poly_row_data, ssbo_col_idxs, result_targets, add_rowid);
            });

        // now bus the built data buffers to the gpu. From there, we'll build out the poly
        // buffers, using groups and such

        // NOTE: Needed to use a PolyGpuCounts* argument for this lambda for std::async to
        // work. If you use a non-const reference argument to a function called by
        // std::async, it won't compile
        CHECK(render_query_data.render_allocator_map_ptr)
            << "Render allocator map not initialized.";
        multithread_container(gpu_idx_to_poly_data_map.begin(),
                              gpu_idx_to_poly_data_map.end(),
                              [&](decltype(gpu_idx_to_poly_data_map)::value_type* item) {
                                item->second.initializeRenderAllocator(
                                    *render_query_data.render_allocator_map_ptr);
                              });
      };

  // Process the result set and capture row data in a thread-state object.
  START_RENDERER_TIMER(capture_vertex_info_timer);
  const auto row_count = ExecutorProcessResultRows<PolyResultSetThreadState>(
      *rows, do_thread_state_capture_row_data, do_thread_state_reduction);
  poly_row_data.resize(row_count);
  poly_row_data.shrink_to_fit();
  STOP_RENDERER_TIMER(
      capture_vertex_info_timer, nullptr, INFO, "    capture vertex info");

  // TODO(croot): the following per-gpu code to build out the gpu buffers via thrust is
  // done multi-threaded. However, the code is broken out into stages because some of
  // the intermediate steps can not be multi-threaded - namely any render_manager
  // methods. Until those methods can be made thread-safe, the stages will need to be
  // broken up awkwardly like this.

  // run thrust stage 1
  multithread_container(gpu_idx_to_poly_data_map.begin(),
                        gpu_idx_to_poly_data_map.end(),
                        [&](decltype(gpu_idx_to_poly_data_map)::value_type* item) {
                          CHECK_RENDER_CUDA_ERRORS(
                              cuCtxSetCurrent(cuda_device_contexts[item->second.gpu_idx]),
                              item->second.gpu_idx);
                          item->second.runThrustStage1();
                        });

  // NOTE: adding the release scope guard first in case the initialize call fails within
  // that first loop
  ScopeGuard releaseBuffers = [&] {
    // release the render buffers.
    for (auto& item : gpu_idx_to_poly_data_map) {
      item.second.releasePolyRenderBuffers(vertLayout,
                                           data_query_result.render_data_layout);
    }
  };
  // initialize poly render buffers from results of stage 1
  for (auto& item : gpu_idx_to_poly_data_map) {
    item.second.initializePolyRenderBuffers(data_query_result.align_bytes);
  }

  // run thrust stage 2
  multithread_container(gpu_idx_to_poly_data_map.begin(),
                        gpu_idx_to_poly_data_map.end(),
                        [&](decltype(gpu_idx_to_poly_data_map)::value_type* item) {
                          CHECK_RENDER_CUDA_ERRORS(
                              cuCtxSetCurrent(cuda_device_contexts[item->second.gpu_idx]),
                              item->second.gpu_idx);
                          item->second.runThrustStage2(
                              per_row_data_buffer_col_idxs,
                              per_row_data_ssbo_offsets,
                              per_row_data_buffer_col_types,
                              data_query_result.align_bytes,
                              geo_col_sql_type.get_compression());
                        });

  render_query_data.setInSituDataIfUnset(false);
  render_query_data.setQueryVboLayout(vertLayout);
  render_query_data.setQuerySsboLayout(data_query_result.render_data_layout);
#else
  throw std::runtime_error("CUDA is currently required for non-insitu polygon rendering");
#endif  // HAVE_CUDA
}
}  // namespace
#endif  // HAVE_RENDERING

std::shared_ptr<ResultSet> Executor::renderPolygonsNonInSitu(
    const std::string& query_str,
    const ExecutionResult& results,
    const Catalog_Namespace::SessionInfo& session,
    const int render_widget_id,
    const ::QueryRenderer::JSONLocation* data_loc,
    RenderInfo* render_query_data,
    const std::string& poly_table_name) {
#ifdef HAVE_RENDERING
  CHECK(render_query_data);
  CHECK(data_loc && data_loc->isValid());

  // capture the lock acquistion time
  auto clock_begin = timer_start();
  std::lock_guard<std::mutex> lock(execute_mutex_);
  ScopeGuard restore_metainfo_cache = [this] { clearMetaInfoCache(); };
  int64_t queue_time_ms = timer_stop(clock_begin);
  clock_begin = timer_start();
  const auto& rows = results.getRows();
  CHECK(rows);
  const auto session_id = session.get_session_id();

  LOG(INFO) << "renderPolygons: start";
  START_RENDERER_TIMER(total_timer);

  // TODO(croot): we need to reset the cache if the poly table has been modified in any
  // way NOTE: we have to be careful here about appropriately locking for multi-threads.
  // This function can be called thru two separate code paths, one is
  // QueryRenderManager::runRenderRequest(), which uses an appropriate render lock,
  // and the other is thru the old MapDHandler::render(), which also has a render lock
  // which keeps this code safe, but if either of those locks are to be removed, it
  // could leave this code vulnerable without the above lock
  bool changed = false;
  auto& poly_mgr = render_manager_->getPolyMgr();
  bool update = !poly_mgr.hasPolyTableGpuCache(poly_table_name, query_str);
  if (update || changed) {
    // get the column index for "rowid"
    const auto& result_targets = results.getTargetsMeta();
    int rowid_idx = -1, polygeo_idx = -1;
    for (size_t i = 0; i < result_targets.size(); ++i) {
      const auto& col_ti = result_targets[i].get_type_info();
      if (result_targets[i].get_resname() == kRowIdColumnName) {
        CHECK_EQ(kBIGINT, col_ti.get_type());
        rowid_idx = i;
      } else if (IS_GEO_POLY(col_ti.get_type())) {
        polygeo_idx = i;
      }
    }

    const bool useLegacyCache = polygeo_idx < 0;

    if (useLegacyCache) {
      renderLegacyPolygonsNonInsitu(poly_mgr,
                                    query_str,
                                    rows,
                                    session,
                                    *data_loc,
                                    *render_query_data,
                                    poly_table_name,
                                    result_targets,
                                    rowid_idx);
    } else {
      renderResultPolygonsNonInsitu(*render_manager_,
                                    query_str,
                                    rows,
                                    session,
                                    *data_loc,
                                    *render_query_data,
                                    result_targets,
                                    polygeo_idx,
                                    rowid_idx);
    }
  } else {
    auto cachedLayoutInfo =
        poly_mgr.getPolyTableCacheLayoutInfo(poly_table_name, query_str);
    CHECK(cachedLayoutInfo.vboLayout);
    CHECK(cachedLayoutInfo.ssboLayout);
    // TODO(croot): could there be a case where the ssboLayout is unset when we get
    // here? I can't think of a case. Perhaps, if the ssbo layout is undefined, we build
    // it by calling getRenderDataTemplate()
    render_query_data->setQueryVboLayout(cachedLayoutInfo.vboLayout);
    render_query_data->setQuerySsboLayout(cachedLayoutInfo.ssboLayout);
  }

  STOP_RENDERER_TIMER(total_timer, nullptr, INFO, "total");
  LOG(INFO) << "renderPolygons: end";

  int64_t render_time_ms = timer_stop(clock_begin);
  return std::make_shared<ResultSet>(queue_time_ms, render_time_ms, row_set_mem_owner_);
#else   // !HAVE_RENDERING
  CHECK(false);
  return nullptr;
#endif  // HAVE_RENDERING
}

#ifdef HAVE_CUDA
std::shared_ptr<ResultSet> Executor::renderGeoInSitu(
    const InSituGeoRenderType in_situ_geo_render_type,
    const std::string& queryStr,
    const ExecutionResult& results,
    const Catalog_Namespace::SessionInfo& session,
    const int render_widget_id,
    const ::QueryRenderer::JSONLocation* data_loc,
    RenderInfo* render_query_data,
    const std::string& geo_table_name) {
#ifdef HAVE_RENDERING
  CHECK(render_query_data);
  CHECK(render_query_data->hasInSituData());
  CHECK(data_loc && data_loc->isValid());

  // capture the lock acquistion time
  auto clock_begin = timer_start();
  std::lock_guard<std::mutex> lock(execute_mutex_);
  ScopeGuard restore_metainfo_cache = [this] { clearMetaInfoCache(); };
  int64_t queue_time_ms = timer_stop(clock_begin);

  clock_begin = timer_start();

  const auto name_loc =
      data_loc->getMember(::QueryRenderer::JSONSchema_v1::Data::kNameProp);
  const std::string vega_data_table_name = name_loc.getString();

#ifndef NDEBUG
  LOG(INFO) << "renderGeo: start";
#endif

  START_RENDERER_TIMER(total_timer);

  // derive resultTargets from RenderInfo::targets as the ExecutionSet ResultSet is
  // empty
  // @TODO (croot) the one in the ResultSet should not be empty, so fix that
  std::vector<TargetMetaInfo> resultTargets;
  for (const auto& t : render_query_data->targets) {
    const std::string& name = t->get_resname();
    const auto& ti = t->get_expr()->get_type_info();
    resultTargets.emplace_back(name, ti);
  }

  // scan the query result columns for ONE geo column of the appropriate type
  std::string geo_column_name;
  SQLTypeInfo geo_column_type_info;
  switch (in_situ_geo_render_type) {
    case InSituGeoRenderType::kPOLYGONS:
      for (const auto& t : resultTargets) {
        const auto& ti = t.get_type_info();
        if (ti.get_type() == kPOLYGON || ti.get_type() == kMULTIPOLYGON) {
          if (geo_column_name.size()) {
            throw std::runtime_error(
                "Found more than one POLYGON or MULTIPOLYGON column in query result");
          } else {
            geo_column_name = t.get_resname();
            geo_column_type_info = ti;
          }
        }
      }
      if (geo_column_name.size() == 0) {
        throw std::runtime_error(
            "Query result does not contain a POLYGON or MULTIPOLYGON column");
      }
      break;
    case InSituGeoRenderType::kLINES:
      for (const auto& t : resultTargets) {
        const auto ti = t.get_type_info();
        if (ti.get_type() == kLINESTRING) {
          if (geo_column_name.size()) {
            throw std::runtime_error(
                "Found more than one LINESTRING column in query result");
          } else {
            geo_column_name = t.get_resname();
            geo_column_type_info = ti;
          }
        }
      }
      if (geo_column_name.size() == 0) {
        throw std::runtime_error("Query result does not contain a LINESTRING column");
      }
      break;
    default:
      throw std::runtime_error("Unsupported In-Situ Render Type");
      break;
  }

  // determine if the coords column is compressed
  // we only support uncompressed and compressed(32) for now
  // @TODO support more
  EncodingType coords_encoding = geo_column_type_info.get_compression();
  int coords_comp_param = geo_column_type_info.get_comp_param();
  if (!(coords_encoding == kENCODING_NONE ||
        (coords_encoding == kENCODING_GEOINT && coords_comp_param == 32))) {
    throw std::runtime_error(
        "Geo column '" + geo_column_name + "' in table '" + geo_table_name +
        "' has unsupported compression type (must be 'NONE' or 'GEOINT(32)')");
  }

  // start the timer
  clock_begin = timer_start();

  // @TODO (simon) combine these sets of indices into a struct to be passed around

  // get query buffer column indices for the
  // mandatory columns, and all the others
  uint32_t coords_ptr_buffer_col_idx = 0;
  uint32_t ring_sizes_ptr_buffer_col_idx = 0;
  uint32_t bounds_ptr_buffer_col_idx = 0;
  uint32_t render_group_buffer_col_idx = 0;
  std::map<uint32_t, std::string> other_buffer_col_idx_to_name;

  // also capture target column indices for these
  // needed by getRenderDataTemplate()
  // the first one is mandatory
  // the others are captured so we can tell getRenderDataTemplate() to ignore them
  int rowid_target_col_idx = 0;
  unsigned int geo_target_col_idx = 0;
  unsigned int bounds_target_col_idx = 0;
  unsigned int render_group_target_col_idx = 0;

  // first buffer column is 'key' which we skip
  uint32_t buffer_col_idx = 1;
  for (size_t i = 0; i < resultTargets.size(); i++) {
    const auto& t = resultTargets[i];
    const auto& ti = t.get_type_info();
    if (t.get_resname() == geo_column_name) {
      // capture the geo (coords, ring_sizes, and [if multi] poly_rings)
      switch (in_situ_geo_render_type) {
        case InSituGeoRenderType::kLINES:
          CHECK(ti.get_type() == kLINESTRING);
          coords_ptr_buffer_col_idx = buffer_col_idx++;
          buffer_col_idx++;  // skip over coords_num
          geo_target_col_idx = (unsigned int)i;
          break;
        case InSituGeoRenderType::kPOLYGONS:
          CHECK(IS_GEO_POLY(ti.get_type()));
          coords_ptr_buffer_col_idx = buffer_col_idx++;
          buffer_col_idx++;  // skip over coords_num
          ring_sizes_ptr_buffer_col_idx = buffer_col_idx++;
          buffer_col_idx++;  // skip over ring_sizes_num
          geo_target_col_idx = (unsigned int)i;
          if (geo_column_type_info.get_type() == kMULTIPOLYGON) {
            buffer_col_idx += 2;  // skip over poly_rings_ptr and poly_rings_num
          }
          break;
        default:
          break;
      }
    } else if (t.get_resname() == geo_column_name + "_bounds") {
      // capture bounds (just the ptr, cast to a BIGINT)
      CHECK(in_situ_geo_render_type == InSituGeoRenderType::kPOLYGONS);
      CHECK(ti.get_type() == kBIGINT);
      bounds_ptr_buffer_col_idx = buffer_col_idx++;
      bounds_target_col_idx = (unsigned int)i;
    } else if (t.get_resname() == geo_column_name + "_render_group") {
      // capture render group
      CHECK(in_situ_geo_render_type == InSituGeoRenderType::kPOLYGONS);
      CHECK(ti.get_type() == kINT);
      render_group_buffer_col_idx = buffer_col_idx++;
      render_group_target_col_idx = (unsigned int)i;
    } else {
      // capture other column buffer col name and idx
      CHECK(!ti.is_array());
      other_buffer_col_idx_to_name[buffer_col_idx] = t.get_resname();
      buffer_col_idx++;
    }
  }

  // check we've got everything we need
  if (coords_ptr_buffer_col_idx == 0) {
    throw std::runtime_error("Failed to find '" + geo_column_name +
                             "_coords' in query result");
  }
  if (in_situ_geo_render_type == InSituGeoRenderType::kPOLYGONS) {
    if (ring_sizes_ptr_buffer_col_idx == 0) {
      throw std::runtime_error("Failed to find '" + geo_column_name +
                               "_ring_sizes' in query result");
    }
    if (bounds_ptr_buffer_col_idx == 0) {
      throw std::runtime_error("Failed to find '" + geo_column_name +
                               "_bounds' in query result");
    }
    if (render_group_buffer_col_idx == 0) {
      throw std::runtime_error("Failed to find '" + geo_column_name +
                               "_render_group' in query result");
    }
  }

  // now we know how many actual buffer columns, we can compute the overall stride
  uint32_t query_output_buffer_stride = buffer_col_idx * DefaultNumBytesPerColumnType;

  // the target column indices we need
  std::vector<unsigned int> target_column_indices(resultTargets.size());
  std::iota(target_column_indices.begin(), target_column_indices.end(), 0);

  // in-situ render, so always handle as projection query
  const bool is_projection_query = true;

  // get destination for per-row shading data
  // we need the QueryDataLayout, size, and alignment
  // but we don't allocate a local buffer (as the SSBO is populated directly)
  // we only need one of these even for multi-GPU if we don't let it allocate
  // a buffer and compute the num_data_bytes ourselves

  std::unordered_set<unsigned int> target_column_indices_to_ignore;
  switch (in_situ_geo_render_type) {
    case InSituGeoRenderType::kPOLYGONS:
      target_column_indices_to_ignore = {
          geo_target_col_idx, bounds_target_col_idx, render_group_target_col_idx};
      break;
    case InSituGeoRenderType::kLINES:
      target_column_indices_to_ignore = {geo_target_col_idx};
      break;
    default:
      break;
  }

  auto data_query_result =
      getRenderDataTemplate(resultTargets,
                            render_query_data->targets,
                            target_column_indices,
                            target_column_indices_to_ignore,
                            0,  // not allocating buffer so this can be zero
                            rowid_target_col_idx,
                            is_projection_query,
                            false);  // do NOT allocate local per-row buffer

  // get the SSBO layout for the per-row buffer
  CHECK(data_query_result.render_data_layout);

  auto pSSBOLayout = data_query_result.render_data_layout->convertToSSBOLayout();
  CHECK(pSSBOLayout);

  // the simple data we need to pass to Stage 2 to describe the SSBO
  std::vector<uint32_t> per_row_data_buffer_col_idxs;
  std::vector<uint32_t> per_row_data_ssbo_offsets;
  std::vector<::GfxDriver::BufferAttrType> per_row_data_buffer_col_types;

  // then the other attrs in buffer_col_idx order (implicit from being a std::set)
  for (const auto& o : other_buffer_col_idx_to_name) {
    const auto& buffer_col_idx = o.first;
    const auto& name = o.second;
    auto offset = pSSBOLayout->getAttributeByteOffset(name);
    auto gl_buffer_attr_type = pSSBOLayout->getAttributeType(name);
    per_row_data_buffer_col_idxs.push_back(buffer_col_idx);
    per_row_data_ssbo_offsets.push_back(offset);
    switch (gl_buffer_attr_type) {
      case ::GfxDriver::BufferAttrType::kInt:
      case ::GfxDriver::BufferAttrType::kUint:
      case ::GfxDriver::BufferAttrType::kInt64:
      case ::GfxDriver::BufferAttrType::kUint64:
      case ::GfxDriver::BufferAttrType::kFloat:
      case ::GfxDriver::BufferAttrType::kDouble:
        per_row_data_buffer_col_types.push_back(gl_buffer_attr_type);
        break;
      default:
        // @TODO simon.eves
        // do we need to support any other types?
        throw std::runtime_error(
            "Internal Error: In-Situ Geo SSBO has unsupported attr '" + name +
            "' of type " + to_string(gl_buffer_attr_type));
    }
  }

  // vertex data layout
  std::shared_ptr<::QueryRenderer::QueryDataLayout> vertLayout(
      new ::QueryRenderer::QueryDataLayout(
          {::QueryRenderer::QueryDataLayout::AliasInfo("x", SQLTypeInfo(kDOUBLE, true)),
           ::QueryRenderer::QueryDataLayout::AliasInfo("y",
                                                       SQLTypeInfo(kDOUBLE, true))}));

  // get the CUDA contexts
  auto& cudaDeviceContexts = render_manager_->getCudaMgr()->getDeviceContexts();
  int numGpus = (int)cudaDeviceContexts.size();

  //
  // per GPU from here on?
  //

  uint32_t total_query_output_buffer_row_count = 0;
  uint32_t total_row_count = 0;
  uint32_t total_vert_count = 0;
  uint32_t total_item_count = 0;

  // GPU loop

  for (int gpuId = 0; gpuId < numGpus; gpuId++) {
    // get the actual query output buffer size and pointer
    CHECK(render_query_data->render_allocator_map_ptr);
    RenderAllocator* ra =
        render_query_data->render_allocator_map_ptr->getRenderAllocator(gpuId);
    CHECK(ra);
    const auto query_output_buffer_offset = ra->getCurrentChunkOffset();
    const size_t num_query_output_buffer_bytes = ra->getCurrentChunkSize();
    int8_t* query_output_buffer_base_ptr = ra->getBasePtr() + query_output_buffer_offset;
    ScopeGuard chunk_finish = [ra] { ra->markChunkComplete(); };

    if (!num_query_output_buffer_bytes) {
      // This means there was no data written to the buffer via the render allocator so
      // skip
      continue;
    }

    // now we can deduce the number of rows
    // size should a whole multiple of the stride
    // @TODO make this work for all query types
    // currently only works for simple whole-table projections
    // also breaks with multi-fragment tables
    CHECK_EQ(num_query_output_buffer_bytes % query_output_buffer_stride, 0u)
        << "NQOBB=" << num_query_output_buffer_bytes
        << ", QOBS=" << query_output_buffer_stride;
    uint32_t query_output_buffer_row_count =
        num_query_output_buffer_bytes / query_output_buffer_stride;

#ifndef NDEBUG
    {
      std::stringstream ss;
      ss << "{ ";
      bool comma = false;
      for (auto it : other_buffer_col_idx_to_name) {
        if (comma) {
          ss << ", ";
        }
        ss << it.first << " : '" << it.second << "'";
        comma = true;
      }
      ss << " }";
      LOG(INFO) << "DEBUG: BasePtr " << (void*)query_output_buffer_base_ptr
                << " AllocatedSize " << num_query_output_buffer_bytes << " Stride "
                << query_output_buffer_stride << " RowCount "
                << query_output_buffer_row_count << " OBCI " << ss.str();
    }
#endif

    total_query_output_buffer_row_count += query_output_buffer_row_count;

    // no query output rows from this GPU?
    if (query_output_buffer_row_count == 0) {
      continue;
    }

    // set the context for this GPU
    CHECK_RENDER_CUDA_ERRORS(cuCtxSetCurrent(cudaDeviceContexts[gpuId]), gpuId);

    // now completely diverge based on render type
    switch (in_situ_geo_render_type) {
      case InSituGeoRenderType::kPOLYGONS: {
        // make a PolygonDataConverter
        ::QueryEngine::Rendering::thrust::PolygonDataConverter pdc;

        // outputs of stage 1
        uint32_t row_count = 0;   // number of non-empty rows
        uint32_t vert_count = 0;  // total number of verts across all non-empty rows
        uint32_t poly_count =
            0;  // total number of polys (rings) across all non-empty rows

        START_RENDERER_TIMER(thrust_stage1_timer);

        // run stage 1
        pdc.ConvertStage1(query_output_buffer_row_count,
                          query_output_buffer_base_ptr,
                          query_output_buffer_stride,
                          ring_sizes_ptr_buffer_col_idx,
                          render_group_buffer_col_idx,
                          row_count,
                          vert_count,
                          poly_count);

        STOP_RENDERER_TIMER(thrust_stage1_timer, nullptr, INFO, " Thrust Stage 1");

#ifndef NDEBUG
        LOG(INFO) << "DEBUG: query: " << query_output_buffer_row_count
                  << " rows, output: " << row_count << " rows, " << vert_count
                  << " verts, " << poly_count << " polys";
#endif

        total_row_count += row_count;
        total_vert_count += vert_count;
        total_item_count += poly_count;

        // no non-empty rows from this GPU?
        if (row_count == 0) {
          continue;
        }

        // anything to render from this GPU?
        if (vert_count == 0 || poly_count == 0) {
          continue;
        }

        // allocate cache buffers now that we know what size they need to be
        ::QueryRenderer::PolyTableByteData polyByteData(
            {static_cast<ssize_t>(vert_count * sizeof(double) * 2),
             static_cast<ssize_t>(row_count *
                                  sizeof(::GfxDriver::GL::IndirectDrawVertexData)),
             static_cast<ssize_t>(poly_count *
                                  sizeof(::GfxDriver::GL::IndirectDrawVertexData)),
             static_cast<ssize_t>(row_count *
                                  sizeof(::GfxDriver::GL::IndirectDrawVertexData)),
             static_cast<ssize_t>(data_query_result.align_bytes * row_count)});

        // create the in-situ buffers
        auto& poly_mgr = render_manager_->getPolyMgr();
        ::QueryRenderer::PolyBufferPtrs bufferPtrs =
            poly_mgr.createPolyTableInSituBuffers(
                vega_data_table_name, gpuId, polyByteData);

        ScopeGuard releaseBuffers = [&] {
          // map buffers back to GL for rendering, but also be sure they're released on
          // errors as well
          poly_mgr.releasePolyTableInSituBuffersForRendering(
              bufferPtrs, gpuId, vertLayout, data_query_result.render_data_layout);
        };

        // switch the buffers we just created to CUDA mode and get their handles
        ::QueryRenderer::PolyCudaHandles cudaHandles =
            poly_mgr.getPolyTableInSituBuffersCudaHandles(bufferPtrs, gpuId);

        // outputs of stage 2
        std::vector<uint32_t> active_render_groups;
        std::vector<uint32_t> num_rows_per_active_render_group;
        std::vector<uint32_t> num_polys_per_active_render_group;

        START_RENDERER_TIMER(thrust_stage2_timer);

        // run stage 2
        // @TODO simplify argument list with structs
        pdc.ConvertStage2(row_count,
                          query_output_buffer_base_ptr,
                          query_output_buffer_stride,
                          coords_ptr_buffer_col_idx,
                          ring_sizes_ptr_buffer_col_idx,
                          bounds_ptr_buffer_col_idx,
                          ::QueryEngine::Rendering::thrust::TransformMode::kPassThrough,
                          coords_encoding,
                          per_row_data_buffer_col_idxs,
                          per_row_data_ssbo_offsets,
                          per_row_data_buffer_col_types,
                          data_query_result.align_bytes,
                          cudaHandles,
                          active_render_groups,
                          num_rows_per_active_render_group,
                          num_polys_per_active_render_group);

        STOP_RENDERER_TIMER(thrust_stage2_timer, nullptr, INFO, "  Thrust Stage 2");

        // build map of rows and polys per render group
        // PolyMark::draw needs this to break up the draw sequence
        auto rowsAndPolysPerRenderGroup =
            std::make_unique<::QueryRenderer::RowsAndPolysPerRenderGroup>();
        for (size_t i = 0; i < active_render_groups.size(); i++) {
          uint32_t rg = active_render_groups[i];
          uint32_t nr = num_rows_per_active_render_group[i];
          uint32_t np = num_polys_per_active_render_group[i];
          CHECK(nr > 0 && np > 0);
          (*rowsAndPolysPerRenderGroup)[rg] = std::make_pair(nr, np);
        }

        // attach this also
        poly_mgr.setPolyTableInSituBuffersRowsAndPolysPerRenderGroup(
            vega_data_table_name, gpuId, std::move(rowsAndPolysPerRenderGroup));
        break;
      }
      case InSituGeoRenderType::kLINES: {
        // make a LineDataConverter
        ::QueryEngine::Rendering::thrust::LineDataConverter ldc;

        // outputs of stage 1
        uint32_t row_count = 0;   // number of non-empty rows
        uint32_t vert_count = 0;  // total number of verts across all non-empty rows
        uint32_t line_count = 0;  // total number of lines across all non-empty rows

        START_RENDERER_TIMER(thrust_stage1_timer);

        // run stage 1
        ldc.ConvertStage1(query_output_buffer_row_count,
                          query_output_buffer_base_ptr,
                          query_output_buffer_stride,
                          coords_ptr_buffer_col_idx,
                          coords_encoding,
                          row_count,
                          vert_count,
                          line_count);

        STOP_RENDERER_TIMER(thrust_stage1_timer, nullptr, INFO, " Thrust Stage 1");

#ifndef NDEBUG
        LOG(INFO) << "DEBUG: query: " << query_output_buffer_row_count
                  << " rows, output: " << row_count << " rows, " << vert_count
                  << " verts, " << line_count << " lines";
#endif

        total_row_count += row_count;
        total_vert_count += vert_count;
        total_item_count += line_count;

        // no non-empty rows from this GPU?
        if (row_count == 0) {
          continue;
        }

        // anything to render from this GPU?
        if (vert_count == 0 || line_count == 0) {
          continue;
        }

        // allocate cache buffers now that we know what size they need to be
        ::QueryRenderer::LineTableByteData lineByteData(
            {vert_count * sizeof(double) * 2,
             0,
             row_count * data_query_result.align_bytes,
             row_count * sizeof(::GfxDriver::GL::IndirectDrawVertexData),
             0});

        auto& line_mgr = render_manager_->getLineMgr();
        // create the in-situ buffers
        ::QueryRenderer::LineBufferPtrs bufferPtrs =
            line_mgr.createLineTableInSituBuffers(
                vega_data_table_name, gpuId, lineByteData);

        ScopeGuard releaseBuffers = [&] {
          // map buffers back to GL for rendering, but also be sure they're released on
          // errors as well
          line_mgr.releaseLineTableInSituBuffersForRendering(
              bufferPtrs, gpuId, vertLayout, data_query_result.render_data_layout);
        };

        // switch the buffers we just created to CUDA mode and get their handles
        ::QueryRenderer::LineCudaHandles cudaHandles =
            line_mgr.getLineTableInSituBuffersCudaHandles(bufferPtrs, gpuId);

        START_RENDERER_TIMER(thrust_stage2_timer);

        // run stage 2
        ldc.ConvertStage2(query_output_buffer_base_ptr,
                          query_output_buffer_stride,
                          coords_ptr_buffer_col_idx,
                          ::QueryEngine::Rendering::thrust::TransformMode::kPassThrough,
                          coords_encoding,
                          per_row_data_buffer_col_idxs,
                          per_row_data_ssbo_offsets,
                          per_row_data_buffer_col_types,
                          data_query_result.align_bytes,
                          cudaHandles);

        STOP_RENDERER_TIMER(thrust_stage2_timer, nullptr, INFO, "  Thrust Stage 2");
        break;
      }
      default:
        break;
    }
  }  // end of gpu loop

#ifndef NDEBUG
  if (total_query_output_buffer_row_count == 0) {
    LOG(INFO) << "renderGeo: Query returned no result rows on any GPU";
  }
  if (total_row_count == 0) {
    LOG(INFO) << "renderGeo: Query returned no non-empty rows";
  }
  if (total_vert_count == 0 || total_item_count == 0) {
    LOG(INFO) << "renderGeo: Query returned no renderable geometry";
  }
#endif

  // update the render query data
  render_query_data->setInSituDataIfUnset(true);
  render_query_data->setQueryVboLayout(vertLayout);
  render_query_data->setQuerySsboLayout(data_query_result.render_data_layout);

  STOP_RENDERER_TIMER(total_timer, nullptr, INFO, "total");

#ifndef NDEBUG
  LOG(INFO) << "renderGeo: end";
#endif

  int64_t render_time_ms = timer_stop(clock_begin);
  return std::make_shared<ResultSet>(queue_time_ms, render_time_ms, row_set_mem_owner_);
#else   // !HAVE_RENDERING
  CHECK(false);
  return nullptr;
#endif  // HAVE_RENDERING
}
#endif  // HAVE_CUDA

std::shared_ptr<ResultSet> Executor::renderPointsNonInSitu(
    const std::string& queryStr,
    const ExecutionResult& results,
    const Catalog_Namespace::SessionInfo& session,
    const int render_widget_id,
    const ::QueryRenderer::JSONLocation* data_loc,
    RenderInfo* render_query_data) {
#ifdef HAVE_RENDERING
  CHECK(render_query_data && render_query_data->render_allocator_map_ptr &&
        !render_query_data->hasInSituData());

  // capture the lock acquistion time
  auto clock_begin = timer_start();
  std::lock_guard<std::mutex> lock(execute_mutex_);
  ScopeGuard restore_metainfo_cache = [this] { clearMetaInfoCache(); };
  int64_t queue_time_ms = timer_stop(clock_begin);

  clock_begin = timer_start();
  const auto session_id = session.get_session_id();

  // TODO(croot): do something more sophisticated (avail mem, etc.) to determine which
  // gpu to use
  const int gpu_idx = 0;
  auto render_allocator =
      render_query_data->render_allocator_map_ptr->getRenderAllocator(gpu_idx);

  const auto& rows = results.getRows();
  const auto entry_count = rows->entryCount();
  const auto row_count = rows->rowCount(entry_count > kMinRowCountWorthMultiThreading);

  const auto& resultTargets = results.getTargetsMeta();
  const auto rowid_idx = get_rowid_idx(resultTargets);

  std::vector<unsigned int> target_column_indices(resultTargets.size());
  std::iota(target_column_indices.begin(), target_column_indices.end(), 0);
  auto data_query_result = getRenderDataTemplate(resultTargets,
                                                 render_query_data->targets,
                                                 target_column_indices,
                                                 {},
                                                 row_count,
                                                 rowid_idx,
                                                 false,
                                                 true);  // allocate local row data buffer

  const auto do_work = [&data_query_result, &resultTargets, rowid_idx](
                           std::vector<TargetValue>&& crt_row,
                           const size_t row_idx,
                           const size_t resultrow_entry_idx) {
    setRenderDataEntry(data_query_result,
                       crt_row,
                       resultTargets,
                       row_idx,
                       resultrow_entry_idx,
                       rowid_idx,
                       data_query_result.align_bytes,
                       false);
  };

  ExecutorProcessResultRows(*rows, do_work);

  render_allocator->alloc(data_query_result.num_data_bytes);

  render_query_data->render_allocator_map_ptr->bufferData(
      reinterpret_cast<int8_t*>(data_query_result.data.get()),
      data_query_result.num_data_bytes,
      gpu_idx);
  render_query_data->render_allocator_map_ptr->setDataLayout(
      data_query_result.render_data_layout);

  render_query_data->setInSituDataIfUnset(false);
  render_query_data->setQueryVboLayout(data_query_result.render_data_layout);

  int64_t render_time_ms = timer_stop(clock_begin);
  return std::make_shared<ResultSet>(queue_time_ms, render_time_ms, row_set_mem_owner_);
#else
  CHECK(false);
  return nullptr;
#endif  // HAVE_RENDERING
}

std::vector<int32_t> Executor::getStringIds(
    const std::string& col_name,
    const std::vector<std::string>& col_vals,
    const ::QueryRenderer::QueryDataLayout* query_data_layout,
    const ResultSet* results,
    const std::shared_ptr<RowSetMemoryOwner>& row_set_mem_owner,
    const bool warn) const {
#ifdef HAVE_RENDERING
  if (!col_vals.size()) {
    return {};
  }

  auto sdp = getStringDictProxyForRendering(col_name,
                                            this,
                                            this->row_set_mem_owner_,
                                            query_data_layout,
                                            results,
                                            row_set_mem_owner);

  int32_t stringId;
  std::vector<int32_t> stringIds;
  for (const auto& col_val : col_vals) {
    stringId = sdp->getIdOfStringNoGeneration(col_val);
    if (stringId == StringDictionary::INVALID_STR_ID) {
      const auto errStr = "The string \"" + col_val +
                          "\" does not have a valid id in the dictionary-encoded string "
                          "column aliased by \"" +
                          col_name + "\".";
      if (warn) {
        LOG(WARNING) << errStr;
      } else {
        throw std::runtime_error(errStr);
      }
    }
    stringIds.push_back(stringId);
  }
  return stringIds;
#else
  CHECK(false);
  return {};
#endif
}

std::vector<std::string> Executor::getStringsFromIds(
    const std::string& col_name,
    const std::vector<int32_t>& ids,
    const ::QueryRenderer::QueryDataLayout* query_data_layout,
    const ResultSet* results,
    const std::shared_ptr<RowSetMemoryOwner>& row_set_mem_owner) const {
#ifdef HAVE_RENDERING
  if (!ids.size()) {
    return {};
  }

  auto sdp = getStringDictProxyForRendering(col_name,
                                            this,
                                            this->row_set_mem_owner_,
                                            query_data_layout,
                                            results,
                                            row_set_mem_owner);

  std::vector<std::string> stringvals;
  for (const auto& id : ids) {
    stringvals.push_back(sdp->getString(id));
  }
  return stringvals;
#else
  CHECK(false);
  return {};
#endif
}
