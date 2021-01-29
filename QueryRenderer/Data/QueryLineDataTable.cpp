#include "QueryRenderer/Data/QueryLineDataTable.h"

#include "GfxDriver/RenderLogger.h"
#include "QueryRenderer/Data/Utils.h"
#include "QueryRenderer/GlobalRenderContext.h"
#include "QueryRenderer/QueryDataLayout.h"
#include "QueryRenderer/QueryRendererContext.h"
#include "QueryRenderer/Utils/StringUtils.h"

namespace QueryRenderer {

using ::gfx::BufferAttrType;
using ::gfx::BufferLayoutShPtr;
using ::gfx::BufferType;
using ::gfx::ColorRGBA;
using ::gfx::IndirectDrawIndexData;
using ::gfx::IndirectDrawVertexData;
using ::gfx::InterleavedBufferLayout;
using ::gfx::SequentialBufferLayout;
using ::gfx::ShaderBlockLayout;
using ::gfx::ShaderBlockLayoutShPtr;
using ::gfx::ShaderBlockLayoutType;

const std::string BaseQueryLineDataTable::x_coord_name = "x";
const std::string BaseQueryLineDataTable::y_coord_name = "y";

const gfx::VertexBuffer* BaseQueryLineDataTable::getVertexBuffer(
    const GpuId gpu_id) const {
  auto itr = per_gpu_data_.find(gpu_id);
  RUNTIME_EX_ASSERT(
      itr != per_gpu_data_.end(),
      "Cannot find gpu id: " + std::to_string(gpu_id) +
          " in per-gpu resources. Used gpus: " + to_string(getUsedGpuIds()));

  return (itr->second.vbo ? itr->second.vbo->getVertexBufferPtr() : nullptr);
}

const gfx::IndexBuffer* BaseQueryLineDataTable::getIndexBuffer(const GpuId gpu_id) const {
  auto itr = per_gpu_data_.find(gpu_id);
  RUNTIME_EX_ASSERT(
      itr != per_gpu_data_.end(),
      "Cannot find gpu id: " + std::to_string(gpu_id) +
          " in per-gpu resources. Used gpus: " + to_string(getUsedGpuIds()));

  return (itr->second.ibo ? itr->second.ibo->getIndexBufferPtr() : nullptr);
}

const gfx::ShaderStorageBuffer* BaseQueryLineDataTable::getShaderStorageBuffer(
    const GpuId gpu_id) const {
  auto itr = per_gpu_data_.find(gpu_id);
  RUNTIME_EX_ASSERT(
      itr != per_gpu_data_.end(),
      "Cannot find gpu id: " + std::to_string(gpu_id) +
          " in per-gpu resources. Used gpus: " + to_string(getUsedGpuIds()));

  return (itr->second.ssbo ? itr->second.ssbo->getShaderStorageBufferPtr() : nullptr);
}

const gfx::IndirectDrawVertexBuffer* BaseQueryLineDataTable::getIndirectDrawVertexBuffer(
    const GpuId gpu_id) const {
  auto itr = per_gpu_data_.find(gpu_id);
  RUNTIME_EX_ASSERT(
      itr != per_gpu_data_.end(),
      "Cannot find gpu id: " + std::to_string(gpu_id) +
          " in per-gpu resources. Used gpus: " + to_string(getUsedGpuIds()));

  return (itr->second.ind_vbo ? itr->second.ind_vbo->getIndirectVboPtr() : nullptr);
}

const gfx::IndirectDrawIndexBuffer* BaseQueryLineDataTable::getIndirectDrawIndexBuffer(
    const GpuId gpu_id) const {
  auto itr = per_gpu_data_.find(gpu_id);
  RUNTIME_EX_ASSERT(
      itr != per_gpu_data_.end(),
      "Cannot find gpu id: " + std::to_string(gpu_id) +
          " in per-gpu resources. Used gpus: " + to_string(getUsedGpuIds()));

  return (itr->second.ind_ibo ? itr->second.ind_ibo->getIndirectIboPtr() : nullptr);
}

std::set<GpuId> BaseQueryLineDataTable::getUsedGpuIds() const {
  std::set<GpuId> rtn;

  for (auto& itr : per_gpu_data_) {
    rtn.insert(itr.first);
  }

  return rtn;
}

LineTableByteData BaseQueryLineDataTable::getLineBufferByteData(
    const GpuId gpu_id) const {
  auto itr = per_gpu_data_.find(gpu_id);
  RUNTIME_EX_ASSERT(
      itr != per_gpu_data_.end(),
      "Cannot find gpu id: " + std::to_string(gpu_id) +
          " in per-gpu resources. Used gpus: " + to_string(getUsedGpuIds()));

  return {
      (itr->second.vbo ? itr->second.vbo->getNumBytes() : 0),
      (itr->second.ibo ? itr->second.ibo->getNumBytes() : 0),
      (itr->second.ind_vbo ? itr->second.ind_vbo->getNumBytes() : 0),
      (itr->second.ind_ibo ? itr->second.ind_ibo->getNumBytes() : 0),
      (itr->second.ssbo ? itr->second.ssbo->getNumBytes() : 0),
  };
}

LineTableDataInfo BaseQueryLineDataTable::getLineBufferData(const GpuId gpu_id) const {
  auto itr = per_gpu_data_.find(gpu_id);
  RUNTIME_EX_ASSERT(
      itr != per_gpu_data_.end(),
      "Cannot find gpu id: " + std::to_string(gpu_id) +
          " in per-gpu resources. Used gpus: " + to_string(getUsedGpuIds()));

  LineTableDataInfo buffer_data;

  buffer_data.num_vertices = (itr->second.vbo ? itr->second.vbo->numVertices() : 0);
  buffer_data.num_indices = (itr->second.ibo ? itr->second.ibo->numItems() : 0);
  buffer_data.num_line_segments =
      (itr->second.ind_ibo ? itr->second.ind_ibo->numItems() : 0);
  buffer_data.num_ssbo_bytes =
      (itr->second.ssbo ? itr->second.ssbo->getNumUsedBytes() : 0);

  return buffer_data;
}

BaseQueryLineDataTable& BaseQueryLineDataTable::operator=(
    const BaseQueryLineDataTable& rhs) {
  per_gpu_data_ = rhs.per_gpu_data_;

  return *this;
}

void BaseQueryLineDataTable::initGpuResourcesFromBuffers(
    const GlobalRenderContext& global_ctx,
    bool use_index_buffer,
    const std::string& vega_data_table_name) {
  RENDER_LOG_SCOPE() << "table name: " << vega_data_table_name;
  // TODO(croot): collapse this function into a parent class as it is nearly identical
  // to BaseQueryPolyDataTable::_initGpuResourcesFromBuffers()

  std::vector<GpuId> unused_gpus;
  switch (getInputFormat()) {
    case DataInputFormat::kEmbedded:
    case DataInputFormat::kURL: {
      // forcing these tables to always be on the first gpu
      auto& qrm_per_gpu_data = global_ctx.getRootPerGpuData();
      auto itr = qrm_per_gpu_data.begin();
      if (per_gpu_data_.find((*itr)->getGpuId()) == per_gpu_data_.end()) {
        per_gpu_data_.try_emplace((*itr)->getGpuId(), **itr);
      }

      for (++itr; itr != qrm_per_gpu_data.end(); ++itr) {
        unused_gpus.push_back((*itr)->getGpuId());
      }

      break;
    }
    case DataInputFormat::kSQL: {
      RUNTIME_EX_ASSERT(vega_data_table_name.size() > 0,
                        "Unable to find name for line data table when attempting to "
                        "initialize from buffers.");
      for (const auto& item : global_ctx.getRootPerGpuData()) {
        auto tmp_data_ptrs = item->getTmpLineBuffersForDataTable(vega_data_table_name);
        if (tmp_data_ptrs) {
          auto rtn = per_gpu_data_.try_emplace(item->getGpuId(), *item);

          auto line_vbo = tmp_data_ptrs->verts.lock();
          if (line_vbo) {
            rtn.first->second.vbo = line_vbo;
          }

          auto line_ssbo = tmp_data_ptrs->per_row_data.lock();
          if (line_ssbo) {
            rtn.first->second.ssbo = line_ssbo;
          }

          auto line_indirect_vbo = tmp_data_ptrs->indirect_vertex_struct.lock();
          if (line_indirect_vbo) {
            rtn.first->second.ind_vbo = line_indirect_vbo;
          }

          if (use_index_buffer) {
            auto line_ibo = tmp_data_ptrs->indices.lock();
            if (line_ibo) {
              rtn.first->second.ibo = line_ibo;
            }

            auto line_indirect_ibo = tmp_data_ptrs->indirect_index_struct.lock();
            if (line_indirect_ibo) {
              rtn.first->second.ind_ibo = line_indirect_ibo;
            }
          }
        } else {
          unused_gpus.push_back(item->getGpuId());
        }
      }
      break;
    }
    default:
      THROW_RUNTIME_EX("Unsupported data table type for multi-gpu configuration: " +
                       std::to_string(static_cast<int>(getInputFormat())));
  }

  for (auto gpu_id : unused_gpus) {
    per_gpu_data_.erase(gpu_id);
  }
}

void BaseQueryLineDataTable::cleanupGpuResources() {
  for (auto& item : per_gpu_data_) {
    item.second.vbo = nullptr;
    item.second.ibo = nullptr;
    item.second.ssbo = nullptr;
    item.second.ind_vbo = nullptr;
    item.second.ind_ibo = nullptr;
  }
}

::QueryRenderer::QueryDataLayout::LayoutType SqlQueryLineJSONParser::SetVertexLayout(
    const JSONLocation& data_loc) {
  const auto format_loc = data_loc.getMember(JSONSchema_v1::Data::kFormatProp);
  if (!data_loc.isValid() || format_loc.isString()) {
    // no "format" or it's a string means in-situ
    return ::QueryRenderer::QueryDataLayout::LayoutType::INTERLEAVED;
  }

  RUNTIME_EX_ASSERT(format_loc.isObject(),
                    RapidJSONUtils::createJsonParseError(
                        format_loc,
                        "\"" + std::string(JSONSchema_v1::Data::kFormatProp) +
                            "\" must be an object or string"));

  const auto layout_loc = format_loc.getMember(JSONSchema_v1::Data::kLayoutProp);
  if (layout_loc.isValid()) {
    if (layout_loc.getString() == "sequential") {
      return ::QueryRenderer::QueryDataLayout::LayoutType::SEQUENTIAL;
    } else if (layout_loc.getString() == "interleaved") {
      return ::QueryRenderer::QueryDataLayout::LayoutType::INTERLEAVED;
    }
    THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
        layout_loc,
        "\"" + std::string(JSONSchema_v1::Data::kLayoutProp) +
            "\" must be \"interleaved\" or \"sequential\""))
  }
  return ::QueryRenderer::QueryDataLayout::LayoutType::INTERLEAVED;
}

