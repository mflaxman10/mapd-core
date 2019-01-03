#include "QueryLineDataTable.h"
#include "../QueryDataLayout.h"
#include "../QueryRendererContext.h"
#include "../Utils/StringUtils.h"
#include "Utils.h"

namespace QueryRenderer {

using ::GfxDriver::Colors::ColorRGBA;
using ::GfxDriver::GL::GLBufferAttrType;
using ::GfxDriver::GL::GLBufferLayoutShPtr;
using ::GfxDriver::GL::GLBufferType;
using ::GfxDriver::GL::GLIndexBufferShPtr;
using ::GfxDriver::GL::GLIndexBufferWkPtr;
using ::GfxDriver::GL::GLIndirectDrawIndexBufferShPtr;
using ::GfxDriver::GL::GLIndirectDrawIndexBufferWkPtr;
using ::GfxDriver::GL::GLIndirectDrawVertexBufferShPtr;
using ::GfxDriver::GL::GLIndirectDrawVertexBufferWkPtr;
using ::GfxDriver::GL::GLInterleavedBufferLayout;
using ::GfxDriver::GL::GLSequentialBufferLayout;
using ::GfxDriver::GL::GLShaderBlockLayout;
using ::GfxDriver::GL::GLShaderBlockLayoutShPtr;
using ::GfxDriver::GL::GLShaderStorageBufferShPtr;
using ::GfxDriver::GL::GLShaderStorageBufferWkPtr;
using ::GfxDriver::GL::GLUniformBufferShPtr;
using ::GfxDriver::GL::GLUniformBufferWkPtr;
using ::GfxDriver::GL::GLVertexBufferShPtr;
using ::GfxDriver::GL::GLVertexBufferWkPtr;
using ::GfxDriver::GL::IndirectDrawIndexData;
using ::GfxDriver::GL::IndirectDrawVertexData;
using ::GfxDriver::GL::ShaderBlockLayoutType;

const std::string BaseQueryLineDataTable::xcoordName = "x";
const std::string BaseQueryLineDataTable::ycoordName = "y";

GLVertexBufferWkPtr BaseQueryLineDataTable::getGLVertexBuffer(const GpuId& gpuId) const {
  auto itr = _perGpuData.find(gpuId);
  RUNTIME_EX_ASSERT(
      itr != _perGpuData.end(),
      "Cannot find gpu id: " + std::to_string(gpuId) +
          " in per-gpu resources. Used gpus: " + to_string(getUsedGpuIds()));

  return (itr->second.vbo ? itr->second.vbo->getGLVertexBufferPtr() : nullptr);
}

GLIndexBufferWkPtr BaseQueryLineDataTable::getGLIndexBuffer(const GpuId& gpuId) const {
  auto itr = _perGpuData.find(gpuId);
  RUNTIME_EX_ASSERT(
      itr != _perGpuData.end(),
      "Cannot find gpu id: " + std::to_string(gpuId) +
          " in per-gpu resources. Used gpus: " + to_string(getUsedGpuIds()));

  return (itr->second.ibo ? itr->second.ibo->getGLIndexBufferPtr() : nullptr);
}

GLShaderStorageBufferWkPtr BaseQueryLineDataTable::getGLShaderStorageBuffer(
    const GpuId& gpuId) const {
  auto itr = _perGpuData.find(gpuId);
  RUNTIME_EX_ASSERT(
      itr != _perGpuData.end(),
      "Cannot find gpu id: " + std::to_string(gpuId) +
          " in per-gpu resources. Used gpus: " + to_string(getUsedGpuIds()));

  return (itr->second.ssbo ? itr->second.ssbo->getGLShaderStorageBufferPtr() : nullptr);
}

GLIndirectDrawVertexBufferWkPtr BaseQueryLineDataTable::getGLIndirectDrawVertexBuffer(
    const GpuId& gpuId) const {
  auto itr = _perGpuData.find(gpuId);
  RUNTIME_EX_ASSERT(
      itr != _perGpuData.end(),
      "Cannot find gpu id: " + std::to_string(gpuId) +
          " in per-gpu resources. Used gpus: " + to_string(getUsedGpuIds()));

  return (itr->second.indvbo ? itr->second.indvbo->getGLIndirectVboPtr() : nullptr);
}

GLIndirectDrawIndexBufferWkPtr BaseQueryLineDataTable::getGLIndirectDrawIndexBuffer(
    const GpuId& gpuId) const {
  auto itr = _perGpuData.find(gpuId);
  RUNTIME_EX_ASSERT(
      itr != _perGpuData.end(),
      "Cannot find gpu id: " + std::to_string(gpuId) +
          " in per-gpu resources. Used gpus: " + to_string(getUsedGpuIds()));

  return (itr->second.indibo ? itr->second.indibo->getGLIndirectIboPtr() : nullptr);
}

std::set<GpuId> BaseQueryLineDataTable::getUsedGpuIds() const {
  std::set<GpuId> rtn;

  for (auto& itr : _perGpuData) {
    rtn.insert(itr.first);
  }

  return rtn;
}

LineTableByteData BaseQueryLineDataTable::getLineBufferByteData(
    const GpuId& gpuId) const {
  auto itr = _perGpuData.find(gpuId);
  RUNTIME_EX_ASSERT(
      itr != _perGpuData.end(),
      "Cannot find gpu id: " + std::to_string(gpuId) +
          " in per-gpu resources. Used gpus: " + to_string(getUsedGpuIds()));

  return {
      (itr->second.vbo ? itr->second.vbo->getNumBytes() : 0),
      (itr->second.ibo ? itr->second.ibo->getNumBytes() : 0),
      (itr->second.indvbo ? itr->second.indvbo->getNumBytes() : 0),
      (itr->second.indibo ? itr->second.indibo->getNumBytes() : 0),
      (itr->second.ssbo ? itr->second.ssbo->getNumBytes() : 0),
  };
}

LineTableDataInfo BaseQueryLineDataTable::getLineBufferData(const GpuId& gpuId) const {
  auto itr = _perGpuData.find(gpuId);
  RUNTIME_EX_ASSERT(
      itr != _perGpuData.end(),
      "Cannot find gpu id: " + std::to_string(gpuId) +
          " in per-gpu resources. Used gpus: " + to_string(getUsedGpuIds()));

  LineTableDataInfo bufferData;

  bufferData.numVerts = (itr->second.vbo ? itr->second.vbo->numVertices() : 0);
  bufferData.numIndices = (itr->second.ibo ? itr->second.ibo->numItems() : 0);
  bufferData.numLineSegments = (itr->second.indibo ? itr->second.indibo->numItems() : 0);
  bufferData.numDataBytes = (itr->second.ssbo ? itr->second.ssbo->getNumUsedBytes() : 0);

  return bufferData;
}

BaseQueryLineDataTable& BaseQueryLineDataTable::operator=(
    const BaseQueryLineDataTable& rhs) {
  _perGpuData = rhs._perGpuData;

  return *this;
}

void BaseQueryLineDataTable::_initGpuResourcesFromBuffers(
    const RootCache& qrmGpuCache,
    bool use_index_buffer,
    const std::string& vega_data_table_name) {
  // TODO(croot): collapse this function into a parent class as it is nearly identical
  // to BaseQueryPolyDataTable::_initGpuResourcesFromBuffers()

  std::vector<GpuId> unusedGpus;
  switch (getType()) {
    case QueryDataTableType::EMBEDDED:
    case QueryDataTableType::URL: {
      // forcing these tables to always be on the first gpu
      auto& qrm_per_gpu_data = qrmGpuCache.getRootPerGpuData();
      auto itr = qrm_per_gpu_data.begin();
      if (_perGpuData.find((*itr)->getGpuId()) == _perGpuData.end()) {
        _perGpuData.emplace(std::piecewise_construct,
                            std::forward_as_tuple((*itr)->getGpuId()),
                            std::forward_as_tuple(**itr));
      }

      for (++itr; itr != qrm_per_gpu_data.end(); ++itr) {
        unusedGpus.push_back((*itr)->getGpuId());
      }

    } break;
    case QueryDataTableType::SQLQUERY: {
      RUNTIME_EX_ASSERT(vega_data_table_name.size() > 0,
                        "Unable to find name for line data table when attempting to "
                        "initialize from buffers.");
      for (const auto& item : qrmGpuCache.getRootPerGpuData()) {
        auto tmpDataPtrs = item->getTmpLineBuffersForDataTable(vega_data_table_name);
        if (tmpDataPtrs) {
          auto rtn = _perGpuData.emplace(std::piecewise_construct,
                                         std::forward_as_tuple(item->getGpuId()),
                                         std::forward_as_tuple(*item));

          auto queryResultVertexBufferShPtr = tmpDataPtrs->verts.lock();
          if (queryResultVertexBufferShPtr) {
            rtn.first->second.vbo = queryResultVertexBufferShPtr;
          }

          auto queryResultShaderStorageBufferShPtr = tmpDataPtrs->perRowData.lock();
          if (queryResultShaderStorageBufferShPtr) {
            rtn.first->second.ssbo = queryResultShaderStorageBufferShPtr;
          }

          auto queryResultIndirectVboShPtr = tmpDataPtrs->indirectVertexStruct.lock();
          if (queryResultIndirectVboShPtr) {
            rtn.first->second.indvbo = queryResultIndirectVboShPtr;
          }

          if (use_index_buffer) {
            auto queryResultIndexBufferShPtr = tmpDataPtrs->indices.lock();
            if (queryResultIndexBufferShPtr) {
              rtn.first->second.ibo = queryResultIndexBufferShPtr;
            }

            auto queryResultIndirectIboShPtr = tmpDataPtrs->indirectIndexStruct.lock();
            if (queryResultIndirectIboShPtr) {
              rtn.first->second.indibo = queryResultIndirectIboShPtr;
            }
          }
        } else {
          unusedGpus.push_back(item->getGpuId());
        }
      }
    } break;
    default:
      THROW_RUNTIME_EX("Unsupported data table type for multi-gpu configuration: " +
                       std::to_string(static_cast<int>(getType())));
  }

  for (auto gpuId : unusedGpus) {
    _perGpuData.erase(gpuId);
  }
}

void BaseQueryLineDataTable::_cleanupGpuResources() {
  for (auto& _perGpuDataItem : _perGpuData) {
    _perGpuDataItem.second.vbo = nullptr;
    _perGpuDataItem.second.ibo = nullptr;
    _perGpuDataItem.second.ssbo = nullptr;
    _perGpuDataItem.second.indvbo = nullptr;
    _perGpuDataItem.second.indibo = nullptr;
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
                    RapidJSONUtils::getJsonParseErrorStr(
                        format_loc.getValueRef(),
                        "\"" + std::string(JSONSchema_v1::Data::kFormatProp) +
                            "\" must be an object or string"));

  const auto layout_loc = format_loc.getMember(JSONSchema_v1::Data::kLayoutProp);
  if (layout_loc.isValid()) {
    if (layout_loc.getString() == "sequential") {
      return ::QueryRenderer::QueryDataLayout::LayoutType::SEQUENTIAL;
    } else if (layout_loc.getString() == "interleaved") {
      return ::QueryRenderer::QueryDataLayout::LayoutType::INTERLEAVED;
    }
    THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
        layout_loc.getValueRef(),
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
      THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
          col_loc.getValueRef(),
          "Can not find vertex column with name \"" + col_name +
              "\" in the query. All vertex columns must be "
              "included in the SQL query for "
              "line rendering."));
    }
    return query_col_info_map_itr->second.first;
  };

  auto GetVertexInfoForColumn = [&](const JSONLocation& item_loc) {
    if (item_loc.isString()) {
      return ::QueryRenderer::SqlQueryLineJSONParser::LineVertexColumnInfo(
          {item_loc.getString(),
           static_cast<int>(GetIndexForTargetColumn(item_loc)),
           /*is_reference=*/false});
    } else if (item_loc.isObject()) {
      auto from_loc = item_loc.getMember(JSONSchema_v1::Data::kFromProp);
      RUNTIME_EX_ASSERT(
          from_loc.isValid() && from_loc.isString(),
          RapidJSONUtils::getJsonParseErrorStr(
              from_loc.isValid() ? from_loc.getValueRef() : item_loc.getValueRef(),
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
    THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
        format_loc.getValueRef(), "Short-form Line Render only supports LINESTRING"));
  }

  const auto coords_loc = format_loc.getMember(JSONSchema_v1::Data::kCoordsProp);
  const auto x_loc = coords_loc.getMember(JSONSchema_v1::Data::kXProp);
  const auto y_loc = coords_loc.getMember(JSONSchema_v1::Data::kYProp);

  for (size_t i = 0; i < x_loc.size(); ++i) {
    auto x_item_loc = x_loc[i];
    auto y_item_loc = y_loc[i];
    auto x_col_obj = GetVertexInfoForColumn(x_item_loc);
    auto y_col_obj = GetVertexInfoForColumn(y_item_loc);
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
      THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
          coords_loc.getValueRef(),
          "The x and y vertex column entries cannot both be references."));
    } else {
      // TODO(adb): we could probably remove this limitation. Is there a use case?
      if (x_col_obj.name != y_col_obj.name) {
        THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
            y_item_loc.getValueRef(),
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

SqlQueryLineDataTableJSON::SqlQueryLineDataTableJSON(const QueryRendererContextShPtr& ctx,
                                                     const std::string& name,
                                                     const JSONLocation& json_loc)
    : BaseQueryLineDataTable(QueryDataTableType::SQLQUERY)
    , BaseQueryDataTableSQLJSON(ctx, name, json_loc, RenderQuerySpecialtyType::LINES)
    , _justInitialized(false) {
  _updateFromJSONObj(json_loc);
}

SqlQueryLineDataTableJSON::~SqlQueryLineDataTableJSON() {}

std::set<GpuId> SqlQueryLineDataTableJSON::getUsedGpuIds() const {
  std::set<GpuId> rtn;

  const auto vbolayout = getVboQueryDataLayout();
  CHECK(vbolayout);
  for (auto& itr : _perGpuData) {
    if (itr.second.vbo && itr.second.vbo->numVertices(vbolayout)) {
      rtn.insert(itr.first);
    }
  }

  return rtn;
}

bool SqlQueryLineDataTableJSON::hasData() const {
  // Only need to check the vbo here because if that's not present, no
  // geometry will be rendered
  auto vbolayout = getVboQueryDataLayout();
  CHECK(vbolayout);
  for (auto& item : _perGpuData) {
    if (item.second.vbo && item.second.vbo->numVertices(vbolayout)) {
      return true;
    }
  }
  return false;
}

bool SqlQueryLineDataTableJSON::hasAttribute(const std::string& attrName) const {
  const auto vbolayout = getVboQueryDataLayout();
  if (vbolayout && vbolayout->hasAttribute(attrName)) {
    return true;
  }
  const auto ssbolayout = getSsboQueryDataLayout();
  return ssbolayout && ssbolayout->hasAttribute(attrName);
}

std::set<std::string> SqlQueryLineDataTableJSON::getAllAttrNames() const {
  std::set<std::string> rtn;
  auto itr = _perGpuData.begin();
  if (itr == _perGpuData.end()) {
    return rtn;
  }

  const auto vbolayout = getVboQueryDataLayout();
  const auto ssbolayout = getSsboQueryDataLayout();
  CHECK(vbolayout);
  CHECK(ssbolayout);
  CHECK(!itr->second.vbo || itr->second.vbo->hasBufferLayout(vbolayout));
  auto attrs = vbolayout->getAllAttrNames();
  std::copy(attrs.begin(), attrs.end(), std::inserter(rtn, rtn.end()));

  CHECK(!itr->second.ssbo || itr->second.ssbo->hasBufferLayout(ssbolayout));
  attrs = ssbolayout->getAllAttrNames();
  std::copy(attrs.begin(), attrs.end(), std::inserter(rtn, rtn.end()));

  return rtn;
}

QueryBufferWkPtr SqlQueryLineDataTableJSON::getAttributeDataBuffer(
    const GpuId& gpuId,
    const std::string& attrName) {
  auto itr = _perGpuData.find(gpuId);

  RUNTIME_EX_ASSERT(
      itr != _perGpuData.end(),
      createJSONRefError("Cannot get buffer for gpu " + std::to_string(gpuId)));

  const auto vbolayout = getVboQueryDataLayout();
  const auto ssbolayout = getSsboQueryDataLayout();
  CHECK(vbolayout);
  CHECK(ssbolayout);
  if (itr->second.vbo && itr->second.vbo->hasAttribute(attrName, vbolayout)) {
    return itr->second.vbo;
  } else if (itr->second.ssbo && itr->second.ssbo->hasAttribute(attrName, ssbolayout)) {
    return itr->second.ssbo;
  } else {
    THROW_RUNTIME_EX(createJSONRefError("Cannot get buffer for \"" + attrName +
                                        "\". Attribute does not exist."));
  }

  return QueryBufferWkPtr();
}

std::map<GpuId, QueryBufferWkPtr> SqlQueryLineDataTableJSON::getAttributeDataBuffers(
    const std::string& attrName) {
  std::map<GpuId, QueryBufferWkPtr> rtn;
  std::map<GpuId, QueryBufferWkPtr>::iterator insertedItr;

  if (hasData()) {
    // Note: not checking that the data layout ptrs exist here because that would already
    // be done in hasData()
    const auto vbolayout = getVboQueryDataLayout();
    const auto ssbolayout = getSsboQueryDataLayout();
    CHECK(vbolayout);
    CHECK(ssbolayout);
    for (auto& itr : _perGpuData) {
      if (itr.second.vbo && itr.second.vbo->hasAttribute(attrName, vbolayout)) {
        insertedItr = rtn.insert({itr.first, itr.second.vbo}).first;
      } else if (itr.second.ssbo && itr.second.ssbo->hasAttribute(attrName, ssbolayout)) {
        insertedItr = rtn.insert({itr.first, itr.second.ssbo}).first;
      } else {
        RUNTIME_EX_ASSERT(
            !itr.second.ssbo,
            createJSONRefError("Cannot get buffer for \"" + attrName +
                               "\". Attribute does not exist in the line data."));
        // if we reach here, the data is empty, or in other words possible empty query
        // Note: we're only checking for the existence of the uniform buffer above
        // because the vbo may be populated due to a cache.
        // If the ubo doesn't exist, that means the query returned 0 results.
        continue;
      }

      CHECK(!rtn.begin()->second.expired() && !insertedItr->second.expired() &&
            rtn.begin()->second.lock()->getGLResourceType() ==
                insertedItr->second.lock()->getGLResourceType());
    }
  }

  return rtn;
}

SQLTypeInfo SqlQueryLineDataTableJSON::getAttributeTypeInfo(
    const std::string& attrName) const {
  const auto vbolayout = getVboQueryDataLayout();
  const auto ssbolayout = getSsboQueryDataLayout();
  if (vbolayout && vbolayout->hasAttribute(attrName)) {
    return vbolayout->getAttrSQLTypeInfoRef(attrName);
  }

  if (ssbolayout && ssbolayout->hasAttribute(attrName)) {
    return ssbolayout->getAttrSQLTypeInfoRef(attrName);
  }

  RUNTIME_EX_ASSERT(vbolayout || ssbolayout,
                    createJSONRefError("Cannot get type for \"" + attrName +
                                       "\". The line vega data table has no data."));
  THROW_RUNTIME_EX(createJSONRefError("Cannot get type for \"" + attrName +
                                      "\". The attribute does not exist."));
  return SQLTypeInfo();
}

QueryDataType SqlQueryLineDataTableJSON::getAttributeType(
    const std::string& attrName) const {
  return convertToQueryDataType(getAttributeGLType(attrName));
}

GLBufferAttrType SqlQueryLineDataTableJSON::getAttributeGLType(
    const std::string& attrName) const {
  bool invbo = false;
  const auto vbolayout = getVboQueryDataLayout();
  const auto ssbolayout = getSsboQueryDataLayout();
  const auto gllayout = ((invbo = vbolayout && vbolayout->hasAttribute(attrName))
                             ? vbolayout->getBufferLayout()
                             : (ssbolayout && ssbolayout->hasAttribute(attrName)
                                    ? ssbolayout->getBufferLayout()
                                    : nullptr));
  if (gllayout) {
    return gllayout->getAttributeType(attrName);
  }

  RUNTIME_EX_ASSERT(
      vbolayout || ssbolayout,
      createJSONRefError("Cannot get type for \"" + attrName +
                         "\". The line table has not been initialized with data yet."));
  THROW_RUNTIME_EX(
      createJSONRefError("Cannot get type for \"" + attrName +
                         "\". The attributedoes not exist in the line data."));
  return GLBufferAttrType::INT;
}

GLBufferLayoutShPtr SqlQueryLineDataTableJSON::getAttributeGLDataLayout(
    const std::string& attrName) {
  bool invbo = false;
  const auto vbolayout = getVboQueryDataLayout();
  const auto ssbolayout = getSsboQueryDataLayout();
  const auto gllayout = ((invbo = vbolayout && vbolayout->hasAttribute(attrName))
                             ? vbolayout->getBufferLayout()
                             : (ssbolayout && ssbolayout->hasAttribute(attrName)
                                    ? ssbolayout->getBufferLayout()
                                    : nullptr));
  if (gllayout) {
    return gllayout;
  }

  RUNTIME_EX_ASSERT(vbolayout || ssbolayout,
                    createJSONRefError("Cannot get the layout for \"" + attrName +
                                       "\". The line vega data table has no data."));

  THROW_RUNTIME_EX(createJSONRefError("Cannot get layout for \"" + attrName +
                                      "\". The attribute does not exist."));
  return nullptr;
}

int SqlQueryLineDataTableJSON::numRows(const GpuId& gpuId) {
  auto itr = _perGpuData.find(gpuId);

  RUNTIME_EX_ASSERT(
      itr != _perGpuData.end(),
      createJSONRefError("Cannot find line data on gpu " + std::to_string(gpuId) +
                         ". Used gpus: " + to_string(getUsedGpuIds())));

  return (itr->second.indibo ? itr->second.indibo->numItems() : 0);
}

QueryDataLayoutShPtr SqlQueryLineDataTableJSON::getVboQueryDataLayout() const {
  auto rtn = BaseQueryDataTableSQLJSON::getVboQueryDataLayout();
  if (rtn) {
    return rtn;
  }

  if (_perGpuData.empty()) {
    return nullptr;
  }

  auto itr = _perGpuData.begin();

  RUNTIME_EX_ASSERT(itr->second.vbo != nullptr,
                    createJSONRefError("Cannot get vertex data layout. The line data has "
                                       "no vertex data defined."));

  auto resultBuffer = dynamic_cast<QueryResultVertexBuffer*>(itr->second.vbo.get());
  CHECK(resultBuffer);

  return resultBuffer->getQueryDataLayout();
}

QueryDataLayoutShPtr SqlQueryLineDataTableJSON::getSsboQueryDataLayout() const {
  auto rtn = BaseQueryDataTableSQLJSON::getSsboQueryDataLayout();
  if (rtn) {
    return rtn;
  }

  if (_perGpuData.empty()) {
    return nullptr;
  }

  auto itr = _perGpuData.begin();

  RUNTIME_EX_ASSERT(
      itr->second.ssbo != nullptr,
      createJSONRefError("Cannot get query data layout. The data has no query results "
                         "defined in the buffer."));

  auto resultBuffer =
      dynamic_cast<QueryResultShaderStorageBuffer*>(itr->second.ssbo.get());
  CHECK(resultBuffer);

  return resultBuffer->getQueryDataLayout();
}

bool SqlQueryLineDataTableJSON::_isInternalCacheUpToDate() {
  return false;  // always false for lines
}

void SqlQueryLineDataTableJSON::_updateFromJSONObj(const JSONLocation& json_loc,
                                                   const bool force) {
  auto currSql = _sqlQueryStr;
  BaseQueryDataTableSQLJSON::_updateFromJSONObj(json_loc, force);

  const auto format_loc = json_loc.getMember(JSONSchema_v1::Data::kFormatProp);
  RUNTIME_EX_ASSERT(
      format_loc.isValid() && (format_loc.isObject() || format_loc.isString()),
      RapidJSONUtils::getJsonParseErrorStr(
          (format_loc.isValid() ? format_loc.getValueRef() : json_loc.getValueRef()),
          "Line data object \"" + _name + "\" must contain a \"" +
              std::string(JSONSchema_v1::Data::kFormatProp) +
              "\" property and it must be an object or a string"));

  if (format_loc.isObject()) {
    const auto coords_loc = format_loc.getMember(JSONSchema_v1::Data::kCoordsProp);
    RUNTIME_EX_ASSERT(
        coords_loc.isValid() && coords_loc.isObject(),
        RapidJSONUtils::getJsonParseErrorStr(
            (coords_loc.isValid() ? coords_loc.getValueRef() : format_loc.getValueRef()),
            "Line data object \"" + _name + "\" must contain a \"" +
                std::string(JSONSchema_v1::Data::kCoordsProp) +
                "\" property and it must be an object"));

    const auto x_loc = coords_loc.getMember(JSONSchema_v1::Data::kXProp);
    RUNTIME_EX_ASSERT(
        x_loc.isValid() && x_loc.isArray(),
        RapidJSONUtils::getJsonParseErrorStr(
            x_loc.isValid() ? x_loc.getValueRef() : coords_loc.getValueRef(),
            "Line data object \"" + _name +
                "\" must contain a coords object consisting of arrays of x "
                "and y indices."));

    const auto y_loc = coords_loc.getMember(JSONSchema_v1::Data::kYProp);
    RUNTIME_EX_ASSERT(
        y_loc.isValid() && y_loc.isArray(),
        RapidJSONUtils::getJsonParseErrorStr(
            y_loc.isValid() ? y_loc.getValueRef() : coords_loc.getValueRef(),
            "Line data object \"" + _name +
                "\" must contain a coords object consisting of arrays of x "
                "and y indices."));

    RUNTIME_EX_ASSERT(x_loc.size() == y_loc.size(),
                      RapidJSONUtils::getJsonParseErrorStr(
                          coords_loc.getValueRef(),
                          "Line data object \"" + _name +
                              "\" vertex arrays must both be the same size."));

    for (size_t i = 0; i < x_loc.size(); ++i) {
      const auto x_array_loc = x_loc[i];
      RUNTIME_EX_ASSERT(
          x_array_loc.isString() || x_array_loc.isObject(),
          RapidJSONUtils::getJsonParseErrorStr(
              x_array_loc.getValueRef(),
              "Line data object \"" + _name +
                  "\" coordinates must be either strings (column references) "
                  "or objects (array column references)."));

      const auto y_array_loc = y_loc[i];
      RUNTIME_EX_ASSERT(
          y_array_loc.isString() || y_array_loc.isObject(),
          RapidJSONUtils::getJsonParseErrorStr(
              y_array_loc.getValueRef(),
              "Line data object \"" + _name +
                  "\" coordinates must be either strings (column references) "
                  "or objects (array column references)."));
    }
  }

  bool executeQuery = (currSql != _sqlQueryStr || force || !_isInternalCacheUpToDate());

  if (executeQuery) {
    _runQueryAndInitResources(_ctx->getRootGpuCache(), true, json_loc);
  }
}

bool SqlQueryLineDataTableJSON::_runQueryAndInitResources(const RootCache& qrmGpuCache,
                                                          bool isInitializing,
                                                          const JSONLocation& json_loc) {
  auto query_execd = false;
  if (!_justInitialized) {
    // first run the sql query, then initialize the resources
    query_execd =
        _executeQuery(&json_loc,
                      OptionalStr(),
                      !SqlQueryLineJSONParser::ShouldAttemptInSituRender(json_loc));

    bool use_index_buffer = false;  // TODO(adb): read / set from somewhere?

    // now initialize resources
    BaseQueryLineDataTable::_initGpuResourcesFromBuffers(
        qrmGpuCache, use_index_buffer, _name);
  }
  _justInitialized = isInitializing;
  return query_execd;
}

bool SqlQueryLineDataTableJSON::_initGpuResources(const RootCache& qrmGpuCache) {
  auto json_obj = _ctx->getJSONObj(_jsonPath);
  CHECK(json_obj.isValid());
  return _runQueryAndInitResources(qrmGpuCache, false, json_obj);
}

template <typename T>
struct ArrayData2d {
  std::vector<T> x_coords;
  std::vector<T> y_coords;

  ArrayData2d(unsigned int startVert = 0) : _startVert(startVert) {}
  ~ArrayData2d() {}

  size_t numVerts() const { return x_coords.size(); }
  size_t numLineSegments() const { return x_coords.size() - 1; }
  unsigned int startVert() const { return _startVert; }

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
  unsigned int _startVert;
};

static JSONLocation validateCoordinate(const JSONLocation& json_loc,
                                       const std::string& coordName) {
  auto coord_loc = json_loc.getMember(coordName);
  RUNTIME_EX_ASSERT(coord_loc.isValid(),
                    RapidJSONUtils::getJsonParseErrorStr(
                        json_loc.getValueRef(),
                        "Line data is missing the \"" + coordName + "\" coordinate."));

  RUNTIME_EX_ASSERT(
      coord_loc.isArray(),
      RapidJSONUtils::getJsonParseErrorStr(
          coord_loc.getValueRef(),
          "Line data for coordinate \"" + coordName + "\" must be an array."));

  RUNTIME_EX_ASSERT(coord_loc.size() > 0,
                    RapidJSONUtils::getJsonParseErrorStr(
                        coord_loc.getValueRef(),
                        "Data for line coordinate \"" + coordName + "\" is empty."));

  const auto first_item_loc = coord_loc[0];
  bool isArray;
  RUNTIME_EX_ASSERT((isArray = first_item_loc.isArray()) || first_item_loc.isNumber(),
                    RapidJSONUtils::getJsonParseErrorStr(
                        coord_loc.getValueRef(),
                        "Unsupported type for coordinate \"" + coordName +
                            "\". Coordinates must be arrays of numbers, or arrays of "
                            "arrays of numbers."));

  auto array_loc = (isArray ? &first_item_loc : &coord_loc);
  RUNTIME_EX_ASSERT(array_loc->size() >= 2,
                    RapidJSONUtils::getJsonParseErrorStr(
                        array_loc->getValueRef(),
                        "Coordinate \"" + coordName +
                            "\" needs to have at least 2 values to create a line."));

  const auto first_coord_item_loc = (*array_loc)[0];
  RUNTIME_EX_ASSERT(first_coord_item_loc.isNumber(),
                    RapidJSONUtils::getJsonParseErrorStr(
                        first_coord_item_loc.getValueRef(),
                        "Coordinate \"" + coordName + "\" must be a number."));

  return coord_loc;
}

template <typename T>
static void buildLineFromJSONObj(const JSONLocation& x_arr_loc,
                                 const JSONLocation& y_arr_loc,
                                 ArrayData2d<T>& lineData) {
  T x, y;

  // NOTE: xarray & yarray have already been validated (both are arrays and are of the
  // same size)
  lineData.reserve(x_arr_loc.size());

  for (size_t i = 0; i < x_arr_loc.size(); i++) {
    const auto x_item_loc = x_arr_loc[i];
    RUNTIME_EX_ASSERT(
        x_item_loc.isNumber(),
        RapidJSONUtils::getJsonParseErrorStr(
            x_item_loc.getValueRef(),
            "Found a non-number at index " + std::to_string(i) +
                " in the \"x\" coord of the line. All coords must be numbers."));

    const auto y_item_loc = y_arr_loc[i];
    RUNTIME_EX_ASSERT(
        y_item_loc.isNumber(),
        RapidJSONUtils::getJsonParseErrorStr(
            y_item_loc.getValueRef(),
            "Found a non-number at index " + std::to_string(i) +
                " in the \"y\" coord of the line. All coords must be numbers."));

    x = RapidJSONUtils::getNumValFromJSONObj<T>(x_item_loc.getValueRef());
    y = RapidJSONUtils::getNumValFromJSONObj<T>(y_item_loc.getValueRef());

    lineData.x_coords.push_back(x);
    lineData.y_coords.push_back(y);
  }
}

template <>
void TDataColumn<ArrayData2d<double>>::push_back(const std::string& val) {}

template <>
void TDataColumn<ArrayData2d<double>>::_initFromRowMajorJSONObj(
    const JSONLocation& json_loc) {
  RUNTIME_EX_ASSERT(
      json_loc.isArray(),
      RapidJSONUtils::getJsonParseErrorStr(json_loc.getValueRef(),
                                           "Row-major data object is not an array."));

  for (size_t i = 0; i < json_loc.size(); ++i) {
    const auto array_item_loc = json_loc[i];
    RUNTIME_EX_ASSERT(
        array_item_loc.isObject(),
        RapidJSONUtils::getJsonParseErrorStr(
            array_item_loc.getValueRef(),
            "Item " + std::to_string(i) +
                "in data array must be an object for row-major-defined data."));

    const auto x_loc = validateCoordinate(array_item_loc, LineDataTable::xcoordName);
    const auto y_loc = validateCoordinate(array_item_loc, LineDataTable::ycoordName);

    // We know after validation that the objects at mitrx & mitry are arrays > 0
    RUNTIME_EX_ASSERT(x_loc.size() == y_loc.size(),
                      RapidJSONUtils::getJsonParseErrorStr(
                          array_item_loc.getValueRef(),
                          "Item " + std::to_string(i) +
                              " in data array has mismatched sizes in the \"x\" & \"y\" "
                              "coords. They must be the same length."));

    if (_columnDataPtr->size()) {
      _columnDataPtr->emplace_back(_columnDataPtr->back().startVert() +
                                   _columnDataPtr->back().numVerts());
    } else {
      _columnDataPtr->emplace_back();
    }
    auto item_loc = x_loc[0];
    if (item_loc.isArray()) {
      for (size_t i = 0; i < x_loc.size(); ++i) {
        const auto x_item_loc = x_loc[i];
        const auto y_item_loc = y_loc[i];
        RUNTIME_EX_ASSERT(
            x_item_loc.isArray() && y_item_loc.isArray() &&
                x_item_loc.size() == y_item_loc.size(),
            RapidJSONUtils::getJsonParseErrorStr(
                array_item_loc.getValueRef(),
                "Item " + std::to_string(i) +
                    " in data array has mismatched types/sizes in the \"x\" & \"y\" "
                    "coords. They must be the same type & same length."));
        buildLineFromJSONObj<double>(x_item_loc, y_item_loc, _columnDataPtr->back());
      }
    } else {
      buildLineFromJSONObj<double>(x_loc, y_loc, _columnDataPtr->back());
    }
  }
}

template <>
QueryDataType TDataColumn<ArrayData2d<double>>::getColumnType() {
  return QueryDataType::LINE_DOUBLE;
}

template <typename T>
static int getNumVertsInLineColumn(TDataColumn<ArrayData2d<T>>* lineDataCol) {
  int numVerts = 0;

  std::vector<ArrayData2d<T>>* lineDataVec = lineDataCol->getColumnData().get();

  for (auto& lineData : (*lineDataVec)) {
    numVerts += lineData.numVerts();
  }

  return numVerts;
}

template <typename T>
static int setSequentialLineData(std::unique_ptr<char[]>& byteDataPtr,
                                 TDataColumn<ArrayData2d<T>>* lineDataCol,
                                 int numTotalVerts) {
  int dataSz = sizeof(T);

  // get x & y data
  int numBytes = numTotalVerts * dataSz * 2;
  int numBytesPerItem = dataSz * 2;

  // now cpy the column data into one big buffer, sequentially, and
  // buffer it all to the gpu via the VBO.
  // char byteData[numBytes];
  byteDataPtr.reset(new char[numBytes]);
  char* byteData = byteDataPtr.get();

  // float byteData[numBytes/sizeof(float)];
  // memset(byteData, 0x0, numBytes);
  // memset(&byteData[0], 0x0, numBytes);
  memset(byteData, 0x0, numBytes);

  int startIdx = 0;
  int bufSz;

  std::vector<ArrayData2d<T>>* lineDataVec = lineDataCol->getColumnData().get();
  // get x coords first
  for (auto& lineData : (*lineDataVec)) {
    bufSz = lineData.x_coords.size() * dataSz;
    memcpy(&byteData[startIdx], &lineData.x_coords[0], bufSz);
    startIdx += bufSz;
  }

  // now get y coords
  for (auto& lineData : (*lineDataVec)) {
    bufSz = lineData.y_coords.size() * dataSz;
    memcpy(&byteData[startIdx], &lineData.y_coords[0], bufSz);
    startIdx += bufSz;
  }

  return numBytesPerItem;
}

template <typename T>
static int setInterleavedLineData(std::unique_ptr<char[]>& byteDataPtr,
                                  TDataColumn<ArrayData2d<T>>* lineDataCol,
                                  int numTotalVerts) {
  int dataSz = sizeof(T);

  // get x & y data
  int numBytes = numTotalVerts * dataSz * 2;
  int numBytesPerItem = dataSz * 2;

  // now cpy the column data into one big buffer, sequentially, and
  // buffer it all to the gpu via the VBO.
  // char byteData[numBytes];
  byteDataPtr.reset(new char[numBytes]);
  char* byteData = byteDataPtr.get();

  // float byteData[numBytes/sizeof(float)];
  // memset(byteData, 0x0, numBytes);
  // memset(&byteData[0], 0x0, numBytes);
  memset(byteData, 0x0, numBytes);

  int startIdx = 0;

  std::vector<ArrayData2d<T>>* lineDataVec = lineDataCol->getColumnData().get();

  // get x/y coords in interleaved fashion
  for (auto& lineData : (*lineDataVec)) {
    for (size_t i = 0; i < lineData.numVerts(); ++i) {
      memcpy(&byteData[startIdx], &lineData.x_coords[i], dataSz);
      startIdx += dataSz;
      memcpy(&byteData[startIdx], &lineData.y_coords[i], dataSz);
      startIdx += dataSz;
    }
  }

  return numBytesPerItem;
}

template <typename T>
static int getNumLineSegmentsInLineColumn(TDataColumn<ArrayData2d<T>>* lineDataCol) {
  int numLineSegments = 0;

  std::vector<ArrayData2d<T>>* lineDataVec = lineDataCol->getColumnData().get();

  for (auto& lineData : (*lineDataVec)) {
    numLineSegments += lineData.numLineSegments();
  }

  return numLineSegments;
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
    const std::string& columnName,
    const JSONLocation& x_coord_loc,
    const JSONLocation& y_coord_loc,
    const JSONLocation& array_loc) {
  const auto x_item_loc = getCoordStartItem(x_coord_loc);
  const auto y_item_loc = getCoordStartItem(y_coord_loc);

  DataColumnUqPtr lineDataColumnPtr;
  if (x_item_loc.isDouble()) {
    RUNTIME_EX_ASSERT(y_item_loc.isDouble(),
                      RapidJSONUtils::getJsonParseErrorStr(
                          array_loc.getValueRef(),
                          "x and y coordinates of the array are different types."));

    lineDataColumnPtr.reset(new TDataColumn<ArrayData2d<double>>(
        columnName, array_loc, DataColumn::InitType::ROW_MAJOR));
    auto lineDataColumn =
        dynamic_cast<TDataColumn<ArrayData2d<double>>*>(lineDataColumnPtr.get());
    CHECK(lineDataColumn != nullptr);

    int numVerts = getNumVertsInLineColumn(lineDataColumn);
    int numLineSegments = getNumLineSegmentsInLineColumn(lineDataColumn);

    return std::make_tuple(std::move(lineDataColumnPtr), numVerts, numLineSegments);
  } else {
    THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
        x_item_loc.getValueRef(),
        "Cannot create line data. The JSON data type for the coordinates is not "
        "supported."));
  }
  return std::make_tuple(nullptr, -1, -1);
}

