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

#include "../../Execute.h"
#include "../../RelAlgExecutionDescriptor.h"

#ifdef HAVE_RENDERING
#include "../../JsonAccessors.h"
#include <QueryRenderer/QueryRenderManager.h>
#include <QueryRenderer/QueryDataLayout.h>

#include <Shared/scope.h>
#include <Shared/thread_count.h>
#include <Shared/measure.h>
#include <numeric>

namespace {

static const int DefaultNumBytesPerColumnType = 8;
static const size_t parallel_rowcnt_cutoff = 10000;

::QueryRenderer::QueryDataLayout::AttrType sql_type_to_render_type(const std::string& attr, const SQLTypeInfo& ti) {
  if (ti.is_fp()) {
    return ::QueryRenderer::QueryDataLayout::AttrType::DOUBLE;
  }
  if (ti.is_integer() || ti.is_boolean() || ti.is_decimal()) {
    return ::QueryRenderer::QueryDataLayout::AttrType::INT64;
  }
  if (ti.is_string()) {
    CHECK_EQ(kENCODING_DICT, ti.get_compression());
    return ::QueryRenderer::QueryDataLayout::AttrType::INT64;
  }
  throw std::runtime_error("The attr \"" + attr + "\" has a sql type of " + ti.get_type_name() +
                           " which is not supported in render queries.");
  return ::QueryRenderer::QueryDataLayout::AttrType::INT64;
}

void set_render_widget(::QueryRenderer::QueryRenderManager* render_manager,
                       const std::string& session_id,
                       const int render_widget_id) {
  CHECK(render_manager);
  if (!render_manager->hasUserWidget(session_id, render_widget_id)) {
    render_manager->addUserWidget(session_id, render_widget_id, true, true);
  }
  render_manager->setActiveUserWidget(session_id, render_widget_id);
}

int get_rowid_idx(const std::vector<TargetMetaInfo>& targets) {
  for (size_t i = 0; i < targets.size(); ++i) {
    if (targets[i].get_resname() == "rowid") {
      const auto& col_ti = targets[i].get_type_info();
      CHECK_EQ(kBIGINT, col_ti.get_type());
      return i;
    }
  }
  return -1;
}

struct ChunkWithMetaInfo {
  const std::shared_ptr<Chunk_NS::Chunk> chunk;
  const ChunkMetadata meta;
};

ChunkWithMetaInfo get_poly_shapes_chunk(const Catalog_Namespace::Catalog& cat,
                                        const TableDescriptor* td,
                                        const std::string& col_name) {
  const auto cd = cat.getMetadataForColumn(td->tableId, col_name);
  CHECK(cd);  // TODO(alex): throw exception instead
  const auto table_info = td->fragmenter->getFragmentsForQuery();
  CHECK_EQ(size_t(1), table_info.fragments.size());  // TODO(alex): throw exception instead
  const auto& fragment = table_info.fragments.front();
  ChunkKey chunk_key{cat.get_currentDB().dbId, td->tableId, cd->columnId, fragment.fragmentId};
  auto chunk_meta_it = fragment.getChunkMetadataMap().find(cd->columnId);
  CHECK(chunk_meta_it != fragment.getChunkMetadataMap().end());
  return {Chunk_NS::Chunk::getChunk(cd,
                                    &cat.get_dataMgr(),
                                    chunk_key,
                                    Data_Namespace::CPU_LEVEL,
                                    0,
                                    chunk_meta_it->second.numBytes,
                                    chunk_meta_it->second.numElements),
          chunk_meta_it->second};
}

size_t get_data_row_size(const std::vector<TargetMetaInfo>& targets,
                         const std::vector<unsigned int>& target_column_indices) {
  size_t sz = 0;
  for (auto index : target_column_indices) {
    const auto& target = targets[index];
    const auto& target_ti = target.get_type_info();
    sz += target_ti.get_logical_size();
  }
  return sz;
}

struct RenderRowIdIndexInfo {
  int idx;
  bool use_idx;
};

struct RenderDataQueryResult {
  std::shared_ptr<::QueryRenderer::QueryDataLayout> render_data_layout;
  std::vector<unsigned int> target_column_indices;
  std::unique_ptr<char[]> data;
  const size_t num_data_bytes;
  const size_t align_bytes;
};

template <typename T>
std::vector<T> getPolyArrayData(const Catalog_Namespace::SessionInfo& session,
                                const TableDescriptor* td,
                                const std::string& col_name) {
  const auto& cat = session.get_catalog();
  const auto chunk_with_meta = get_poly_shapes_chunk(cat, td, col_name);
  CHECK(chunk_with_meta.chunk);
  auto chunk_iter = chunk_with_meta.chunk->begin_iterator(chunk_with_meta.meta);
  const auto row_count = chunk_with_meta.meta.numElements;
  const auto num_threads = std::min(static_cast<uint64_t>(cpu_threads()), row_count);

  std::vector<T> geo_data;
  if (num_threads == 1 || row_count < parallel_rowcnt_cutoff) {
    for (size_t row_pos = 0; row_pos < row_count; ++row_pos) {
      ArrayDatum ad;
      bool is_end;
      ChunkIter_get_nth(&chunk_iter, row_pos, &ad, &is_end);
      CHECK(!is_end);
      CHECK(ad.pointer);
      const auto num_elems = ad.length / sizeof(T);
      const auto data_buf = reinterpret_cast<const T*>(ad.pointer);
      for (size_t i = 0; i < num_elems; ++i) {
        geo_data.push_back(data_buf[i]);
      }
    }
  } else {
    const auto rows_thread = row_count / num_threads;
    const auto remainder_rows = row_count % num_threads;
    std::vector<std::future<size_t>> prefix_sum_threads;
    for (size_t i = 0; i < num_threads; ++i) {
      const auto start_row = i * rows_thread + (i < remainder_rows ? i : remainder_rows);
      const auto end_row = start_row + rows_thread + (i < remainder_rows ? 1 : 0);
      prefix_sum_threads.emplace_back(std::async(std::launch::async,
                                                 [&chunk_iter](const size_t start_row, const size_t end_row) {
                                                   size_t total_num_elems(0);
                                                   for (size_t row_pos = start_row; row_pos < end_row; ++row_pos) {
                                                     ArrayDatum ad;
                                                     bool is_end;
                                                     ChunkIter_get_nth(&chunk_iter, row_pos, &ad, &is_end);
                                                     CHECK(!is_end);
                                                     CHECK(ad.pointer);
                                                     total_num_elems += ad.length / sizeof(T);
                                                   }
                                                   return total_num_elems;
                                                 },
                                                 start_row,
                                                 end_row));
    }
    std::vector<size_t> start_indices;
    for (auto& prefix_sum_thread : prefix_sum_threads) {
      prefix_sum_thread.wait();
    }
    for (auto& prefix_sum_thread : prefix_sum_threads) {
      start_indices.push_back(prefix_sum_thread.get());
    }
    size_t sum(0);
    for (size_t i = 0; i < start_indices.size(); ++i) {
      const auto tmp = start_indices[i];
      start_indices[i] = sum;
      sum += tmp;
    }

    geo_data.resize(sum);
    auto geo_data_ptr = &geo_data[0];
    std::vector<std::thread> buffer_fill_threads;
    for (size_t i = 0; i < num_threads; ++i) {
      const auto start_row = i * rows_thread + (i < remainder_rows ? i : remainder_rows);
      const auto end_row = start_row + rows_thread + (i < remainder_rows ? 1 : 0);
      const auto start_idx = start_indices[i];
      buffer_fill_threads.emplace_back(
          [&chunk_iter, &geo_data_ptr](const size_t start_row, const size_t end_row, const size_t start_idx) {
            auto curr_idx = start_idx;
            for (size_t row_pos = start_row; row_pos < end_row; ++row_pos) {
              ArrayDatum ad;
              bool is_end;
              ChunkIter_get_nth(&chunk_iter, row_pos, &ad, &is_end);
              CHECK(!is_end);
              CHECK(ad.pointer);
              std::memcpy(&(geo_data_ptr[curr_idx]), ad.pointer, ad.length);
              curr_idx += ad.length / sizeof(T);  // TODO(alex): support float as well
            }
          },
          start_row,
          end_row,
          start_idx);
    }
    for (auto& buffer_fill_thread : buffer_fill_threads) {
      buffer_fill_thread.join();
    }
  }

  return geo_data;
}

// TODO(alex): We can cache this template based on the row shape.
RenderDataQueryResult getRenderDataTemplate(const Catalog_Namespace::Catalog* catalog,
                                            ::QueryRenderer::QueryRenderManager* render_manager,
                                            const std::vector<TargetMetaInfo>& targets_meta,
                                            const std::vector<std::shared_ptr<Analyzer::TargetEntry>>& targets,
                                            const std::vector<unsigned int>& target_column_indices,
                                            const size_t entry_count,
                                            const size_t gpuId,
                                            const RenderRowIdIndexInfo& rowid_info,
                                            const ::QueryRenderer::RenderQuerySpecialtyType renderQueryType,
                                            const bool is_projection_query,
                                            const size_t additional_col_count = 0) {
  auto row_size = get_data_row_size(targets_meta, target_column_indices);
  auto align_bytes = target_column_indices.size() * DefaultNumBytesPerColumnType;
  // TODO(croot): support smaller types. This is straight forward
  // to do in a non in-situ data case, but in the in situ case, it appears
  // that all data is encoded into 8-byte chunks. Keeping this consistent
  // in both cases for now.

  if (rowid_info.use_idx && rowid_info.idx < 0) {  // TODO(croot): optionally add the rowid column
                                                   // adding the rowid column automatically if it doesn't exist
    row_size += DefaultNumBytesPerColumnType;
    align_bytes += DefaultNumBytesPerColumnType;
  }

  std::vector<std::string> attr_names;
  std::vector<::QueryRenderer::QueryDataLayout::AttrType> attr_types;
  std::unordered_map<std::string, std::pair<std::string, std::string>> alias_to_name;
  std::unordered_map<std::string, uint64_t> decimal_to_scale;

  for (auto i : target_column_indices) {
    const auto alias = targets_meta[i].get_resname();
    attr_names.push_back(alias);

    if (rowid_info.use_idx && static_cast<int>(i) == rowid_info.idx && !is_projection_query) {
      // Adding the row index as our rowid in these cases, not the rowid of
      // the primary table

      // TODO(croot): can we ever have more than max(size_t) rows?
      attr_types.push_back(::QueryRenderer::QueryDataLayout::AttrType::UINT64);
    } else {
      const auto type_info = targets_meta[i].get_type_info();
      attr_types.push_back(sql_type_to_render_type(alias, type_info));
      if (type_info.is_decimal()) {
        decimal_to_scale.insert(std::make_pair(alias, exp_to_scale(type_info.get_scale())));
      }
    }
  }

  if (targets.size()) {
    CHECK_EQ(targets.size(), targets_meta.size());
    for (int i = 0; i < static_cast<int>(targets_meta.size()); ++i) {
      const auto& te = targets[i];
      const auto alias = te->get_resname();
      CHECK_EQ(alias, targets_meta[i].get_resname());
      const auto target_expr = te->get_expr();
      const auto col_var = dynamic_cast<const Analyzer::ColumnVar*>(target_expr);
      if (col_var) {
        const int col_id = col_var->get_column_id();
        const int table_id = col_var->get_table_id();
        const auto td = catalog->getMetadataForTable(table_id);
        if (td) {
          const auto cd = catalog->getMetadataForColumn(table_id, col_id);
          if (cd) {
            const auto it_ok =
                alias_to_name.insert(std::make_pair(alias, std::make_pair(td->tableName, cd->columnName)));
            CHECK(it_ok.second);
          }
        }
      }
    }
  }

  if (rowid_info.use_idx && rowid_info.idx < 0) {
    attr_names.push_back("rowid");
    attr_types.push_back(::QueryRenderer::QueryDataLayout::AttrType::UINT64);
  }

  // here, we used to override align_bytes with the UBO alignment
  // if we were rendering polys or lines, but now that we're using
  // SSBOs for that, we no longer need to, as the data is tightly
  // and consecutively packed

  CHECK_LE(row_size, align_bytes);

  // For some rendering queries, we may want to pad the returned result with additional values (e.g. duplicate
  // vertices at the beginning and end of each line segment for line strip rendering). additional_col_count
  // allows us to pad the data buffer with additional columns.
  if (additional_col_count > 0) {
    align_bytes += additional_col_count * DefaultNumBytesPerColumnType;
  }

  size_t num_data_bytes = entry_count * align_bytes;

  // setting the rendering/rowid data. Tightly packed at the front of each row
  // with extra padding at end to align with alignBytes.
  auto raw_data = new char[num_data_bytes];
  std::memset(raw_data, 0, num_data_bytes);

  auto query_data_layout =
      new ::QueryRenderer::QueryDataLayout(attr_names, attr_types, alias_to_name, decimal_to_scale);

  return {std::shared_ptr<::QueryRenderer::QueryDataLayout>(query_data_layout),
          target_column_indices,
          std::unique_ptr<char[]>(raw_data),
          num_data_bytes,
          align_bytes};
}

void setLineVertexBufferDataEntry(
    const std::shared_ptr<std::vector<double>>& vertexDataShPtr,
    const ::QueryRenderer::SqlQueryLineJSONParser::LineVertexDataTemplate& vertexDataTemplate,
    const std::vector<TargetValue>& row,
    const std::vector<TargetMetaInfo>& targets,
    const size_t num_duplicate_entries) {
  CHECK_EQ(row.size(), targets.size());

  auto DataFromTargetValue = [](const ScalarTargetValue* scalar_tv, const TargetMetaInfo& target) {
    const auto type_info = target.get_type_info();
    // TODO(adb): are array columns always floating point?
    if (type_info.is_fp() || type_info.is_array()) {
      if (type_info.get_type() == kFLOAT) {
        const auto float_ptr = boost::get<float>(scalar_tv);
        return static_cast<double>(*float_ptr);
      } else {
        const auto double_ptr = boost::get<double>(scalar_tv);
        CHECK(double_ptr);
        return *double_ptr;
      }
    } else {
      const auto i64_ptr = boost::get<int64_t>(scalar_tv);
      CHECK(i64_ptr);
      return static_cast<double>(*i64_ptr);
    }
  };

  int ctr = num_duplicate_entries - 1;
  size_t offset = vertexDataShPtr->size();
  for (auto col_idx : vertexDataTemplate.target_column_indices) {
    const auto tv = row[col_idx];
    const ScalarTargetValue* scalar_tv = boost::get<ScalarTargetValue>(&tv);
    if (scalar_tv) {
      // vertexDataShPtr->push_back(DataFromTargetValue(scalar_tv));
      vertexDataShPtr->push_back(DataFromTargetValue(scalar_tv, targets[col_idx]));
      if (ctr == 0) {
        for (size_t i = 0; i < num_duplicate_entries; i++) {
          vertexDataShPtr->push_back((*vertexDataShPtr)[offset + i]);
        }
      }
      ctr--;
      continue;
    }
    const auto scalar_tv_vector = boost::get<std::vector<ScalarTargetValue>>(&tv);
    CHECK(scalar_tv_vector);
    for (const ScalarTargetValue scalar_tv : *scalar_tv_vector) {
      // vertexDataShPtr->push_back(DataFromTargetValue(&scalar_tv));
      vertexDataShPtr->push_back(DataFromTargetValue(&scalar_tv, targets[col_idx]));
      if (ctr == 0) {
        for (size_t i = 0; i < num_duplicate_entries; i++) {
          vertexDataShPtr->push_back((*vertexDataShPtr)[offset + i]);
        }
      }
      ctr--;
    }
  }
  // Duplicate the last num_duplicate_vertices vertices (in reverse order)
  for (size_t i = 0; i < num_duplicate_entries; i++) {
    vertexDataShPtr->push_back(*(vertexDataShPtr->end() - num_duplicate_entries));
  }
}

void setRenderDataEntry(RenderDataQueryResult& render_data,
                        const std::vector<TargetValue>& row,
                        const std::vector<TargetMetaInfo>& targets,
                        const size_t rowidx,
                        const size_t resultrow_entry_idx,
                        const RenderRowIdIndexInfo& rowid_info,
                        const size_t align_bytes,
                        const bool is_projection_query) {
  CHECK_EQ(row.size(), targets.size());
  auto startoffset = rowidx * align_bytes;
  auto offset = startoffset;

  auto dataptr = render_data.data.get() + offset;
  for (auto col_idx : render_data.target_column_indices) {
    const auto tv = row[col_idx];
    const auto scalar_tv = boost::get<ScalarTargetValue>(&tv);
    const auto i64_ptr = boost::get<int64_t>(scalar_tv);

    // TODO(croot): get attr offset per row from the layout
    // and use here
    if (i64_ptr) {
      if (rowid_info.use_idx && static_cast<int>(col_idx) == rowid_info.idx && !is_projection_query) {
        std::memcpy(dataptr, &resultrow_entry_idx, sizeof(decltype(resultrow_entry_idx)));
        dataptr += sizeof(decltype(resultrow_entry_idx));
      } else {
        std::memcpy(dataptr, i64_ptr, sizeof(int64_t));
        dataptr += sizeof(int64_t);
      }
      continue;
    }
    const auto float_ptr = boost::get<float>(scalar_tv);
    if (float_ptr) {
      const double dval = *float_ptr;  // TODO(alex): remove this conversion
      std::memcpy(dataptr, &dval, sizeof(double));
      dataptr += sizeof(double);
      continue;
    }
    const auto double_ptr = boost::get<double>(scalar_tv);
    CHECK(double_ptr);
    std::memcpy(dataptr, double_ptr, sizeof(double));
    dataptr += sizeof(double);
  }

  if (rowid_info.use_idx && rowid_info.idx < 0) {
    std::memcpy(dataptr, &resultrow_entry_idx, sizeof(decltype(resultrow_entry_idx)));
    dataptr += sizeof(decltype(resultrow_entry_idx));
  }

  CHECK(offset - startoffset <= align_bytes);
}

}  // namespace