SqlQueryLineJSONParser::LineVertexQueryTargetInfo
SqlQueryLineJSONParser::SetVertexQueryTargets(
    const JSONLocation& data_loc,
    const QueryColumnInfoMap& query_column_info_map,
    const QueryDataLayout::LayoutType vertex_layout) {
  std::unordered_map<unsigned int,
                     ::QueryRenderer::SqlQueryLineJSONParser::LineVertexColumnInfo>
      vertex_target_map;
  // Separate query targets by rendering buffer
  std::vector<unsigned int> primary_vertex_query_indices;
  std::vector<unsigned int> secondary_vertex_query_indices;

  auto GetIndexForTargetColumn = [&](const JSONLocation& col_loc) {
    const std::string col_name = col_loc.getString();
    auto query_col_info_map_itr = query_column_info_map.find(col_name);
    if (query_col_info_map_itr == query_column_info_map.end()) {
      THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
          col_loc,
          "Cannot find vertex column with name \"" + col_name +
              "\" in the query. All vertex columns must be "
              "included in the SQL query for "
              "line rendering."));
    }
    return query_col_info_map_itr->second.first;
  };

  auto get_vertex_info_for_column = [&](const JSONLocation& item_loc) {
    if (item_loc.isString()) {
      return ::QueryRenderer::SqlQueryLineJSONParser::LineVertexColumnInfo(
          {item_loc.getString(),
           static_cast<int>(GetIndexForTargetColumn(item_loc)),
           /*is_reference=*/false});
    } else if (item_loc.isObject()) {
      auto from_loc = item_loc.getMember(JSONSchema_v1::Data::kFromProp);
      RUNTIME_EX_ASSERT(from_loc.isValid() && from_loc.isString(),
                        RapidJSONUtils::createJsonParseError(
                            from_loc.isValid() ? from_loc : item_loc,
                            "Vertex coordinate reference object must contain a \"from\" "
                            "member and it must be a string."));
      return ::QueryRenderer::SqlQueryLineJSONParser::LineVertexColumnInfo(
          {from_loc.getString(),
           static_cast<int>(GetIndexForTargetColumn(from_loc)),
           /*is_reference=*/true});
    } else {
      // Note that this check should never be tripped, since both coordinate arrays are
      // checked and validated in SqlQueryLineDataTable
      CHECK(false) << "Error: Unsupported array member type.";
    }
    return ::QueryRenderer::SqlQueryLineJSONParser::LineVertexColumnInfo();
  };

  // NOTE: all the json props have been previously validated so no need to check that they
  // exist or are the appropriate type

  const auto format_loc = data_loc.getMember(JSONSchema_v1::Data::kFormatProp);
  // short form?
  if (format_loc.isString()) {
    // short-form only supports LINESTRING
    for (const auto& entry : query_column_info_map) {
      if (entry.second.second == kLINESTRING) {
        LineVertexColumnInfo lvci{entry.first, int(entry.second.first), false};
        vertex_target_map.insert(std::make_pair(lvci.target_column_index, lvci));
        primary_vertex_query_indices.push_back(lvci.target_column_index);
        return {vertex_target_map,
                primary_vertex_query_indices,
                secondary_vertex_query_indices};
      }
    }
    THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
        format_loc, "Short-form Line Render only supports LINESTRING"));
  }

  const auto coords_loc = format_loc.getMember(JSONSchema_v1::Data::kCoordsProp);
  const auto x_loc = coords_loc.getMember(JSONSchema_v1::Data::kXProp);
  const auto y_loc = coords_loc.getMember(JSONSchema_v1::Data::kYProp);

  for (size_t i = 0; i < x_loc.size(); ++i) {
    auto x_item_loc = x_loc[i];
    auto y_item_loc = y_loc[i];
    auto x_col_obj = get_vertex_info_for_column(x_item_loc);
    auto y_col_obj = get_vertex_info_for_column(y_item_loc);
    if (!x_col_obj.is_reference && !y_col_obj.is_reference) {
      vertex_target_map.insert(std::make_pair(x_col_obj.target_column_index, x_col_obj));
      primary_vertex_query_indices.push_back(x_col_obj.target_column_index);
      vertex_target_map.insert(std::make_pair(y_col_obj.target_column_index, y_col_obj));
      if (vertex_layout == ::QueryRenderer::QueryDataLayout::LayoutType::SEQUENTIAL) {
        secondary_vertex_query_indices.push_back(y_col_obj.target_column_index);
      } else {
        primary_vertex_query_indices.push_back(y_col_obj.target_column_index);
      }

    } else if (x_col_obj.is_reference && y_col_obj.is_reference) {
      THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
          coords_loc, "The x and y vertex column entries cannot both be references."));
    } else {
      // TODO(adb): we could probably remove this limitation. Is there a use case?
      if (x_col_obj.name != y_col_obj.name) {
        THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
            y_item_loc,
            "A referencing column must be in the same position in the coordinates array "
            "as the column it references. "
            "The x column \"" +
                x_col_obj.name + "\" does not match the y column \"" + y_col_obj.name +
                "\"."));
      }
      // pick the reference column, since it stores the layout. assume all layouts are
      // (x,y) [for now]
      if (x_col_obj.is_reference) {
        vertex_target_map.insert(
            std::make_pair(x_col_obj.target_column_index, x_col_obj));
        primary_vertex_query_indices.push_back(x_col_obj.target_column_index);
      } else {
        // y must be the reference
        vertex_target_map.insert(
            std::make_pair(y_col_obj.target_column_index, y_col_obj));
        if (vertex_layout == ::QueryRenderer::QueryDataLayout::LayoutType::SEQUENTIAL) {
          secondary_vertex_query_indices.push_back(y_col_obj.target_column_index);
        } else {
          primary_vertex_query_indices.push_back(y_col_obj.target_column_index);
        }
      }
    }
  }
  return {
      vertex_target_map, primary_vertex_query_indices, secondary_vertex_query_indices};
}