std::string LineDataTable::defaultLineDataColumnName = "__linedata__";

LineDataTable::LineDataTable(const QueryRendererContextShPtr& ctx,
                             const std::string& name,
                             const JSONLocation& json_loc,
                             QueryDataTableType type,
                             bool buildIdColumn,
                             DataTable::VboType vboType)
    : BaseQueryLineDataTable(type)
    , BaseQueryDataTableJSON(ctx, name, json_loc)
    , _vboType(vboType)
    , _numRows(0)
    , _numVerts(0)
    , _numLineSegments(0) {
  _buildLineDataFromJSONObj(json_loc, buildIdColumn);
  _initGpuResources(ctx->getRootGpuCache());
}

LineDataTable::~LineDataTable() {}

bool LineDataTable::hasData() const {
  // NOTE: only checking the vbo here because that's needed to
  // draw anything. No need to check the ssbo here.
  for (auto& item : _perGpuData) {
    if (item.second.vbo && item.second.vbo->numVertices()) {
      return true;
    }
  }
  return false;
}

bool LineDataTable::hasAttribute(const std::string& attrName) const {
  if (attrName == xcoordName || attrName == ycoordName) {
    return true;
  } else {
    const auto& nameLookup = _columns.get<DataColumn::ColumnName>();
    return (nameLookup.find(attrName) != nameLookup.end());
  }
}