#endif  // HAVE_RENDERING

std::string Executor::renderRows(RenderInfo* render_query_data) {
#ifdef HAVE_RENDERING
  CHECK(render_query_data && (render_query_data->isInSituDataFlagUnset() || render_query_data->hasInSituData()));
  render_query_data->setInSituDataIfUnset(true);  // this function is only called in in-situ rendering cases

  std::vector<std::string> attr_names{"key"};
  std::vector<::QueryRenderer::QueryDataLayout::AttrType> attr_types{::QueryRenderer::QueryDataLayout::AttrType::INT64};
  std::unordered_map<std::string, std::pair<std::string, std::string>> alias_to_name;
  std::unordered_map<std::string, uint64_t> decimal_to_scale;
  for (const auto te : render_query_data->targets) {
    const auto alias = te->get_resname();
    attr_names.push_back(alias);
    const auto target_expr = te->get_expr();
    const auto type_info = target_expr->get_type_info();
    attr_types.push_back(sql_type_to_render_type(alias, type_info));
    if (type_info.is_decimal()) {
      decimal_to_scale.insert(std::make_pair(alias, exp_to_scale(type_info.get_scale())));
    }
    const auto col_var = dynamic_cast<const Analyzer::ColumnVar*>(target_expr);
    if (col_var) {
      const int col_id = col_var->get_column_id();
      const int table_id = col_var->get_table_id();
      const auto td = catalog_->getMetadataForTable(table_id);
      if (td) {
        const auto cd = catalog_->getMetadataForColumn(table_id, col_id);
        if (cd) {
          const auto it_ok = alias_to_name.insert(std::make_pair(alias, std::make_pair(td->tableName, cd->columnName)));
          CHECK(it_ok.second);
        }
      }
    }
  }

  // TODO(alex): make it more general, only works for projection queries
  std::shared_ptr<::QueryRenderer::QueryDataLayout> query_data_layout(
      new ::QueryRenderer::QueryDataLayout(attr_names,
                                           attr_types,
                                           alias_to_name,
                                           decimal_to_scale,
                                           ::QueryRenderer::QueryDataLayout::LayoutType::INTERLEAVED,
                                           EMPTY_KEY_64,
                                           0));

  if (!render_query_data->hasVega()) {
    // NOTE: this is a new render call, but we need the
    // query_data_layout for later use, so storing it here
    // TODO(croot): refactor as part of render query validation
    // effort
    render_query_data->setQueryVboLayout(query_data_layout);
    return "";
  }

  CHECK(render_query_data->render_allocator_map_ptr);

  // the following function unmaps the gl buffers used by cuda
  render_query_data->render_allocator_map_ptr->prepForRendering(query_data_layout);

  set_render_widget(render_manager_, render_query_data->session_id, render_query_data->render_widget_id);

  std::shared_ptr<rapidjson::Document> json_doc(new rapidjson::Document());
  json_doc->Parse(render_query_data->render_vega.c_str());
  CHECK(!json_doc->HasParseError());

  render_manager_->configureRender(json_doc, this);

  const auto png_data = render_manager_->renderToPng(3);

  CHECK(png_data.pngDataPtr);
  CHECK(png_data.pngSize);

  return std::string(png_data.pngDataPtr.get(), png_data.pngSize);
#else
  CHECK(false);
  return "";
#endif  // HAVE_RENDERING
}