bool SqlQueryLineJSONParser::ShouldAttemptInSituRender(const JSONLocation& data_loc) {
  const auto format_loc = data_loc.getMember(JSONSchema_v1::Data::kFormatProp);
  if (format_loc.isValid() && format_loc.isString()) {
    // no need to check string value or we wouldn't be here
    // short-form Vega for LINESTRING only
    return true;
  }
  // @TODO support in-situ render for long-form Vega coords mapping
  return false;
}

SqlQueryLineDataTableJSON::SqlQueryLineDataTableJSON(QueryRendererContext& ctx,
                                                     const std::string& name,
                                                     const JSONLocation& json_loc)
    : BaseQueryLineDataTable(DataInputFormat::kSQL)
    , BaseQueryDataTableSQLJSON(ctx, name, json_loc, RenderQuerySpecialtyType::LINES)
    , just_initialized_{false} {
  updateFromJSONObj(json_loc);
}

SqlQueryLineDataTableJSON::~SqlQueryLineDataTableJSON() {}

std::set<GpuId> SqlQueryLineDataTableJSON::getUsedGpuIds() const {
  std::set<GpuId> rtn;

  const auto vbo_layout = getVboQueryDataLayout();
  CHECK(vbo_layout);
  for (auto& itr : per_gpu_data_) {
    if (itr.second.vbo && itr.second.vbo->numVertices(vbo_layout)) {
      rtn.insert(itr.first);
    }
  }

  return rtn;
}

bool SqlQueryLineDataTableJSON::hasData() const {
  // Only need to check the vbo here because if that's not present, no
  // geometry will be rendered
  auto vbo_layout = getVboQueryDataLayout();
  CHECK(vbo_layout);
  for (auto& item : per_gpu_data_) {
    if (item.second.vbo && item.second.vbo->numVertices(vbo_layout)) {
      return true;
    }
  }
  return false;
}

bool SqlQueryLineDataTableJSON::hasAttribute(const std::string& attr_name) const {
  const auto vbo_layout = getVboQueryDataLayout();
  if (vbo_layout && vbo_layout->hasAttribute(attr_name)) {
    return true;
  }
  const auto ssbo_layout = getSsboQueryDataLayout();
  return ssbo_layout && ssbo_layout->hasAttribute(attr_name);
}

std::set<std::string> SqlQueryLineDataTableJSON::getAllAttrNames() const {
  std::set<std::string> rtn;
  const auto vbo_layout = getVboQueryDataLayout();
  if (vbo_layout) {
    auto attrs = vbo_layout->getAllAttrNames();
    std::copy(attrs.begin(), attrs.end(), std::inserter(rtn, rtn.end()));
  }
  const auto ssbo_layout = getSsboQueryDataLayout();
  if (ssbo_layout) {
    auto attrs = ssbo_layout->getAllAttrNames();
    std::copy(attrs.begin(), attrs.end(), std::inserter(rtn, rtn.end()));
  }

  return rtn;
}

QueryLayoutBufferWkPtr SqlQueryLineDataTableJSON::getAttributeDataBuffer(
    const GpuId gpu_id,
    const std::string& attr_name) {
  auto itr = per_gpu_data_.find(gpu_id);

  RUNTIME_EX_ASSERT(
      itr != per_gpu_data_.end(),
      createJSONRefError("Cannot get buffer for gpu " + std::to_string(gpu_id)));

  const auto vbo_layout = getVboQueryDataLayout();
  const auto ssbo_layout = getSsboQueryDataLayout();
  CHECK(vbo_layout);
  CHECK(ssbo_layout);
  if (itr->second.vbo && itr->second.vbo->hasAttribute(attr_name, vbo_layout.get())) {
    return itr->second.vbo;
  } else if (itr->second.ssbo &&
             itr->second.ssbo->hasAttribute(attr_name, ssbo_layout.get())) {
    return itr->second.ssbo;
  } else {
    THROW_RUNTIME_EX(createJSONRefError("Cannot get buffer for \"" + attr_name +
                                        "\". Attribute does not exist."));
  }

  return QueryLayoutBufferWkPtr();
}

std::map<GpuId, QueryLayoutBufferWkPtr>
SqlQueryLineDataTableJSON::getAttributeDataBuffers(const std::string& attr_name) {
  std::map<GpuId, QueryLayoutBufferWkPtr> rtn;
  std::map<GpuId, QueryLayoutBufferWkPtr>::iterator inserted_itr;

  if (hasData()) {
    // Note: not checking that the data layout ptrs exist here because that would already
    // be done in hasData()
    const auto vbo_layout = getVboQueryDataLayout();
    const auto ssbo_layout = getSsboQueryDataLayout();
    CHECK(vbo_layout);
    CHECK(ssbo_layout);
    for (auto& itr : per_gpu_data_) {
      if (itr.second.vbo && itr.second.vbo->hasAttribute(attr_name, vbo_layout.get())) {
        inserted_itr = rtn.insert({itr.first, itr.second.vbo}).first;
      } else if (itr.second.ssbo &&
                 itr.second.ssbo->hasAttribute(attr_name, ssbo_layout.get())) {
        inserted_itr = rtn.insert({itr.first, itr.second.ssbo}).first;
      } else {
        RUNTIME_EX_ASSERT(
            !itr.second.ssbo,
            createJSONRefError("Cannot get buffer for \"" + attr_name +
                               "\". Attribute does not exist in the line data."));
        // if we reach here, the data is empty, or in other words possible empty query
        // Note: we're only checking for the existence of the uniform buffer above
        // because the vbo may be populated due to a cache.
        // If the ubo doesn't exist, that means the query returned 0 results.
        continue;
      }

      CHECK(!rtn.begin()->second.expired() && !inserted_itr->second.expired() &&
            rtn.begin()->second.lock()->getResourceType() ==
                inserted_itr->second.lock()->getResourceType());
    }
  }

  return rtn;
}

SQLTypeInfo SqlQueryLineDataTableJSON::getAttributeTypeInfo(
    const std::string& attr_name) const {
  const auto vbo_layout = getVboQueryDataLayout();
  const auto ssbo_layout = getSsboQueryDataLayout();
  if (vbo_layout && vbo_layout->hasAttribute(attr_name)) {
    return vbo_layout->getAttrSQLTypeInfoRef(attr_name);
  }

  if (ssbo_layout && ssbo_layout->hasAttribute(attr_name)) {
    return ssbo_layout->getAttrSQLTypeInfoRef(attr_name);
  }

  RUNTIME_EX_ASSERT(vbo_layout || ssbo_layout,
                    createJSONRefError("Cannot get type for \"" + attr_name +
                                       "\". The line vega data table has no data."));
  THROW_RUNTIME_EX(createJSONRefError("Cannot get type for \"" + attr_name +
                                      "\". The attribute does not exist."));
  return SQLTypeInfo();
}

QueryDataType SqlQueryLineDataTableJSON::getAttributeType(
    const std::string& attr_name) const {
  return convertToQueryDataType(getAttributeGLType(attr_name));
}

BufferAttrType SqlQueryLineDataTableJSON::getAttributeGLType(
    const std::string& attr_name) const {
  const auto vbo_layout = getVboQueryDataLayout();
  const auto ssbo_layout = getSsboQueryDataLayout();
  const auto gl_layout = (vbo_layout && vbo_layout->hasAttribute(attr_name)
                              ? vbo_layout->getBufferLayout()
                              : (ssbo_layout && ssbo_layout->hasAttribute(attr_name)
                                     ? ssbo_layout->getBufferLayout()
                                     : nullptr));
  if (gl_layout) {
    return gl_layout->getAttributeType(attr_name);
  }

  RUNTIME_EX_ASSERT(
      vbo_layout || ssbo_layout,
      createJSONRefError("Cannot get type for \"" + attr_name +
                         "\". The line table has not been initialized with data yet."));
  THROW_RUNTIME_EX(
      createJSONRefError("Cannot get type for \"" + attr_name +
                         "\". The attributedoes not exist in the line data."));
  return BufferAttrType::kInt;
}