std::set<std::string> LineDataTable::getAllAttrNames() const {
  std::set<std::string> rtn = {xcoordName, ycoordName};
  for (auto& column : _columns) {
    rtn.insert(column->columnName);
  }
  return rtn;
}

QueryBufferWkPtr LineDataTable::getAttributeDataBuffer(const GpuId& gpuId,
                                                       const std::string& attrName) {
  auto itr = _perGpuData.find(gpuId);

  RUNTIME_EX_ASSERT(
      itr != _perGpuData.end(),
      createJSONRefError("Cannot get buffer for gpu " + std::to_string(gpuId) +
                         ". Used gpus: " + to_string(getUsedGpuIds())));

  _initBuffers(itr->second);

  if (itr->second.vbo->hasAttribute(attrName)) {
    return itr->second.vbo;
  } else if (itr->second.ssbo->hasAttribute(attrName)) {
    return itr->second.ssbo;
  } else {
    THROW_RUNTIME_EX(createJSONRefError("Cannot get buffer for \"" + attrName +
                                        "\". The attribute does not exist."));
  }

  return QueryBufferWkPtr();
}

std::map<GpuId, QueryBufferWkPtr> LineDataTable::getAttributeDataBuffers(
    const std::string& attrName) {
  std::map<GpuId, QueryBufferWkPtr> rtn;
  std::map<GpuId, QueryBufferWkPtr>::iterator insertedItr;
  std::pair<GLBufferLayoutShPtr, std::pair<std::unique_ptr<char[]>, size_t>> vboData;

  for (auto& itr : _perGpuData) {
    _initBuffers(itr.second);

    if (itr.second.vbo->hasAttribute(attrName)) {
      insertedItr = rtn.insert({itr.first, itr.second.vbo}).first;
    } else if (itr.second.ssbo->hasAttribute(attrName)) {
      insertedItr = rtn.insert({itr.first, itr.second.ssbo}).first;
    } else {
      THROW_RUNTIME_EX(createJSONRefError("Cannot get buffer for \"" + attrName +
                                          "\". The attribute does not exist."));
    }

    CHECK(!rtn.begin()->second.expired() && !insertedItr->second.expired() &&
          rtn.begin()->second.lock()->getGLResourceType() ==
              insertedItr->second.lock()->getGLResourceType());
  }

  return rtn;
}