int64_t Executor::getRowidForPixel(const int64_t x,
                                   const int64_t y,
                                   const std::string& session_id,
                                   const int render_widget_id,
                                   const int pixelRadius) {
#ifdef HAVE_RENDERING
  // DEPRECATED
  set_render_widget(render_manager_, session_id, render_widget_id);

  auto pixelData = render_manager_->getIdAt(x, y, pixelRadius);

  // NOTE: the table id of the above call should be -1,
  // indicating the use of the old APIs
  CHECK(std::get<0>(pixelData) == -1);

  return std::get<1>(pixelData);
#else
  CHECK(false);
  return 0;
#endif  // HAVE_RENDERING
}

std::shared_ptr<ResultSet> Executor::renderLines(const std::string& queryStr,
                                                 const ExecutionResult& results,
                                                 const Catalog_Namespace::SessionInfo& session,
                                                 const int render_widget_id,
                                                 const rapidjson::Value& data_desc,
                                                 RenderInfo* render_query_data,
                                                 const bool is_projection_query) {
#ifdef HAVE_RENDERING
#ifdef HAVE_CUDA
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
  session.get_catalog().get_dataMgr().cudaMgr_->setContext(gpu_idx);

  const auto& rows = results.getRows();
  const auto entry_count = rows->entryCount();
  const auto row_count = rows->rowCount(entry_count > parallel_rowcnt_cutoff);

  const auto& resultTargets = results.getTargetsMeta();
  const auto rowid_idx = get_rowid_idx(resultTargets);

  CHECK(data_desc.HasMember("name"));
  auto mitr = data_desc.FindMember("name");
  CHECK(mitr->value.IsString());
  std::string vega_data_table_name = mitr->value.GetString();

  // TODO(adb): Determine whether or not to use indices based on the vega specification
  bool use_index_buffer = false;

  std::unordered_map<std::string, unsigned int> query_column_indices;
  unsigned int query_column_index_ctr = 0;
  for (const auto& target : resultTargets) {
    query_column_indices.insert(std::make_pair(target.get_resname(), query_column_index_ctr++));
  }

  // Parse vega specification to get vertex layout and indices of vertex columns in query
  auto itr = data_desc.FindMember("format");
  CHECK(itr != data_desc.MemberEnd());
  auto vertex_layout = ::QueryRenderer::SqlQueryLineJSONParser::SetVertexLayout(itr->value);
  const auto lineVertexQueryTargets =
      ::QueryRenderer::SqlQueryLineJSONParser::SetVertexQueryTargets(itr->value, query_column_indices, vertex_layout);

  // Populate data query indices
  std::vector<unsigned int> data_query_indices;
  std::set<unsigned int> vertex_query_col_index_set(lineVertexQueryTargets.primary_vertex_query_indices.begin(),
                                                    lineVertexQueryTargets.primary_vertex_query_indices.end());
  vertex_query_col_index_set.insert(lineVertexQueryTargets.secondary_vertex_query_indices.begin(),
                                    lineVertexQueryTargets.secondary_vertex_query_indices.end());
  for (unsigned int i = 0; i < resultTargets.size(); i++) {
    auto itr = vertex_query_col_index_set.find(i);
    if (itr == vertex_query_col_index_set.end()) {
      data_query_indices.push_back(i);
    }
  }

  std::vector<::QueryRenderer::SqlQueryLineJSONParser::LineDrawBufferData> lineDrawBufferDataVec;

  std::pair<::QueryRenderer::SqlQueryLineJSONParser::LineVertexDataTemplate,
            ::QueryRenderer::SqlQueryLineJSONParser::LineVertexDataTemplate>
      vertexDataTemplate{{lineVertexQueryTargets.primary_vertex_query_indices, 2 * DefaultNumBytesPerColumnType},
                         {lineVertexQueryTargets.secondary_vertex_query_indices, 2 * DefaultNumBytesPerColumnType}};

  auto data_query_result = getRenderDataTemplate(catalog_,
                                                 render_manager_,
                                                 resultTargets,
                                                 render_query_data->targets,
                                                 data_query_indices,
                                                 row_count,
                                                 gpu_idx,
                                                 RenderRowIdIndexInfo({rowid_idx, true}),
                                                 ::QueryRenderer::RenderQuerySpecialtyType::LINES,
                                                 is_projection_query);

  std::vector<::Rendering::GL::Resources::IndirectDrawVertexData> indvboData(row_count);
  std::vector<::Rendering::GL::Resources::IndirectDrawIndexData> indiboData;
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
                        use_index_buffer,
                        is_projection_query](
      const std::vector<TargetValue>& crt_row,
      const size_t row_idx,
      const size_t resultrow_entry_idx,
      size_t& vertex_ctr,
      ::QueryRenderer::SqlQueryLineJSONParser::LineDrawBufferData& lineDrawBufferData) {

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
                       RenderRowIdIndexInfo({rowid_idx, true}),
                       data_query_result.align_bytes,
                       is_projection_query);

    const auto numVerts =
        (lineDrawBufferData.primary_vertices_ptr->size() + lineDrawBufferData.secondary_vertices_ptr->size()) / 2 -
        vertex_ctr;
    indvboData[row_idx] = ::Rendering::GL::Resources::IndirectDrawVertexData(numVerts, -1);

    if (use_index_buffer) {
      // TODO(adb): support indices and indirect draw index buffer
      indiboData[row_idx] = ::Rendering::GL::Resources::IndirectDrawIndexData();
    }

    vertex_ctr += numVerts;
  };

  if (!rows->isTruncated() && entry_count > parallel_rowcnt_cutoff) {
    const size_t worker_count = cpu_threads();
    std::vector<size_t> worker_vertex_counts(worker_count, 0);
    std::vector<std::vector<size_t>> worker_rowid_assignment(worker_count);
    size_t approx_count_per_worker = row_count / worker_count;
    {
      // Since the workload can exhibit high skew, each thread returns a measure of whether or not work was done along
      // with the parsed draw buffer data. This approach avoids extra cuMemCpy calls later.
      std::vector<std::future<std::pair<bool, ::QueryRenderer::SqlQueryLineJSONParser::LineDrawBufferData>>>
          buffer_threads;
      std::atomic<size_t> row_idx{0};
      for (size_t i = 0, start_entry = 0, stride = (entry_count + worker_count - 1) / worker_count;
           i < worker_count && start_entry < entry_count;
           ++i, start_entry += stride) {
        const auto end_entry = std::min(start_entry + stride, entry_count);
        buffer_threads.push_back(
            std::async(std::launch::async,
                       [&rows,
                        &do_work,
                        &lineVertexQueryTargets,
                        &worker_vertex_counts,
                        &worker_rowid_assignment,
                        &row_idx,
                        &approx_count_per_worker](const size_t start, const size_t end, const size_t worker_idx) {

                         worker_rowid_assignment[worker_idx].reserve(approx_count_per_worker);

                         ::QueryRenderer::SqlQueryLineJSONParser::LineDrawBufferData lineDrawBufferData;
                         lineDrawBufferData.primary_vertices_ptr = std::make_shared<std::vector<double>>();
                         lineDrawBufferData.primary_vertices_ptr->reserve(
                             approx_count_per_worker * lineVertexQueryTargets.primary_vertex_query_indices.size());

                         lineDrawBufferData.secondary_vertices_ptr = std::make_shared<std::vector<double>>();
                         lineDrawBufferData.secondary_vertices_ptr->reserve(
                             approx_count_per_worker * lineVertexQueryTargets.secondary_vertex_query_indices.size());
                         for (size_t i = start; i < end; ++i) {
                           const auto crt_row = rows->getRowAtNoTranslations(i);
                           if (!crt_row.empty()) {
                             size_t cur_row_idx = row_idx.fetch_add(1);
                             worker_rowid_assignment[worker_idx].push_back(cur_row_idx);
                             do_work(crt_row, cur_row_idx, i, worker_vertex_counts[worker_idx], lineDrawBufferData);
                           }
                         }

                         if ((lineDrawBufferData.primary_vertices_ptr->size() == 0) &&
                             (lineDrawBufferData.secondary_vertices_ptr->size() == 0)) {
                           return std::make_pair(false, ::QueryRenderer::SqlQueryLineJSONParser::LineDrawBufferData{});
                         }
                         return std::make_pair(true, lineDrawBufferData);
                       },
                       start_entry,
                       end_entry,
                       i));
      }
      lineDrawBufferDataVec.reserve(worker_count);

      for (auto& child : buffer_threads) {
        child.wait();
      }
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
            [&indvboData, &indiboData, &worker_rowid_assignment, &worker_vertex_counts](const size_t worker_idx) {

              // vertex_ctr_offset is the number of vertices processed by all other workers that came before this one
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
        child.wait();
      }
      for (auto& child : buffer_threads) {
        child.get();
      }
    }
  } else {
    lineDrawBufferDataVec.emplace_back();
    auto& lineDrawBufferData = lineDrawBufferDataVec[0];
    lineDrawBufferData.primary_vertices_ptr = std::make_shared<std::vector<double>>();
    lineDrawBufferData.primary_vertices_ptr->reserve(row_count *
                                                     lineVertexQueryTargets.primary_vertex_query_indices.size());

    lineDrawBufferData.secondary_vertices_ptr = std::make_shared<std::vector<double>>();
    lineDrawBufferData.secondary_vertices_ptr->reserve(row_count *
                                                       lineVertexQueryTargets.secondary_vertex_query_indices.size());
    size_t row_idx = 0;
    size_t vertex_ctr = 0;
    for (size_t i = 0; i < entry_count; ++i) {
      if (rows->isRowAtTruncated(i)) {
        continue;
      }

      const auto crt_row = rows->getRowAtNoTranslations(i);
      if (crt_row.empty()) {
        continue;
      }
      do_work(crt_row, row_idx, i, vertex_ctr, lineDrawBufferData);
      indvboData[row_idx].firstIndex = vertex_ctr - indvboData[row_idx].count;

      row_idx++;
    }
  }

  // If the buffer layout is interleaved, secondaryVertexData.data will be size 0
  size_t num_vertex_bytes = 0;
  for (const auto& workerVertexIndexData : lineDrawBufferDataVec) {
    num_vertex_bytes +=
        (workerVertexIndexData.primary_vertices_ptr->size() + workerVertexIndexData.secondary_vertices_ptr->size()) *
        DefaultNumBytesPerColumnType;
  }

  ::QueryRenderer::LineTableByteData lineByteData(
      {static_cast<int>(num_vertex_bytes),
       -1,
       static_cast<int>(data_query_result.num_data_bytes),
       static_cast<int>(row_count * sizeof(::Rendering::GL::Resources::IndirectDrawVertexData)),
       static_cast<int>(use_index_buffer ? row_count * sizeof(::Rendering::GL::Resources::IndirectDrawIndexData) : 0)});

  std::shared_ptr<::QueryRenderer::QueryDataLayout> vertLayout(new ::QueryRenderer::QueryDataLayout(
      {"x", "y"},
      {::QueryRenderer::QueryDataLayout::AttrType::DOUBLE, ::QueryRenderer::QueryDataLayout::AttrType::DOUBLE},
      {{}},
      {{}},
      vertex_layout));

  // get cuda handles for each of the 5 buffers for line rendering
  auto lineDataCudaHandles = render_manager_->getLineTableCudaHandles(vega_data_table_name, lineByteData, gpu_idx);

  // use simple cuda driver calls to push data to buffers
  size_t cuVertexByteOffset = 0;
  for (const auto& lineDrawBufferData : lineDrawBufferDataVec) {
    cuMemcpyHtoD(reinterpret_cast<CUdeviceptr>(lineDataCudaHandles.verts.handle) + cuVertexByteOffset,
                 &(*lineDrawBufferData.primary_vertices_ptr)[0],
                 lineDrawBufferData.primary_vertices_ptr->size() * DefaultNumBytesPerColumnType);
    cuVertexByteOffset += lineDrawBufferData.primary_vertices_ptr->size() * DefaultNumBytesPerColumnType;
    if (vertex_layout == ::QueryRenderer::QueryDataLayout::LayoutType::SEQUENTIAL) {
      cuMemcpyHtoD(reinterpret_cast<CUdeviceptr>(lineDataCudaHandles.verts.handle) + cuVertexByteOffset,
                   &(*lineDrawBufferData.secondary_vertices_ptr)[0],
                   lineDrawBufferData.secondary_vertices_ptr->size() * DefaultNumBytesPerColumnType);
      cuVertexByteOffset += lineDrawBufferData.secondary_vertices_ptr->size();
    }
  }

  if ((lineByteData.numIndexBytes > 0) && lineDataCudaHandles.indices.handle) {
    size_t cuIndexByteOffset = 0;
    for (const auto& lineDrawBufferData : lineDrawBufferDataVec) {
      cuMemcpyHtoD(reinterpret_cast<CUdeviceptr>(lineDataCudaHandles.indices.handle),
                   &(*lineDrawBufferData.indices_ptr)[0] + cuIndexByteOffset,
                   lineDrawBufferData.indices_ptr->size() * sizeof(unsigned int));
      cuIndexByteOffset += lineDrawBufferData.indices_ptr->size() * sizeof(unsigned int);
    }
  }

  cuMemcpyHtoD(reinterpret_cast<CUdeviceptr>(lineDataCudaHandles.perRowData.handle),
               data_query_result.data.get(),
               lineByteData.numRowDataBytes);

  cuMemcpyHtoD(reinterpret_cast<CUdeviceptr>(lineDataCudaHandles.indirectVertexStruct.handle),
               &indvboData[0],
               lineByteData.numIndirectVertexBytes);

  if (use_index_buffer) {
    cuMemcpyHtoD(reinterpret_cast<CUdeviceptr>(lineDataCudaHandles.indirectIndexStruct.handle),
                 &indiboData[0],
                 lineByteData.numIndirectIndexBytes);
  }

  render_manager_->setLineQueryReadyForRender(
      vega_data_table_name, gpu_idx, data_query_result.render_data_layout, vertLayout);

  render_query_data->setQueryVboLayout(vertLayout);
  render_query_data->setQuerySsboLayout(data_query_result.render_data_layout);

  int64_t render_time_ms = timer_stop(clock_begin);
  return std::make_shared<ResultSet>("", queue_time_ms, render_time_ms, row_set_mem_owner_);