BufferLayoutShPtr SqlQueryLineDataTableJSON::getAttributeGLDataLayout(
    const std::string& attr_name) {
  const auto vbo_layout = getVboQueryDataLayout();
  const auto ssbo_layout = getSsboQueryDataLayout();
  const auto gl_layout = (vbo_layout && vbo_layout->hasAttribute(attr_name)
                              ? vbo_layout->getBufferLayout()
                              : (ssbo_layout && ssbo_layout->hasAttribute(attr_name)
                                     ? ssbo_layout->getBufferLayout()
                                     : nullptr));
  if (gl_layout) {
    return gl_layout;
  }

  RUNTIME_EX_ASSERT(vbo_layout || ssbo_layout,
                    createJSONRefError("Cannot get the layout for \"" + attr_name +
                                       "\". The line vega data table has no data."));

  THROW_RUNTIME_EX(createJSONRefError("Cannot get layout for \"" + attr_name +
                                      "\". The attribute does not exist."));
  return nullptr;
}

int SqlQueryLineDataTableJSON::numRows(const GpuId gpu_id) {
  auto itr = per_gpu_data_.find(gpu_id);

  RUNTIME_EX_ASSERT(
      itr != per_gpu_data_.end(),
      createJSONRefError("Cannot find line data on gpu " + std::to_string(gpu_id) +
                         ". Used gpus: " + to_string(getUsedGpuIds())));

  return (itr->second.ind_ibo ? itr->second.ind_ibo->numItems() : 0);
}

QueryDataLayoutShPtr SqlQueryLineDataTableJSON::getVboQueryDataLayout() const {
  auto rtn = BaseQueryDataTableSQLJSON::getVboQueryDataLayout();
  if (rtn) {
    return rtn;
  }

  if (per_gpu_data_.empty()) {
    return nullptr;
  }

  auto itr = per_gpu_data_.begin();

  RUNTIME_EX_ASSERT(itr->second.vbo != nullptr,
                    createJSONRefError("Cannot get vertex data layout. The line data has "
                                       "no vertex data defined."));

  auto result_buffer = dynamic_cast<QueryVertexBuffer*>(itr->second.vbo.get());
  CHECK(result_buffer);

  return result_buffer->getQueryDataLayout();
}

QueryDataLayoutShPtr SqlQueryLineDataTableJSON::getSsboQueryDataLayout() const {
  auto rtn = BaseQueryDataTableSQLJSON::getSsboQueryDataLayout();
  if (rtn) {
    return rtn;
  }

  if (per_gpu_data_.empty()) {
    return nullptr;
  }

  auto itr = per_gpu_data_.begin();

  RUNTIME_EX_ASSERT(
      itr->second.ssbo != nullptr,
      createJSONRefError("Cannot get query data layout. The data has no query results "
                         "defined in the buffer."));

  auto result_buffer = dynamic_cast<QueryShaderStorageBuffer*>(itr->second.ssbo.get());
  CHECK(result_buffer);

  return result_buffer->getQueryDataLayout();
}

bool SqlQueryLineDataTableJSON::isInternalCacheUpToDate() {
  return false;  // always false for lines
}

void SqlQueryLineDataTableJSON::updateFromJSONObjInternal(const JSONLocation& json_loc,
                                                          const bool force) {
  RENDER_LOG_SCOPE();
  auto curr_sql_query_str = sql_query_str_;
  auto curr_query_opts = query_opts_;
  BaseQueryDataTableSQLJSON::updateFromJSONObjInternal(json_loc, force);

  const auto format_loc = json_loc.getMember(JSONSchema_v1::Data::kFormatProp);
  RUNTIME_EX_ASSERT(
      format_loc.isValid() && (format_loc.isObject() || format_loc.isString()),
      RapidJSONUtils::createJsonParseError(
          (format_loc.isValid() ? format_loc : json_loc),
          "Line data object \"" + name_ + "\" must contain a \"" +
              std::string(JSONSchema_v1::Data::kFormatProp) +
              "\" property and it must be an object or a string"));

  if (format_loc.isObject()) {
    const auto coords_loc = format_loc.getMember(JSONSchema_v1::Data::kCoordsProp);
    RUNTIME_EX_ASSERT(coords_loc.isValid() && coords_loc.isObject(),
                      RapidJSONUtils::createJsonParseError(
                          (coords_loc.isValid() ? coords_loc : format_loc),
                          "Line data object \"" + name_ +
                              "\" must contain a \"coords\" property "
                              "and it must be an object"));

    const auto x_loc = coords_loc.getMember(JSONSchema_v1::Data::kXProp);
    RUNTIME_EX_ASSERT(x_loc.isValid() && x_loc.isArray(),
                      RapidJSONUtils::createJsonParseError(
                          x_loc.isValid() ? x_loc : coords_loc,
                          "Line data object \"" + name_ +
                              "\" must contain a coords object consisting of arrays of x "
                              "and y indices."));

    const auto y_loc = coords_loc.getMember(JSONSchema_v1::Data::kYProp);
    RUNTIME_EX_ASSERT(y_loc.isValid() && y_loc.isArray(),
                      RapidJSONUtils::createJsonParseError(
                          y_loc.isValid() ? y_loc : coords_loc,
                          "Line data object \"" + name_ +
                              "\" must contain a coords object consisting of arrays of x "
                              "and y indices."));

    RUNTIME_EX_ASSERT(x_loc.size() == y_loc.size(),
                      RapidJSONUtils::createJsonParseError(
                          coords_loc,
                          "Line data object \"" + name_ +
                              "\" vertex arrays must both be the same size."));

    for (size_t i = 0; i < x_loc.size(); ++i) {
      const auto x_array_loc = x_loc[i];
      RUNTIME_EX_ASSERT(
          x_array_loc.isString() || x_array_loc.isObject(),
          RapidJSONUtils::createJsonParseError(
              x_array_loc,
              "Line data object \"" + name_ +
                  "\" coordinates must be either strings (column references) "
                  "or objects (array column references)."));

      const auto y_array_loc = y_loc[i];
      RUNTIME_EX_ASSERT(
          y_array_loc.isString() || y_array_loc.isObject(),
          RapidJSONUtils::createJsonParseError(
              y_array_loc,
              "Line data object \"" + name_ +
                  "\" coordinates must be either strings (column references) "
                  "or objects (array column references)."));
    }
  }

  bool execute_query =
      (curr_sql_query_str != sql_query_str_ || curr_query_opts != query_opts_ || force ||
       !isInternalCacheUpToDate());

  if (execute_query) {
    runQueryAndInitResources(ctx_.getGlobalContext(), true, json_loc);
  }
}

bool SqlQueryLineDataTableJSON::runQueryAndInitResources(
    const GlobalRenderContext& global_ctx,
    bool is_initializing,
    const JSONLocation& json_loc) {
  RENDER_LOG_SCOPE();
  auto query_execd = false;
  if (!just_initialized_) {
    // first run the sql query, then initialize the resources
    query_execd =
        executeQuery(&json_loc,
                     OptionalStr(),
                     !SqlQueryLineJSONParser::ShouldAttemptInSituRender(json_loc));

    bool use_index_buffer = false;  // TODO(adb): read / set from somewhere?

    // now initialize resources
    BaseQueryLineDataTable::initGpuResourcesFromBuffers(
        global_ctx, use_index_buffer, name_);
  }
  just_initialized_ = is_initializing;
  return query_execd;
}

bool SqlQueryLineDataTableJSON::initGpuResources(
    const GlobalRenderContext& globalContext) {
  auto json_obj = ctx_.getJSONObj(json_path_);
  CHECK(json_obj.isValid());
  return runQueryAndInitResources(globalContext, false, json_obj);
}

template <typename T>
struct ArrayData2d {
  std::vector<T> x_coords;
  std::vector<T> y_coords;

  ArrayData2d(unsigned int start_vert = 0) : start_vert_{start_vert} {}
  ~ArrayData2d() {}

  size_t numVerts() const { return x_coords.size(); }
  size_t numLineSegments() const { return x_coords.size() - 1; }
  unsigned int startVert() const { return start_vert_; }

  void reserve(size_t sz) {
    x_coords.reserve(sz);
    y_coords.reserve(sz);
  }

  std::vector<unsigned int> getLineIndices() {
    std::vector<unsigned int> indices;
    indices.reserve(x_coords.size() + 2);

    indices.push_back(0);

    for (size_t i = 0; i < x_coords.size(); i++) {
      indices.push_back(i);
    }

    indices.push_back(x_coords.size() - 1);
    return indices;
  }

 private:
  unsigned int start_vert_;
};