SQLTypeInfo LineDataTable::getAttributeTypeInfo(const std::string& attrName) const {
  return QueryDataLayout::render_type_to_sql_type(getAttributeGLType(attrName));
}

QueryDataType LineDataTable::getAttributeType(const std::string& attrName) const {
  return convertToQueryDataType(getAttributeGLType(attrName));
}

GLBufferAttrType LineDataTable::getAttributeGLType(const std::string& attrName) const {
  // all buffers should have the same set of attributes, so only need to check the first
  // one.
  auto itr = _perGpuData.begin();
  CHECK(itr != _perGpuData.end());

  _initBuffers(itr->second);

  GLBufferAttrType attrType;
  if (itr->second.vbo->hasAttribute(attrName)) {
    attrType = itr->second.vbo->getAttributeType(attrName);
  } else if (itr->second.ssbo->hasAttribute(attrName)) {
    attrType = itr->second.ssbo->getAttributeType(attrName);
  } else {
    THROW_RUNTIME_EX(createJSONRefError("Cannot get type for \"" + attrName +
                                        "\". The attribute does not exist."));
  }

  return attrType;
}

GLBufferLayoutShPtr LineDataTable::getAttributeGLDataLayout(const std::string& attrName) {
  // all buffers should have the same set of attributes, so only need to check the first
  // one.
  auto itr = _perGpuData.begin();
  CHECK(itr != _perGpuData.end());

  _initBuffers(itr->second);

  GLBufferLayoutShPtr rtnlayout;
  if (itr->second.vbo->hasAttribute(attrName)) {
    auto glbuffer = itr->second.vbo->getGLVertexBufferPtr();
    rtnlayout = glbuffer->getBufferLayoutAtIndex(0);
  } else if (itr->second.ssbo->hasAttribute(attrName)) {
    auto glbuffer = itr->second.ssbo->getGLShaderStorageBufferPtr();
    rtnlayout = glbuffer->getBufferLayoutAtIndex(0);
  } else {
    THROW_RUNTIME_EX(
        createJSONRefError("Attribute \"" + attrName + "\" does not exist in table."));
  }

  return rtnlayout;
}

