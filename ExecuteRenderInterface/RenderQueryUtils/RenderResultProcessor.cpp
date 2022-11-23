#include "ExecuteRenderInterface/RenderQueryUtils/RenderResultProcessor.h"

#include <numeric>

#include <glm/geometric.hpp>
#include <glm/gtx/string_cast.hpp>
#include <glm/vec2.hpp>

#include "CudaMgr/CudaMgr.h"
#include "ExecuteRenderInterface/RenderQueryUtils/thrust/ThrustGeo.h"
#include "Geospatial/Transforms.h"
#include "QueryEngine/Descriptors/RelAlgExecutionDescriptor.h"
#include "QueryEngine/GpuRtConstants.h"
#include "QueryRenderer/Cache/LineMgr.h"
#include "QueryRenderer/Cache/PolyMgr.h"
#include "QueryRenderer/Cache/RasterMeshMgr.h"
#include "QueryRenderer/Data/Utils.h"
#include "QueryRenderer/QueryDataLayout.h"
#include "QueryRenderer/Utils/ProfUtils.h"
#include "Shared/scope.h"
#include "Shared/thread_count.h"
#include "Utils/ChunkAccessorTable.h"

#ifdef HAVE_CUDA
#include "GfxInterop/Utils/CudaErrorCheck.h"
#endif  // HAVE_CUDA

namespace QueryRenderer {

namespace {

#define DISABLE_MULTI_THREADING 0
#define DEBUG_RENDER_POLYGONS 0

static const int DefaultNumBytesPerColumnType = 8;
static const size_t kMinRowCountWorthMultiThreading = 5000;
constexpr char kRowIdColumnName[] = "rowid";

/**
 * @brief RowIdStatus oversees the current status of rowid management from query results.
 * If the results of a query includes a "rowid" column, this struct will tag the column
 * index for the "rowid" column. If a "rowid" column does not exist, and the query is a
 * non-insitu query, then a "rowid" column may be automatically added. This struct
 * maintains the logic for when a rowid column can be automatically added.
 */
struct RowIdStatus {
  explicit RowIdStatus(const int in_rowid_idx, const RenderInfo& render_info)
      : rowid_idx{in_rowid_idx}, add_rowid{false} {
    const bool is_rowid_in_query_results = rowid_idx >= 0;
    if (!is_rowid_in_query_results) {
      // NOTE: an insitu query could be forced non-insitu, but we still want to treat it
      // as insitu for hit-testing purposes. In such a case, rowid is not auto-injected
      // here. This is checked with coundRunInSitu() below
      const bool is_insitu_query = render_info.couldRunInSitu();
      if (!is_insitu_query) {
        auto const& render_query_options = render_info.getRenderQueryOptions();
        // legacy rowid injection means rowid is automatically added if an
        // `enableHitTesting` property is not defined in a vega data block
        // Need to also add rowid for PPLL poly rendering, even if hit-testing
        // is explicitly disabled.
        if (render_query_options.isHitTestingEnabled() ||
            render_query_options.injectRowIdForPPLL()) {
          add_rowid = true;
        }
      }
    }
  }

  // the column index in the result set of a valid rowid column. Value is -1 if such a
  // column doesn't exist.
  int rowid_idx;