static JSONLocation validateCoordinate(const JSONLocation& json_loc,
                                       const std::string& coord_name) {
  auto coord_loc = json_loc.getMember(coord_name);
  RUNTIME_EX_ASSERT(
      coord_loc.isValid(),
      RapidJSONUtils::createJsonParseError(
          json_loc, "Line data is missing the \"" + coord_name + "\" coordinate."));

  RUNTIME_EX_ASSERT(
      coord_loc.isArray(),
      RapidJSONUtils::createJsonParseError(
          coord_loc,
          "Line data for coordinate \"" + coord_name + "\" must be an array."));

  RUNTIME_EX_ASSERT(
      coord_loc.size() > 0,
      RapidJSONUtils::createJsonParseError(
          coord_loc, "Data for line coordinate \"" + coord_name + "\" is empty."));

  const auto first_item_loc = coord_loc[0];
  bool is_array;
  RUNTIME_EX_ASSERT((is_array = first_item_loc.isArray()) || first_item_loc.isNumber(),
                    RapidJSONUtils::createJsonParseError(
                        coord_loc,
                        "Unsupported type for coordinate \"" + coord_name +
                            "\". Coordinates must be arrays of numbers, or arrays of "
                            "arrays of numbers."));

  auto array_loc = (is_array ? &first_item_loc : &coord_loc);
  RUNTIME_EX_ASSERT(array_loc->size() >= 2,
                    RapidJSONUtils::createJsonParseError(
                        *array_loc,
                        "Coordinate \"" + coord_name +
                            "\" needs to have at least 2 values to create a line."));

  const auto first_coord_item_loc = (*array_loc)[0];
  RUNTIME_EX_ASSERT(
      first_coord_item_loc.isNumber(),
      RapidJSONUtils::createJsonParseError(
          first_coord_item_loc, "Coordinate \"" + coord_name + "\" must be a number."));

  return coord_loc;
}

template <typename T>
static void buildLineFromJSONObj(const JSONLocation& x_arr_loc,
                                 const JSONLocation& y_arr_loc,
                                 ArrayData2d<T>& line_data) {
  T x, y;

  // NOTE: xarray & yarray have already been validated (both are arrays and are of the
  // same size)
  line_data.reserve(x_arr_loc.size());

  for (size_t i = 0; i < x_arr_loc.size(); i++) {
    const auto x_item_loc = x_arr_loc[i];
    RUNTIME_EX_ASSERT(
        x_item_loc.isNumber(),
        RapidJSONUtils::createJsonParseError(
            x_item_loc,
            "Found a non-number at index " + std::to_string(i) +
                " in the \"x\" coord of the line. All coords must be numbers."));

    const auto y_item_loc = y_arr_loc[i];
    RUNTIME_EX_ASSERT(
        y_item_loc.isNumber(),
        RapidJSONUtils::createJsonParseError(
            y_item_loc,
            "Found a non-number at index " + std::to_string(i) +
                " in the \"y\" coord of the line. All coords must be numbers."));

    x = RapidJSONUtils::getNumValFromJSONObj<T>(x_item_loc);
    y = RapidJSONUtils::getNumValFromJSONObj<T>(y_item_loc);

    line_data.x_coords.push_back(x);
    line_data.y_coords.push_back(y);
  }
}

template <>
void TDataColumn<ArrayData2d<double>>::push_back(const std::string& val) {}

template <>
void TDataColumn<ArrayData2d<double>>::initFromRowMajorJSONObj(
    const JSONLocation& json_loc) {
  RUNTIME_EX_ASSERT(json_loc.isArray(),
                    RapidJSONUtils::createJsonParseError(
                        json_loc, "Row-major data object is not an array."));

  for (size_t i = 0; i < json_loc.size(); ++i) {
    const auto array_item_loc = json_loc[i];
    RUNTIME_EX_ASSERT(
        array_item_loc.isObject(),
        RapidJSONUtils::createJsonParseError(
            array_item_loc,
            "Item " + std::to_string(i) +
                "in data array must be an object for row-major-defined data."));

    const auto x_loc = validateCoordinate(array_item_loc, LineDataTable::x_coord_name);
    const auto y_loc = validateCoordinate(array_item_loc, LineDataTable::y_coord_name);

    // We know after validation that the objects at mitrx & mitry are arrays > 0
    RUNTIME_EX_ASSERT(x_loc.size() == y_loc.size(),
                      RapidJSONUtils::createJsonParseError(
                          array_item_loc,
                          "Item " + std::to_string(i) +
                              " in data array has mismatched sizes in the \"x\" & \"y\" "
                              "coords. They must be the same length."));

    if (column_data_->size()) {
      column_data_->emplace_back(column_data_->back().startVert() +
                                 column_data_->back().numVerts());
    } else {
      column_data_->emplace_back();
    }
    auto item_loc = x_loc[0];
    if (item_loc.isArray()) {
      for (size_t i = 0; i < x_loc.size(); ++i) {
        const auto x_item_loc = x_loc[i];
        const auto y_item_loc = y_loc[i];
        RUNTIME_EX_ASSERT(
            x_item_loc.isArray() && y_item_loc.isArray() &&
                x_item_loc.size() == y_item_loc.size(),
            RapidJSONUtils::createJsonParseError(
                array_item_loc,
                "Item " + std::to_string(i) +
                    " in data array has mismatched types/sizes in the \"x\" & \"y\" "
                    "coords. They must be the same type & same length."));
        buildLineFromJSONObj<double>(x_item_loc, y_item_loc, column_data_->back());
      }
    } else {
      buildLineFromJSONObj<double>(x_loc, y_loc, column_data_->back());
    }
  }
}

template <>
QueryDataType TDataColumn<ArrayData2d<double>>::getColumnType() {
  return QueryDataType::LINE_DOUBLE;
}

template <typename T>
static int getNumVertsInLineColumn(TDataColumn<ArrayData2d<T>>* line_data_col) {
  int num_verts = 0;
  auto* line_data_vec = line_data_col->getColumnData().get();
  for (auto& line_data : (*line_data_vec)) {
    num_verts += line_data.numVerts();
  }
  return num_verts;
}

template <typename T>
static int setSequentialLineData(std::unique_ptr<char[]>& byte_data,
                                 TDataColumn<ArrayData2d<T>>* line_data_col,
                                 int num_total_verts) {
  int data_size = sizeof(T);

  // get x & y data
  int num_bytes = num_total_verts * data_size * 2;
  int num_bytes_per_item = data_size * 2;

  // now cpy the column data into one big buffer, sequentially, and
  // buffer it all to the gpu via the VBO.
  byte_data.reset(new char[num_bytes]);
  memset(byte_data.get(), 0x0, num_bytes);

  int start_idx = 0;
  int buf_size;

  std::vector<ArrayData2d<T>>* line_data_vec = line_data_col->getColumnData().get();
  // get x coords first
  for (auto& line_data : (*line_data_vec)) {
    buf_size = line_data.x_coords.size() * data_size;
    memcpy(&byte_data[start_idx], &line_data.x_coords[0], buf_size);
    start_idx += buf_size;
  }

  // now get y coords
  for (auto& line_data : (*line_data_vec)) {
    buf_size = line_data.y_coords.size() * data_size;
    memcpy(&byte_data[start_idx], &line_data.y_coords[0], buf_size);
    start_idx += buf_size;
  }

  return num_bytes_per_item;
}

template <typename T>
static int setInterleavedLineData(std::unique_ptr<char[]>& byte_data,
                                  TDataColumn<ArrayData2d<T>>* line_data_col,
                                  int num_total_verts) {
  int data_size = sizeof(T);

  // get x & y data
  int num_bytes = num_total_verts * data_size * 2;
  int num_bytes_per_item = data_size * 2;

  // now cpy the column data into one big buffer, sequentially, and
  // buffer it all to the gpu via the VBO.
  byte_data.reset(new char[num_bytes]);
  memset(byte_data.get(), 0x0, num_bytes);

  int start_idx = 0;

  std::vector<ArrayData2d<T>>* line_data_vec = line_data_col->getColumnData().get();

  // get x/y coords in interleaved fashion
  for (auto& line_data : (*line_data_vec)) {
    for (size_t i = 0; i < line_data.numVerts(); ++i) {
      memcpy(&byte_data[start_idx], &line_data.x_coords[i], data_size);
      start_idx += data_size;
      memcpy(&byte_data[start_idx], &line_data.y_coords[i], data_size);
      start_idx += data_size;
    }
  }

  return num_bytes_per_item;
}