DataColumnShPtr LineDataTable::getColumn(const std::string& columnName) {
  RUNTIME_EX_ASSERT(
      columnName != xcoordName && columnName != ycoordName,
      createJSONRefError("\"" + columnName +
                         "\" is embedded in a special column specific to the line "
                         "and is not supported for external use yet."));

  ColumnMap_by_name& nameLookup = _columns.get<DataColumn::ColumnName>();

  ColumnMap_by_name::iterator itr;
  RUNTIME_EX_ASSERT((itr = nameLookup.find(columnName)) != nameLookup.end(),
                    createJSONRefError("Cannot get column data for \"" + columnName +
                                       "\". The column does not exist."));

  return *itr;
}

void LineDataTable::_updateFromJSONObj(const JSONLocation& json_loc, const bool force) {
  CHECK(false) << "LineDataTable::_updateFromJSONObj() has yet to be implemented.";
}

void LineDataTable::_buildLineRowsFromJSONObj(const JSONLocation& json_loc) {
  // NOTE: obj has already been verified to be an array and have at least 1 item

  const auto item_loc = json_loc[0];
  RUNTIME_EX_ASSERT(item_loc.isObject(),
                    RapidJSONUtils::getJsonParseErrorStr(
                        _ctx->getRenderSession(),
                        item_loc.getValueRef(),
                        "every row of JSON line data must be defined as an object."));

  const auto x_loc = validateCoordinate(item_loc, xcoordName);
  const auto y_loc = validateCoordinate(item_loc, ycoordName);

  auto dataTuple = createLineDataColumnFromRowMajorObj(
      defaultLineDataColumnName, x_loc, y_loc, json_loc);
  _columns.push_back(std::move(std::get<0>(dataTuple)));
  _numVerts = std::get<1>(dataTuple);
  _numLineSegments = std::get<2>(dataTuple);

  // init all non-coord columns
  for (const auto& colName : item_loc.getMemberNames()) {
    if (colName == xcoordName || colName == ycoordName) {
      continue;
    }

    const auto col_loc = item_loc[colName];
    // TODO: Support strings? bools? Anything else?
    if (col_loc.isNumber()) {
      _columns.push_back(
          DataTable::createDataColumnFromRowMajorObj(colName, col_loc, json_loc));
    } else if (col_loc.isString()) {
      RUNTIME_EX_ASSERT(ColorRGBA::isColorString(col_loc.getString()),
                        RapidJSONUtils::getJsonParseErrorStr(
                            _ctx->getRenderSession(),
                            col_loc.getValueRef(),
                            "Unsupported string for line data column \"" + colName +
                                "\". Only color strings are currently supported."));
      _columns.push_back(
          DataTable::createColorDataColumnFromRowMajorObj(colName, col_loc, json_loc));
    } else {
      THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
          _ctx->getRenderSession(),
          col_loc.getValueRef(),
          "Unsupported type for line data column \"" + std::string(colName) + "\""));
    }
  }
}

