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
#include <QueryRenderer/Utils/ProfUtils.h>
#include <Shared/scope.h>
#include <Shared/thread_count.h>
#include <Shared/measure.h>
#include <Shared/geosupport.h>
#include <numeric>
#include <Utils/ChunkAccessorTable.h>

namespace {

#define DISABLE_MULTI_THREADING 0
#define DISABLE_RENDER_GROUPS 0
#define DEBUG_RENDER_POLYGONS 0

static const int DefaultNumBytesPerColumnType = 8;
static const size_t kMinRowCountWorthMultiThreading = 10000;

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

struct RenderDataQueryResult {
  std::shared_ptr<::QueryRenderer::QueryDataLayout> render_data_layout;
  std::vector<unsigned int> target_column_indices;
  std::unique_ptr<char[]> data;
  const size_t num_data_bytes;
  const size_t align_bytes;
};

// TODO(alex): We can cache this template based on the row shape.
RenderDataQueryResult getRenderDataTemplate(const Catalog_Namespace::Catalog* catalog,
                                            ::QueryRenderer::QueryRenderManager* render_manager,
                                            const std::vector<TargetMetaInfo>& targets_meta,
                                            const std::vector<std::shared_ptr<Analyzer::TargetEntry>>& targets,
                                            const std::vector<unsigned int>& target_column_indices,
                                            const size_t entry_count,
                                            const size_t gpuId,
                                            const int rowid_idx,
                                            const ::QueryRenderer::RenderQuerySpecialtyType renderQueryType,
                                            const bool is_projection_query,
                                            const size_t additional_col_count = 0) {
  auto row_size = get_data_row_size(targets_meta, target_column_indices);
  auto align_bytes = target_column_indices.size() * DefaultNumBytesPerColumnType;
  // TODO(croot): support smaller types. This is straight forward
  // to do in a non in-situ data case, but in the in situ case, it appears
  // that all data is encoded into 8-byte chunks. Keeping this consistent
  // in both cases for now.

  if (rowid_idx < 0) {  // TODO(croot): optionally add the rowid column
                        // adding the rowid column automatically if it doesn't exist
    row_size += DefaultNumBytesPerColumnType;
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
      const auto target_expr = te->get_expr();
      const auto col_var = dynamic_cast<const Analyzer::ColumnVar*>(target_expr);
      if (col_var) {
        const auto type_info = target_expr->get_type_info();
        CHECK_EQ(col_var->get_comp_param(), type_info.get_comp_param());
        return std::make_pair(col_var->get_table_id(), col_var->get_column_id());
      }
      return std::make_pair(-1, -1);
    };
  }

  for (auto i : target_column_indices) {
    const auto alias = targets_meta[i].get_resname();
    if (static_cast<int>(i) == rowid_idx && !is_projection_query) {
      // Adding the row index of the results as our rowid in these cases, not the rowid of
      // the primary table
      attr_info.emplace_back(alias, SQLTypeInfo(kBIGINT, true), -1, -1);
    } else {
      int table_id, col_id;
      std::tie(table_id, col_id) = getTableIdColIdFunc(i);
      attr_info.emplace_back(alias, targets_meta[i].get_type_info(), table_id, col_id);
    }
  }