template <typename T>
static int getNumLineSegmentsInLineColumn(TDataColumn<ArrayData2d<T>>* line_data_col) {
  int num_line_segments = 0;

  std::vector<ArrayData2d<T>>* line_data_vec = line_data_col->getColumnData().get();

  for (auto& line_data : (*line_data_vec)) {
    num_line_segments += line_data.numLineSegments();
  }

  return num_line_segments;
}

static JSONLocation getCoordStartItem(const JSONLocation& coord_loc) {
  // NOTE: validation of mitr will have taken place before getting in here
  // via the validateCoordinate() function
  const auto first_item_loc = coord_loc[0];
  if (first_item_loc.isArray()) {
    return first_item_loc[0];
  }
  return first_item_loc;
}

std::tuple<DataColumnUqPtr, int, int> createLineDataColumnFromRowMajorObj(
    const std::string& column_name,
    const JSONLocation& x_coord_loc,
    const JSONLocation& y_coord_loc,
    const JSONLocation& array_loc) {
  const auto x_item_loc = getCoordStartItem(x_coord_loc);
  const auto y_item_loc = getCoordStartItem(y_coord_loc);

  DataColumnUqPtr line_data_col_ptr;
  if (x_item_loc.isNumber()) {
    RUNTIME_EX_ASSERT(
        y_item_loc.isNumber(),
        RapidJSONUtils::createJsonParseError(
            array_loc, "x and y coordinates of the array are different types."));

    line_data_col_ptr.reset(new TDataColumn<ArrayData2d<double>>(
        column_name, array_loc, DataColumn::InitType::ROW_MAJOR));
    auto line_data_column =
        dynamic_cast<TDataColumn<ArrayData2d<double>>*>(line_data_col_ptr.get());
    CHECK(line_data_column != nullptr);

    int num_verts = getNumVertsInLineColumn(line_data_column);
    int num_line_segments = getNumLineSegmentsInLineColumn(line_data_column);

    return std::make_tuple(std::move(line_data_col_ptr), num_verts, num_line_segments);
  } else {
    THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
        x_item_loc,
        "Cannot create line data. The JSON data type for the coordinates is not "
        "supported."));
  }
  return std::make_tuple(nullptr, -1, -1);
}

std::string LineDataTable::kDefaultLineDataColumnName = "__linedata__";

LineDataTable::LineDataTable(QueryRendererContext& ctx,
                             const std::string& name,
                             const JSONLocation& json_loc,
                             DataInputFormat input_format,
                             bool build_id_column,
                             DataTable::VboType vbo_type)
    : BaseQueryLineDataTable(input_format)
    , BaseQueryDataTableJSON(ctx, name, json_loc)
    , vbo_type_{vbo_type}
    , num_rows_{0}
    , num_verts_{0}
    , num_line_segments_{0} {
  buildLineDataFromJSONObj(json_loc, build_id_column);
  initGpuResources(ctx.getGlobalContext());
}

LineDataTable::~LineDataTable() {}

bool LineDataTable::hasData() const {
  // NOTE: only checking the vbo here because that's needed to
  // draw anything. No need to check the ssbo here.
  for (auto& item : per_gpu_data_) {
    if (item.second.vbo && item.second.vbo->numVertices()) {
      return true;
    }
  }
  return false;
}

bool LineDataTable::hasAttribute(const std::string& attr_name) const {
  if (attr_name == x_coord_name || attr_name == y_coord_name) {
    return true;
  } else {
    const auto& nameLookup = columns_.get<DataColumn::ColumnName>();
    return (nameLookup.find(attr_name) != nameLookup.end());
  }
}

std::set<std::string> LineDataTable::getAllAttrNames() const {
  std::set<std::string> rtn = {x_coord_name, y_coord_name};
  for (auto& column : columns_) {
    rtn.insert(column->column_name);
  }
  return rtn;
}

QueryLayoutBufferWkPtr LineDataTable::getAttributeDataBuffer(
    const GpuId gpu_id,
    const std::string& attr_name) {
  auto itr = per_gpu_data_.find(gpu_id);

  RUNTIME_EX_ASSERT(
      itr != per_gpu_data_.end(),
      createJSONRefError("Cannot get buffer for gpu " + std::to_string(gpu_id) +
                         ". Used gpus: " + to_string(getUsedGpuIds())));

  initBuffers(itr->second);

  if (itr->second.vbo->hasAttribute(attr_name)) {
    return itr->second.vbo;
  } else if (itr->second.ssbo->hasAttribute(attr_name)) {
    return itr->second.ssbo;
  } else {
    THROW_RUNTIME_EX(createJSONRefError("Cannot get buffer for \"" + attr_name +
                                        "\". The attribute does not exist."));
  }

  return QueryLayoutBufferWkPtr();
}

std::map<GpuId, QueryLayoutBufferWkPtr> LineDataTable::getAttributeDataBuffers(
    const std::string& attr_name) {
  std::map<GpuId, QueryLayoutBufferWkPtr> rtn;
  std::map<GpuId, QueryLayoutBufferWkPtr>::iterator inserted_itr;

  for (auto& itr : per_gpu_data_) {
    initBuffers(itr.second);

    if (itr.second.vbo->hasAttribute(attr_name)) {
      inserted_itr = rtn.insert({itr.first, itr.second.vbo}).first;
    } else if (itr.second.ssbo->hasAttribute(attr_name)) {
      inserted_itr = rtn.insert({itr.first, itr.second.ssbo}).first;
    } else {
      THROW_RUNTIME_EX(createJSONRefError("Cannot get buffer for \"" + attr_name +
                                          "\". The attribute does not exist."));
    }

    CHECK(!rtn.begin()->second.expired() && !inserted_itr->second.expired() &&
          rtn.begin()->second.lock()->getResourceType() ==
              inserted_itr->second.lock()->getResourceType());
  }

  return rtn;
}

SQLTypeInfo LineDataTable::getAttributeTypeInfo(const std::string& attr_name) const {
  return QueryDataLayout::render_type_to_sql_type(getAttributeGLType(attr_name));
}

QueryDataType LineDataTable::getAttributeType(const std::string& attr_name) const {
  return convertToQueryDataType(getAttributeGLType(attr_name));
}

BufferAttrType LineDataTable::getAttributeGLType(const std::string& attr_name) const {
  // all buffers should have the same set of attributes, so only need to check the first
  // one.
  auto itr = per_gpu_data_.begin();
  CHECK(itr != per_gpu_data_.end());

  initBuffers(itr->second);

  BufferAttrType attrType;
  if (itr->second.vbo->hasAttribute(attr_name)) {
    attrType = itr->second.vbo->getAttributeType(attr_name);
  } else if (itr->second.ssbo->hasAttribute(attr_name)) {
    attrType = itr->second.ssbo->getAttributeType(attr_name);
  } else {
    THROW_RUNTIME_EX(createJSONRefError("Cannot get type for \"" + attr_name +
                                        "\". The attribute does not exist."));
  }

  return attrType;
}

BufferLayoutShPtr LineDataTable::getAttributeGLDataLayout(const std::string& attr_name) {
  // all buffers should have the same set of attributes, so only need to check the first
  // one.
  auto itr = per_gpu_data_.begin();
  CHECK(itr != per_gpu_data_.end());

  initBuffers(itr->second);

  BufferLayoutShPtr rtnlayout;
  if (itr->second.vbo->hasAttribute(attr_name)) {
    auto glbuffer = itr->second.vbo->getVertexBufferPtr();
    rtnlayout = glbuffer->getLayoutManager().getBufferLayoutAtIndex(0);
  } else if (itr->second.ssbo->hasAttribute(attr_name)) {
    auto glbuffer = itr->second.ssbo->getShaderStorageBufferPtr();
    rtnlayout = glbuffer->getLayoutManager().getBufferLayoutAtIndex(0);
  } else {
    THROW_RUNTIME_EX(
        createJSONRefError("Attribute \"" + attr_name + "\" does not exist in table."));
  }

  return rtnlayout;
}