void LineDataTable::_buildLineDataFromJSONObj(const JSONLocation& json_loc,
                                              bool buildIdColumn) {
  RUNTIME_EX_ASSERT(json_loc.isObject(),
                    RapidJSONUtils::getJsonParseErrorStr(
                        _ctx->getRenderSession(),
                        json_loc.getValueRef(),
                        "data must be an object. Cannot build data table from JSON."));

  const auto format_loc = json_loc.getMember(JSONSchema_v1::Data::kFormatProp);
  RUNTIME_EX_ASSERT(
      format_loc.isValid() && format_loc.isObject(),
      RapidJSONUtils::getJsonParseErrorStr(
          _ctx->getRenderSession(),
          (format_loc.isValid() ? format_loc.getValueRef() : json_loc.getValueRef()),
          "Line data must have a \"" + std::string(JSONSchema_v1::Data::kFormatProp) +
              "\" object property"));

  const auto type_loc = format_loc.getMember(JSONSchema_v1::Data::kTypeProp);
  RUNTIME_EX_ASSERT(
      type_loc.isValid() && type_loc.isString() &&
          type_loc.getString() == std::string("lines"),
      RapidJSONUtils::getJsonParseErrorStr(
          _ctx->getRenderSession(),
          type_loc.isValid() ? type_loc.getValueRef() : json_loc.getValueRef(),
          "Line data \"" + std::string(JSONSchema_v1::Data::kFormatProp) +
              "\" object property must contain a \"" +
              std::string(JSONSchema_v1::Data::kTypeProp) +
              "\" string field with value \"lines\""));

  const auto values_loc = json_loc.getMember(JSONSchema_v1::Data::kValuesProp);
  if (values_loc.isValid()) {
    RUNTIME_EX_ASSERT(values_loc.isArray(),
                      RapidJSONUtils::getJsonParseErrorStr(
                          _ctx->getRenderSession(),
                          values_loc.getValueRef(),
                          "\"" + std::string(JSONSchema_v1::Data::kValuesProp) +
                              "\" property in the json must be an array."));

    // row format in an array

    // TODO(croot) - should we just log a warning if no data is supplied instead?
    RUNTIME_EX_ASSERT(
        values_loc.size() > 0,
        RapidJSONUtils::getJsonParseErrorStr(_ctx->getRenderSession(),
                                             values_loc.getValueRef(),
                                             "there is no line data defined."));

    _buildLineRowsFromJSONObj(values_loc);

  } else {
    THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
        _ctx->getRenderSession(),
        json_loc.getValueRef(),
        "JSON data object must contain a \"values\" property."));
  }

  // TODO(croot) - throw a warning instead if no data?
  RUNTIME_EX_ASSERT(_columns.size(),
                    RapidJSONUtils::getJsonParseErrorStr(
                        _ctx->getRenderSession(),
                        json_loc.getValueRef(),
                        "there are no columns in the line data table."));
  _numRows = (*_columns.begin())->size();

  if (buildIdColumn) {
    TDataColumn<unsigned int>* idColumn =
        new TDataColumn<unsigned int>(DataTable::defaultIdColumnName, _numRows);

    for (int i = 0; i < _numRows; ++i) {
      (*idColumn)[i] = i;
    }

    _columns.push_back(DataColumnUqPtr(idColumn));
  }
}