  // if true, a rowid column is capable of being automatically added. If true, rowid_idx
  // above should be -1, and should only be true for non-insitu results.
  bool add_rowid;
};

RowIdStatus get_rowid_status(const std::vector<TargetMetaInfo>& targets,
                             const RenderInfo& render_info) {
  int rowid_idx = -1;
  for (size_t i = 0; i < targets.size(); ++i) {
    if (targets[i].get_resname() == kRowIdColumnName) {
      const auto& col_ti = targets[i].get_type_info();
      CHECK_EQ(kBIGINT, col_ti.get_type());
      rowid_idx = i;
      break;
    }
  }
  return RowIdStatus(rowid_idx, render_info);
}

struct RenderDataQueryResult {
  std::shared_ptr<QueryDataLayout> render_data_layout;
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
    const std::unordered_map<std::string, std::string>& target_aliases,
    const size_t entry_count,
    const RowIdStatus& rowid_status,
    const bool uses_result_set,
    const bool allocate_local_row_data_buffer,
    const size_t additional_col_count = 0) {
  // the overall stride of the SSBO
  size_t align_bytes = 0;

  const bool add_rowid = rowid_status.add_rowid && uses_result_set;
  if (add_rowid) {
    align_bytes += DefaultNumBytesPerColumnType;
  }

  std::vector<QueryDataLayout::AliasInfo> attr_info;

  std::function<std::pair<int, int>(const int)> getTableIdColIdFunc = [](const int idx) {
    return std::make_pair(-1, -1);
  };
  if (targets.size()) {
    getTableIdColIdFunc = [&targets_meta, &targets](const int idx) {
      const auto& te = targets[idx];
      const auto alias = te->get_resname();
      CHECK_EQ(alias, targets_meta[idx].get_resname());
      return QueryDataLayout::get_tableid_colid_from_target_expr(te->get_expr());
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
    auto alias = targets_meta[i].get_resname();
    if (auto itr = target_aliases.find(alias); itr != target_aliases.end()) {
      alias = itr->second;
    }

    // type
    if (static_cast<int>(i) == rowid_status.rowid_idx && uses_result_set) {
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

  if (add_rowid) {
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

  return {
      std::make_shared<QueryDataLayout>(std::move(attr_info),
                                        QueryDataLayout::LayoutType::INTERLEAVED,
                                        QueryDataLayout::query_sql_type_to_render_type),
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

using GeoLineCoordsAndSizes = std::pair<std::shared_ptr<std::vector<double>>,
                                        std::shared_ptr<std::vector<int32_t>>>;
struct GeoLineCoordsAndSizesBufferVisitor
    : public boost::static_visitor<GeoLineCoordsAndSizes> {
  template <class T>
  GeoLineCoordsAndSizes operator()(const T& tv) const {
    if constexpr (std::is_same_v<T, GeoMultiLineStringTargetValue>) {
      return {tv.coords, tv.linestring_sizes};
    } else if constexpr (std::is_same_v<T, GeoLineStringTargetValue>) {
      return {tv.coords, nullptr};
    }
    throw std::runtime_error(
        "Invalid geo target value type when trying to extract linestring coords and "
        "sizes. Expecting a LINESTRING/MULTILINESTRING.");
  }
};

void setLineVertexBufferDataEntry(
    const std::shared_ptr<std::vector<double>>& vertexDataShPtr,
    const SqlQueryLineJSONParser::LineVertexDataTemplate& vertexDataTemplate,
    const std::vector<TargetValue>& row,
    const std::vector<TargetMetaInfo>& targets,
    const size_t num_duplicate_entries) {
  CHECK_EQ(row.size(), targets.size());

  auto DataFromTargetValue = [](const ScalarTargetValue* scalar_tv) {
    return boost::apply_visitor(LineVertexBufferVisitor(), *scalar_tv);
  };
  auto GeoLineCoordsAndSizesFromTargetValue = [](const GeoTargetValue* geo_tv) {
    const auto& checked_geo_tv = geo_tv->get();
    return boost::apply_visitor(GeoLineCoordsAndSizesBufferVisitor(), checked_geo_tv);
  };

  //
  // LINESTRING/MULTILINESTRING
  // will always be interleaved, and never mixed with other columns
  // this code is directly equivalent to that in CopyVertexDataFunctor in ThrustLines
  //

  if (num_duplicate_entries == 2 &&
      vertexDataTemplate.target_column_indices.size() == 1) {
    auto const& tv = row[vertexDataTemplate.target_column_indices[0]];
    auto const* geo_tv = boost::get<GeoTargetValue>(&tv);
    if (geo_tv && geo_tv->is_initialized()) {
      // get coords and sizes
      auto const [geo_coords_arr_ptr, geo_linesizes_arr_ptr] =
          GeoLineCoordsAndSizesFromTargetValue(geo_tv);

      // coords mandatory, sizes optional
      CHECK(geo_coords_arr_ptr);

      // how many line sizes
      uint32_t num_linesizes;
      if (geo_linesizes_arr_ptr) {
        num_linesizes = geo_linesizes_arr_ptr->size();
      } else {
        num_linesizes = 1u;
      }

      // how many verts
      uint32_t num_verts = geo_coords_arr_ptr->size() / 2;

      // build lines
      uint32_t coord_index{};
      uint32_t last_line = num_linesizes - 1;
      for (uint32_t i = 0; i < num_linesizes; i++) {
        // this line size
        uint32_t linesize;
        if (geo_linesizes_arr_ptr) {
          // this line's actual size
          linesize = (*geo_linesizes_arr_ptr)[i];
        } else {
          // only one line, size = num_verts
          linesize = num_verts;
        }

        // repeat first vert
        vertexDataShPtr->push_back((*geo_coords_arr_ptr)[coord_index]);
        vertexDataShPtr->push_back((*geo_coords_arr_ptr)[coord_index + 1]);

        // copy verts
        for (uint32_t j = 0; j < linesize; j++) {
          vertexDataShPtr->push_back((*geo_coords_arr_ptr)[coord_index++]);
          vertexDataShPtr->push_back((*geo_coords_arr_ptr)[coord_index++]);
        }

        // repeat last vert
        vertexDataShPtr->push_back((*geo_coords_arr_ptr)[coord_index - 2]);
        vertexDataShPtr->push_back((*geo_coords_arr_ptr)[coord_index - 1]);

        // separator (between lines only)
        if (i < last_line) {
          static constexpr double kSeparatorValue = -std::numeric_limits<double>::max();
          vertexDataShPtr->push_back(kSeparatorValue);
          vertexDataShPtr->push_back(kSeparatorValue);
        }
      }

      // done
      return;
    }
  }

  //
  // more general scalar/array data (interleaved or sequential)
  //

  int ctr = num_duplicate_entries - 1;
  size_t offset = vertexDataShPtr->size();
  for (auto col_idx : vertexDataTemplate.target_column_indices) {
    const auto tv = row[col_idx];
    // TODO(adb): Use a top-level visitor for reading the TargetValue type
    auto const* geo_tv = boost::get<GeoTargetValue>(&tv);
    if (geo_tv) {
      throw std::runtime_error("Unexpected geo column in line render data template");
    }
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
    const auto array_tv = boost::get<ArrayTargetValue>(&tv);
    if (array_tv && array_tv->is_initialized()) {
      const auto& scalar_tv_vector = array_tv->get();
      for (const ScalarTargetValue& scalar_tv : scalar_tv_vector) {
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

void setNonInSituRenderDataEntry(RenderDataQueryResult& render_data,
                                 const std::vector<TargetValue>& row,
                                 const std::vector<TargetMetaInfo>& targets,
                                 const size_t rowidx,
                                 const size_t resultrow_entry_idx,
                                 const RowIdStatus& rowid_status,
                                 const size_t align_bytes) {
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
    bool use_resultrow_rowidx = static_cast<int>(col_idx) == rowid_status.rowid_idx;
    const auto renderDataEntryFunctor =
        RenderDataEntryFunctor(!use_resultrow_rowidx, resultrow_entry_idx, dataptr);
    dataptr = boost::apply_visitor(renderDataEntryFunctor, *scalar_tv);
  }

  if (rowid_status.add_rowid) {
    std::memcpy(dataptr, &resultrow_entry_idx, sizeof(decltype(resultrow_entry_idx)));
    dataptr += sizeof(decltype(resultrow_entry_idx));
  }

  CHECK(offset - startoffset <= align_bytes);
}

inline auto buildLinePolyVboLayout(EncodingType coords_encoding,
                                   const QueryDataLayout::LayoutType vertex_layout =
                                       QueryDataLayout::LayoutType::INTERLEAVED) {
  // the actual data type for the coords in the VBO
  // uncompressed = double
  // compressed = int32_t
  auto const sql_type =
      (coords_encoding == kENCODING_GEOINT) ? SQLTypes::kINT : SQLTypes::kDOUBLE;
  return std::make_shared<QueryDataLayout>(
      std::vector<QueryDataLayout::AliasInfo>(
          {QueryDataLayout::AliasInfo("x", SQLTypeInfo(sql_type, true)),
           QueryDataLayout::AliasInfo("y", SQLTypeInfo(sql_type, true))}),
      vertex_layout,
      QueryDataLayout::sql_type_to_render_type);
}

template <SQLTypes geo_type, SQLTypes... geo_types>
inline std::string print_geo_types(const std::string& separator) {
  return (toString(geo_type) + ... + (separator.data() + toString(geo_types)));
}

template <SQLTypes... geo_types>
int get_unique_geo_column_index_from_targets(
    const std::vector<TargetMetaInfo>& result_targets) {
  int geo_column_idx{-1};
  for (auto i = 0u; i < result_targets.size(); ++i) {
    auto const curr_type = result_targets[i].get_type_info().get_type();
    auto const is_valid_type = (... || (curr_type == geo_types));
    if (is_valid_type) {
      if (geo_column_idx >= 0) {
        throw std::runtime_error(
            "Found more than one " + print_geo_types<geo_types...>("/") +
            " column in query result. This is currently unsupported.");
      }
      geo_column_idx = i;
    }
  }
  if (geo_column_idx < 0) {
    throw std::runtime_error("Query result does not contain a " +
                             print_geo_types<geo_types...>(" or ") + " column. A " +
                             print_geo_types<geo_types...>("/") + " column is required.");
  }

  return geo_column_idx;
}

auto get_unique_poly_column_index_from_targets =
    get_unique_geo_column_index_from_targets<kPOLYGON, kMULTIPOLYGON>;
auto get_unique_line_column_index_from_targets =
    get_unique_geo_column_index_from_targets<kLINESTRING, kMULTILINESTRING>;

}  // namespace

uint64_t RenderResultProcessor::renderPointsInSitu(RenderInfo& render_info) {
  // we should only get here if we have in-situ data ready
  CHECK(render_info.isInSitu());

  std::vector<QueryDataLayout::AliasInfo> attr_info;
  attr_info.emplace_back("key", SQLTypeInfo(kBIGINT, true), -1, -1);
  for (const auto& te : render_info.targets) {
    const auto alias = te->get_resname();
    int table_id = -1, col_id = -1;
    const auto target_expr = te->get_expr();
    const auto& type_info = target_expr->get_type_info();
    std::tie(table_id, col_id) =
        QueryDataLayout::get_tableid_colid_from_target_expr(target_expr);
    attr_info.emplace_back(alias, type_info, table_id, col_id);
  }

  // TODO(alex): make it more general, only works for projection queries
  auto query_data_layout =
      std::make_shared<QueryDataLayout>(std::move(attr_info),
                                        QueryDataLayout::LayoutType::INTERLEAVED,
                                        QueryDataLayout::query_sql_type_to_render_type,
                                        EMPTY_KEY_64);

  render_info.setQueryVboLayout(query_data_layout);

  uint64_t total_used_bytes{0};
  for (size_t i = 0; i < render_info.render_allocator_map_ptr->size(); ++i) {
    auto render_allocator = render_info.render_allocator_map_ptr->getRenderAllocator(i);
    // only GPUs that have data
    if (render_allocator->getAllocatedSize()) {
      total_used_bytes += render_allocator->getCurrentChunkSize();
      if (!render_info.useCudaBuffers()) {
        // copy the render allocator buffer to the GPU
        auto ptr =
            render_allocator->getBasePtr() + render_allocator->getCurrentChunkOffset();
        render_info.render_allocator_map_ptr->bufferData(
            ptr, render_allocator->getCurrentChunkSize(), i);
      }
    }
  }

  render_info.render_allocator_map_ptr->setDataLayout(query_data_layout);

  auto bytes_per_row = query_data_layout->convertToBufferLayout()->getNumBytesPerItem();
  CHECK_GT(bytes_per_row, 0ull);
  CHECK_EQ(total_used_bytes % bytes_per_row, 0ull);
  return total_used_bytes / bytes_per_row;
}

size_t ExecutorProcessResultRows(
    const ResultSet& rows,
    std::function<void(std::vector<TargetValue>&&, const size_t, const size_t)> do_work,
    const bool force_singlethreaded = false) {
  size_t entry_count = rows.entryCount();
  if (!DISABLE_MULTI_THREADING && !force_singlethreaded && !rows.isTruncated() &&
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
          [&rows,
           &do_work,
           &row_idx,
           parent_thread_local_ids = logger::thread_local_ids()](const size_t start,
                                                                 const size_t end) {
            logger::LocalIdsScopeGuard lisg = parent_thread_local_ids.setNewThreadId();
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
          [&, parent_thread_local_ids = logger::thread_local_ids()](
              const size_t start, const size_t end, const size_t thread_idx) {
            logger::LocalIdsScopeGuard lisg = parent_thread_local_ids.setNewThreadId();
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

uint64_t RenderResultProcessor::renderLinesNonInSitu(
    QueryRenderManager& render_manager,
    const ExecutionResult& results,
    const Catalog_Namespace::SessionInfo& session,
    const JSONLocation* data_loc,
    RenderInfo& render_info) {
  const auto session_id = session.get_session_id();

  // TODO(croot): do something more sophisticated (avail mem, etc.) to determine
  // which gpu to use
  const int gpu_idx = 0;

  const auto& rows = results.getRows();
  rows->setGeoReturnType(ResultSet::GeoReturnType::GeoTargetValue);
  const auto entry_count = rows->entryCount();
  const auto row_count = rows->rowCount(entry_count > kMinRowCountWorthMultiThreading);

  const auto& resultTargets = results.getTargetsMeta();
  const auto rowid_status = get_rowid_status(resultTargets, render_info);

  CHECK(data_loc && data_loc->isValid());
  const auto name_loc = data_loc->getMember(JSONSchema_v1::Data::kNameProp);
  CHECK(name_loc.isValid() && name_loc.isString());
  std::string vega_data_table_name = name_loc.getString();

  // TODO(adb): Determine whether or not to use indices based on the vega specification
  bool use_index_buffer = false;

  SqlQueryLineJSONParser::QueryColumnInfoMap query_column_info_map;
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
        !(type_info.get_type() == kLINESTRING ||
          type_info.get_type() == kMULTILINESTRING || type_info.get_type() == kPOINT)) {
      const auto msg =
          std::string("Unable to complete line rendering request. Geo column " +
                      target.get_resname() + " (" + type_info.get_type_name() +
                      ") is not of type `LINESTRING`, `MULTILINESTRING` or `POINT`.");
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
  CHECK(data_loc->hasMember(JSONSchema_v1::Data::kFormatProp));
  auto vertex_layout = SqlQueryLineJSONParser::SetVertexLayout(*data_loc);
  const auto lineVertexQueryTargets = SqlQueryLineJSONParser::SetVertexQueryTargets(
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

  std::vector<SqlQueryLineJSONParser::LineDrawBufferData> lineDrawBufferDataVec;

  std::pair<SqlQueryLineJSONParser::LineVertexDataTemplate,
            SqlQueryLineJSONParser::LineVertexDataTemplate>
      vertexDataTemplate{{lineVertexQueryTargets.primary_vertex_query_indices,
                          2 * DefaultNumBytesPerColumnType},
                         {lineVertexQueryTargets.secondary_vertex_query_indices,
                          2 * DefaultNumBytesPerColumnType}};

  auto data_query_result = getRenderDataTemplate(resultTargets,
                                                 render_info.targets,
                                                 data_query_indices,
                                                 {},  // targets to ignore
                                                 {},  // extra target aliases
                                                 row_count,
                                                 rowid_status,
                                                 true,   // uses a result set
                                                 true);  // allocate local row data buffer

  std::vector<gfx::IndirectDrawVertexData> indvboData(row_count);
  std::vector<gfx::IndirectDrawIndexData> indiboData;
  if (use_index_buffer) {
    indiboData.resize(row_count);
  }

  const auto do_work =
      [&rowid_status,
       &resultTargets,
       &data_query_result,
       &indvboData,
       &indiboData,
       &vertexDataTemplate,
       vertex_layout,
       use_index_buffer](const std::vector<TargetValue>& crt_row,
                         const size_t row_idx,
                         const size_t resultrow_entry_idx,
                         size_t& vertex_ctr,
                         SqlQueryLineJSONParser::LineDrawBufferData& lineDrawBufferData) {
        if (vertex_layout == QueryDataLayout::LayoutType::SEQUENTIAL) {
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

        setNonInSituRenderDataEntry(data_query_result,
                                    crt_row,
                                    resultTargets,
                                    row_idx,
                                    resultrow_entry_idx,
                                    rowid_status,
                                    data_query_result.align_bytes);

        const auto numVerts = (lineDrawBufferData.primary_vertices_ptr->size() +
                               lineDrawBufferData.secondary_vertices_ptr->size()) /
                                  2 -
                              vertex_ctr;
        indvboData[row_idx] = gfx::IndirectDrawVertexData(numVerts, -1);

        if (use_index_buffer) {
          // TODO(adb): support indices and indirect draw index buffer
          indiboData[row_idx] = gfx::IndirectDrawIndexData();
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
      std::vector<
          std::future<std::pair<bool, SqlQueryLineJSONParser::LineDrawBufferData>>>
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
             &approx_count_per_worker,
             parent_thread_local_ids = logger::thread_local_ids()](
                const size_t start, const size_t end, const size_t worker_idx) {
              logger::LocalIdsScopeGuard lisg = parent_thread_local_ids.setNewThreadId();
              worker_rowid_assignment[worker_idx].reserve(approx_count_per_worker);

              SqlQueryLineJSONParser::LineDrawBufferData lineDrawBufferData;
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
                return std::make_pair(false,
                                      SqlQueryLineJSONParser::LineDrawBufferData{});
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
            [&indvboData,
             &worker_rowid_assignment,
             &worker_vertex_counts,
             parent_thread_local_ids =
                 logger::thread_local_ids()](const size_t worker_idx) {
              logger::LocalIdsScopeGuard lisg = parent_thread_local_ids.setNewThreadId();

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

  LineTableByteData lineByteData(
      {num_vertex_bytes,
       0,
       data_query_result.num_data_bytes,
       row_count * sizeof(gfx::IndirectDrawVertexData),
       use_index_buffer ? row_count * sizeof(gfx::IndirectDrawIndexData) : 0});

  auto vertLayout = buildLinePolyVboLayout(kENCODING_NONE, vertex_layout);

  auto& line_mgr = render_manager.getLineMgr();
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

  render_info.setQueryVboLayout(vertLayout);
  render_info.setQuerySsboLayout(data_query_result.render_data_layout);

  return row_count;
}

namespace {

enum DependentColumns { XMIN = 0, XMAX, YMIN, YMAX, RENDER_GROUP, MAX_DEPENDENCIES };
using DependentIdxArray = std::array<int, DependentColumns::MAX_DEPENDENCIES>;

/**
 * A utility struct that describes the structure for the column slots of a query output
 * buffer (QOB) that are reserved for poly-related data when rendering a non-insitu poly
 * query. An instance of this struct will map out the layout of the geo slots in the QOB
 * dynamically where render group and bounds are optional slots.
 * For more info on the layout here, see the comments ahead of the PolyResultBufferInfo
 * class.
 */
struct QOBGeoSlotDescriptor {
  // total # of 8-byte slots for geo-related data in the qob
  int32_t num_qob_geo_slots;

  // the byte stride of the geo-related slots in the qob
  // min 3 slots, max 5 slots, 8 bytes/slot
  int32_t qob_geo_stride;

  // 1st geo slot - coords offset per row - required
  int32_t qob_geo_coords_slot;
  int32_t qob_geo_coords_slot_offset;

  // 2nd geo slot - rings offset per row - required
  int32_t qob_geo_rings_slot;
  int32_t qob_geo_rings_slot_offset;

  // 3rd geo slot - # rings for the row - required
  int32_t qob_geo_num_rings_slot;
  int32_t qob_geo_num_rings_slot_offset;

  // 4th geo slot - bounds offset per row
  // Required when not doing ppll poly rendering, optional otherwise
  int32_t qob_geo_bounds_slot;
  int32_t qob_geo_bounds_slot_offset;

  // 5th geo slot - render group for the row
  // Required only not doing ppll poly rendering
  int32_t qob_geo_render_grp_slot;
  int32_t qob_geo_render_grp_slot_offset;

  QOBGeoSlotDescriptor(const bool use_ppll = true, const bool generate_bounds = false)
      : num_qob_geo_slots{0}
      , qob_geo_stride{0}
      , qob_geo_coords_slot{-1}
      , qob_geo_coords_slot_offset{-1}
      , qob_geo_rings_slot{-1}
      , qob_geo_rings_slot_offset{-1}
      , qob_geo_num_rings_slot{-1}
      , qob_geo_num_rings_slot_offset{-1}
      , qob_geo_bounds_slot{-1}
      , qob_geo_bounds_slot_offset{-1}
      , qob_geo_render_grp_slot{-1}
      , qob_geo_render_grp_slot_offset{-1} {
    auto add_slot = [&](auto& slot_idx, auto& slot_offset) {
      slot_idx = num_qob_geo_slots++;
      slot_offset = DefaultNumBytesPerColumnType * slot_idx;
    };
    add_slot(qob_geo_coords_slot, qob_geo_coords_slot_offset);
    add_slot(qob_geo_rings_slot, qob_geo_rings_slot_offset);
    add_slot(qob_geo_num_rings_slot, qob_geo_num_rings_slot_offset);
    if (!use_ppll || generate_bounds) {
      add_slot(qob_geo_bounds_slot, qob_geo_bounds_slot_offset);
    }
    if (!use_ppll) {
      add_slot(qob_geo_render_grp_slot, qob_geo_render_grp_slot_offset);
    }
    qob_geo_stride = DefaultNumBytesPerColumnType * num_qob_geo_slots;
  }

  bool generateBounds() const { return qob_geo_bounds_slot >= 0; }
  bool generateRenderGroup() const { return qob_geo_render_grp_slot >= 0; }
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
                          QOBGeoSlotDescriptor& slot_descriptor,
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
    if (slot_descriptor.generateBounds()) {
      bounds_[DependentColumns::XMIN] = extractPolyDataFromTargetValue<double>(
          row_target_vals_[poly_deps_idxs[DependentColumns::XMIN]]);
      bounds_[DependentColumns::XMAX] = extractPolyDataFromTargetValue<double>(
          row_target_vals_[poly_deps_idxs[DependentColumns::XMAX]]);
      bounds_[DependentColumns::YMIN] = extractPolyDataFromTargetValue<double>(
          row_target_vals_[poly_deps_idxs[DependentColumns::YMIN]]);
      bounds_[DependentColumns::YMAX] = extractPolyDataFromTargetValue<double>(
          row_target_vals_[poly_deps_idxs[DependentColumns::YMAX]]);
    }

    if (slot_descriptor.generateRenderGroup()) {
      render_group_ = extractPolyDataFromTargetValue<int64_t>(
          row_target_vals_[poly_deps_idxs[DependentColumns::RENDER_GROUP]]);
    }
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
 * [Query-output-buffer (qob)][bounds per row (optional)][coords per row][rings per row]
 *
 * And the layout of the QOB looks like the following:
 *
 */
// clang-format off
/*
 * [--8bytes--] [--8bytes--] [--8bytes--]   [--0 or 8bytes--]      [--0 or 8bytes--]    [...8bytes per attr...]
 * [Coords Ptr] [PRings Ptr]  [# PRings] [Bounds Ptr (optional)][RenderGroup (optional)]  [Rest of the attrs]
 */
// clang-format on
/*
 * Coords ptr: byte offset into the coords data for this row
 * Bounds ptr: byte offset into the bounds data for this row
 *             optional, since the render may not require bounds
 * PRings ptr: byte offset into the rings data for this row
 * # PRings: Number of poly rings for this row. The number of vertices/coords from this
 *           row can be derived from the rings.
 * RenderGroup: The render group stored for this row
 *              optional since the render may not require render groups
 */
class PolyResultBufferInfo {
 public:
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
  explicit PolyResultBufferInfo(QueryRenderManager& in_render_manager,
                                QOBGeoSlotDescriptor& in_geo_slot_descriptor,
                                const std::string& in_vega_data_table_name,
                                const int in_gpu_idx,
                                const size_t in_qob_stride,
                                const bool is_geo_data_on_device,
                                const int coord_byte_sz)
      : gpu_idx(in_gpu_idx)
      , render_manager(in_render_manager)
      , geo_slot_descriptor(in_geo_slot_descriptor)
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
    if (geo_slot_descriptor.generateBounds()) {
      bounds_bytes = gpu_row_count * 4 * sizeof(double);
    }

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

  static inline void applyBoundsPtr(const int qob_geo_bounds_slot_offset,
                                    uint8_t* row_data_ptr,
                                    const size_t bounds_idx) {
    // add the bounds buffer offset to the QOB
    // TODO(croot): can the bounds data be sitting on the device to retrieve? Could we
    // use the "HeavyDB_Geo_PolyBoundsPtr" extension function to force that?
    auto bounds_offset_ptr =
        reinterpret_cast<int64_t*>(row_data_ptr + qob_geo_bounds_slot_offset);
    *bounds_offset_ptr = static_cast<int64_t>(
        bounds_idx * sizeof(std::remove_pointer_t<decltype(PolyBufferRawPtrs::bounds)>));
  }

  static inline void applyCoordsPtrOnDevice(const int qob_geo_coords_slot_offset,
                                            uint8_t* row_data_ptr,
                                            const PolyPtrVisitor& poly_row) {
    // adds the device ptr where the coords for a particular row can be accessed.

    // in this case, the geo data is already sitting on the device, so what we
    // received from the result set is the actual device ptr, so just use that.
    auto coords_offset_ptr =
        reinterpret_cast<int64_t*>(row_data_ptr + qob_geo_coords_slot_offset);
    *coords_offset_ptr = reinterpret_cast<int64_t>(poly_row.getCoordsPtr());
  }

  static inline void applyCoordsPtr(const int qob_geo_coords_slot_offset,
                                    uint8_t* row_data_ptr,
                                    const size_t coords_idx,
                                    const int coord_byte_sz) {
    // add the coords buffer offset to the QOB
    auto coords_offset_ptr =
        reinterpret_cast<int64_t*>(row_data_ptr + qob_geo_coords_slot_offset);
    *coords_offset_ptr = static_cast<int64_t>(coords_idx * coord_byte_sz);
  }

  static inline void applyRingSizesPtrOnDevice(const int qob_geo_rings_slot_offset,
                                               uint8_t* row_data_ptr,
                                               const PolyPtrVisitor& poly_row) {
    // adds the device ptr where the rings for a particular row can be accessed.

    // in this case, the geo data is already sitting on the device, so what we received
    // from the result set is the actual device ptr for the rings, so we can just use
    // that.
    auto rings_offset_ptr =
        reinterpret_cast<int64_t*>(row_data_ptr + qob_geo_rings_slot_offset);
    *rings_offset_ptr = reinterpret_cast<int64_t>(poly_row.getRingSizesPtr());
  }

  static inline void applyRingSizesPtr(const int qob_geo_rings_slot_offset,
                                       uint8_t* row_data_ptr,
                                       const size_t rings_idx) {
    // add the rings buffer offset to the QOB
    auto rings_offset_ptr =
        reinterpret_cast<int64_t*>(row_data_ptr + qob_geo_rings_slot_offset);
    *rings_offset_ptr = static_cast<int64_t>(
        rings_idx *
        sizeof(std::remove_pointer_t<decltype(PolyBufferRawPtrs::ring_sizes)>));
  }

  static inline void applyNumRings(const int qob_geo_num_rings_slot_offset,
                                   uint8_t* row_data_ptr,
                                   const PolyPtrVisitor& poly_row) {
    // add the # of rings to the QOB
    auto num_rings_ptr =
        reinterpret_cast<int64_t*>(row_data_ptr + qob_geo_num_rings_slot_offset);
    *num_rings_ptr = static_cast<int64_t>(poly_row.getNumRingSizes());
  }

  static inline void applyRenderGroup(const int qob_geo_render_grp_slot_offset,
                                      uint8_t* row_data_ptr,
                                      const PolyPtrVisitor& poly_row) {
    // and add the render group to the QOB
    auto render_grp_ptr =
        reinterpret_cast<int64_t*>(row_data_ptr + qob_geo_render_grp_slot_offset);
    *render_grp_ptr = static_cast<int64_t>(poly_row.getRenderGroup());
  }

  static inline void applyResultSetColumns(
      const int qob_geo_stride,
      uint8_t* row_data_ptr,
      const PolyPtrVisitor& poly_row,
      const std::unordered_set<int>& ssbo_col_idxs,
      const std::vector<TargetMetaInfo>& result_targets,
      const size_t entry_idx,
      const RowIdStatus& rowid_status) {
    // add the additional column data from the row to the QOB
    auto& target_values = poly_row.getTargetValuesRef();
    QueryOutputBufferDataVisitor visitor(row_data_ptr + qob_geo_stride);
    for (auto col_idx : ssbo_col_idxs) {
      auto col_target = result_targets[col_idx];
      auto& col_tv = target_values[col_idx];
      auto scalar_tv = ::boost::get<ScalarTargetValue>(&col_tv);
      if (!scalar_tv) {
        throw std::runtime_error(
            "Only scalar target values are currently supported in poly rendering. "
            "Column \"" +
            col_target.get_resname() + "\" is of type " +
            col_target.get_type_info().get_type_name());
      }

      if (col_idx == rowid_status.rowid_idx) {
        // For all non-insitu queries, we need to replace any explicit rowids in the query
        // with the entry index of the results for proper hit-testing
        ScalarTargetValue new_rowid_value{static_cast<int64_t>(entry_idx)};
        ::boost::apply_visitor(visitor, new_rowid_value);
      } else {
        ::boost::apply_visitor(visitor, *scalar_tv);
      }
    }

    if (rowid_status.add_rowid) {
      auto rowid_ptr = reinterpret_cast<int64_t*>(visitor.curr_data_ptr);
      *rowid_ptr = static_cast<int64_t>(entry_idx);
    }
  }

  static inline void applyBoundsData(double* bounds,
                                     const PolyPtrVisitor& poly_row,
                                     size_t& bounds_idx) {
    // Adds the bounds data.
    // NOTE: ThrustPolygons::CopyVertexAndBoundsDataFunctor() expects
    // xmin, ymin, xmax, ymax, as that's the form the bounds are stored by
    // query engine
    CHECK(bounds);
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
   * @param rowid_status struct holding on to state determining the current status of a
   *                     rowid column(s)
   */
  void applyThreadStateData(
      const PolyResultSetThreadState& state,
      const std::vector<std::unique_ptr<PolyPtrVisitor>>& poly_row_data,
      const std::unordered_set<int>& ssbo_col_idxs,
      const std::vector<TargetMetaInfo>& result_targets,
      const RowIdStatus& rowid_status) {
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

        applyCoordsPtrOnDevice(
            geo_slot_descriptor.qob_geo_coords_slot_offset, row_data_ptr, poly_row);
        applyRingSizesPtrOnDevice(
            geo_slot_descriptor.qob_geo_rings_slot_offset, row_data_ptr, poly_row);
        applyNumRings(
            geo_slot_descriptor.qob_geo_num_rings_slot_offset, row_data_ptr, poly_row);
        if (geo_slot_descriptor.generateBounds()) {
          applyBoundsPtr(
              geo_slot_descriptor.qob_geo_bounds_slot_offset, row_data_ptr, bounds_idx);
        }
        if (geo_slot_descriptor.generateRenderGroup()) {
          applyRenderGroup(
              geo_slot_descriptor.qob_geo_render_grp_slot_offset, row_data_ptr, poly_row);
        }
        applyResultSetColumns(geo_slot_descriptor.qob_geo_stride,
                              row_data_ptr,
                              poly_row,
                              ssbo_col_idxs,
                              result_targets,
                              entry_idx,
                              rowid_status);

        // Apply bounds only to the buffers. Coords/rings are already on the device.
        if (geo_slot_descriptor.generateBounds()) {
          applyBoundsData(buffer_ptrs.bounds, poly_row, bounds_idx);
        }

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

        applyCoordsPtr(geo_slot_descriptor.qob_geo_coords_slot_offset,
                       row_data_ptr,
                       coords_idx,
                       _coord_byte_sz);
        applyRingSizesPtr(
            geo_slot_descriptor.qob_geo_rings_slot_offset, row_data_ptr, rings_idx);
        applyNumRings(
            geo_slot_descriptor.qob_geo_num_rings_slot_offset, row_data_ptr, poly_row);
        if (geo_slot_descriptor.generateBounds()) {
          applyBoundsPtr(
              geo_slot_descriptor.qob_geo_bounds_slot_offset, row_data_ptr, bounds_idx);
        }
        if (geo_slot_descriptor.generateRenderGroup()) {
          applyRenderGroup(
              geo_slot_descriptor.qob_geo_render_grp_slot_offset, row_data_ptr, poly_row);
        }

        applyResultSetColumns(geo_slot_descriptor.qob_geo_stride,
                              row_data_ptr,
                              poly_row,
                              ssbo_col_idxs,
                              result_targets,
                              entry_idx,
                              rowid_status);

        // apply bounds, coords, and rings to the buffers.
        if (geo_slot_descriptor.generateBounds()) {
          applyBoundsData(buffer_ptrs.bounds, poly_row, bounds_idx);
        }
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
  void runThrustStage1(DataMgrThrustContext&& thrust_context,
                       const EncodingType geo_enc_type,
                       const int32_t qob_rowid_slot) {
    if (qob_base_ptr) {
      CHECK(!pdc);
      pdc = std::make_unique<PolygonDataConverter>(std::move(thrust_context));

      pdc->ConvertStage1(
          gpu_row_count,
          qob_base_ptr,
          qob_stride,
          geo_slot_descriptor.qob_geo_rings_slot,
          geo_slot_descriptor.qob_geo_render_grp_slot,
          qob_rowid_slot,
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
      PolyTableByteData polyByteData(
          // allocate space for uncompressed verts. If verts are compressed, they will be
          // uncompressed in the 2nd thrust stage
          {stage1_vert_count * sizeof(double) * 2,
           stage1_row_count * sizeof(gfx::IndirectDrawVertexData),
           stage1_poly_count * sizeof(gfx::IndirectDrawVertexData),
           0,
           ssbo_align_bytes * stage1_row_count,
           0});

      // allocate based on PPLL state
      if (render_manager.usePPLLPolyRendering()) {
        polyByteData.num_poly_rowids_bytes = stage1_poly_count * sizeof(uint32_t);
        if (render_manager.alwaysGenerateBoundsForPolyRendering()) {
          polyByteData.num_bounds_indirect_draw_bytes =
              stage1_row_count * sizeof(gfx::IndirectDrawVertexData);
        }
      } else {
        polyByteData.num_bounds_indirect_draw_bytes =
            stage1_row_count * sizeof(gfx::IndirectDrawVertexData);
      }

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
      const std::vector<gfx::BufferAttrType>& per_row_data_buffer_col_types,
      const size_t ssbo_align_bytes,
      const EncodingType geo_enc_type) {
    if (qob_base_ptr && stage1_vert_count && stage1_row_count && stage1_poly_count) {
      // outputs of thrust buffer builder stage 2
      std::vector<uint32_t> num_rows_per_active_render_group_or_batch;
      std::vector<uint32_t> num_polys_per_active_render_group_or_batch;
      uint32_t total_triangles{0u};

      CHECK(pdc);

      const bool use_ppll = render_manager.usePPLLPolyRendering();
      const bool generate_bounds = render_manager.alwaysGenerateBoundsForPolyRendering();
      const bool generate_total_triangles =
          render_manager.generateTotalTrianglesForPPLL();

      // run stage 2
      // @TODO simplify argument list with structs
      if (_is_geo_data_on_device) {
        pdc->ConvertStage2(use_ppll,
                           generate_bounds,
                           stage1_row_count,
                           qob_base_ptr,
                           qob_stride,
                           geo_slot_descriptor.qob_geo_coords_slot,
                           geo_slot_descriptor.qob_geo_rings_slot,
                           geo_slot_descriptor.qob_geo_bounds_slot,
                           geo_enc_type,
                           per_row_data_buffer_col_idxs,
                           per_row_data_ssbo_offsets,
                           per_row_data_buffer_col_types,
                           ssbo_align_bytes,
                           cuda_handles,
                           num_rows_per_active_render_group_or_batch,
                           num_polys_per_active_render_group_or_batch,
                           generate_total_triangles,
                           total_triangles,
                           qob_base_ptr + bounds_buffer_ptr_offset,
                           nullptr,
                           nullptr);
      } else {
        pdc->ConvertStage2(use_ppll,
                           generate_bounds,
                           stage1_row_count,
                           qob_base_ptr,
                           qob_stride,
                           geo_slot_descriptor.qob_geo_coords_slot,
                           geo_slot_descriptor.qob_geo_rings_slot,
                           geo_slot_descriptor.qob_geo_bounds_slot,
                           geo_enc_type,
                           per_row_data_buffer_col_idxs,
                           per_row_data_ssbo_offsets,
                           per_row_data_buffer_col_types,
                           ssbo_align_bytes,
                           cuda_handles,
                           num_rows_per_active_render_group_or_batch,
                           num_polys_per_active_render_group_or_batch,
                           generate_total_triangles,
                           total_triangles,
                           qob_base_ptr + bounds_buffer_ptr_offset,
                           qob_base_ptr + coords_buffer_ptr_offset,
                           qob_base_ptr + rings_buffer_ptr_offset);
      }

      // package and store the batch info
      poly_draw_batch_info = std::make_unique<PolyDrawBatchInfo>(
          std::move(num_rows_per_active_render_group_or_batch),
          std::move(num_polys_per_active_render_group_or_batch),
          total_triangles);
    }
  }

  /**
   * Releases the poly render buffers for rendering by unmapping the interop buffer.
   * This should be called after runThrustStage2().
   *
   * This is not thread safe until locks in QueryRenderManager are cleaned up.
   */
  void releasePolyRenderBuffers(std::shared_ptr<QueryDataLayout> vert_layout,
                                std::shared_ptr<QueryDataLayout> ssbo_layout) {
    if (qob_base_ptr) {
      auto& poly_mgr = render_manager.getPolyMgr();
      if (poly_draw_batch_info) {
        // attach this also
        poly_mgr.setPolyTableInSituBuffersPolyDrawBatchInfo(
            vega_data_table_name, gpu_idx, std::move(poly_draw_batch_info));
      }

      // unmap buffers for rendering
      poly_mgr.releasePolyTableInSituBuffersForRendering(
          buffer_ptrs, gpu_idx, vert_layout, ssbo_layout);
    }
  }

 private:
  struct PolyBufferRawPtrs {
    uint8_t* qob;
    double* bounds;
    int8_t* coords;  // coords, will be casted later on to handle compressed/uncompressed
    int32_t* ring_sizes;
  };
  /**
   * Gets the buffer ptrs for all the sections - qob, bounds, coords, rings
   */
  PolyBufferRawPtrs _getBufferPtrs() {
    auto qob = all_data.data();
    return PolyBufferRawPtrs{
        qob,
        geo_slot_descriptor.generateBounds()
            ? reinterpret_cast<double*>(qob + bounds_buffer_ptr_offset)
            : nullptr,                                               // bounds
        reinterpret_cast<int8_t*>(qob + coords_buffer_ptr_offset),   // uncasted coords
        reinterpret_cast<int32_t*>(qob + rings_buffer_ptr_offset)};  // rings
  }

  QueryRenderManager& render_manager;
  QOBGeoSlotDescriptor& geo_slot_descriptor;
  const std::string& vega_data_table_name;
  const size_t qob_stride;
  const bool _is_geo_data_on_device;
  const int _coord_byte_sz;

  // Render allocator the data here will be bussed to.
  RenderAllocator* render_allocator{nullptr};

  // the start pointer of the buffered data from the render allocator
  int8_t* qob_base_ptr{nullptr};

  // functional object for running the thrust polygon conversions.
  std::unique_ptr<PolygonDataConverter> pdc;

  // the render buffer ptrs
  PolyBufferPtrs buffer_ptrs;

  // the cuda handles for the above render buffers - needed for thrust
  PolyInteropBufferHandles cuda_handles;

  // poly draw batch info
  PolyDrawBatchInfoUqPtr poly_draw_batch_info;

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
          [&, parent_thread_local_ids = logger::thread_local_ids()](InputIt curr_item,
                                                                    InputIt end_item) {
            logger::LocalIdsScopeGuard lisg = parent_thread_local_ids.setNewThreadId();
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
 * @brief Runs a single-threaded operation over a container.
 * @param first Container iterator to start iteration from.
 * @param last Container iterator to end iteration at.
 * @param f Unary function to apply to every element in the container between first and
 *          last.
 */
template <class InputIt, class UnaryFunction>
inline void singlethread_container(InputIt first, InputIt last, UnaryFunction f) {
  for (; first != last; ++first) {
    f(&(*first));
  }
}

/**
 * @brief Builds polygon render buffers from a non-insitu query.
 * Builds polygon render buffers from a non-insitu query result set.
 * @param render_manager Render manager singleton.
 * @param rows The result set from running the query.
 * @param session Current session.
 * @param data_loc The json location for the data block in the vega that defined the
 * query.
 * @param render_info The render info object that was passed thru the query
 * engine. Contains useful metadata about the query execution and result.
 * @param result_targets The target meta info for the resulting columns of the result
 * set.
 * @param polygeo_idx The result_targets index of the location of the polygon data
 * column to be rendered.
 * @param rowid_idx The result_targets index of the rowid column, if it exists.
 */
uint64_t renderResultPolygonsNonInsitu(QueryRenderManager& render_manager,
                                       const std::shared_ptr<ResultSet>& rows,
                                       const Catalog_Namespace::SessionInfo& session,
                                       const JSONLocation& data_loc,
                                       RenderInfo& render_info,
                                       const std::vector<TargetMetaInfo>& result_targets,
                                       const int polygeo_idx) {
  CHECK_GE(polygeo_idx, 0);
  CHECK_LE(static_cast<size_t>(polygeo_idx), result_targets.size());

  // Get the name of the vega data block. This is used as a key in a map to store the
  // poly render buffers in the end.
  const auto name_loc = data_loc.getMember(JSONSchema_v1::Data::kNameProp);
  const std::string vega_data_table_name = name_loc.getString();

  uint64_t num_rows{0};

  // set the appropriate poly return type from the result set. Setting to GpuPtr here to
  // indicate that if any of the geo data is still sitting on gpu to be fetched, leave it
  // there on the gpu, and just return the device pts
  // TODO(croot): Look into direct-memory-access fetching rather than going thru
  // boost::variant
  rows->setGeoReturnType(ResultSet::GeoReturnType::GeoTargetValueGpuPtr);

  const auto rowid_status = get_rowid_status(result_targets, render_info);

  const bool use_ppll = render_manager.usePPLLPolyRendering();
  const bool generate_bounds = render_manager.alwaysGenerateBoundsForPolyRendering();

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

  std::map<std::string, int> dependent_render_cols;
  if (!use_ppll || generate_bounds) {
    dependent_render_cols = {{poly_column_prefix + "_xmin", DependentColumns::XMIN},
                             {poly_column_prefix + "_xmax", DependentColumns::XMAX},
                             {poly_column_prefix + "_ymin", DependentColumns::YMIN},
                             {poly_column_prefix + "_ymax", DependentColumns::YMAX}};
  }
  if (!use_ppll) {
    dependent_render_cols.insert(
        {poly_column_prefix + "_render_group", DependentColumns::RENDER_GROUP});
  }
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
  if (dependent_render_cols.size() > 0) {
    for (size_t i = 0; i < dependent_idxs.size(); ++i) {
      if (use_ppll && i == DependentColumns::RENDER_GROUP) {
        continue;
      }
      if (dependent_idxs[i] < 0) {
        throw std::runtime_error("Poly render-dependent column \"" + std::to_string(i) +
                                 "\" not found");
      }
    }
  }

  // the target column indices we need
  std::vector<unsigned int> target_column_indices(result_targets.size());
  std::iota(target_column_indices.begin(), target_column_indices.end(), 0);

  // Build out the template for the ssbo buffer.
  auto data_query_result =
      getRenderDataTemplate(result_targets,
                            render_info.targets,
                            target_column_indices,
                            physical_column_target_indices_to_ignore,
                            {},  // extra target aliases
                            0,
                            rowid_status,
                            true,    // uses a result set
                            false);  // do not allocate a local buffer to place the data
  auto pSSBOLayout = data_query_result.render_data_layout->convertToSSBOLayout();
  CHECK(pSSBOLayout);

  // prepare to capture this
  int32_t qob_rowid_slot = -1;

  // the simple data we need to pass to Stage 2 of the thrust process to describe the
  // SSBO We need the output ssbo index slot, the byte offset into the ssbo, and the
  // attr type.
  std::vector<uint32_t> per_row_data_buffer_col_idxs;
  std::vector<uint32_t> per_row_data_ssbo_offsets;
  std::vector<gfx::BufferAttrType> per_row_data_buffer_col_types;

  QOBGeoSlotDescriptor geo_slot_descriptor(use_ppll, generate_bounds);

  uint32_t curr_buf_idx = geo_slot_descriptor.num_qob_geo_slots;
  const auto addSsboMetaData = [&](const std::string& name) {
    auto offset = pSSBOLayout->getAttributeByteOffset(name);
    auto buffer_attr_type = pSSBOLayout->getAttributeType(name);
    if (name == kRowIdColumnName) {
      // capture rowid QOB slot
      qob_rowid_slot = curr_buf_idx;
    }
    per_row_data_buffer_col_idxs.push_back(curr_buf_idx++);
    per_row_data_ssbo_offsets.push_back(offset);
    switch (buffer_attr_type) {
      case gfx::BufferAttrType::kInt:
      case gfx::BufferAttrType::kUint:
      case gfx::BufferAttrType::kInt64:
      case gfx::BufferAttrType::kUint64:
      case gfx::BufferAttrType::kFloat:
      case gfx::BufferAttrType::kDouble:
        per_row_data_buffer_col_types.push_back(buffer_attr_type);
        break;
      default:
        // @TODO simon.eves
        // do we need to support any other types?
        throw std::runtime_error(
            "Internal Error: In-Situ Geo SSBO has unsupported attr '" + name +
            "' of type " + gfx::to_string(buffer_attr_type));
    }
  };

  // then the other attrs in buffer_col_idx order (implicit from being a std::set)
  for (auto idx : ssbo_col_idxs) {
    addSsboMetaData(result_targets[idx].get_resname());
  }
  if (rowid_status.add_rowid) {
    addSsboMetaData(kRowIdColumnName);
  }

  // polys always require rowid
  if (render_manager.usePPLLPolyRendering() && qob_rowid_slot < 0) {
    throw std::runtime_error(
        "Failed to find '" + std::string(kRowIdColumnName) +
        "' column in poly query result, which is required for PPLL rendering");
  }

  // now we know how many actual buffer columns, we can compute the overall stride
  uint32_t query_output_buffer_stride =
      (ssbo_col_idxs.size() + (rowid_status.add_rowid ? 1 : 0)) *
          DefaultNumBytesPerColumnType +
      geo_slot_descriptor.qob_geo_stride;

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
    // Initial debugging seems to point to a GfxDriver->cuda device pairing issue or
    // initialize steps that fail if not on the first device. Stage 1 works fine, which
    // means the data in the QOB on the render allocator and the result-set data on the
    // gpu is fine. It crashes in stage2 when writing to buffers allocated by
    // GfxDriver. If the server is forced to be only single-gpu, or the device_id = 0,
    // then this all works fine. Here's an example query using the default render test
    // data that triggers a device_id > 0 with a multi-gpu-configured server:
    //
    // SELECT contributor_state  AS key0,
    //        Sum(amount)        AS color,
    //        Sample(geo_column) AS geo_column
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

#ifdef HAVE_CUDA
  auto cuda_mgr = render_manager.getCudaMgr();
  CHECK(cuda_mgr);
  // get the CUDA contexts and num gpus. This will be used later in building the buffers
  auto& cuda_device_contexts = cuda_mgr->getDeviceContexts();

  // get num gpus to use. If geo data is already on a device, then forcing number of gpus
  // to 1 as the result set only supports single-device pairing.
  const auto num_gpus = is_geo_data_on_device ? 1 : cuda_device_contexts.size();
#else
  // no cuda means all queries run on cpu currently, so is_geo_on_device should always be
  // false
  CHECK(!is_geo_data_on_device);
  const auto num_gpus = render_manager.getNumGpus();
#endif  // HAVE_CUDA

  // a gpu idx -> poly data map
  std::unordered_map<int, PolyResultBufferInfo> gpu_idx_to_poly_data_map;
  // NOTE: in distributed, when geo data is serialized on the leaves to be sent to the
  // aggregator, compression is lost. To handle this case, we need to grab the geo type
  // from the result set which knows of this state.
  const auto& geo_col_sql_type = result_targets[polygeo_idx].get_type_info();

  // validate coords encoding
  // we only support uncompressed and compressed(32) for now
  const auto coords_encoding = geo_col_sql_type.get_compression();
  const auto coords_comp_param = geo_col_sql_type.get_comp_param();
  if (!(coords_encoding == kENCODING_NONE ||
        (coords_encoding == kENCODING_GEOINT && coords_comp_param == 32))) {
    throw std::runtime_error("MULTIPOLYGON geo column '" + poly_column_prefix +
                             "' has unsupported compression type " +
                             geo_col_sql_type.to_string() +
                             ". It must be 'NONE' or 'COMPRESSED(32)')");
  }
  const auto num_coord_bytes =
      coords_encoding == kENCODING_GEOINT ? coords_comp_param / 8 : sizeof(double);

  // now that we know the coords encoding, get the vertex data layout
  auto vertLayout = buildLinePolyVboLayout(coords_encoding);

  // per-thread callback for capturing a row from the result set
  const auto do_thread_state_capture_row_data =
      [&](PolyResultSetThreadState& thread_state,
          std::vector<TargetValue>&& crt_row,
          const size_t row_idx,
          const size_t entry_idx) {
        poly_row_data[row_idx] = std::make_unique<PolyPtrVisitor>(std::move(crt_row),
                                                                  geo_slot_descriptor,
                                                                  entry_idx,
                                                                  polygeo_idx,
                                                                  num_coord_bytes,
                                                                  dependent_idxs);
        thread_state.addRow(row_idx, entry_idx, *poly_row_data[row_idx]);
      };

  // callback to reduce all the thread states built in the per-thread callback
  const auto do_thread_state_reduction =
      [&](std::vector<PolyResultSetThreadState>& thread_states) {
        const int states_per_gpu =
            num_gpus > thread_states.size()
                // all thread states on a single-gpu - TODO(croot):
                // should this be 1 thread-state per gpu yet?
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
                                                             geo_slot_descriptor,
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
          auto row_count = thread_state.rowCount();
          curr_stats->gpu_row_count += row_count;
          num_rows += row_count;

          state_gpu_cnt++;
        }

        // need to initialize the per-gpu buffers. This needs to be done in the main
        // thread to avoid memory contention seg-faults.
        for (auto& item : gpu_idx_to_poly_data_map) {
          item.second.initializeBufferAndOffsets();
        }

        multithread_container(thread_states.begin(),
                              thread_states.end(),
                              [&](const PolyResultSetThreadState* thread_state) {
                                auto itr =
                                    gpu_idx_to_poly_data_map.find(thread_state->gpu_idx);
                                CHECK(itr != gpu_idx_to_poly_data_map.end());
                                itr->second.applyThreadStateData(*thread_state,
                                                                 poly_row_data,
                                                                 ssbo_col_idxs,
                                                                 result_targets,
                                                                 rowid_status);
                              });

        // now bus the built data buffers to the gpu. From there, we'll build out the poly
        // buffers, using groups and such

        // NOTE: Needed to use a PolyGpuCounts* argument for this lambda for std::async to
        // work. If you use a non-const reference argument to a function called by
        // std::async, it won't compile
        CHECK(render_info.render_allocator_map_ptr)
            << "Render allocator map not initialized.";
        multithread_container(gpu_idx_to_poly_data_map.begin(),
                              gpu_idx_to_poly_data_map.end(),
                              [&](decltype(gpu_idx_to_poly_data_map)::value_type* item) {
                                item->second.initializeRenderAllocator(
                                    *(render_info.render_allocator_map_ptr));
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
#ifdef HAVE_CUDA
                          CHECK_RENDER_CUDA_ERRORS(
                              cuCtxSetCurrent(cuda_device_contexts[item->second.gpu_idx]),
                              item->second.gpu_idx);
#endif  // HAVE_CUDA
                          item->second.runThrustStage1(
                              DataMgrThrustContext(ThrustAllocator(
                                  render_manager.getDataMgr(), item->second.gpu_idx)),
                              geo_col_sql_type.get_compression(),
                              qob_rowid_slot);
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
#ifdef HAVE_CUDA
                          CHECK_RENDER_CUDA_ERRORS(
                              cuCtxSetCurrent(cuda_device_contexts[item->second.gpu_idx]),
                              item->second.gpu_idx);
#endif  // HAVE_CUDA
                          item->second.runThrustStage2(
                              per_row_data_buffer_col_idxs,
                              per_row_data_ssbo_offsets,
                              per_row_data_buffer_col_types,
                              data_query_result.align_bytes,
                              geo_col_sql_type.get_compression());
                        });

  render_info.setQueryVboLayout(vertLayout);
  render_info.setQuerySsboLayout(data_query_result.render_data_layout);

  return num_rows;
}
}  // namespace

uint64_t RenderResultProcessor::renderPolygonsNonInSitu(
    QueryRenderManager& render_manager,
    const ExecutionResult& results,
    const Catalog_Namespace::SessionInfo& session,
    const JSONLocation* data_loc,
    RenderInfo& render_info) {
  CHECK(data_loc && data_loc->isValid());

  const auto& rows = results.getRows();
  CHECK(rows);

  LOG(INFO) << "renderPolygons: start";
  START_RENDERER_TIMER(total_timer);

  // get the column index for the poly geo column
  const auto& result_targets = results.getTargetsMeta();
  auto const polygeo_idx =
      get_unique_poly_column_index_from_targets(results.getTargetsMeta());

  auto num_rows = renderResultPolygonsNonInsitu(
      render_manager, rows, session, *data_loc, render_info, result_targets, polygeo_idx);

  STOP_RENDERER_TIMER(total_timer, nullptr, INFO, "total");
  LOG(INFO) << "renderPolygons: end " << num_rows << " rows";

  return num_rows;
}

uint64_t RenderResultProcessor::renderGeoInSitu(
    QueryRenderManager& render_manager,
    const InSituGeoRenderType in_situ_geo_render_type,
    const ExecutionResult& results,
    const Catalog_Namespace::SessionInfo& session,
    const JSONLocation* data_loc,
    RenderInfo& render_info) {
  CHECK(render_info.isInSitu());
  CHECK(data_loc && data_loc->isValid());

  const auto name_loc = data_loc->getMember(JSONSchema_v1::Data::kNameProp);
  const std::string vega_data_table_name = name_loc.getString();

#ifndef NDEBUG
  LOG(INFO) << "renderGeo: start";
#endif

  START_RENDERER_TIMER(total_timer);

  // derive TargetMetaInfo from RenderInfo::targets as the ExecutionSet ResultSet is
  // empty
  // @TODO (croot) the one in the ResultSet should not be empty, so fix that
  std::vector<TargetMetaInfo> result_targets;
  for (const auto& t : render_info.targets) {
    const std::string& name = t->get_resname();
    const auto& ti = t->get_expr()->get_type_info();
    result_targets.emplace_back(name, ti);
  }

  // scan the query result columns for ONE geo column of the appropriate type
  int geo_column_index{-1};
  switch (in_situ_geo_render_type) {
    case InSituGeoRenderType::kPOLYGONS:
      geo_column_index = get_unique_poly_column_index_from_targets(result_targets);
      break;
    case InSituGeoRenderType::kLINES:
      geo_column_index = get_unique_line_column_index_from_targets(result_targets);
      break;
    default:
      CHECK(false) << toString(in_situ_geo_render_type);
  }
  auto const geo_column_name = result_targets[geo_column_index].get_resname();
  auto const geo_column_type_info = result_targets[geo_column_index].get_type_info();

  // determine if the coords column is compressed
  // we only support uncompressed and compressed(32) for now
  // @TODO support more
  EncodingType coords_encoding = geo_column_type_info.get_compression();
  int coords_comp_param = geo_column_type_info.get_comp_param();
  CHECK(coords_encoding == kENCODING_NONE ||
        (coords_encoding == kENCODING_GEOINT && coords_comp_param == 32))
      << "Geo column '" << geo_column_name
      << "' has unsupported compression type (must be 'NONE' or 'GEOINT(32)')";

  // @TODO (simon) combine these sets of indices into a struct to be passed around

  // get query buffer column indices for the
  // mandatory columns, and all the others
  int32_t coords_ptr_buffer_col_idx = -1;
  int32_t ring_sizes_ptr_buffer_col_idx = -1;

  // NOTE: this needs to default to 0 as it's required to be 0 in the non-multi linestring
  // case
  int32_t linestring_sizes_ptr_buffer_col_idx = 0;

  int32_t bounds_ptr_buffer_col_idx = -1;
  int32_t render_group_buffer_col_idx = -1;
  int32_t rowid_buffer_col_idx = -1;
  std::map<uint32_t, std::string> other_buffer_col_idx_to_name;

  // also capture target column indices for these
  // needed by getRenderDataTemplate()
  // the first one is mandatory
  // the others are captured so we can tell getRenderDataTemplate() to ignore them
  unsigned int geo_target_col_idx = 0;
  unsigned int bounds_target_col_idx = 0;
  unsigned int render_group_target_col_idx = 0;

  const bool use_ppll = render_manager.usePPLLPolyRendering();
  const bool generate_bounds = render_manager.alwaysGenerateBoundsForPolyRendering();
  const bool generate_total_triangles = render_manager.generateTotalTrianglesForPPLL();

  // first buffer column is 'key' which we skip
  int32_t buffer_col_idx = 1;
  for (size_t i = 0; i < result_targets.size(); i++) {
    const auto& t = result_targets[i];
    const auto& ti = t.get_type_info();
    if (t.get_resname() == geo_column_name) {
      // capture the geo (coords, ring_sizes, and [if multi] poly_rings)
      switch (in_situ_geo_render_type) {
        case InSituGeoRenderType::kLINES:
          CHECK(IS_GEO_LINE(ti.get_type()));
          coords_ptr_buffer_col_idx = buffer_col_idx++;
          buffer_col_idx++;  // skip over coords_num
          if (geo_column_type_info.get_type() == kMULTILINESTRING) {
            linestring_sizes_ptr_buffer_col_idx = buffer_col_idx++;
            buffer_col_idx++;  // skip over linestring_sizes_num
          }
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
      CHECK(!use_ppll || generate_bounds) << "Bounds projected for non-bounds PPLL";
      bounds_ptr_buffer_col_idx = buffer_col_idx++;
      bounds_target_col_idx = (unsigned int)i;
    } else if (t.get_resname() == geo_column_name + "_render_group") {
      // capture render group
      CHECK(in_situ_geo_render_type == InSituGeoRenderType::kPOLYGONS);
      CHECK(ti.get_type() == kINT);
      CHECK(!use_ppll) << "Render Groups projected for PPLL";
      render_group_buffer_col_idx = buffer_col_idx++;
      render_group_target_col_idx = (unsigned int)i;
    } else {
      // capture rowid
      if (t.get_resname() == kRowIdColumnName) {
        rowid_buffer_col_idx = buffer_col_idx;
      }
      // capture other column buffer col name and idx
      CHECK(!ti.is_array());
      other_buffer_col_idx_to_name[buffer_col_idx] = t.get_resname();
      buffer_col_idx++;
    }
  }

  // check we've got everything we need
  if (coords_ptr_buffer_col_idx < 0) {
    throw std::runtime_error("Failed to find '" + geo_column_name +
                             "_coords' in query result");
  }
  if (in_situ_geo_render_type == InSituGeoRenderType::kLINES) {
    if (geo_column_type_info.get_type() == kMULTILINESTRING &&
        linestring_sizes_ptr_buffer_col_idx == 0) {
      throw std::runtime_error("Failed to find '" + geo_column_name +
                               "_linestring_sizes' in query result");
    }
  } else if (in_situ_geo_render_type == InSituGeoRenderType::kPOLYGONS) {
    if (ring_sizes_ptr_buffer_col_idx < 0) {
      throw std::runtime_error("Failed to find '" + geo_column_name +
                               "_ring_sizes' in query result");
    }
    if (!use_ppll) {
      if (bounds_ptr_buffer_col_idx < 0) {
        throw std::runtime_error("Failed to find '" + geo_column_name +
                                 "_bounds' in query result");
      }
    } else if (rowid_buffer_col_idx < 0) {
      // ppll polys always require rowid
      throw std::runtime_error(
          "Failed to find '" + std::string(kRowIdColumnName) +
          "' column in poly query result, which is required for PPLL rendering");
    }
  }

  // now we know how many actual buffer columns, we can compute the overall stride
  uint32_t query_output_buffer_stride = buffer_col_idx * DefaultNumBytesPerColumnType;

  // the target column indices we need
  std::vector<unsigned int> target_column_indices(result_targets.size());
  std::iota(target_column_indices.begin(), target_column_indices.end(), 0);

  // get destination for per-row shading data
  // we need the QueryDataLayout, size, and alignment
  // but we don't allocate a local buffer (as the SSBO is populated directly)
  // we only need one of these even for multi-GPU if we don't let it allocate
  // a buffer and compute the num_data_bytes ourselves

  std::unordered_set<unsigned int> target_column_indices_to_ignore;
  switch (in_situ_geo_render_type) {
    case InSituGeoRenderType::kPOLYGONS:
      if (use_ppll) {
        target_column_indices_to_ignore = {geo_target_col_idx};
      } else {
        target_column_indices_to_ignore = {
            geo_target_col_idx, bounds_target_col_idx, render_group_target_col_idx};
      }
      break;
    case InSituGeoRenderType::kLINES:
      target_column_indices_to_ignore = {geo_target_col_idx};
      break;
    default:
      break;
  }

  auto data_query_result =
      getRenderDataTemplate(result_targets,
                            render_info.targets,
                            target_column_indices,
                            target_column_indices_to_ignore,
                            {},  // extra target aliases
                            0,   // not allocating buffer so this can be zero
                            RowIdStatus(result_targets.size(), render_info),
                            false,   // in-situ render, so does not use a result set
                            false);  // do NOT allocate local per-row buffer

  // get the SSBO layout for the per-row buffer
  CHECK(data_query_result.render_data_layout);

  auto pSSBOLayout = data_query_result.render_data_layout->convertToSSBOLayout();
  CHECK(pSSBOLayout);

  // the simple data we need to pass to Stage 2 to describe the SSBO
  std::vector<uint32_t> per_row_data_buffer_col_idxs;
  std::vector<uint32_t> per_row_data_ssbo_offsets;
  std::vector<gfx::BufferAttrType> per_row_data_buffer_col_types;

  // then the other attrs in buffer_col_idx order (implicit from being a std::set)
  for (const auto& o : other_buffer_col_idx_to_name) {
    const auto& buffer_col_idx = o.first;
    const auto& name = o.second;
    auto offset = pSSBOLayout->getAttributeByteOffset(name);
    auto buffer_attr_type = pSSBOLayout->getAttributeType(name);
    per_row_data_buffer_col_idxs.push_back(buffer_col_idx);
    per_row_data_ssbo_offsets.push_back(offset);
    switch (buffer_attr_type) {
      case gfx::BufferAttrType::kInt:
      case gfx::BufferAttrType::kUint:
      case gfx::BufferAttrType::kInt64:
      case gfx::BufferAttrType::kUint64:
      case gfx::BufferAttrType::kFloat:
      case gfx::BufferAttrType::kDouble:
        per_row_data_buffer_col_types.push_back(buffer_attr_type);
        break;
      default:
        // @TODO simon.eves
        // do we need to support any other types?
        throw std::runtime_error(
            "Internal Error: In-Situ Geo SSBO has unsupported attr '" + name +
            "' of type " + gfx::to_string(buffer_attr_type));
    }
  }

  // vertex data layout
  auto vertLayout = buildLinePolyVboLayout(coords_encoding);

  auto data_mgr = render_manager.getDataMgr();
  CHECK(data_mgr);
#ifdef HAVE_CUDA
  // get the CUDA contexts
  auto& cudaDeviceContexts = data_mgr->getCudaMgr()->getDeviceContexts();
  int numGpus = (int)cudaDeviceContexts.size();
#else
  int numGpus = render_manager.getNumGpus();
#endif  // HAVE_CUDA

  //
  // per GPU from here on?
  //

  struct InSituThrustResults {
    uint32_t in_row_count = 0;    // number of rows from query
    uint32_t out_row_count = 0;   // number of non-empty rows
    uint32_t out_vert_count = 0;  // total number of verts across all non-empty rows
    uint32_t out_item_count = 0;  // total number of polys/rings all non-empty rows
    InSituThrustResults& operator+=(const InSituThrustResults& rhs) {
      in_row_count += rhs.in_row_count;
      out_row_count += rhs.out_row_count;
      out_vert_count += rhs.out_vert_count;
      out_item_count += rhs.out_item_count;
      return *this;
    }
  };

  struct InSituThrustState {
    int gpu_id;
    InSituThrustResults results;
    std::unique_ptr<LineDataConverter> line_data_converter;
    std::unique_ptr<PolygonDataConverter> poly_data_converter;
    int8_t* query_output_buffer_base_ptr{nullptr};
    LineBufferPtrs line_buffer_ptrs;
    PolyBufferPtrs poly_buffer_ptrs;
    LineInteropBufferHandles line_interop_buffer_handles;
    PolyInteropBufferHandles poly_interop_buffer_handles;
  };

  //
  // thrust stage 1 task
  //

  auto execute_thrust_stage_1 = [&](InSituThrustState* state) {
    // get the actual query output buffer size and pointer
    CHECK(render_info.render_allocator_map_ptr);
    RenderAllocator* ra =
        render_info.render_allocator_map_ptr->getRenderAllocator(state->gpu_id);
    CHECK(ra);
    const auto query_output_buffer_offset = ra->getCurrentChunkOffset();
    const size_t num_query_output_buffer_bytes = ra->getCurrentChunkSize();
    state->query_output_buffer_base_ptr = ra->getBasePtr() + query_output_buffer_offset;
    ScopeGuard chunk_finish = [ra] { ra->markChunkComplete(); };

    if (!num_query_output_buffer_bytes) {
      // This means there was no data written to the buffer via the render allocator
      // so skip
      return;
    }

    // now we can deduce the number of rows
    // size should a whole multiple of the stride
    // @TODO make this work for all query types
    // currently only works for simple whole-table projections
    // also breaks with multi-fragment tables
    CHECK_EQ(num_query_output_buffer_bytes % query_output_buffer_stride, 0u)
        << "NQOBB=" << num_query_output_buffer_bytes
        << ", QOBS=" << query_output_buffer_stride;
    state->results.in_row_count =
        num_query_output_buffer_bytes / query_output_buffer_stride;

    // no query output rows from this GPU?
    if (state->results.in_row_count == 0) {
      return;
    }

#ifdef HAVE_CUDA
    // set the context for this GPU
    CHECK_RENDER_CUDA_ERRORS(cuCtxSetCurrent(cudaDeviceContexts[state->gpu_id]),
                             state->gpu_id);
#endif  // HAVE_CUDA

    // create a ThrustContext to pass to the data converter
    DataMgrThrustContext thrust_context(ThrustAllocator(data_mgr, state->gpu_id));

    switch (in_situ_geo_render_type) {
      case InSituGeoRenderType::kLINES:
        // make a line data converter
        state->line_data_converter =
            std::make_unique<LineDataConverter>(std::move(thrust_context));

        // run stage 1
        START_RENDERER_TIMER(thrust_stage1_timer);
        state->line_data_converter->ConvertStage1(state->results.in_row_count,
                                                  state->query_output_buffer_base_ptr,
                                                  query_output_buffer_stride,
                                                  coords_ptr_buffer_col_idx,
                                                  linestring_sizes_ptr_buffer_col_idx,
                                                  coords_encoding,
                                                  state->results.out_row_count,
                                                  state->results.out_vert_count,
                                                  state->results.out_item_count);
        STOP_RENDERER_TIMER(thrust_stage1_timer, nullptr, INFO, " Thrust Stage 1");
        break;
      case InSituGeoRenderType::kPOLYGONS:
        // make a poly data converter
        state->poly_data_converter =
            std::make_unique<PolygonDataConverter>(std::move(thrust_context));

        // run stage 1
        START_RENDERER_TIMER(thrust_stage1_timer);
        state->poly_data_converter->ConvertStage1(state->results.in_row_count,
                                                  state->query_output_buffer_base_ptr,
                                                  query_output_buffer_stride,
                                                  ring_sizes_ptr_buffer_col_idx,
                                                  render_group_buffer_col_idx,
                                                  rowid_buffer_col_idx,
                                                  state->results.out_row_count,
                                                  state->results.out_vert_count,
                                                  state->results.out_item_count);
        STOP_RENDERER_TIMER(thrust_stage1_timer, nullptr, INFO, " Thrust Stage 1");
        break;
    }

#ifndef NDEBUG
    LOG(INFO) << "DEBUG: GPU " << state->gpu_id
              << ", query: " << state->results.in_row_count
              << " rows, output: " << state->results.out_row_count << " rows, "
              << state->results.out_vert_count << " verts, "
              << state->results.out_item_count << " items";
#endif
  };

  //
  // create buffers task
  //

  // NOTE: num_rows does not need to be atomic because it is incremented in a
  // single-thread-only lambda. But using std::atomic as a safety precaution
  // in case the lambda is changed to be parallel at some point
  std::atomic<uint64_t> num_rows{0};
  auto execute_create_buffers = [&](InSituThrustState* state) {
    // anything to do?
    num_rows.fetch_add(state->results.out_row_count);
    if (state->results.out_row_count == 0) {
      return;
    }

    switch (in_situ_geo_render_type) {
      case InSituGeoRenderType::kLINES: {
        // allocate cache buffers now that we know what size they need to be
        auto const coord_value_size =
            (coords_encoding == kENCODING_GEOINT) ? sizeof(int32_t) : sizeof(double);
        LineTableByteData lineByteData(
            {state->results.out_vert_count * coord_value_size * 2,
             0,
             state->results.out_row_count * data_query_result.align_bytes,
             state->results.out_row_count * sizeof(gfx::IndirectDrawVertexData),
             0});

        auto& line_mgr = render_manager.getLineMgr();
        // create the in-situ buffers
        state->line_buffer_ptrs = line_mgr.createLineTableInSituBuffers(
            vega_data_table_name, state->gpu_id, lineByteData);

        // switch the buffers we just created to CUDA mode and get their handles
        state->line_interop_buffer_handles =
            line_mgr.getLineTableInSituBuffersCudaHandles(state->line_buffer_ptrs,
                                                          state->gpu_id);
      } break;
      case InSituGeoRenderType::kPOLYGONS: {
        // allocate cache buffers now that we know what size they need to bex
        auto const coord_value_size =
            (coords_encoding == kENCODING_GEOINT) ? sizeof(int32_t) : sizeof(double);
        PolyTableByteData polyByteData(
            {state->results.out_vert_count * coord_value_size * 2,
             state->results.out_row_count * sizeof(gfx::IndirectDrawVertexData),
             state->results.out_item_count * sizeof(gfx::IndirectDrawVertexData),
             0,
             data_query_result.align_bytes * state->results.out_row_count,
             0});

        // selectively allocate one or other of these two based on PPLL state
        if (use_ppll) {
          polyByteData.num_poly_rowids_bytes =
              state->results.out_item_count * sizeof(uint32_t);
          if (generate_bounds) {
            polyByteData.num_bounds_indirect_draw_bytes =
                state->results.out_row_count * sizeof(gfx::IndirectDrawVertexData);
          }
        } else {
          polyByteData.num_bounds_indirect_draw_bytes =
              state->results.out_row_count * sizeof(gfx::IndirectDrawVertexData);
        }

        // create the in-situ buffers
        auto& poly_mgr = render_manager.getPolyMgr();
        state->poly_buffer_ptrs = poly_mgr.createPolyTableInSituBuffers(
            vega_data_table_name, state->gpu_id, polyByteData);

        // switch the buffers we just created to CUDA mode and get their handles
        state->poly_interop_buffer_handles =
            poly_mgr.getPolyTableInSituBuffersCudaHandles(state->poly_buffer_ptrs,
                                                          state->gpu_id);
      } break;
    }
  };

  //
  // thrust stage 2 task
  //

  auto execute_thrust_stage_2 = [&](InSituThrustState* state) {
    // anything to do?
    if (state->results.out_row_count == 0) {
      return;
    }

#ifdef HAVE_CUDA
    // set the context for this GPU
    CHECK_RENDER_CUDA_ERRORS(cuCtxSetCurrent(cudaDeviceContexts[state->gpu_id]),
                             state->gpu_id);
#endif  // HAVE_CUDA

    switch (in_situ_geo_render_type) {
      case InSituGeoRenderType::kLINES: {
        // run stage 2
        CHECK(state->line_data_converter);
        START_RENDERER_TIMER(thrust_stage2_timer);
        state->line_data_converter->ConvertStage2(state->query_output_buffer_base_ptr,
                                                  query_output_buffer_stride,
                                                  coords_ptr_buffer_col_idx,
                                                  linestring_sizes_ptr_buffer_col_idx,
                                                  coords_encoding,
                                                  per_row_data_buffer_col_idxs,
                                                  per_row_data_ssbo_offsets,
                                                  per_row_data_buffer_col_types,
                                                  data_query_result.align_bytes,
                                                  state->line_interop_buffer_handles);
        STOP_RENDERER_TIMER(thrust_stage2_timer, nullptr, INFO, "  Thrust Stage 2");
      } break;
      case InSituGeoRenderType::kPOLYGONS: {
        // outputs of stage 2
        std::vector<uint32_t> num_rows_per_active_render_group_or_batch;
        std::vector<uint32_t> num_polys_per_active_render_group_or_batch;
        uint32_t total_triangles{0u};

        // run stage 2
        CHECK(state->poly_data_converter);
        START_RENDERER_TIMER(thrust_stage2_timer);
        // @TODO simplify argument list with structs
        state->poly_data_converter->ConvertStage2(
            use_ppll,
            generate_bounds,
            state->results.out_row_count,
            state->query_output_buffer_base_ptr,
            query_output_buffer_stride,
            coords_ptr_buffer_col_idx,
            ring_sizes_ptr_buffer_col_idx,
            bounds_ptr_buffer_col_idx,
            coords_encoding,
            per_row_data_buffer_col_idxs,
            per_row_data_ssbo_offsets,
            per_row_data_buffer_col_types,
            data_query_result.align_bytes,
            state->poly_interop_buffer_handles,
            num_rows_per_active_render_group_or_batch,
            num_polys_per_active_render_group_or_batch,
            generate_total_triangles,
            total_triangles);
        STOP_RENDERER_TIMER(thrust_stage2_timer, nullptr, INFO, "  Thrust Stage 2");

        // package the batch info
        auto poly_draw_batch_info = std::make_unique<PolyDrawBatchInfo>(
            std::move(num_rows_per_active_render_group_or_batch),
            std::move(num_polys_per_active_render_group_or_batch),
            total_triangles);

        // attach it to the table
        auto& poly_mgr = render_manager.getPolyMgr();
        poly_mgr.setPolyTableInSituBuffersPolyDrawBatchInfo(
            vega_data_table_name, state->gpu_id, std::move(poly_draw_batch_info));
      } break;
    }
  };

  //
  // release buffers task
  //

  auto execute_release_buffers = [&](InSituThrustState* state) {
    switch (in_situ_geo_render_type) {
      case InSituGeoRenderType::kLINES: {
        auto& line_mgr = render_manager.getLineMgr();
        line_mgr.releaseLineTableInSituBuffersForRendering(
            state->line_buffer_ptrs,
            state->gpu_id,
            vertLayout,
            data_query_result.render_data_layout);
      } break;
      case InSituGeoRenderType::kPOLYGONS: {
        auto& poly_mgr = render_manager.getPolyMgr();
        poly_mgr.releasePolyTableInSituBuffersForRendering(
            state->poly_buffer_ptrs,
            state->gpu_id,
            vertLayout,
            data_query_result.render_data_layout);
      } break;
    }
  };

  //
  // Run Thrust tasks on one thread per GPU
  // Buffer create/release cannot be threaded
  //

  std::vector<InSituThrustState> states(numGpus);
  int gpu_id = 0;
  for (auto& state : states) {
    state.gpu_id = gpu_id++;
  }

#ifndef NDEBUG
  InSituThrustResults total_results;
#endif

  // run tasks
  {
    ScopeGuard always_release_buffers = [&]() {
      // even if thrust_stage_2 throws
      singlethread_container(states.begin(), states.end(), execute_release_buffers);
    };
    multithread_container(states.begin(), states.end(), execute_thrust_stage_1);
    singlethread_container(states.begin(), states.end(), execute_create_buffers);
    multithread_container(states.begin(), states.end(), execute_thrust_stage_2);
  }

#ifndef NDEBUG
  // sum results
  for (int gpu_id = 0; gpu_id < numGpus; gpu_id++) {
    total_results += states[gpu_id].results;
  }

  if (total_results.in_row_count == 0) {
    LOG(INFO) << "renderGeo: Query returned no result rows on any GPU";
  }
  if (total_results.out_row_count == 0) {
    LOG(INFO) << "renderGeo: Query returned no non-empty rows";
  }
  if (total_results.out_vert_count == 0 || total_results.out_item_count == 0) {
    LOG(INFO) << "renderGeo: Query returned no renderable geometry";
  }
#endif

  // update the render query data
  render_info.setQueryVboLayout(vertLayout);
  render_info.setQuerySsboLayout(data_query_result.render_data_layout);

  STOP_RENDERER_TIMER(total_timer, nullptr, INFO, "total");

#ifndef NDEBUG
  LOG(INFO) << "renderGeo: end " << num_rows << " rows";
#endif

  return num_rows;
}

uint64_t RenderResultProcessor::renderPointsNonInSitu(
    const ExecutionResult& results,
    const Catalog_Namespace::SessionInfo& session,
    const JSONLocation* data_loc,
    RenderInfo& render_info) {
  CHECK(render_info.render_allocator_map_ptr && !render_info.isInSitu());

  const auto session_id = session.get_session_id();

  // TODO(croot): do something more sophisticated (avail mem, etc.) to determine which
  // gpu to use
  const int gpu_idx = 0;
  auto render_allocator =
      render_info.render_allocator_map_ptr->getRenderAllocator(gpu_idx);

  const auto& rows = results.getRows();
  const auto entry_count = rows->entryCount();
  const auto row_count = rows->rowCount(entry_count > kMinRowCountWorthMultiThreading);

  const auto& resultTargets = results.getTargetsMeta();
  const auto rowid_status = get_rowid_status(resultTargets, render_info);

  std::vector<unsigned int> target_column_indices(resultTargets.size());
  std::iota(target_column_indices.begin(), target_column_indices.end(), 0);
  auto data_query_result = getRenderDataTemplate(resultTargets,
                                                 render_info.targets,
                                                 target_column_indices,
                                                 {},  // target columns to ignore
                                                 {},  // extra target aliases
                                                 row_count,
                                                 rowid_status,
                                                 true,   // uses a result set
                                                 true);  // allocate local row data buffer

  const auto do_work = [&data_query_result, &resultTargets, &rowid_status](
                           std::vector<TargetValue>&& crt_row,
                           const size_t row_idx,
                           const size_t resultrow_entry_idx) {
    setNonInSituRenderDataEntry(data_query_result,
                                crt_row,
                                resultTargets,
                                row_idx,
                                resultrow_entry_idx,
                                rowid_status,
                                data_query_result.align_bytes);
  };

  ExecutorProcessResultRows(*rows, do_work);

  render_allocator->alloc(data_query_result.num_data_bytes);

  render_info.render_allocator_map_ptr->bufferData(
      reinterpret_cast<int8_t*>(data_query_result.data.get()),
      data_query_result.num_data_bytes,
      gpu_idx);
  render_info.render_allocator_map_ptr->setDataLayout(
      data_query_result.render_data_layout);

  render_info.setQueryVboLayout(data_query_result.render_data_layout);

  return row_count;
}

uint64_t RenderResultProcessor::processRasterMeshNonInsitu(
    QueryRenderManager& render_manager,
    const ExecutionResult& results,
    const RasterMeshMetadata& raster_mesh_metadata,
    const JSONLocation& data_loc,
    RenderInfo& render_info) {
  // TODO(croot): do something more sophisticated (avail mem, etc.) to determine which
  // gpu to use
  const int gpu_idx = 0;

  const auto name_loc = data_loc.getMember(JSONSchema_v1::Data::kNameProp);
  CHECK(name_loc.isString());

  auto const& rows = results.getRows();
  auto const entry_count = rows->entryCount();
  auto const row_count = rows->rowCount(entry_count > kMinRowCountWorthMultiThreading);
  const bool force_singlethreaded = entry_count > row_count;

  auto const raster_width = raster_mesh_metadata.width;
  auto const raster_height = raster_mesh_metadata.height;

  CHECK_EQ(raster_width * raster_height, row_count)
      << raster_width << "x" << raster_height << " != " << row_count;

  const auto& result_targets = results.getTargetsMeta();
  const auto rowid_status = get_rowid_status(result_targets, render_info);

  std::vector<unsigned int> target_column_indices(result_targets.size());
  std::iota(target_column_indices.begin(), target_column_indices.end(), 0);
  auto data_query_result = getRenderDataTemplate(
      result_targets,
      render_info.targets,
      target_column_indices,
      {},  // targert columns to ignore
      {{raster_mesh_metadata.x_coord_name, "x"},
       {raster_mesh_metadata.y_coord_name, "y"}},  // extra target aliases
      row_count,
      rowid_status,
      true,   // uses a result set
      true);  // allocate local row data buffer

  if (row_count > 0) {
    std::function<void(std::vector<TargetValue>&&, const size_t, const size_t)> do_work;
    if (force_singlethreaded) {
      do_work = [&](std::vector<TargetValue>&& crt_row,
                    const size_t row_idx,
                    const size_t resultrow_entry_idx) {
        setNonInSituRenderDataEntry(data_query_result,
                                    crt_row,
                                    result_targets,
                                    row_idx,
                                    resultrow_entry_idx,
                                    rowid_status,
                                    data_query_result.align_bytes);
      };
    } else {
      do_work = [&](std::vector<TargetValue>&& crt_row,
                    const size_t row_idx,
                    const size_t resultrow_entry_idx) {
        // we know that resultrow_entry_idx is the row index of the result set
        setNonInSituRenderDataEntry(data_query_result,
                                    crt_row,
                                    result_targets,
                                    resultrow_entry_idx,
                                    resultrow_entry_idx,
                                    rowid_status,
                                    data_query_result.align_bytes);
      };
    }

    ExecutorProcessResultRows(*rows, do_work, force_singlethreaded);

    // Since we know that the input raster result set is in row-major order,
    // and we know the dimensions, the indices for triangulating the mesh will be in a
    // very predictable form and can be generated on its own.

    // TODO(croot): multithread this, and/or, generate it in parallel while building the
    // vbo above
    auto const num_triangles = (raster_width - 1) * (raster_height - 1) * 2;
    std::vector<uint32_t> indices(num_triangles * 3);

    uint32_t index_buffer_idx = 0;
    for (uint32_t y = 0; y < raster_height - 1; ++y) {
      auto const y_offset = y * raster_width;
      for (uint32_t x = 0; x < raster_width - 1; ++x) {
        auto const lower_left_idx = y_offset + x;
        auto const lower_right_idx = lower_left_idx + 1;
        auto const upper_left_idx = lower_left_idx + raster_width;
        auto const upper_right_idx = upper_left_idx + 1;
        indices[index_buffer_idx++] = lower_left_idx;
        indices[index_buffer_idx++] = lower_right_idx;
        indices[index_buffer_idx++] = upper_left_idx;
        indices[index_buffer_idx++] = upper_left_idx;
        indices[index_buffer_idx++] = lower_right_idx;
        indices[index_buffer_idx++] = upper_right_idx;
      }
    }

    // create the in-situ buffers
    auto& raster_mesh_mgr = render_manager.getRasterMeshMgr();
    auto buffer_ptrs = raster_mesh_mgr.createRasterMeshBuffers(
        name_loc.getString(),
        gpu_idx,
        {data_query_result.num_data_bytes, indices.size() * sizeof(uint32_t)});

    auto interop_handles = raster_mesh_mgr.getCudaHandles(buffer_ptrs, gpu_idx);

#ifdef HAVE_CUDA
    auto const* cuda_mgr = render_manager.getCudaMgr();
    cuda_mgr->setContext(gpu_idx);
    cuMemcpyHtoD(reinterpret_cast<CUdeviceptr>(interop_handles.vbo_handle.handle),
                 data_query_result.data.get(),
                 interop_handles.vbo_handle.num_bytes);

    cuMemcpyHtoD(reinterpret_cast<CUdeviceptr>(interop_handles.ibo_handle.handle),
                 indices.data(),
                 interop_handles.ibo_handle.num_bytes);
#else   // !HAVE_CUDA
    std::memcpy(interop_handles.vbo_handle.handle,
                data_query_result.data.get(),
                interop_handles.vbo_handle.num_bytes);

    std::memcpy(interop_handles.ibo_handle.handle,
                indices.data(),
                interop_handles.ibo_handle.num_bytes);
#endif  // HAVE_CUDA

    buffer_ptrs.vbo->setQueryDataLayout(data_query_result.render_data_layout,
                                        data_query_result.num_data_bytes);
  } else {
    data_query_result.render_data_layout->convertToBufferLayout();
  }

  render_info.setQueryVboLayout(data_query_result.render_data_layout);

  return row_count;
}

namespace {

// TODO(croot): this is duplicated from RenderQueryRunner, it's worth consolidating, or
// better yet, find already defined utilities for extracting this data elsewhere. There
// must be some.
template <typename T>
T get_numeric_column(const TargetValue& value) {
  auto const* scalar_value = boost::get<ScalarTargetValue>(&value);
  CHECK(scalar_value != nullptr);
  return boost::apply_visitor(
      [](auto&& val) {
        using ValType = std::decay_t<decltype(val)>;
        if constexpr (std::is_same_v<ValType, NullableString>) {
          CHECK(false);
          return T{0};
        } else {
          // TODO(croot): do bounds checking?
          return static_cast<T>(val);
        }
      },
      *scalar_value);
}

/**
 * Baseline metadata used to define the structure of each slice of the raster volume going
 * up in z
 */
struct RegularRasterMetadata {
  const glm::uvec2 dimensions;  // size of x/y
  const glm::dvec2 origin;      // origin of x/y
  const glm::dvec2 spacing;     // spacing between each grid cell in x/y

  uint32_t getWidth() const { return dimensions[0]; }
  uint32_t getHeight() const { return dimensions[1]; }
};

/**
 * Basic abstract sampler class that will be used to sample an xy slice of the
 * raster volume
 */
class Sampler {
 public:
  Sampler(const RegularRasterMetadata raster_metadata)
      : raster_metadata_(std::move(raster_metadata)) {}

  virtual ~Sampler() = default;

  virtual void sample(std::vector<TargetValue>& row, const glm::dvec2& pos) const = 0;

  /**
   * used to set the pixels of the current x/y slice of the raster volume
   */
  void setPixel(const glm::dvec2& pos, std::vector<TargetValue> values) {
    auto idx = getPositionIndex(pos);

    std::lock_guard lock{pixels_mutex_};
    sparse_pixels_.insert_or_assign(idx, std::move(values));
  }

 protected:
  RegularRasterMetadata raster_metadata_;

  mutable std::mutex pixels_mutex_;
  std::map<uint32_t, std::vector<TargetValue>> sparse_pixels_;

  /**
   * Gets the flattened index (y*width + x) of the current grid cell according to the
   * regular grid defined by a RegularRasterMetadata instance
   * @param pos 2d position of the current grid cell
   * @return flattened index (y*width + x) of the pos
   */
  inline uint32_t getPositionIndex(const glm::dvec2& pos) const {
    auto const indices =
        glm::floor((pos - raster_metadata_.origin) / raster_metadata_.spacing);
    // TODO(croot): bounds/range checking?
    return static_cast<uint32_t>(indices.y) * raster_metadata_.getWidth() +
           static_cast<uint32_t>(indices.x);
  }

  /**
   * Returns the grid-cell position of a flattened index of the grid
   * This is the inverse of getPositionIndex() above
   * @param idx flattened index (y*width + x) to convert to a 2d position
   * @return 2d position of the grid cell defined by idx
   */
  inline glm::dvec2 getPositionFromIndex(const uint32_t idx) const {
    uint32_t y_idx = idx / raster_metadata_.getWidth();
    uint32_t x_idx = idx % raster_metadata_.getWidth();
    return raster_metadata_.origin + glm::dvec2(x_idx, y_idx) * raster_metadata_.spacing;
  }
};

/**
 * BilinearSampler deriviation. Only works on numeric columns.
 */
class BilinearSampler : public Sampler {
 public:
  BilinearSampler(const RegularRasterMetadata raster_metadata,
                  const std::vector<TargetMetaInfo>& targets_meta)
      : Sampler(std::move(raster_metadata)) {
    for (auto const& target_meta : targets_meta) {
      RUNTIME_EX_ASSERT(
          IS_NUMBER(target_meta.get_type_info()),
          "Invalid cross-section query with bilinear interpolation. The column '" +
              target_meta.get_resname() + "' is of type " +
              target_meta.get_type_info().get_type_name() +
              ". Only numeric types are supported with bilinear interpolation.");
    }
  }

  ~BilinearSampler() override = default;

  static constexpr double epsilon = 0.000001;

  /**
   * Bilinearly samples the neighborhood around pos to generate values to append to the
   * input row
   * @param row Defines the result set row for the current cross section sample.
   *            Bilinearly interpolated values will be appended to this vector
   * @param pos The position of the sample in the x/y plane of the current slice of the
   *            raster volume to interpolate from
   */
  void sample(std::vector<TargetValue>& row, const glm::dvec2& pos) const final {
    auto const index = getPositionIndex(pos);

    CacheItem* cache_item{nullptr};
    {
      std::lock_guard<std::mutex> cache_lock{cache_mutex_};

      // stores the weights of the neighborhood of the index in a cache since the weights
      // will be the same for each vertical slize of the raster volume in z
      auto itr = weight_cache_.find(index);
      if (itr == weight_cache_.end()) {
        auto const width = raster_metadata_.getWidth();

        // find the 4-index neighborhood. Note there is no bounds checking as weights
        // should be zeroed out for out-of-bounds neighbors
        std::array<uint32_t, 4> neighbor_idxs = {
            index, index + 1, index + width, index + width + 1};

        // compute the neighborhood weights
        auto const denom = raster_metadata_.spacing.x * raster_metadata_.spacing.y;
        CHECK_GT(denom, 0l);
        auto const diff_x1 =
            std::fmod(pos.x - raster_metadata_.origin.x, raster_metadata_.spacing.x);
        auto const diff_x2 = raster_metadata_.spacing.x - diff_x1;
        auto const diff_y1 =
            std::fmod(pos.y - raster_metadata_.origin.y, raster_metadata_.spacing.y);
        auto const diff_y2 = raster_metadata_.spacing.y - diff_y1;
        std::array<double, 4> weights = {diff_x2 * diff_y2 / denom,
                                         diff_x1 * diff_y2 / denom,
                                         diff_x2 * diff_y1 / denom,
                                         diff_x1 * diff_y1 / denom};

        itr =
            weight_cache_.try_emplace(index, std::move(neighbor_idxs), std::move(weights))
                .first;
      }
      cache_item = &(itr->second);
    }

    CHECK(cache_item) << glm::to_string(pos) << " - " << index;

    auto const& neighbor_idxs = cache_item->neighbor_idxs;
    auto const& weights = cache_item->weights;

    std::vector<double> interp_vals;
    {
      // perform the bilinear interpolation for all columns
      std::lock_guard<std::mutex> pixel_lock(pixels_mutex_);
      if (sparse_pixels_.size()) {
        interp_vals.resize(sparse_pixels_.begin()->second.size(), 0.0l);
        for (auto i = 0u; i < neighbor_idxs.size(); ++i) {
          // only apply if weight is valid
          if (weights[i] > epsilon) {
            auto itr = sparse_pixels_.find(neighbor_idxs[i]);

            // validate the neighbor exists and is aligned
            CHECK(itr != sparse_pixels_.end())
                << glm::to_string(pos) << "|" << i << "|" << neighbor_idxs[i] << "|"
                << weights[i] << "|"
                << glm::to_string(getPositionFromIndex(neighbor_idxs[i]));
            CHECK_EQ(interp_vals.size(), itr->second.size())
                << glm::to_string(pos) << "|" << i << "|" << neighbor_idxs[i] << "|"
                << weights[i] << "|"
                << glm::to_string(getPositionFromIndex(neighbor_idxs[i]));

            for (auto j = 0u; j < interp_vals.size(); ++j) {
              interp_vals[j] += weights[i] * get_numeric_column<double>(itr->second[j]);
            }
          }
        }
      }
    }

    // append the interpolated results back to the row
    std::transform(interp_vals.begin(),
                   interp_vals.end(),
                   std::back_inserter(row),
                   [](auto const& val) { return val; });
  }

 private:
  // cache item to store the neighborhood/weights of a sample in the x/y slice of the
  // cross section
  struct CacheItem {
    using NeighborIdxs = std::array<uint32_t, 4>;
    using Weights = std::array<double, 4>;
    NeighborIdxs neighbor_idxs = {0, 0, 0, 0};
    Weights weights = {0, 0, 0, 0};

    CacheItem(NeighborIdxs in_neighbor_idxs, Weights in_weights)
        : neighbor_idxs{std::move(in_neighbor_idxs)}, weights{std::move(in_weights)} {}
  };

  mutable std::mutex cache_mutex_;
  mutable std::unordered_map<uint32_t, CacheItem> weight_cache_;
};

}  // namespace

namespace {

// Cohen–Sutherland axis-aligned bbox intersection test algorithm from
// https://en.wikipedia.org/wiki/Cohen%E2%80%93Sutherland_algorithm

enum AABBoxLocality {
  kInside = 0,
  kLeft = 1 << 0,
  kRight = 1 << 1,
  kBottom = 1 << 2,
  kTop = 1 << 3
};

enum BoundsIdx { kXMin = 0, kYMin = 1, kXMax = 2, kYMax = 3 };

// Determines the positional status for a point (x, y) relative to an axis-aligned
// bounding box: [xmin, ymin, xmax, ymax]
AABBoxLocality get_aabbox_locality(const glm::dvec4& bounds, const glm::dvec2& pt) {
  auto check = AABBoxLocality ::kInside;  // initialized as being inside of bounds

  if (pt.x < bounds[kXMin]) {  // to the left of AABB
    check = static_cast<AABBoxLocality>(check | AABBoxLocality::kLeft);
  } else if (pt.x > bounds[kXMax]) {  // to the right of bounds
    check = static_cast<AABBoxLocality>(check | AABBoxLocality::kRight);
  }

  if (pt.y < bounds[kYMin]) {  // below the clip window
    check = static_cast<AABBoxLocality>(check | AABBoxLocality::kBottom);
  } else if (pt.y > bounds[kYMax]) {  // above the bounds
    check = static_cast<AABBoxLocality>(check | AABBoxLocality::kTop);
  }

  return check;
}

// Cohen–Sutherland clipping algorithm clips a line from
// pt0 = (x0, y0) to pt1 = (x1, y1) against an axis-aligned bounding box
// [xmin, ymin, xmax, ymax]
// Returns true if the intersects or is fully contained within the bounds
// Returns false if the line does not intersect.
// if pt0 and/or pt1 lie outside the bounds but the line that they defined
// does intersect the bounds, then p0 &/ p1 will be modified in place to be
// the intersection point of that line with the bounding box.
bool cohen_sutherland_bounds_check(const glm::dvec4& bounds,
                                   glm::dvec2& pt0,
                                   glm::dvec2& pt1) {
  // get locality of start/end pt against bounds, and whatever point lies
  // outside the bounds
  auto locality_pt0 = get_aabbox_locality(bounds, pt0);
  auto locality_pt1 = get_aabbox_locality(bounds, pt1);
  bool intersects_bounds = false;

  while (true) {
    if (!(locality_pt0 | locality_pt1)) {
      // both points inside bounds
      intersects_bounds = true;
      break;
    } else if (locality_pt0 & locality_pt1) {
      // both points share the same outside locality (left, right, top, or
      // or bottom), so both points are outside the bounds in the same general direction
      // and therefore will not intersect the bounds
      break;
    } else {
      // adjust the an endpoint of a line that is outside the bounds to an intersection
      // with a 'clip edge' A 'clip edge' is one of the bounds' extrema that goes to
      // infinity.
      double x{0}, y{0};

      // At least one endpoint is outside the clip rectangle; pick it.
      auto const adjust_locality =
          locality_pt1 > locality_pt0 ? locality_pt1 : locality_pt0;

      // Now find the intersection point;
      // use formulas:
      //   slope = (y1 - y0) / (x1 - x0)
      //   x = x0 + (1 / slope) * (ym - y0), where ym is ymin or ymax
      //   y = y0 + slope * (xm - x0), where xm is xmin or xmax
      // No need to worry about divide-by-zero because, in each case, the
      // locality bit being tested guarantees the denominator is non-zero
      if (adjust_locality & AABBoxLocality::kTop) {
        // point is above the clip window
        x = pt0.x + (pt1.x - pt0.x) * (bounds[kYMax] - pt0.y) / (pt1.y - pt0.y);
        y = bounds[kYMax];
      } else if (adjust_locality & AABBoxLocality::kBottom) {
        // point is below the clip window
        x = pt0.x + (pt1.x - pt0.x) * (bounds[kYMin] - pt0.y) / (pt1.y - pt0.y);
        y = bounds[kYMin];
      } else if (adjust_locality & AABBoxLocality::kRight) {
        // point is to the right of clip window
        y = pt0.y + (pt1.y - pt0.y) * (bounds[kXMax] - pt0.x) / (pt1.x - pt0.x);
        x = bounds[kXMax];
      } else if (adjust_locality & AABBoxLocality::kLeft) {
        // point is to the left of clip window
        y = pt0.y + (pt1.y - pt0.y) * (bounds[kXMin] - pt0.x) / (pt1.x - pt0.x);
        x = bounds[kXMin];
      }

      // Now we move point to intersection point with a bounds clip-edge and test again.
      if (adjust_locality == locality_pt0) {
        pt0.x = x;
        pt0.y = y;
        locality_pt0 = get_aabbox_locality(bounds, pt0);
      } else {
        pt1.x = x;
        pt1.y = y;
        locality_pt1 = get_aabbox_locality(bounds, pt1);
      }
    }
  }

  return intersects_bounds;
}

}  // namespace

uint64_t RenderResultProcessor::processCrossSectionNonInsitu(
    QueryRenderManager& render_manager,
    const ExecutionResult& results,
    const CrossSectionMetadata& cross_section_metadata,
    const JSONLocation& data_loc,
    RenderInfo& render_info) {
  // TODO(croot): do something more sophisticated (avail mem, etc.) to determine which
  // gpu to use
  const int gpu_idx = 0;

  const auto name_loc = data_loc.getMember(JSONSchema_v1::Data::kNameProp);
  CHECK(name_loc.isString());

  auto const& rows = results.getRows();
  auto const entry_count = rows->entryCount();
  auto row_count = rows->rowCount(entry_count > kMinRowCountWorthMultiThreading);

  RegularRasterMetadata regular_raster_metadata = {
      {cross_section_metadata.width, cross_section_metadata.height},
      {cross_section_metadata.origin_x, cross_section_metadata.origin_y},
      {cross_section_metadata.spacing_x, cross_section_metadata.spacing_y}};

  glm::dvec4 bounds(
      regular_raster_metadata.origin,
      regular_raster_metadata.origin +
          regular_raster_metadata.spacing *
              glm::dvec2(regular_raster_metadata.dimensions - glm::uvec2(1)));

  glm::dvec2 orig_start_pt(cross_section_metadata.linestring[0][0],
                           cross_section_metadata.linestring[0][1]);
  glm::dvec2 orig_end_pt(cross_section_metadata.linestring[1][0],
                         cross_section_metadata.linestring[1][1]);

  auto const orig_line_segment_length = glm::length(orig_end_pt - orig_start_pt);

  auto start_pt = orig_start_pt;
  auto end_pt = orig_end_pt;

  // now clip the line to the bounds
  if (row_count && !cohen_sutherland_bounds_check(bounds, start_pt, end_pt)) {
    // reset the start/end as they may have changed in the above bounds check
    start_pt = orig_start_pt;
    end_pt = orig_end_pt;
    row_count = 0;
  }

  // determine a ratio determining how much of the line was clipped in the above call
  // This ratio will be used to adjust the normalized distance when sampling across the
  // length of the clipped line
  auto const line_segment_dir = end_pt - start_pt;
  auto const line_segment_length = glm::length(line_segment_dir);

  auto const orig_line_segment_ratio = line_segment_length / orig_line_segment_length;
  auto const orig_line_segment_offset =
      glm::length(start_pt - orig_start_pt) / orig_line_segment_length;

  // automatically determine the number of samples along the length of the cross section
  // line
  uint32_t num_samples{0}, raster_width{0}, raster_height{0};
  double normalized_sample_dist{1.0l};
  if (row_count > 0) {
    auto const denom =
        std::min(cross_section_metadata.spacing_x, cross_section_metadata.spacing_y);
    auto const line_length_cell_size_ratio =
        denom > BilinearSampler::epsilon ? (line_segment_length / denom) : 0.0l;
    num_samples =
        std::max(static_cast<uint32_t>(std::ceil(line_length_cell_size_ratio)), 1u);
    normalized_sample_dist = 1.0 / static_cast<double>(num_samples);

    raster_width = num_samples + 1;
    raster_height = cross_section_metadata.depth;
  }

  // need to transform the targets as they will be different after the cross-section
  // build. We need to replace the x/y targets with a new target defining the dimension
  // defined by the slice in x/y.

  // First find the x/y/z/ column indices.
  const auto& orig_result_targets = results.getTargetsMeta();
  auto const col_size = static_cast<uint32_t>(orig_result_targets.size());
  std::array<uint32_t, 3> xyz_cols = {col_size, col_size, col_size};
  for (auto i = 0u; i < col_size; ++i) {
    auto const& column_name = orig_result_targets[i].get_resname();
    if (column_name == cross_section_metadata.x_coord_name) {
      xyz_cols[0] = i;
    } else if (column_name == cross_section_metadata.y_coord_name) {
      xyz_cols[1] = i;
    } else if (column_name == cross_section_metadata.z_coord_name) {
      xyz_cols[2] = i;
    }
  }
  CHECK_LT(xyz_cols[0], col_size);
  CHECK_LT(xyz_cols[1], col_size);
  CHECK_LT(xyz_cols[2], col_size);

  // make sure the x/y targets are of the same type (for collapsing)
  auto const& x_type_info = orig_result_targets[xyz_cols[0]].get_type_info();
  auto const& y_type_info = orig_result_targets[xyz_cols[1]].get_type_info();
  RUNTIME_EX_ASSERT(x_type_info == y_type_info,
                    "Invalid raster volume. The '" + cross_section_metadata.x_coord_name +
                        "' and '" + cross_section_metadata.y_coord_name +
                        "' columns defining the x/y plane of the volume need to be of "
                        "the same type. (" +
                        x_type_info.to_string() + " != " + y_type_info.to_string() + ")");

  // start defining the new result targets, starting with the new xy dimnsion as a double
  // followed by the vertical (z) dimension
  std::vector<TargetMetaInfo> result_targets = {
      {cross_section_metadata.cross_section_dimension, SQLTypeInfo(kDOUBLE)},
      std::move(orig_result_targets[xyz_cols[2]])};

  // now append all the other non-dimension targets
  for (auto i = 0u; i < orig_result_targets.size(); ++i) {
    if (i != xyz_cols[0] && i != xyz_cols[1] && i != xyz_cols[2]) {
      result_targets.push_back(std::move(orig_result_targets[i]));
    }
  }

  const auto rowid_status = get_rowid_status(result_targets, render_info);
  std::vector<unsigned int> target_column_indices(result_targets.size());
  std::iota(target_column_indices.begin(), target_column_indices.end(), 0);

  // build out the layout for the vbo
  auto data_query_result = getRenderDataTemplate(result_targets,
                                                 {},
                                                 target_column_indices,
                                                 {},  // targert columns to ignore
                                                 {},  // extra target aliases
                                                 raster_width * raster_height,
                                                 rowid_status,
                                                 true,   // uses a result set
                                                 true);  // allocate local row data buffer

  std::vector<uint32_t> indices;
  if (row_count > 0) {
    CHECK_GT(cross_section_metadata.depth, 0u);
    CHECK_EQ(row_count % cross_section_metadata.depth, 0u)
        << row_count << "|" << cross_section_metadata.depth;

    // number of rows from the result set in each x/y slice of the raster volume.
    // There should be an equal number of rows per slice, so it's just a simple division
    // by the size of the vertical dimension (z/depth)
    auto const num_rows_per_slice = row_count / cross_section_metadata.depth;

    BilinearSampler sampler(std::move(regular_raster_metadata), result_targets);

    TargetValue z_row_value;

    auto write_slice = [&](size_t result_row_idx) {
      uint32_t z_idx = result_row_idx / num_rows_per_slice - 1;
      double curr_dist = 0.0;
      uint64_t rowid = z_idx * raster_width;
      for (auto i = 0u; i <= num_samples;
           ++i, curr_dist += normalized_sample_dist, ++rowid) {
        auto const sample_pt = start_pt + curr_dist * line_segment_dir;

        // write out the normalized distance of the current sample (according to the
        // original line) and the current z value first
        std::vector<TargetValue> row{
            orig_line_segment_offset + curr_dist * orig_line_segment_ratio, z_row_value};

        // now interpolate the rest of the columns
        sampler.sample(row, sample_pt);

        // write out the row
        setNonInSituRenderDataEntry(data_query_result,
                                    row,
                                    result_targets,
                                    rowid,
                                    rowid,
                                    rowid_status,
                                    data_query_result.align_bytes);
      }
    };

    // iterate the rows of the result
    ExecutorProcessResultRows(
        *rows,
        [&](std::vector<TargetValue>&& crt_row,
            const size_t row_idx,
            const size_t resultrow_entry_idx) {
          if (row_idx % num_rows_per_slice == 0) {
            if (row_idx > 0) {
              write_slice(row_idx);
            }

            // get the current value of the slice in z
            z_row_value = crt_row[xyz_cols[2]];
          }

          // get the position in the x/y plane of the current raster volume grid cell
          glm::dvec2 pos(get_numeric_column<double>(crt_row[xyz_cols[0]]),
                         get_numeric_column<double>(crt_row[xyz_cols[1]]));

          // rebuild the row of only the columns that are to be interpolated
          // i.e. mask out the x/y/z columns.
          std::vector<TargetValue> transformed_row;
          for (auto i = 0u; i < crt_row.size(); ++i) {
            if (i != xyz_cols[0] && i != xyz_cols[1] && i != xyz_cols[2]) {
              transformed_row.emplace_back(std::move(crt_row[i]));
            }
          }
          sampler.setPixel(pos, std::move(transformed_row));
        },
        true);  // force single-threaded

    // write the remainder slice
    write_slice(row_count);

    // duplicates code in RenderResultProcessor::processRasterMeshNonInsitu
    // TODO(croot): refactor into a utility, or move the above raster build into a table
    // function

    // Since we know that the input raster result set is in row-major order,
    // and we know the dimensions, the indices for triangulating the mesh will be in a
    // very predictable form and can be generated on its own.

    // TODO(croot): multithread this, and/or, generate it in parallel while building the
    // vbo above

    auto const num_triangles = (raster_width - 1) * (raster_height - 1) * 2;
    indices.resize(num_triangles * 3);

    uint32_t index_buffer_idx = 0;
    for (uint32_t y = 0; y < raster_height - 1; ++y) {
      auto const y_offset = y * raster_width;
      for (uint32_t x = 0; x < raster_width - 1; ++x) {
        auto const lower_left_idx = y_offset + x;
        auto const lower_right_idx = lower_left_idx + 1;
        auto const upper_left_idx = lower_left_idx + raster_width;
        auto const upper_right_idx = upper_left_idx + 1;
        indices[index_buffer_idx++] = lower_left_idx;
        indices[index_buffer_idx++] = lower_right_idx;
        indices[index_buffer_idx++] = upper_left_idx;
        indices[index_buffer_idx++] = upper_left_idx;
        indices[index_buffer_idx++] = lower_right_idx;
        indices[index_buffer_idx++] = upper_right_idx;
      }
    }

    // create the in-situ buffers
    auto& raster_mesh_mgr = render_manager.getRasterMeshMgr();
    auto buffer_ptrs = raster_mesh_mgr.createRasterMeshBuffers(
        name_loc.getString(),
        gpu_idx,
        {data_query_result.num_data_bytes, indices.size() * sizeof(uint32_t)});

    CHECK(buffer_ptrs.vbo);
    CHECK(buffer_ptrs.ibo);

    auto interop_handles = raster_mesh_mgr.getCudaHandles(buffer_ptrs, gpu_idx);

#ifdef HAVE_CUDA
    auto const* cuda_mgr = render_manager.getCudaMgr();
    cuda_mgr->setContext(gpu_idx);
    cuMemcpyHtoD(reinterpret_cast<CUdeviceptr>(interop_handles.vbo_handle.handle),
                 data_query_result.data.get(),
                 interop_handles.vbo_handle.num_bytes);

    cuMemcpyHtoD(reinterpret_cast<CUdeviceptr>(interop_handles.ibo_handle.handle),
                 indices.data(),
                 interop_handles.ibo_handle.num_bytes);
#else   // !HAVE_CUDA
    std::memcpy(interop_handles.vbo_handle.handle,
                data_query_result.data.get(),
                interop_handles.vbo_handle.num_bytes);

    std::memcpy(interop_handles.ibo_handle.handle,
                indices.data(),
                interop_handles.ibo_handle.num_bytes);
#endif  // HAVE_CUDA

    buffer_ptrs.vbo->setQueryDataLayout(data_query_result.render_data_layout,
                                        data_query_result.num_data_bytes);
  } else {
    // make sure the buffer layout is converted before exiting.
    // In the case where there is data, this is done in the above setQueryDataLayout()
    // call
    data_query_result.render_data_layout->convertToBufferLayout();
  }

  render_info.setQueryVboLayout(data_query_result.render_data_layout);

  return row_count;
}

}  // namespace QueryRenderer