DataColumnShPtr LineDataTable::getColumn(const std::string& column_name) {
  RUNTIME_EX_ASSERT(
      column_name != x_coord_name && column_name != y_coord_name,
      createJSONRefError("\"" + column_name +
                         "\" is embedded in a special column specific to the line "
                         "and is not supported for external use yet."));

  ColumnMap_by_name& nameLookup = columns_.get<DataColumn::ColumnName>();

  ColumnMap_by_name::iterator itr;
  RUNTIME_EX_ASSERT((itr = nameLookup.find(column_name)) != nameLookup.end(),
                    createJSONRefError("Cannot get column data for \"" + column_name +
                                       "\". The column does not exist."));

  return *itr;
}

void LineDataTable::updateFromJSONObjInternal(const JSONLocation& json_loc,
                                              const bool force) {
  CHECK(false) << "LineDataTable::_updateFromJSONObj() has yet to be implemented.";
}

void LineDataTable::buildLineRowsFromJSONObj(const JSONLocation& json_loc) {
  // NOTE: obj has already been verified to be an array and have at least 1 item

  const auto item_loc = json_loc[0];
  RUNTIME_EX_ASSERT(
      item_loc.isObject(),
      RapidJSONUtils::createJsonParseError(
          item_loc, "Every row of JSON line data must be defined as an object."));

  const auto x_loc = validateCoordinate(item_loc, x_coord_name);
  const auto y_loc = validateCoordinate(item_loc, y_coord_name);

  auto data_tuple = createLineDataColumnFromRowMajorObj(
      kDefaultLineDataColumnName, x_loc, y_loc, json_loc);
  columns_.push_back(std::move(std::get<0>(data_tuple)));
  num_verts_ = std::get<1>(data_tuple);
  num_line_segments_ = std::get<2>(data_tuple);

  // init all non-coord columns
  for (const auto& col_name : item_loc.getMemberNames()) {
    if (col_name == x_coord_name || col_name == y_coord_name) {
      continue;
    }

    const auto col_loc = item_loc[col_name];
    // TODO: Support strings? bools? Anything else?
    if (col_loc.isNumber()) {
      columns_.push_back(
          DataTable::createDataColumnFromRowMajorObj(col_name, col_loc, json_loc));
    } else if (col_loc.isString()) {
      RUNTIME_EX_ASSERT(ColorRGBA::isColorString(col_loc.getString()),
                        RapidJSONUtils::createJsonParseError(
                            col_loc,
                            "Unsupported string for line data column \"" + col_name +
                                "\". Only color strings are currently supported."));
      columns_.push_back(
          DataTable::createColorDataColumnFromRowMajorObj(col_name, col_loc, json_loc));
    } else {
      THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
          col_loc,
          "Unsupported type for line data column \"" + std::string(col_name) + "\""));
    }
  }
}

void LineDataTable::buildLineDataFromJSONObj(const JSONLocation& json_loc,
                                             bool build_id_column) {
  RUNTIME_EX_ASSERT(
      json_loc.isObject(),
      RapidJSONUtils::createJsonParseError(
          json_loc, "Data must be an object. Cannot build data table from JSON."));

  const auto format_loc = json_loc.getMember(JSONSchema_v1::Data::kFormatProp);
  RUNTIME_EX_ASSERT(
      format_loc.isValid() && format_loc.isObject(),
      RapidJSONUtils::createJsonParseError(
          (format_loc.isValid() ? format_loc : json_loc),
          "Line data must have a \"" + std::string(JSONSchema_v1::Data::kFormatProp) +
              "\" object property"));

  const auto type_loc = format_loc.getMember(JSONSchema_v1::Data::kTypeProp);
  RUNTIME_EX_ASSERT(type_loc.isValid() && type_loc.isString() &&
                        type_loc.getString() == std::string("lines"),
                    RapidJSONUtils::createJsonParseError(
                        type_loc.isValid() ? type_loc : json_loc,
                        "Line data \"" + std::string(JSONSchema_v1::Data::kFormatProp) +
                            "\" object property must contain a \"" +
                            std::string(JSONSchema_v1::Data::kTypeProp) +
                            "\" string field with value \"lines\""));

  const auto values_loc = json_loc.getMember(JSONSchema_v1::Data::kValuesProp);
  if (values_loc.isValid()) {
    RUNTIME_EX_ASSERT(values_loc.isArray(),
                      RapidJSONUtils::createJsonParseError(
                          values_loc,
                          "\"" + std::string(JSONSchema_v1::Data::kValuesProp) +
                              "\" property in the json must be an array."));

    // row format in an array

    // TODO(croot) - should we just log a warning if no data is supplied instead?
    RUNTIME_EX_ASSERT(values_loc.size() > 0,
                      RapidJSONUtils::createJsonParseError(
                          values_loc, "There is no line data defined."));

    buildLineRowsFromJSONObj(values_loc);

  } else {
    THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
        json_loc, "JSON data object must contain a \"values\" property."));
  }

  // TODO(croot) - throw a warning instead if no data?
  RUNTIME_EX_ASSERT(columns_.size(),
                    RapidJSONUtils::createJsonParseError(
                        json_loc, "There are no columns in the line data table."));
  num_rows_ = (*columns_.begin())->size();

  if (build_id_column) {
    TDataColumn<unsigned int>* id_column = new TDataColumn<unsigned int>(
        std::string(DataTable::kDefaultIdColumnName), num_rows_);

    for (int i = 0; i < num_rows_; ++i) {
      (*id_column)[i] = i;
    }

    columns_.push_back(DataColumnUqPtr(id_column));
  }
}

DataColumnShPtr LineDataTable::getLineDataColumn() const {
  const auto& name_lookup = columns_.get<DataColumn::ColumnName>();
  auto lineitr = name_lookup.find(kDefaultLineDataColumnName);
  CHECK(lineitr != name_lookup.end());
  return *lineitr;
}

void LineDataTable::initBuffers(BaseQueryLineDataTable::PerGpuData& gpu_data) const {
  if (gpu_data.vbo == nullptr) {
    const auto& qrm_gpu_data = gpu_data.getRootPerGpuData();
    gfx::DeviceContext::ContextGuard ctx_guard(&qrm_gpu_data.getDeviceContext(), false);
    auto& interop_buffer_mgr = qrm_gpu_data.getInteropBufferMgr();

    // TODO(adb): flag whether or not to use index buffer
    auto vbo_data = createVBOData();
    gpu_data.vbo = std::make_shared<QueryVertexBuffer>(interop_buffer_mgr,
                                                       std::get<1>(vbo_data).get(),
                                                       num_verts_ * std::get<2>(vbo_data),
                                                       std::get<0>(vbo_data));

    auto ssbo_data = createSSBOData();
    gpu_data.ssbo =
        std::make_shared<QueryShaderStorageBuffer>(interop_buffer_mgr,
                                                   std::get<1>(ssbo_data).get(),
                                                   num_rows_ * std::get<2>(ssbo_data),
                                                   std::get<0>(ssbo_data));

    auto ibo_data = createIBOData();
    gpu_data.ibo = std::make_shared<QueryIndexBuffer>(interop_buffer_mgr, ibo_data);

    auto line_vertex_data = createLineVertexData();
    gpu_data.ind_vbo =
        std::make_shared<QueryIndirectVbo>(interop_buffer_mgr, line_vertex_data);

    auto line_index_data = createLineIndexData();
    gpu_data.ind_ibo =
        std::make_shared<QueryIndirectIbo>(interop_buffer_mgr, line_index_data);
  }
}