#else
  LOG(ERROR) << "Cannot run renderLineData() without cuda enabled";
  return std::make_shared<ResultSet>("", 0, 0, nullptr);
#endif  // HAVE_CUDA
#else
  CHECK(false);
  return nullptr;
#endif  // HAVE_RENDERING
}

std::shared_ptr<ResultSet> Executor::renderPolygons(const std::string& queryStr,
                                                    const ExecutionResult& results,
                                                    const Catalog_Namespace::SessionInfo& session,
                                                    const int render_widget_id,
                                                    const rapidjson::Value& data_desc,
                                                    RenderInfo* render_query_data,
                                                    const std::string* render_config_json,
                                                    const bool is_projection_query,
                                                    const std::string& poly_table_name) {
#ifdef HAVE_RENDERING
#ifdef HAVE_CUDA
  CHECK(render_query_data);

  // capture the lock acquistion time
  auto clock_begin = timer_start();
  std::lock_guard<std::mutex> lock(execute_mutex_);
  ScopeGuard restore_metainfo_cache = [this] { clearMetaInfoCache(); };
  int64_t queue_time_ms = timer_stop(clock_begin);
  clock_begin = timer_start();
  const auto& rows = results.getRows();
  const auto session_id = session.get_session_id();

  std::string polyTableName = poly_table_name;
  if (data_desc.HasMember("dbTableName")) {
    polyTableName = json_str(field(data_desc, "dbTableName"));
  }
  CHECK(polyTableName.size());

  // TODO(croot): we need to reset the cache if the poly table has been modified in any way
  // NOTE: we have to be careful here about appropriately locking for multi-threads.
  // This function can be called thru two separate code paths, one is
  // QueryRenderManager::runRenderRequest(), which uses an appropriate render lock,
  // and the other is thru the old MapDHandler::render(), which also has a render lock
  // which keeps this code safe, but if either of those locks are to be removed, it
  // could leave this code vulnerable without the above lock
  bool changed = false;
  bool update = !render_manager_->hasPolyTableGpuCache(polyTableName, queryStr);
  if (update || changed) {
    const int gpuId = render_manager_->getPolyTableCacheGpuIdx(polyTableName);
    session.get_catalog().get_dataMgr().cudaMgr_->setContext(gpuId);

    std::string shape_col_group = "mapd";
    if (data_desc.HasMember("shapeColGroup")) {
      shape_col_group = json_str(field(data_desc, "shapeColGroup"));
    }

    // initialize the poly rendering data
    const auto& cat = session.get_catalog();
    const auto td = cat.getMetadataForTable(polyTableName);
    CHECK(td);  // TODO(alex): throw exception instead

    clock_begin = timer_start();
    const auto entry_count = rows->entryCount();
    const auto row_count = rows->rowCount(entry_count > parallel_rowcnt_cutoff);

    const auto lineloop_chunk_with_meta = get_poly_shapes_chunk(cat, td, shape_col_group + "_geo_linedrawinfo");
    CHECK(lineloop_chunk_with_meta.chunk);
    auto lineloop_chunk_iter = lineloop_chunk_with_meta.chunk->begin_iterator(lineloop_chunk_with_meta.meta);
    const auto lineloop_count = lineloop_chunk_with_meta.meta.numElements;

    CHECK(row_count <= lineloop_count);

    std::vector<::Rendering::GL::Resources::IndirectDrawVertexData> lineDrawData(row_count);
    std::vector<::Rendering::GL::Resources::IndirectDrawIndexData> polyDrawData(row_count);

    const auto polydraw_chunk_with_meta = get_poly_shapes_chunk(cat, td, shape_col_group + "_geo_polydrawinfo");
    CHECK(polydraw_chunk_with_meta.chunk);
    auto polydata_chunk_iter = polydraw_chunk_with_meta.chunk->begin_iterator(polydraw_chunk_with_meta.meta);
    const auto polydata_count = polydraw_chunk_with_meta.meta.numElements;

    CHECK(polydata_count == lineloop_count);

    const auto& resultTargets = results.getTargetsMeta();
    const auto rowid_idx = get_rowid_idx(resultTargets);
    CHECK(rowid_idx >= 0);

    std::vector<unsigned int> target_column_indices(resultTargets.size());
    std::iota(target_column_indices.begin(), target_column_indices.end(), 0);

    auto data_query_result = getRenderDataTemplate(catalog_,
                                                   render_manager_,
                                                   resultTargets,
                                                   render_query_data->targets,
                                                   target_column_indices,
                                                   row_count,
                                                   gpuId,
                                                   RenderRowIdIndexInfo({rowid_idx, true}),
                                                   ::QueryRenderer::RenderQuerySpecialtyType::POLYS,
                                                   is_projection_query);

    const auto do_work = [&poly_table_name,
                          rowid_idx,
                          &lineloop_chunk_iter,
                          &lineDrawData,
                          &polydata_chunk_iter,
                          &polyDrawData,
                          &data_query_result,
                          &resultTargets,
                          is_projection_query](
        const std::vector<TargetValue>& crt_row, const size_t row_idx, const size_t resultrow_entry_idx) {
      const auto tv = crt_row[rowid_idx];
      const auto scalar_tv = boost::get<ScalarTargetValue>(&tv);
      const auto rowid_ptr = boost::get<int64_t>(scalar_tv);
      CHECK(rowid_ptr);

      ArrayDatum ad;
      bool is_end;
      ChunkIter_get_nth(&lineloop_chunk_iter, *rowid_ptr, &ad, &is_end);
      CHECK(!is_end);
      CHECK(ad.pointer);
      auto num_elems = ad.length / sizeof(uint32_t);  // TODO(alex): support other integer sizes as well
      auto ui32_buff = reinterpret_cast<const uint32_t*>(ad.pointer);
      if (num_elems != 4) {
        // old geo data with multiple line loop drawinfos
        lineDrawData[row_idx].set(0, 0, 0);
        std::string msg = std::string("Found obsolete geo data at row ") + std::to_string(row_idx) + " in table '" +
                          poly_table_name + "'. Outlines of multi-polygon rows not drawn. Please re-import.";
        LOG(ERROR) << msg;
        throw std::runtime_error(msg);
      } else {
        lineDrawData[row_idx].set(ui32_buff[0], ui32_buff[2], 1);
      }

      ChunkIter_get_nth(&polydata_chunk_iter, *rowid_ptr, &ad, &is_end);
      CHECK(!is_end);
      CHECK(ad.pointer);
      num_elems = ad.length / sizeof(uint32_t);  // TODO(alex): support other integer sizes as well
      CHECK_EQ(size_t(5), num_elems);
      ui32_buff = reinterpret_cast<const uint32_t*>(ad.pointer);
      polyDrawData[row_idx].set(ui32_buff[0], ui32_buff[2], ui32_buff[3], 1);

      setRenderDataEntry(data_query_result,
                         crt_row,
                         resultTargets,
                         row_idx,
                         resultrow_entry_idx,
                         RenderRowIdIndexInfo({rowid_idx, true}),
                         data_query_result.align_bytes,
                         is_projection_query);

    };

    if (!rows->isTruncated() && entry_count > parallel_rowcnt_cutoff) {
      const size_t worker_count = cpu_threads();
      std::vector<std::future<void>> buffer_threads;
      std::atomic<size_t> row_idx{0};
      for (size_t i = 0, start_entry = 0, stride = (entry_count + worker_count - 1) / worker_count;
           i < worker_count && start_entry < entry_count;
           ++i, start_entry += stride) {
        const auto end_entry = std::min(start_entry + stride, entry_count);
        buffer_threads.push_back(std::async(std::launch::async,
                                            [&rows, &do_work, &row_idx](const size_t start, const size_t end) {
                                              for (size_t i = start; i < end; ++i) {
                                                const auto crt_row = rows->getRowAtNoTranslations(i);
                                                if (!crt_row.empty()) {
                                                  do_work(crt_row, row_idx.fetch_add(1), i);
                                                }
                                              }
                                            },
                                            start_entry,
                                            end_entry));
      }
      for (auto& child : buffer_threads) {
        child.wait();
      }
      for (auto& child : buffer_threads) {
        child.get();
      }
    } else {
      size_t row_idx = 0;
      for (size_t i = 0; i < entry_count; ++i) {
        if (rows->isRowAtTruncated(i)) {
          continue;
        }

        const auto crt_row = rows->getRowAtNoTranslations(i);
        if (crt_row.empty()) {
          continue;
        }
        do_work(crt_row, row_idx, i);
        row_idx++;
      }
    }

    // build a struct specifying the number of bytes needed for each buffer used
    // for poly rendering:
    // 1) vertex buffer
    // 2) index buffer (triangles)
    // 3) line draw struct (for strokes/outlines)
    // 4) poly draw struct (for filled polys)
    // 5) extra rendering data / rowids
    ::QueryRenderer::PolyTableByteData polyByteData(
        {-1,
         -1,
         static_cast<int>(lineDrawData.size() * sizeof(::Rendering::GL::Resources::IndirectDrawVertexData)),
         static_cast<int>(polyDrawData.size() * sizeof(::Rendering::GL::Resources::IndirectDrawIndexData)),
         static_cast<int>(data_query_result.num_data_bytes)});

    ::QueryRenderer::PolyCudaHandles polyData;

    if (!render_manager_->hasPolyTableGpuCache(polyTableName, gpuId)) {
      // TODO(croot): if the vertices in the poly table have changed, then we
      // need to force an update and reset the vbo, ibo here.

      // setup the layout for the cached vertex buffer.
      // Since we're caching, this layout should never change, hence only necessary at
      // cache creation

      // setup the verts - 2 squares and 2 triangles
      // NOTE: the first 3 verts of each polygon are repeated at the end of
      // its vertex list in order to get all the adjacent data
      // need for the custom line-drawing shader to draw a closed line.
      const auto verts =
          getPolyArrayData<double>(session, td, shape_col_group + "_geo_coords");  // TODO(croot): support float type

      // setup the tri tesselation by index (must be unsigned int)
      const auto indices = getPolyArrayData<uint32_t>(
          session, td, shape_col_group + "_geo_indices");  // TODO(croot): support other integer types

      polyByteData.numVertBytes = verts.size() * sizeof(double);
      polyByteData.numIndexBytes = indices.size() * sizeof(unsigned int);

      std::shared_ptr<::QueryRenderer::QueryDataLayout> vertLayout(new ::QueryRenderer::QueryDataLayout(
          {"x", "y"},
          {::QueryRenderer::QueryDataLayout::AttrType::DOUBLE, ::QueryRenderer::QueryDataLayout::AttrType::DOUBLE},
          {{}},
          {{}}));

      // now create the cache
      render_manager_->createPolyTableCache(polyTableName, queryStr, gpuId, polyByteData, vertLayout);

      render_query_data->setQueryVboLayout(vertLayout);

      // get cuda handles for each of the 5 buffers for poly rendering
      polyData = render_manager_->getPolyTableCudaHandles(polyTableName, queryStr, gpuId);

      // using simple cuda driver calls to push data to buffers
      cuMemcpyHtoD(reinterpret_cast<CUdeviceptr>(polyData.verts.handle), &verts[0], polyByteData.numVertBytes);
      cuMemcpyHtoD(reinterpret_cast<CUdeviceptr>(polyData.polyIndices.handle), &indices[0], polyByteData.numIndexBytes);
    } else {
      clock_begin = timer_start();
      if (changed) {
        auto cachedByteData = render_manager_->getPolyTableCacheByteInfo(polyTableName, queryStr, gpuId);
        if (cachedByteData.numLineLoopBytes != polyByteData.numLineLoopBytes ||
            cachedByteData.numPolyBytes != polyByteData.numPolyBytes ||
            cachedByteData.numDataBytes != polyByteData.numDataBytes) {
          // TODO(croot): improve this API
          polyByteData.numVertBytes = cachedByteData.numVertBytes;
          polyByteData.numIndexBytes = cachedByteData.numIndexBytes;
        }
      }

      if (update || changed) {
        render_manager_->updatePolyTableCache(polyTableName, queryStr, gpuId, polyByteData, nullptr);
      }

      // get cuda handles for each of the 5 buffers for poly rendering
      polyData = render_manager_->getPolyTableCudaHandles(polyTableName, queryStr, gpuId);
    }

    if (!lineDrawData.empty()) {
      cuMemcpyHtoD(reinterpret_cast<CUdeviceptr>(polyData.lineDrawStruct.handle),
                   &lineDrawData[0],
                   polyByteData.numLineLoopBytes);
    }
    cuMemcpyHtoD(
        reinterpret_cast<CUdeviceptr>(polyData.polyDrawStruct.handle), &polyDrawData[0], polyByteData.numPolyBytes);
    cuMemcpyHtoD(reinterpret_cast<CUdeviceptr>(polyData.perRowData.handle),
                 data_query_result.data.get(),
                 polyByteData.numDataBytes);

    // set the buffers as renderable
    render_manager_->setPolyQueryReadyForRender(polyTableName, queryStr, gpuId, data_query_result.render_data_layout);

    render_query_data->setInSituDataIfUnset(false);
    render_query_data->setQuerySsboLayout(data_query_result.render_data_layout);
  } else {
    auto cachedLayoutInfo = render_manager_->getPolyTableCacheLayoutInfo(polyTableName, queryStr);
    CHECK(cachedLayoutInfo.ssboLayout);
    // TODO(croot): could there be a case where the ssboLayout is unset when we get here?
    // I can't think of a case. Perhaps, if the ssbo layout is undefined, we build it by calling
    // getRenderDataTemplate()
    render_query_data->setQuerySsboLayout(cachedLayoutInfo.ssboLayout);
  }

  if (!render_config_json || !render_config_json->length() || *render_config_json == "NONE") {
    int64_t render_time_ms = timer_stop(clock_begin);
    return std::make_shared<ResultSet>("", queue_time_ms, render_time_ms, row_set_mem_owner_);
  }

  // now configure the render like normal
  std::shared_ptr<rapidjson::Document> json_doc(new rapidjson::Document());
  json_doc->Parse(render_config_json->c_str());
  CHECK(!json_doc->HasParseError());
  CHECK(json_doc->IsObject());

  // set the session, like normal
  set_render_widget(render_manager_, session_id, render_widget_id);

  render_manager_->configureRender(json_doc, this);

  // now perform the render
  const auto png_data = render_manager_->renderToPng(3);

  int64_t render_time_ms = timer_stop(clock_begin);

  return std::make_shared<ResultSet>(
      std::string(png_data.pngDataPtr.get(), png_data.pngSize), queue_time_ms, render_time_ms, row_set_mem_owner_);
#else
  LOG(ERROR) << "Cannot run testRenderSimplePolys() without cuda enabled";
  return std::make_shared<ResultSet>("", 0, 0, nullptr);
#endif  // HAVE_CUDA
#else
  CHECK(false);
  return nullptr;
#endif  // HAVE_RENDERING
}