DataColumnShPtr LineDataTable::_getLineDataColumn() const {
  const auto& nameLookup = _columns.get<DataColumn::ColumnName>();
  auto lineitr = nameLookup.find(defaultLineDataColumnName);
  CHECK(lineitr != nameLookup.end());

  return *lineitr;
}

void LineDataTable::_initBuffers(BaseQueryLineDataTable::PerGpuData& gpuData) const {
  if (gpuData.vbo == nullptr) {
    const auto& qrmGpuData = gpuData.getRootPerGpuData();
    ::GfxDriver::DeviceContext::ContextGuard ctx_guard(&qrmGpuData.getDeviceContext(),
                                                       false);
    auto& rsrcMgr = qrmGpuData.getResourceManager();

    // TODO(adb): flag whether or not to use index buffer
    auto vboData = _createVBOData();
    gpuData.vbo = std::make_shared<QueryVertexBuffer>(rsrcMgr);
    gpuData.vbo->create(std::get<1>(vboData).get(),
                        _numVerts * std::get<2>(vboData),
                        std::get<0>(vboData));

    auto ssboData = _createSSBOData();
    gpuData.ssbo = std::make_shared<QueryShaderStorageBuffer>(rsrcMgr);
    gpuData.ssbo->create(std::get<1>(ssboData).get(),
                         _numRows * std::get<2>(ssboData),
                         std::get<0>(ssboData));

    auto iboData = _createIBOData();
    gpuData.ibo = std::make_shared<QueryIndexBuffer>(rsrcMgr, iboData);

    auto lineVertexData = _createLineVertexData();
    gpuData.indvbo = std::make_shared<QueryIndirectVbo>(rsrcMgr, lineVertexData);

    auto lineIndexData = _createLineIndexData();
    gpuData.indibo = std::make_shared<QueryIndirectIbo>(rsrcMgr, lineIndexData);
  }
}

std::tuple<GLBufferLayoutShPtr, std::unique_ptr<char[]>, size_t>
LineDataTable::_createVBOData() const {
  GLBufferLayoutShPtr vboLayoutPtr;
  QueryVertexBufferShPtr vbo;

  auto lineDataColumn = _getLineDataColumn();

  switch (_vboType) {
    case DataTable::VboType::SEQUENTIAL: {
      vboLayoutPtr = std::make_shared<GLSequentialBufferLayout>();
      auto vboLayout = dynamic_cast<GLSequentialBufferLayout*>(vboLayoutPtr.get());

      // build up the layout of the vertex buffer

      // TODO(croot): We need to add per-vertex attributes here if we
      // support them ever, like fill/stroke color defined per vertex,
      // or varying stroke widths

      int numBytesPerItem = 0;

      std::unique_ptr<char[]> byteDataPtr;

      switch (lineDataColumn->getColumnType()) {
        case QueryDataType::LINE_DOUBLE: {
          vboLayout->addAttribute(xcoordName, GLBufferAttrType::DOUBLE);
          vboLayout->addAttribute(ycoordName, GLBufferAttrType::DOUBLE);

          auto tLineDataColumn =
              dynamic_cast<TDataColumn<ArrayData2d<double>>*>(lineDataColumn.get());
          numBytesPerItem =
              setSequentialLineData<double>(byteDataPtr, tLineDataColumn, _numVerts);
        } break;
        default:
          THROW_RUNTIME_EX(createJSONRefError(
              "Column type " + to_string(lineDataColumn->getColumnType()) +
              " is not supported. Cannot build vertex buffer."));
          break;
      }

      return std::make_tuple(vboLayoutPtr, std::move(byteDataPtr), numBytesPerItem);

    } break;

    case DataTable::VboType::INTERLEAVED: {
      vboLayoutPtr = std::make_shared<GLInterleavedBufferLayout>();
      auto vboLayout = dynamic_cast<GLInterleavedBufferLayout*>(vboLayoutPtr.get());

      // build up the layout of the vertex buffer

      // TODO(croot): We need to add per-vertex attributes here if we
      // support them ever, like fill/stroke color defined per vertex,
      // or varying stroke widths

      int numBytesPerItem = 0;

      std::unique_ptr<char[]> byteDataPtr;

      switch (lineDataColumn->getColumnType()) {
        case QueryDataType::LINE_DOUBLE: {
          vboLayout->addAttribute(xcoordName, GLBufferAttrType::DOUBLE);
          vboLayout->addAttribute(ycoordName, GLBufferAttrType::DOUBLE);

          auto tLineDataColumn =
              dynamic_cast<TDataColumn<ArrayData2d<double>>*>(lineDataColumn.get());
          numBytesPerItem =
              setInterleavedLineData<double>(byteDataPtr, tLineDataColumn, _numVerts);
        } break;
        default:
          THROW_RUNTIME_EX(createJSONRefError(
              "Column type " + to_string(lineDataColumn->getColumnType()) +
              " is not supported. Cannot build vertex buffer."));
          break;
      }

      return std::make_tuple(vboLayoutPtr, std::move(byteDataPtr), numBytesPerItem);

    } break;
    default:
      THROW_RUNTIME_EX(
          createJSONRefError("Layout type " + std::to_string(static_cast<int>(_vboType)) +
                             " is not supported. Cannot build vertex buffer."));
      break;
  }

  return std::make_tuple(nullptr, nullptr, 0);
}