std::tuple<BufferLayoutShPtr, std::unique_ptr<char[]>, size_t>
LineDataTable::createVBOData() const {
  BufferLayoutShPtr rtn_layout;
  QueryVertexBufferShPtr vbo;

  auto line_data_column = getLineDataColumn();

  switch (vbo_type_) {
    case DataTable::VboType::SEQUENTIAL: {
      rtn_layout = std::make_shared<SequentialBufferLayout>();
      auto vbo_layout = dynamic_cast<SequentialBufferLayout*>(rtn_layout.get());

      // build up the layout of the vertex buffer

      // TODO(croot): We need to add per-vertex attributes here if we
      // support them ever, like fill/stroke color defined per vertex,
      // or varying stroke widths

      int num_bytes_per_item = 0;

      std::unique_ptr<char[]> byte_data;

      switch (line_data_column->getColumnType()) {
        case QueryDataType::LINE_DOUBLE: {
          vbo_layout->addAttribute(x_coord_name, BufferAttrType::kDouble);
          vbo_layout->addAttribute(y_coord_name, BufferAttrType::kDouble);

          auto t_line_data_column =
              dynamic_cast<TDataColumn<ArrayData2d<double>>*>(line_data_column.get());
          num_bytes_per_item =
              setSequentialLineData<double>(byte_data, t_line_data_column, num_verts_);
          break;
        }
        default:
          THROW_RUNTIME_EX(createJSONRefError(
              "Column type " + to_string(line_data_column->getColumnType()) +
              " is not supported. Cannot build vertex buffer."));
          break;
      }

      return std::make_tuple(rtn_layout, std::move(byte_data), num_bytes_per_item);

      break;
    }

    case DataTable::VboType::INTERLEAVED: {
      rtn_layout = std::make_shared<InterleavedBufferLayout>();
      auto vbo_layout = dynamic_cast<InterleavedBufferLayout*>(rtn_layout.get());

      // build up the layout of the vertex buffer

      // TODO(croot): We need to add per-vertex attributes here if we
      // support them ever, like fill/stroke color defined per vertex,
      // or varying stroke widths

      int num_bytes_per_item = 0;

      std::unique_ptr<char[]> byte_data;

      switch (line_data_column->getColumnType()) {
        case QueryDataType::LINE_DOUBLE: {
          vbo_layout->addAttribute(x_coord_name, BufferAttrType::kDouble);
          vbo_layout->addAttribute(y_coord_name, BufferAttrType::kDouble);

          auto t_line_data_column =
              dynamic_cast<TDataColumn<ArrayData2d<double>>*>(line_data_column.get());
          num_bytes_per_item =
              setInterleavedLineData<double>(byte_data, t_line_data_column, num_verts_);
          break;
        }
        default:
          THROW_RUNTIME_EX(createJSONRefError(
              "Column type " + to_string(line_data_column->getColumnType()) +
              " is not supported. Cannot build vertex buffer."));
          break;
      }

      return std::make_tuple(rtn_layout, std::move(byte_data), num_bytes_per_item);

      break;
    }
    default:
      THROW_RUNTIME_EX(createJSONRefError(
          "Layout type " + std::to_string(static_cast<int>(vbo_type_)) +
          " is not supported. Cannot build vertex buffer."));
      break;
  }

  return std::make_tuple(nullptr, nullptr, 0);
}

std::tuple<ShaderBlockLayoutShPtr, std::unique_ptr<char[]>, size_t>
LineDataTable::createSSBOData() const {
  ShaderBlockLayoutShPtr block_layout = std::make_shared<ShaderBlockLayout>(
      BufferType::kShaderStorageBuffer, ShaderBlockLayoutType::kStd430);

  ColumnMap::iterator itr;

  // don't include the linedata column
  std::vector<std::pair<TypelessColumnData, int>> column_data(columns_.size() - 1);

  int idx = 0;
  block_layout->beginAddingAttrs();
  for (itr = columns_.begin(); itr != columns_.end(); ++itr) {
    if ((*itr)->column_name == kDefaultLineDataColumnName) {
      continue;
    }

    switch ((*itr)->getColumnType()) {
      case QueryDataType::UINT:
        block_layout->addAttribute<unsigned int>((*itr)->column_name);
        break;
      case QueryDataType::INT:
        block_layout->addAttribute<int>((*itr)->column_name);
        break;
      case QueryDataType::FLOAT:
        block_layout->addAttribute<float>((*itr)->column_name);
        break;
      case QueryDataType::DOUBLE:
        block_layout->addAttribute<double>((*itr)->column_name);
        break;
      case QueryDataType::COLOR:
        block_layout->addAttribute<float, 4>((*itr)->column_name);
        break;
      default:
        THROW_RUNTIME_EX(createJSONRefError(
            "Column type " + to_string((*itr)->getColumnType()) + " for \"" +
            (*itr)->column_name + "\" is not supported. Cannot build vertex buffer."));
        break;
    }

    column_data[idx] =
        std::make_pair((*itr)->getTypelessColumnData(),
                       block_layout->getAttributeByteOffset((*itr)->column_name));

    idx++;
  }
  block_layout->endAddingAttrs();

  // now cpy the column data into one big buffer, interleaving the data, and
  // buffer it all to the gpu via the VBO.
  // char byteData[numBytes];
  size_t bytes_in_block = block_layout->getNumBytesInBlock();
  size_t num_bytes = bytes_in_block * num_rows_;

  auto byte_data = std::make_unique<char[]>(num_bytes);
  memset(byte_data.get(), 0x0, num_bytes);

  int start_idx = 0;
  int offset = 0;
  int bytes_per_item;
  for (int i = 0; i < num_rows_; ++i) {
    for (size_t j = 0; j < column_data.size(); ++j) {
      bytes_per_item = column_data[j].first.num_bytes_per_item;
      offset = column_data[j].second;
      memcpy(&byte_data[start_idx + offset],
             static_cast<char*>(column_data[j].first.data) + (i * bytes_per_item),
             bytes_per_item);
    }
    start_idx += bytes_in_block;
  }

  return std::make_tuple(block_layout, std::move(byte_data), bytes_in_block);
}

std::vector<unsigned int> LineDataTable::createIBOData() const {
  std::vector<unsigned int> combined_idxs;
  auto line_data_column = getLineDataColumn();
  switch (line_data_column->getColumnType()) {
    case QueryDataType::LINE_DOUBLE: {
      auto t_line_data_column =
          dynamic_cast<TDataColumn<ArrayData2d<double>>*>(line_data_column.get());

      CHECK(num_line_segments_);
      combined_idxs.reserve(num_verts_ + 2 * num_rows_);

      auto* line_data_vec = t_line_data_column->getColumnData().get();

      for (auto& line_data : (*line_data_vec)) {
        const auto indices = line_data.getLineIndices();
        for (size_t i = 0; i < indices.size(); ++i) {
          combined_idxs.push_back(indices[i]);
        }
      }
      break;
    }
    default:
      THROW_RUNTIME_EX(createJSONRefError(
          "Column type " + to_string(line_data_column->getColumnType()) +
          " is not supported. Cannot build index buffer."));
      break;
  }

  return combined_idxs;
}

std::vector<IndirectDrawVertexData> LineDataTable::createLineVertexData() const {
  std::vector<IndirectDrawVertexData> vertex_data;
  auto line_data_column = getLineDataColumn();

  switch (line_data_column->getColumnType()) {
    case QueryDataType::LINE_DOUBLE: {
      auto t_line_data_column =
          dynamic_cast<TDataColumn<ArrayData2d<double>>*>(line_data_column.get());

      vertex_data.reserve(num_rows_);
      auto* line_data_vec = t_line_data_column->getColumnData().get();

      // unsigned int vertex_count = 0;
      for (auto& line_data : (*line_data_vec)) {
        vertex_data.emplace_back(line_data.numVerts());
        // vertex_count += line_data.numVerts();
      }
      break;
    }
    default:
      THROW_RUNTIME_EX(createJSONRefError(
          "Column type " + to_string(line_data_column->getColumnType()) +
          " is not supported. Cannot build vertex buffer."));
  }

  return vertex_data;
}

std::vector<IndirectDrawIndexData> LineDataTable::createLineIndexData() const {
  std::vector<IndirectDrawIndexData> index_data;
  auto line_data_column = getLineDataColumn();

  switch (line_data_column->getColumnType()) {
    case QueryDataType::LINE_DOUBLE: {
      auto t_line_data_column =
          dynamic_cast<TDataColumn<ArrayData2d<double>>*>(line_data_column.get());

      index_data.reserve(num_rows_);
      auto* line_data_vec = t_line_data_column->getColumnData().get();

      unsigned int vertex_count = 0;
      unsigned int index_count = 0;
      for (auto& line_data : (*line_data_vec)) {
        index_data.emplace_back(line_data.numVerts() + 2, index_count, vertex_count);
        vertex_count += line_data.numVerts();
        index_count += line_data.numVerts() + 2;
      }
      break;
    }
    default:
      THROW_RUNTIME_EX(createJSONRefError(
          "Column type " + to_string(line_data_column->getColumnType()) +
          " is not supported. Cannot build index buffer."));
      break;
  }

  return index_data;
}

bool LineDataTable::initGpuResources(const GlobalRenderContext& globalContext) {
  BaseQueryLineDataTable::initGpuResourcesFromBuffers(globalContext,
                                                      /*use_index_buffer=*/true);
  return false;  // data was not updated here, so returning false
}

};  // namespace QueryRenderer