std::shared_ptr<ResultSet> Executor::renderNonInSituData(const std::string& queryStr,
                                                         const ExecutionResult& results,
                                                         const Catalog_Namespace::SessionInfo& session,
                                                         const int render_widget_id,
                                                         const rapidjson::Value& data_desc,
                                                         RenderInfo* render_query_data,
                                                         const std::string* render_config_json) {
#ifdef HAVE_RENDERING
#ifdef HAVE_CUDA
  CHECK(render_query_data && render_query_data->render_allocator_map_ptr && !render_query_data->hasInSituData());

  // capture the lock acquistion time
  auto clock_begin = timer_start();

  std::lock_guard<std::mutex> lock(execute_mutex_);
  ScopeGuard restore_metainfo_cache = [this] { clearMetaInfoCache(); };
  int64_t queue_time_ms = timer_stop(clock_begin);
  clock_begin = timer_start();
  const auto session_id = session.get_session_id();

  const int gpu_idx = 0;  // TODO(croot): do something more sophisticated (avail mem, etc.) to determine
                          // which gpu to use
  session.get_catalog().get_dataMgr().cudaMgr_->setContext(gpu_idx);

  const auto& rows = results.getRows();
  const auto entry_count = rows->entryCount();
  const auto row_count = rows->rowCount(entry_count > parallel_rowcnt_cutoff);

  const auto& resultTargets = results.getTargetsMeta();
  const auto rowid_idx = get_rowid_idx(resultTargets);

  std::vector<unsigned int> target_column_indices(resultTargets.size());
  std::iota(target_column_indices.begin(), target_column_indices.end(), 0);
  auto data_query_result = getRenderDataTemplate(catalog_,
                                                 render_manager_,
                                                 resultTargets,
                                                 render_query_data->targets,
                                                 target_column_indices,
                                                 row_count,
                                                 gpu_idx,
                                                 RenderRowIdIndexInfo({rowid_idx, true}),
                                                 ::QueryRenderer::RenderQuerySpecialtyType::NONE,
                                                 false);

  const auto do_work = [&data_query_result, &resultTargets, rowid_idx](
      const std::vector<TargetValue>& crt_row, const size_t row_idx, const size_t resultrow_entry_idx) {
    setRenderDataEntry(data_query_result,
                       crt_row,
                       resultTargets,
                       row_idx,
                       resultrow_entry_idx,
                       RenderRowIdIndexInfo({rowid_idx, true}),
                       data_query_result.align_bytes,
                       false);
  };

  if (!rows->isTruncated() && entry_count > parallel_rowcnt_cutoff) {
    const size_t worker_count = cpu_threads();
    std::vector<std::future<void>> buffer_threads;
    std::atomic<size_t> row_idx{0};
    for (size_t i = 0, start_entry = 0, stride = (entry_count + worker_count - 1) / worker_count;
         i < worker_count && start_entry < entry_count;
         ++i, start_entry += stride) {
      const auto end_entry = std::min(start_entry + stride, entry_count);
      buffer_threads.push_back(std::async(std::launch::async,
                                          [&rows, &do_work, &row_idx](const size_t start, const size_t end) {
                                            for (size_t i = start; i < end; ++i) {
                                              const auto crt_row = rows->getRowAtNoTranslations(i);
                                              if (!crt_row.empty()) {
                                                do_work(crt_row, row_idx.fetch_add(1), i);
                                              }
                                            }
                                          },
                                          start_entry,
                                          end_entry));
    }
    for (auto& child : buffer_threads) {
      child.wait();
    }
    for (auto& child : buffer_threads) {
      child.get();
    }
  } else {
    size_t row_idx = 0;
    for (size_t i = 0; i < entry_count; ++i) {
      if (rows->isRowAtTruncated(i)) {
        continue;
      }

      const auto crt_row = rows->getRowAtNoTranslations(i);
      if (crt_row.empty()) {
        continue;
      }
      do_work(crt_row, row_idx, i);
      row_idx++;
    }
  }

  auto render_allocator = render_query_data->render_allocator_map_ptr->getRenderAllocator(gpu_idx);
  render_allocator->alloc(data_query_result.num_data_bytes);
  cuMemcpyHtoD(
      reinterpret_cast<CUdeviceptr>(render_allocator->getBasePtr() + render_allocator->getCurrentChunkOffset()),
      data_query_result.data.get(),
      data_query_result.num_data_bytes);
  render_query_data->render_allocator_map_ptr->setDataLayout(data_query_result.render_data_layout);

  render_query_data->setInSituDataIfUnset(false);
  render_query_data->setQueryVboLayout(data_query_result.render_data_layout);

  if (!render_config_json || !render_config_json->length() || *render_config_json == "NONE") {
    int64_t render_time_ms = timer_stop(clock_begin);
    return std::make_shared<ResultSet>("", queue_time_ms, render_time_ms, row_set_mem_owner_);
  }

  // now configure the render like normal
  std::shared_ptr<rapidjson::Document> json_doc(new rapidjson::Document());
  json_doc->Parse(render_config_json->c_str());
  CHECK(!json_doc->HasParseError());
  CHECK(json_doc->IsObject());

  // set the session, like normal
  set_render_widget(render_manager_, session_id, render_widget_id);

  render_manager_->configureRender(json_doc, this);

  // now perform the render
  const auto png_data = render_manager_->renderToPng(3);

  int64_t render_time_ms = timer_stop(clock_begin);

  return std::make_shared<ResultSet>(
      std::string(png_data.pngDataPtr.get(), png_data.pngSize), queue_time_ms, render_time_ms, row_set_mem_owner_);
#else
  LOG(ERROR) << "Cannot run renderNonInSituData() without cuda enabled";
  return std::make_shared<ResultSet>("", 0, 0, nullptr);
#endif  // HAVE_CUDA
#else
  CHECK(false);
  return nullptr;
#endif
}