std::tuple<GLShaderBlockLayoutShPtr, std::unique_ptr<char[]>, size_t>
LineDataTable::_createSSBOData() const {
  GLShaderBlockLayoutShPtr blockLayoutPtr = std::make_shared<GLShaderBlockLayout>(
      GLBufferType::SHADER_STORAGE_BUFFER, ShaderBlockLayoutType::STD430);

  ColumnMap::iterator itr;

  // don't include the linedata column
  std::vector<std::pair<TypelessColumnData, int>> columnData(_columns.size() - 1);

  int idx = 0;
  blockLayoutPtr->beginAddingAttrs();
  for (itr = _columns.begin(); itr != _columns.end(); ++itr) {
    if ((*itr)->columnName == defaultLineDataColumnName) {
      continue;
    }

    switch ((*itr)->getColumnType()) {
      case QueryDataType::UINT:
        blockLayoutPtr->addAttribute<unsigned int>((*itr)->columnName);
        break;
      case QueryDataType::INT:
        blockLayoutPtr->addAttribute<int>((*itr)->columnName);
        break;
      case QueryDataType::FLOAT:
        blockLayoutPtr->addAttribute<float>((*itr)->columnName);
        break;
      case QueryDataType::DOUBLE:
        blockLayoutPtr->addAttribute<double>((*itr)->columnName);
        break;
      case QueryDataType::COLOR:
        blockLayoutPtr->addAttribute<float, 4>((*itr)->columnName);
        break;
      default:
        THROW_RUNTIME_EX(createJSONRefError(
            "Column type " + to_string((*itr)->getColumnType()) + " for \"" +
            (*itr)->columnName + "\" is not supported. Cannot build vertex buffer."));
        break;
    }

    columnData[idx] =
        std::make_pair((*itr)->getTypelessColumnData(),
                       blockLayoutPtr->getAttributeByteOffset((*itr)->columnName));

    idx++;
  }
  blockLayoutPtr->endAddingAttrs();

  // now cpy the column data into one big buffer, interleaving the data, and
  // buffer it all to the gpu via the VBO.
  // char byteData[numBytes];
  size_t bytesInBlock = blockLayoutPtr->getNumBytesInBlock();
  size_t numBytes = bytesInBlock * _numRows;

  std::unique_ptr<char[]> byteDataPtr(new char[numBytes]);
  char* byteData = byteDataPtr.get();
  memset(byteData, 0x0, numBytes);

  int startIdx = 0;
  int offset = 0;
  int bytesPerItem;
  for (int i = 0; i < _numRows; ++i) {
    for (size_t j = 0; j < columnData.size(); ++j) {
      bytesPerItem = columnData[j].first.numBytesPerItem;
      offset = columnData[j].second;
      memcpy(&byteData[startIdx + offset],
             static_cast<char*>(columnData[j].first.data) + (i * bytesPerItem),
             bytesPerItem);
    }
    startIdx += bytesInBlock;
  }

  return std::make_tuple(blockLayoutPtr, std::move(byteDataPtr), bytesInBlock);
}

std::vector<unsigned int> LineDataTable::_createIBOData() const {
  std::vector<unsigned int> combined_idxs;
  auto lineDataColumn = _getLineDataColumn();
  switch (lineDataColumn->getColumnType()) {
    case QueryDataType::LINE_DOUBLE: {
      auto tLineDataColumn =
          dynamic_cast<TDataColumn<ArrayData2d<double>>*>(lineDataColumn.get());

      CHECK(_numLineSegments);
      combined_idxs.reserve(_numVerts + 2 * _numRows);

      std::vector<ArrayData2d<double>>* lineDataVec =
          tLineDataColumn->getColumnData().get();

      for (auto& lineData : (*lineDataVec)) {
        const auto indices = lineData.getLineIndices();
        for (size_t i = 0; i < indices.size(); ++i) {
          combined_idxs.push_back(indices[i]);
        }
      }
    } break;
    default:
      THROW_RUNTIME_EX(
          createJSONRefError("Column type " + to_string(lineDataColumn->getColumnType()) +
                             " is not supported. Cannot build index buffer."));
      break;
  }

  return combined_idxs;
}

std::vector<IndirectDrawVertexData> LineDataTable::_createLineVertexData() const {
  std::vector<IndirectDrawVertexData> vertexData;
  auto lineDataColumn = _getLineDataColumn();

  switch (lineDataColumn->getColumnType()) {
    case QueryDataType::LINE_DOUBLE: {
      auto tLineDataColumn =
          dynamic_cast<TDataColumn<ArrayData2d<double>>*>(lineDataColumn.get());

      vertexData.reserve(_numRows);
      std::vector<ArrayData2d<double>>* lineDataVec =
          tLineDataColumn->getColumnData().get();

      // unsigned int vertex_count = 0;
      for (auto& lineData : (*lineDataVec)) {
        vertexData.emplace_back(lineData.numVerts());
        // vertex_count += lineData.numVerts();
      }
    } break;
    default:
      THROW_RUNTIME_EX(
          createJSONRefError("Column type " + to_string(lineDataColumn->getColumnType()) +
                             " is not supported. Cannot build vertex buffer."));
  }

  return vertexData;
}

std::vector<IndirectDrawIndexData> LineDataTable::_createLineIndexData() const {
  std::vector<IndirectDrawIndexData> indexData;
  auto lineDataColumn = _getLineDataColumn();

  switch (lineDataColumn->getColumnType()) {
    case QueryDataType::LINE_DOUBLE: {
      auto tLineDataColumn =
          dynamic_cast<TDataColumn<ArrayData2d<double>>*>(lineDataColumn.get());

      indexData.reserve(_numRows);
      std::vector<ArrayData2d<double>>* lineDataVec =
          tLineDataColumn->getColumnData().get();

      unsigned int vertex_count = 0;
      unsigned int index_count = 0;
      for (auto& lineData : (*lineDataVec)) {
        indexData.emplace_back(lineData.numVerts() + 2, index_count, vertex_count);
        vertex_count += lineData.numVerts();
        index_count += lineData.numVerts() + 2;
      }
    } break;
    default:
      THROW_RUNTIME_EX(
          createJSONRefError("Column type " + to_string(lineDataColumn->getColumnType()) +
                             " is not supported. Cannot build index buffer."));
      break;
  }

  return indexData;
}

bool LineDataTable::_initGpuResources(const RootCache& qrmGpuCache) {
  BaseQueryLineDataTable::_initGpuResourcesFromBuffers(qrmGpuCache,
                                                       /*use_index_buffer=*/true);
  return false;  // data was not updated here, so returning false
}

};  // namespace QueryRenderer