  if (rowid_idx < 0) {
    attr_info.emplace_back("rowid", SQLTypeInfo(kBIGINT, true), -1, -1);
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

  return {std::shared_ptr<::QueryRenderer::QueryDataLayout>(
              new ::QueryRenderer::QueryDataLayout(std::move(attr_info),
                                                   ::QueryRenderer::QueryDataLayout::LayoutType::INTERLEAVED,
                                                   ::QueryRenderer::QueryDataLayout::query_sql_type_to_render_type)),
          target_column_indices,
          std::unique_ptr<char[]>(raw_data),
          num_data_bytes,
          align_bytes};
}

struct LineVertexBufferVisitor : public boost::static_visitor<double> {
  double operator()(const float& f) const { return static_cast<double>(f); }
  double operator()(const double& d) const { return d; }
  double operator()(const int64_t& i) const { return static_cast<double>(i); }
  double operator()(const NullableString& n) const {
    throw std::runtime_error(
        "Cannot convert NullableString to line vertex buffer data. Possibly column validation failure.");
    return 0;
  }
};

void setLineVertexBufferDataEntry(
    const std::shared_ptr<std::vector<double>>& vertexDataShPtr,
    const ::QueryRenderer::SqlQueryLineJSONParser::LineVertexDataTemplate& vertexDataTemplate,
    const std::vector<TargetValue>& row,
    const std::vector<TargetMetaInfo>& targets,
    const size_t num_duplicate_entries) {
  CHECK_EQ(row.size(), targets.size());

  auto DataFromTargetValue = [](const ScalarTargetValue* scalar_tv) {
    return boost::apply_visitor(LineVertexBufferVisitor{}, *scalar_tv);
  };

  int ctr = num_duplicate_entries - 1;
  size_t offset = vertexDataShPtr->size();
  for (auto col_idx : vertexDataTemplate.target_column_indices) {
    const auto tv = row[col_idx];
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
    const auto scalar_tv_vector = boost::get<std::vector<ScalarTargetValue>>(&tv);
    CHECK(scalar_tv_vector);
    for (const ScalarTargetValue scalar_tv : *scalar_tv_vector) {
      vertexDataShPtr->push_back(DataFromTargetValue(&scalar_tv));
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

struct RenderDataEntryFunctor : public boost::static_visitor<char*> {
  RenderDataEntryFunctor(bool use_executor_rowidx, const size_t& resultrow_entry_idx, char* dataptr)
      : use_executor_rowidx_(use_executor_rowidx), resultrow_entry_idx_(resultrow_entry_idx), dataptr_(dataptr) {}

  char* operator()(const int64_t& i) const {
    if (use_executor_rowidx_) {
      std::memcpy(dataptr_, &i, sizeof(int64_t));
      return dataptr_ + sizeof(int64_t);
    } else {
      std::memcpy(dataptr_, &resultrow_entry_idx_, sizeof(decltype(resultrow_entry_idx_)));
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
        "Unable to copy a NullableString into a vertex or uniform/ssbo buffer. Possible column type mismatch.");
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

    // TODO(croot): get attr offset per row from the layout
    // and use here
    bool use_resultrow_rowidx = static_cast<int>(col_idx) == rowid_idx && !is_projection_query;
    const auto renderDataEntryFunctor = RenderDataEntryFunctor(!use_resultrow_rowidx, resultrow_entry_idx, dataptr);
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
  if (!aliasInfo.typeInfo.is_string() || aliasInfo.typeInfo.get_compression() != kENCODING_DICT) {
    throw std::runtime_error("The column alias \"" + dict_enc_str_col +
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
        "A RowSetMemoryOwner object is not defined which is required to retrieve the string dictionary proxy. Cannot "
        "get string ids for column alias \"" +
        dict_enc_str_col + "\".");
  }

  auto sdp = executor->getStringDictionaryProxy(dict_id, row_set_mem_owner_to_use, false);
  if (!sdp) {
    throw std::runtime_error("The string dictionary for dictionary id " + std::to_string(dict_id) +
                             " is undefined. Cannot get string ids for column alias \"" + dict_enc_str_col + "\".");
  }

  return sdp;
}

}  // namespace

#endif  // HAVE_RENDERING

std::string Executor::renderRows(RenderInfo* render_query_data) {
#ifdef HAVE_RENDERING
  CHECK(render_query_data && (render_query_data->isInSituDataFlagUnset() || render_query_data->hasInSituData()));
  render_query_data->setInSituDataIfUnset(true);  // this function is only called in in-situ rendering cases

  std::vector<::QueryRenderer::QueryDataLayout::AliasInfo> attr_info;
  attr_info.emplace_back("key", SQLTypeInfo(kBIGINT, true), -1, -1);
  for (const auto te : render_query_data->targets) {
    const auto alias = te->get_resname();
    int table_id = -1, col_id = -1;
    const auto target_expr = te->get_expr();
    const auto& type_info = target_expr->get_type_info();
    const auto col_var = dynamic_cast<const Analyzer::ColumnVar*>(target_expr);
    if (col_var) {
      CHECK_EQ(col_var->get_comp_param(), type_info.get_comp_param());
      table_id = col_var->get_table_id();
      col_id = col_var->get_column_id();
    }
    attr_info.emplace_back(alias, type_info, table_id, col_id);
  }

  // TODO(alex): make it more general, only works for projection queries
  std::shared_ptr<::QueryRenderer::QueryDataLayout> query_data_layout(
      new ::QueryRenderer::QueryDataLayout(std::move(attr_info),
                                           ::QueryRenderer::QueryDataLayout::LayoutType::INTERLEAVED,
                                           ::QueryRenderer::QueryDataLayout::query_sql_type_to_render_type,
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

#ifdef HAVE_RENDERING
void ExecutorProcessResultRows(
    const std::shared_ptr<ResultSet>& rows,
    std::function<void(const std::vector<TargetValue>&, const size_t, const size_t)> do_work) {
  size_t entry_count = rows->entryCount();
  if (!DISABLE_MULTI_THREADING && !rows->isTruncated() && entry_count > kMinRowCountWorthMultiThreading) {
    const size_t worker_count = cpu_threads();
    std::vector<std::future<void>> threads;
    std::atomic<size_t> row_idx{0};
    for (size_t i = 0, start_entry = 0, stride = (entry_count + worker_count - 1) / worker_count;
         i < worker_count && start_entry < entry_count;
         ++i, start_entry += stride) {
      const auto end_entry = std::min(start_entry + stride, entry_count);
      threads.push_back(std::async(std::launch::async,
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
    for (auto& child : threads) {
      child.wait();
    }
    for (auto& child : threads) {
      child.get();
    }
  } else {
    size_t row_idx = 0;
    rows->moveToBegin();
    while (true) {
      const auto crt_row = rows->getNextRow(false, false);
      if (crt_row.empty()) {
        break;
      }
      do_work(crt_row, row_idx, rows->getCurrentRowBufferIndex());
      row_idx++;
    }
  }
}
#endif  // HAVE_RENDERING

#ifdef HAVE_RENDERING
void ExecutorProcessAllRows(size_t row_count, std::function<void(const size_t)> do_work) {
  if (!DISABLE_MULTI_THREADING && row_count > kMinRowCountWorthMultiThreading) {
    const size_t worker_count = cpu_threads();
    std::vector<std::future<void>> threads;
    for (size_t i = 0, start_entry = 0, stride = (row_count + worker_count - 1) / worker_count;
         i < worker_count && start_entry < row_count;
         ++i, start_entry += stride) {
      const auto end_entry = std::min(start_entry + stride, row_count);
      threads.push_back(std::async(std::launch::async,
                                   [&do_work](const size_t start, const size_t end) {
                                     for (size_t i = start; i < end; ++i) {
                                       do_work(i);
                                     }
                                   },
                                   start_entry,
                                   end_entry));
    }
    for (auto& child : threads) {
      child.wait();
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

std::shared_ptr<ResultSet> Executor::renderLines(const std::string& queryStr,
                                                 const ExecutionResult& results,
                                                 const Catalog_Namespace::SessionInfo& session,
                                                 const int render_widget_id,
                                                 const rapidjson::Value& data_desc,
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
  rows->setGeoReturnDouble();
  const auto entry_count = rows->entryCount();
  const auto row_count = rows->rowCount(entry_count > kMinRowCountWorthMultiThreading);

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
    const auto type_info = target.get_type_info();
    if (type_info.is_array() && !(type_info.get_subtype() == kFLOAT || type_info.get_subtype() == kDOUBLE)) {
      const auto msg = std::string("Unable to complete line rendering request. Array column " + target.get_resname() +
                                   " is not of type `float` or `double`.");
      LOG(ERROR) << msg;
      throw std::runtime_error(msg);
    }
    if (type_info.is_geometry() && !(type_info.get_type() == kLINESTRING || type_info.get_type() == kPOINT)) {
      const auto msg = std::string("Unable to complete line rendering request. Geo column " + target.get_resname() +
                                   " (" + type_info.get_type_name() + ") is not of type `kLINESTIRNG` or `kPOINT`.");
      LOG(ERROR) << msg;
      throw std::runtime_error(msg);
    }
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

  // Since all polygon queries will be cached, we'll set is_projection_query to false so that the row index of the
  // resulting result set will be used as the hit-test index. So forcing all is_projection_query arguments to false
  const bool is_projection_query = false;
  auto data_query_result = getRenderDataTemplate(catalog_,
                                                 render_manager_,
                                                 resultTargets,
                                                 render_query_data->targets,
                                                 data_query_indices,
                                                 row_count,
                                                 gpu_idx,
                                                 rowid_idx,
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
                       rowid_idx,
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

  if (!DISABLE_MULTI_THREADING && !rows->isTruncated() && entry_count > kMinRowCountWorthMultiThreading) {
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
    rows->moveToBegin();
    while (true) {
      const auto crt_row = rows->getNextRow(false, false);
      if (crt_row.empty()) {
        break;
      }
      do_work(crt_row, row_idx, rows->getCurrentRowBufferIndex(), vertex_ctr, lineDrawBufferData);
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
      {num_vertex_bytes,
       0,
       data_query_result.num_data_bytes,
       row_count * sizeof(::Rendering::GL::Resources::IndirectDrawVertexData),
       use_index_buffer ? row_count * sizeof(::Rendering::GL::Resources::IndirectDrawIndexData) : 0});

  std::shared_ptr<::QueryRenderer::QueryDataLayout> vertLayout(new ::QueryRenderer::QueryDataLayout(
      {::QueryRenderer::QueryDataLayout::AliasInfo("x", SQLTypeInfo(kDOUBLE, true)),
       ::QueryRenderer::QueryDataLayout::AliasInfo("y", SQLTypeInfo(kDOUBLE, true))},
      vertex_layout));

  render_manager_->bufferLineData(vega_data_table_name,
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
  return std::make_shared<ResultSet>("", queue_time_ms, render_time_ms, row_set_mem_owner_);
#else   // !HAVE_RENDERING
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
                                                    const std::string& poly_table_name) {
#ifdef HAVE_RENDERING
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
  if (polyTableName.size() == 0) {
    throw std::runtime_error("Invalid polyTableName");
  }

  LOG(INFO) << "renderPolygons: start";
  START_RENDERER_TIMER(total_timer);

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
    // which GPU are we rendering on?
    const int gpuId = render_manager_->getPolyTableCacheGpuIdx(polyTableName);

    // the poly column prefix
    // default, but override from Vega
    std::string poly_column_prefix = MAPD_GEO_PREFIX;
    if (data_desc.HasMember("geocolumn")) {
      poly_column_prefix = json_str(field(data_desc, "geocolumn"));
    }
    if (poly_column_prefix.size() == 0) {
      throw std::runtime_error("Invalid poly_column_prefix");
    }

    // initialize the poly rendering data
    const auto& cat = session.get_catalog();
    const auto td = cat.getMetadataForTable(polyTableName);
    if (!td) {
      throw std::runtime_error("Failed to access table '" + polyTableName + "'");
    }

    // check that we have the specified geo column
    const auto cd_geo = cat.getMetadataForColumn(td->tableId, poly_column_prefix);
    if (!cd_geo) {
      throw std::runtime_error("Failed to find geo column '" + poly_column_prefix + "' in table '" + polyTableName +
                               "'");
    }

    // ...and that it's of a poly type
    SQLTypes cd_geo_type = cd_geo->columnType.get_type();
    if (cd_geo_type != kPOLYGON && cd_geo_type != kMULTIPOLYGON) {
      throw std::runtime_error("Geo column '" + poly_column_prefix + "' in table '" + polyTableName +
                               "' is not of type POLYGON or MULTIPOLYGON");
    }

    // determine if the coords column is compressed
    // we only support uncompressed and compressed(32) for now
    // @TODO support more
    EncodingType coords_encoding = cd_geo->columnType.get_compression();
    int coords_comp_param = cd_geo->columnType.get_comp_param();
    if (!(coords_encoding == kENCODING_NONE || (coords_encoding == kENCODING_GEOINT && coords_comp_param == 32))) {
      throw std::runtime_error("Geo column '" + poly_column_prefix + "' in table '" + polyTableName +
                               "' has unsupported compression type (must be 'NONE' or 'COMPRESSED(32)')");
    }

    // start the timer
    clock_begin = timer_start();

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
      throw std::runtime_error("Table '" + polyTableName + "' has no rows");
    }
    if (row_count > table_count) {
      throw std::runtime_error("Result Set has more rows than Table '" + polyTableName + "'");
    }

    // get the column index for "rowid"
    const auto& resultTargets = results.getTargetsMeta();
    const auto rowid_idx = get_rowid_idx(resultTargets);
    if (rowid_idx < 0) {
      throw std::runtime_error("Failed to find 'rowid' in query result");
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

    if (!render_manager_->hasPolyTableGpuCache(polyTableName, gpuId)) {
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
        throw std::runtime_error("Insufficient CPU memory to build poly render cache (vertex info)");
      }

      // worker lambda
      const auto do_work_capture_vertex_info = [&chunkAccessorTable,
#if DEBUG_RENDER_POLYGONS
                                                &firstVertPerRow,
                                                &DEBUG_numVertsPerRow,
                                                &DEBUG_numPolysPerRow](const size_t rowid) {
#else
                                                &firstVertPerRow](const size_t rowid) {
#endif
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
        CHECK_GT(numRingSizes, 0);
        uint32_t* ringSizes = reinterpret_cast<uint32_t*>(ad.pointer);

        // compute total number of verts
        int numVerts = 0;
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
      STOP_RENDERER_TIMER(capture_vertex_info_timer, nullptr, INFO, "    capture vertex info");

#if DEBUG_RENDER_POLYGONS
      int DEBUG_vertSum = 0, DEBUG_polySum = 0;
      for (size_t i = 0; i < table_count; i++) {
        LOG(INFO) << "Table Row " << std::setfill(' ') << std::setw(2) << i << ": verts " << std::setw(5)
                  << DEBUG_vertSum << " for " << std::setw(4) << DEBUG_numVertsPerRow[i] << ", polys " << std::setw(3)
                  << DEBUG_polySum << " for " << std::setw(2) << DEBUG_numPolysPerRow[i];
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
      STOP_RENDERER_TIMER(compute_vert_prefix_sums_timer, nullptr, INFO, "    compute vert prefix sums");

      //
      // now build the vertex buffer
      //

      // allocate the buffer
      try {
        vertexData.resize(vert_count * 2);
      } catch (const std::exception& e) {
        throw std::runtime_error("Insufficient CPU memory to build poly render cache (vertex buffer)");
      }

      // worker lambda
      const auto do_work_build_vertices_for_row =
          [&chunkAccessorTable, &firstVertPerRow, &vertexData, &vert_count, coords_encoding](const size_t rowid) {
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
            int32_t* coords_compressed = nullptr;
            double* coords_uncompressed = nullptr;
            if (coords_encoding == kENCODING_GEOINT) {
              int numCoords = (int)(ad.length / sizeof(int32_t));
              CHECK_GT(numCoords, 0);
              coords_compressed = reinterpret_cast<int32_t*>(ad.pointer);
            } else {
              int numCoords = (int)(ad.length / sizeof(double));
              CHECK_GT(numCoords, 0);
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
            CHECK_GT(numRingSizes, 0);
            uint32_t* ringSizes = reinterpret_cast<uint32_t*>(ad.pointer);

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
        if (a.renderGroup == b.renderGroup)
          return a.rowid < b.rowid;
        return a.renderGroup < b.renderGroup;
      }
    };

    // make and safely size these
    std::vector<RowInfo> rowInfo;
    try {
      rowInfo.resize(row_count);
    } catch (const std::exception& e) {
      throw std::runtime_error("Insufficient CPU memory to build poly render cache (row info)");
    }

    // worker lambda
    const auto do_work_capture_row_info = [&rowid_idx, &chunkAccessorTable, &rowInfo](
        const std::vector<TargetValue>& crt_row, const size_t row_idx, const size_t entry_idx) {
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

// get render_group (if valid, otherwise default to rowid)
#if DISABLE_RENDER_GROUPS
      int renderGroup = 0;
#else
      int renderGroup = (int)rowid;
      if (renderGroupChunkIter.num_elems > 0) {
        ChunkIter_get_nth(&renderGroupChunkIter, rowid - rowOffset, false, &vd, &is_end);
        CHECK(!is_end);
        renderGroup = *reinterpret_cast<int32_t*>(vd.pointer);
      }
#endif

      // get ring_sizes
      ChunkIter_get_nth(&ringSizesChunkIter, rowid - rowOffset, &ad, &is_end);
      CHECK(!is_end);
      CHECK(ad.pointer);
      int numRingSizes = (int)(ad.length / sizeof(uint32_t));
      CHECK_GT(numRingSizes, 0);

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
    ExecutorProcessResultRows(rows, do_work_capture_row_info);
    STOP_RENDERER_TIMER(capture_row_info_timer, nullptr, INFO, "    capture row info");

//
// now sort row info by render group and rowid (which will be render order)
// this cannot easily be multi-threaded
//

#if DEBUG_RENDER_POLYGONS
    LOG(INFO) << "BEFORE SORT";
    for (size_t i = 0; i < row_count; i++) {
      const RowInfo& ri = rowInfo[i];
      LOG(INFO) << "  Row " << std::setfill(' ') << std::setw(2) << i << ": rowid " << std::setw(2) << ri.rowid
                << ", entry_idx " << std::setw(2) << ri.entry_idx << ", firstPoly " << std::setw(3) << ri.firstPoly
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
    STOP_RENDERER_TIMER(compute_poly_prefix_sums_timer, nullptr, INFO, "    compute poly prefix sums");

    //
    // build the reverse mapping of entry_idx to output order
    //

    std::vector<size_t> entryIdxToOutputIdx;
    try {
      entryIdxToOutputIdx.resize(entry_count, 0);
    } catch (const std::exception& e) {
      throw std::runtime_error("Insufficient CPU memory to build poly render cache (entry index map)");
    }

    for (size_t i = 0; i < row_count; i++) {
      entryIdxToOutputIdx[rowInfo[i].entry_idx] = i;
    }

#if DEBUG_RENDER_POLYGONS
    LOG(INFO) << "AFTER SORT";
    for (size_t i = 0; i < row_count; i++) {
      const RowInfo& ri = rowInfo[i];
      LOG(INFO) << "  Row " << std::setfill(' ') << std::setw(2) << i << ": rowid " << std::setw(2) << ri.rowid
                << ", entry_idx " << std::setw(2) << ri.entry_idx << ", firstPoly " << std::setw(3) << ri.firstPoly
                << ", renderGroup " << std::setw(1) << ri.renderGroup;
    }
    LOG(INFO) << "MAPPING";
    for (size_t i = 0; i < entry_count; i++) {
      LOG(INFO) << "  Entry " << std::setfill(' ') << std::setw(3) << i << " maps to output " << entryIdxToOutputIdx[i];
    }
#endif

    //
    // capture number of rows and polys per render group
    // set insertion might not be that fast
    // @TODO simon.eves multi-thread this
    // ideally combine it with RowInfo build
    // also find a place to typedef the map type (ugh)
    //

    ::QueryRenderer::RowsAndPolysPerRenderGroup rowsAndPolysPerRenderGroup;

    START_RENDERER_TIMER(count_rows_polys_per_render_group_timer);
    for (size_t i = 0; i < row_count; i++) {
      const RowInfo& ri = rowInfo[i];
      auto it = rowsAndPolysPerRenderGroup.find(ri.renderGroup);
      if (it != rowsAndPolysPerRenderGroup.end()) {
        it->second.first++;
        it->second.second += ri.numPolys;
      } else {
        rowsAndPolysPerRenderGroup[ri.renderGroup] = {1, ri.numPolys};
      }
    }
    STOP_RENDERER_TIMER(
        count_rows_polys_per_render_group_timer, nullptr, INFO, "    count rows/polys per render group");

    // allocate rendering data
    std::vector<::Rendering::GL::Resources::IndirectDrawVertexData> lineDrawData(row_count);
    std::vector<::Rendering::GL::Resources::IndirectDrawVertexData> polyDrawData(poly_count);
    std::vector<::Rendering::GL::Resources::IndirectDrawVertexData> boundsDrawData(row_count);

    // the target column indices we need
    std::vector<unsigned int> target_column_indices(resultTargets.size());
    std::iota(target_column_indices.begin(), target_column_indices.end(), 0);

    // Since all polygon queries will be cached, we'll set is_projection_query to false so that the row index of the
    // resulting result set will be used as the hit-test index. So forcing all is_projection_query arguments to false
    const bool is_projection_query = false;

    // get destination for per-row shading data
    auto data_query_result = getRenderDataTemplate(catalog_,
                                                   render_manager_,
                                                   resultTargets,
                                                   render_query_data->targets,
                                                   target_column_indices,
                                                   row_count,
                                                   gpuId,
                                                   rowid_idx,
                                                   ::QueryRenderer::RenderQuerySpecialtyType::POLYS,
                                                   is_projection_query);

    // which first vert per row info to use?
    const ::QueryRenderer::FirstVertPerRow* firstVertPerRowPtr = nullptr;
    if (bHaveNewVertexData) {
      // use the one we just built but haven't cached yet
      firstVertPerRowPtr = &firstVertPerRow;
    } else {
      // use the one already cached for this table & GPU
      firstVertPerRowPtr = &(render_manager_->getFirstVertPerRow(polyTableName, gpuId));
    }
    CHECK(firstVertPerRowPtr);
    CHECK(firstVertPerRowPtr->size() == table_count);

    // worker lambda
    const auto do_work_build_render_data_for_row = [&rowid_idx,
                                                    &rowInfo,
                                                    &chunkAccessorTable,
                                                    &firstVertPerRowPtr,
                                                    &lineDrawData,
                                                    &boundsDrawData,
                                                    &polyDrawData,
                                                    &data_query_result,
                                                    &resultTargets,
                                                    &is_projection_query,
                                                    &row_count,
                                                    &poly_count,
                                                    &entryIdxToOutputIdx](
        const std::vector<TargetValue>& crt_row, const size_t row_idx, const size_t entry_idx) {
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

      // get ring_sizes
      ChunkIter_get_nth(&ringSizesChunkIter, rowid - rowOffset, &ad, &is_end);
      CHECK(!is_end);
      CHECK(ad.pointer);
      int numRingSizes = (int)(ad.length / sizeof(uint32_t));
      CHECK_GT(numRingSizes, 0);
      uint32_t* ringSizes = reinterpret_cast<uint32_t*>(ad.pointer);

      // compute total number of verts (again)
      int numVerts = 0;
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

      // entry index to output index remap
      size_t output_row_idx = entryIdxToOutputIdx[entry_idx];
      CHECK_LT(output_row_idx, row_count);

      // first vertex for this row?
      CHECK_LT(rowid, firstVertPerRowPtr->size());
      size_t first_vert_idx = firstVertPerRowPtr->at(rowid);

      // first poly slot for this row?
      size_t first_poly_idx = rowInfo[output_row_idx].firstPoly;

#if DEBUG_RENDER_POLYGONS && DISABLE_MULTI_THREADING
      int rg = rowInfo[output_row_idx].renderGroup;
      LOG(INFO) << "ridx " << row_idx << ", eidx " << entry_idx << ", rowid " << rowid << ", fvi " << first_vert_idx
                << ", nv " << numVerts << ", fpi " << first_poly_idx << ", np " << numRingSizes << ", rg " << rg;
#endif

      // write line draw data (all but the bounds)
      lineDrawData[output_row_idx].set(numVerts - 4, first_vert_idx);

      // write bounds draw data (just the bounds)
      boundsDrawData[output_row_idx].set(4, first_vert_idx + numVerts - 4);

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
    ExecutorProcessResultRows(rows, do_work_build_render_data_for_row);
    STOP_RENDERER_TIMER(build_rendering_data_timer, nullptr, INFO, "    build rendering data");

    // stop timer
    STOP_RENDERER_TIMER(rendering_data_build_timer, nullptr, INFO, "  total rendering data build");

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
         static_cast<int>(lineDrawData.size() * sizeof(::Rendering::GL::Resources::IndirectDrawVertexData)),
         static_cast<int>(polyDrawData.size() * sizeof(::Rendering::GL::Resources::IndirectDrawVertexData)),
         static_cast<int>(boundsDrawData.size() * sizeof(::Rendering::GL::Resources::IndirectDrawVertexData)),
         static_cast<int>(data_query_result.num_data_bytes)});

    if (bHaveNewVertexData) {
      //
      // all-new data
      //

      START_RENDERER_TIMER(cache_create_timer);

      // populate this so the vertex data is replaced too
      polyByteData.numVertBytes = static_cast<int>(vertexData.size() * sizeof(double));

      // vertex data layout
      std::shared_ptr<::QueryRenderer::QueryDataLayout> vertLayout(new ::QueryRenderer::QueryDataLayout(
          {::QueryRenderer::QueryDataLayout::AliasInfo("x", SQLTypeInfo(kDOUBLE, true)),
           ::QueryRenderer::QueryDataLayout::AliasInfo("y", SQLTypeInfo(kDOUBLE, true))}));

      // create the cache
      render_manager_->createPolyTableCache(polyTableName,
                                            queryStr,
                                            rows,
                                            render_query_data->row_set_mem_owner,
                                            gpuId,
                                            polyByteData,
                                            vertLayout,
                                            rowsAndPolysPerRenderGroup,
                                            firstVertPerRow);

      // set this
      render_query_data->setQueryVboLayout(vertLayout);

      STOP_RENDERER_TIMER(cache_create_timer, nullptr, INFO, "    cache create");

      START_RENDERER_TIMER(vertex_data_push_timer);
      render_manager_->bufferPolyData(polyTableName, queryStr, vertexData, polyByteData, gpuId);
      STOP_RENDERER_TIMER(vertex_data_push_timer, nullptr, INFO, "    vertex data push");

    } else {
      if (update || changed) {
        START_RENDERER_TIMER(cache_update_timer);
        render_manager_->updatePolyTableCache(polyTableName,
                                              queryStr,
                                              rows,
                                              render_query_data->row_set_mem_owner,
                                              gpuId,
                                              polyByteData,
                                              nullptr,
                                              rowsAndPolysPerRenderGroup,
                                              firstVertPerRow);
        STOP_RENDERER_TIMER(cache_update_timer, nullptr, INFO, "    cache update");
      }
    }

    START_RENDERER_TIMER(rendering_data_push_timer);
    render_manager_->bufferPolyDrawData(polyTableName,
                                        queryStr,
                                        lineDrawData,
                                        polyDrawData,
                                        boundsDrawData,
                                        data_query_result.data,
                                        data_query_result.render_data_layout,
                                        polyByteData,
                                        gpuId);
    STOP_RENDERER_TIMER(rendering_data_push_timer, nullptr, INFO, "    rendering data push");

    // update the render query data
    render_query_data->setInSituDataIfUnset(false);
    render_query_data->setQuerySsboLayout(data_query_result.render_data_layout);

    STOP_RENDERER_TIMER(cache_create_or_update_timer, nullptr, INFO, "  total cache create/update");
  } else {
    auto cachedLayoutInfo = render_manager_->getPolyTableCacheLayoutInfo(polyTableName, queryStr);
    CHECK(cachedLayoutInfo.ssboLayout);
    // TODO(croot): could there be a case where the ssboLayout is unset when we get here?
    // I can't think of a case. Perhaps, if the ssbo layout is undefined, we build it by calling
    // getRenderDataTemplate()
    render_query_data->setQuerySsboLayout(cachedLayoutInfo.ssboLayout);
  }

  STOP_RENDERER_TIMER(total_timer, nullptr, INFO, "total");
  LOG(INFO) << "renderPolygons: end";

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
#else   // !HAVE_RENDERING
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
  CHECK(render_query_data && render_query_data->render_allocator_map_ptr && !render_query_data->hasInSituData());

  // capture the lock acquistion time
  auto clock_begin = timer_start();
  std::lock_guard<std::mutex> lock(execute_mutex_);
  ScopeGuard restore_metainfo_cache = [this] { clearMetaInfoCache(); };
  int64_t queue_time_ms = timer_stop(clock_begin);

  clock_begin = timer_start();
  const auto session_id = session.get_session_id();

  // TODO(croot): do something more sophisticated (avail mem, etc.) to determine which gpu to use
  const int gpu_idx = 0;
  auto render_allocator = render_query_data->render_allocator_map_ptr->getRenderAllocator(gpu_idx);

  const auto& rows = results.getRows();
  const auto entry_count = rows->entryCount();
  const auto row_count = rows->rowCount(entry_count > kMinRowCountWorthMultiThreading);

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
                                                 rowid_idx,
                                                 ::QueryRenderer::RenderQuerySpecialtyType::NONE,
                                                 false);

  const auto do_work = [&data_query_result, &resultTargets, rowid_idx](
      const std::vector<TargetValue>& crt_row, const size_t row_idx, const size_t resultrow_entry_idx) {
    setRenderDataEntry(data_query_result,
                       crt_row,
                       resultTargets,
                       row_idx,
                       resultrow_entry_idx,
                       rowid_idx,
                       data_query_result.align_bytes,
                       false);
  };

  ExecutorProcessResultRows(rows, do_work);

  render_allocator->alloc(data_query_result.num_data_bytes);

  render_query_data->render_allocator_map_ptr->bufferData(
      reinterpret_cast<int8_t*>(data_query_result.data.get()), data_query_result.num_data_bytes, gpu_idx);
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
  CHECK(false);
  return nullptr;
#endif  // HAVE_RENDERING
}

std::vector<int32_t> Executor::getStringIds(const std::string& col_name,
                                            const std::vector<std::string>& col_vals,
                                            const ::QueryRenderer::QueryDataLayout* query_data_layout,
                                            const ResultSet* results,
                                            const std::shared_ptr<RowSetMemoryOwner>& row_set_mem_owner,
                                            const bool warn) const {
#ifdef HAVE_RENDERING
  if (!col_vals.size()) {
    return {};
  }

  auto sdp = getStringDictProxyForRendering(
      col_name, this, this->row_set_mem_owner_, query_data_layout, results, row_set_mem_owner);

  int32_t stringId;
  std::vector<int32_t> stringIds;
  for (const auto& col_val : col_vals) {
    stringId = sdp->getIdOfStringNoGeneration(col_val);
    if (stringId == StringDictionary::INVALID_STR_ID) {
      const auto errStr = "The string \"" + col_val +
                          "\" does not have a valid id in the dictionary-encoded string column aliased by \"" +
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

  auto sdp = getStringDictProxyForRendering(
      col_name, this, this->row_set_mem_owner_, query_data_layout, results, row_set_mem_owner);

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