std::vector<int32_t> Executor::getStringIds(const std::string& col_name,
                                            const std::vector<std::string>& col_vals,
                                            const ::QueryRenderer::QueryDataLayout* query_data_layout,
                                            const ResultSet* results,
                                            const std::shared_ptr<RowSetMemoryOwner> row_set_mem_owner,
                                            const bool warn) const {
#ifdef HAVE_RENDERING
  if (!col_vals.size()) {
    return {};
  }

  CHECK(query_data_layout);
  const auto col_real_name_it = query_data_layout->attrAliasToName.find(col_name);
  if (col_real_name_it == query_data_layout->attrAliasToName.end()) {
    std::string aliases = "[";
    for (auto itr = query_data_layout->attrAliasToName.begin(); itr != query_data_layout->attrAliasToName.end();
         ++itr) {
      if (itr != query_data_layout->attrAliasToName.begin()) {
        aliases += ", ";
      }
      aliases += itr->first;
    }
    aliases += "]";

    throw std::runtime_error("Cannot find the column alias \"" + col_name +
                             "\" in the render data layout map. The map knows of these aliases: " + aliases +
                             ". Cannot get string ids.");
  }

  const auto table_name = col_real_name_it->second.first;
  const auto td = catalog_->getMetadataForTable(table_name);
  if (!td) {
    throw std::runtime_error("The column alias \"" + col_name + "\" maps to the column \"" +
                             col_real_name_it->second.second + "\" in table, \"" + table_name +
                             "\", but the table does not exist. Cannot get string ids.");
  }

  const auto cd = catalog_->getMetadataForColumn(td->tableId, col_real_name_it->second.second);
  if (!cd) {
    throw std::runtime_error("The column alias \"" + col_name + "\" maps to the column \"" +
                             col_real_name_it->second.second + "\" in table, \"" + table_name +
                             "\", but the column does not exist in the table. Cannot get string ids.");
  }

  if (!cd->columnType.is_string() || cd->columnType.get_compression() != kENCODING_DICT) {
    throw std::runtime_error("The column alias \"" + col_name + "\" mapping to the column \"" +
                             col_real_name_it->second.second + "\" in table, \"" + table_name +
                             "\", is not a dictionary-encoded string column. Cannot get string ids.");
  }

  const int dict_id = cd->columnType.get_comp_param();
  std::shared_ptr<RowSetMemoryOwner> row_set_mem_owner_to_use;
  if (results) {
    row_set_mem_owner_to_use = results->getRowSetMemOwner();
  }

  if (!row_set_mem_owner_to_use) {
    row_set_mem_owner_to_use = row_set_mem_owner_;
  }

  if (!row_set_mem_owner_to_use) {
    row_set_mem_owner_to_use = row_set_mem_owner;
  }

  if (!row_set_mem_owner_to_use) {
    throw std::runtime_error(
        "A RowSetMemoryOwner object is not defined which is required to retrieve the string dictionary proxy. Cannot "
        "get string ids for column alias \"" +
        col_name + "\" which maps to column \"" + col_real_name_it->second.second + "\" in table \"" + table_name +
        "\".");
  }

  auto sdp = getStringDictionaryProxy(dict_id, row_set_mem_owner_to_use, false);
  CHECK(sdp);

  int32_t stringId;
  std::vector<int32_t> stringIds;
  for (const auto& col_val : col_vals) {
    stringId = sdp->getIdOfStringNoGeneration(col_val);
    if (stringId == StringDictionary::INVALID_STR_ID) {
      const auto errStr = "The string \"" + col_val +
                          "\" does not have a valid id in the dictionary-encoded string column \"" +
                          col_real_name_it->second.second + "\" (aliased by \"" + col_name + "\") for table " +
                          col_real_name_it->second.first;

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
