#include "QueryLineDataTable.h"
#include "../QueryDataLayout.h"
#include "../QueryRendererContext.h"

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
  RUNTIME_EX_ASSERT(itr != _perGpuData.end(),
                    _printInfo(true) + ": Cannot find gpu id: " + std::to_string(gpuId) +
                        " in per-gpu resources.");

  return (itr->second.vbo ? itr->second.vbo->getGLVertexBufferPtr() : nullptr);
}

GLIndexBufferWkPtr BaseQueryLineDataTable::getGLIndexBuffer(const GpuId& gpuId) const {
  auto itr = _perGpuData.find(gpuId);
  RUNTIME_EX_ASSERT(itr != _perGpuData.end(),
                    _printInfo(true) + ": Cannot find gpu id: " + std::to_string(gpuId) +
                        " in per-gpu resources.");

  return (itr->second.ibo ? itr->second.ibo->getGLIndexBufferPtr() : nullptr);
}

GLShaderStorageBufferWkPtr BaseQueryLineDataTable::getGLShaderStorageBuffer(
    const GpuId& gpuId) const {
  auto itr = _perGpuData.find(gpuId);
  RUNTIME_EX_ASSERT(itr != _perGpuData.end(),
                    _printInfo(true) + ": Cannot find gpu id: " + std::to_string(gpuId) +
                        " in per-gpu resources.");

  return (itr->second.ssbo ? itr->second.ssbo->getGLShaderStorageBufferPtr() : nullptr);
}

GLIndirectDrawVertexBufferWkPtr BaseQueryLineDataTable::getGLIndirectDrawVertexBuffer(
    const GpuId& gpuId) const {
  auto itr = _perGpuData.find(gpuId);
  RUNTIME_EX_ASSERT(itr != _perGpuData.end(),
                    _printInfo(true) + ": Cannot find gpu id: " + std::to_string(gpuId) +
                        " in per-gpu resources.");

  return (itr->second.indvbo ? itr->second.indvbo->getGLIndirectVboPtr() : nullptr);
}

GLIndirectDrawIndexBufferWkPtr BaseQueryLineDataTable::getGLIndirectDrawIndexBuffer(
    const GpuId& gpuId) const {
  auto itr = _perGpuData.find(gpuId);
  RUNTIME_EX_ASSERT(itr != _perGpuData.end(),
                    _printInfo(true) + ": Cannot find gpu id: " + std::to_string(gpuId) +
                        " in per-gpu resources.");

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
  RUNTIME_EX_ASSERT(itr != _perGpuData.end(),
                    _printInfo(true) + ": Cannot find gpu id: " + std::to_string(gpuId) +
                        " in per-gpu resources.");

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
  RUNTIME_EX_ASSERT(itr != _perGpuData.end(),
                    _printInfo(true) + ": Cannot find gpu id: " + std::to_string(gpuId) +
                        " in per-gpu resources.");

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

std::string BaseQueryLineDataTable::_printInfo(bool useClassSuffix) const {
  std::ostringstream oss;

  auto usedGpus = getUsedGpuIds();

  if (!usedGpus.empty()) {
    auto end = usedGpus.end()--;
    std::copy(usedGpus.begin(), end, std::ostream_iterator<GpuId>(oss, ","));

    oss << *end;
  }

  std::string rtn = BaseQueryDataTable::_printInfo() + ", usedGpus: [" + oss.str() + "]";

  if (useClassSuffix) {
    rtn = "BaseQueryLineDataTable(" + rtn + ")";
  }

  return rtn;
}

void BaseQueryLineDataTable::_initGpuResourcesFromBuffers(
    const RootCacheShPtr& qrmGpuCache,
    bool use_index_buffer,
    const std::string& vega_data_table_name) {
  // TODO(croot): collapse this function into a parent class as it is nearly identical
  // to BaseQueryPolyDataTable::_initGpuResourcesFromBuffers()

  std::vector<GpuId> unusedGpus;
  switch (getType()) {
    case QueryDataTableType::EMBEDDED:
    case QueryDataTableType::URL: {
      // forcing these tables to always be on the first gpu
      auto itr = qrmGpuCache->perGpuData->begin();
      if (_perGpuData.find((*itr)->gpuId) == _perGpuData.end()) {
        _perGpuData.emplace(std::piecewise_construct,
                            std::forward_as_tuple((*itr)->gpuId),
                            std::forward_as_tuple(*itr));
      }

      for (++itr; itr != qrmGpuCache->perGpuData->end(); ++itr) {
        unusedGpus.push_back((*itr)->gpuId);
      }

    } break;
    case QueryDataTableType::SQLQUERY: {
      RUNTIME_EX_ASSERT(vega_data_table_name.size() > 0,
                        _printInfo(true) +
                            "Unable to find name for line data table when attempting to "
                            "initialize from buffers.");
      for (const auto& item : *(qrmGpuCache->perGpuData)) {
        auto itr = item->_tmpLineBufferWkPtrMap.find(vega_data_table_name);
        if (itr != item->_tmpLineBufferWkPtrMap.end()) {
          auto rtn = _perGpuData.emplace(std::piecewise_construct,
                                         std::forward_as_tuple(item->gpuId),
                                         std::forward_as_tuple(item));

          auto tmpDataPtrs = itr->second;

          auto queryResultVertexBufferShPtr = tmpDataPtrs.verts.lock();
          if (queryResultVertexBufferShPtr) {
            rtn.first->second.vbo = queryResultVertexBufferShPtr;
          }

          auto queryResultShaderStorageBufferShPtr = tmpDataPtrs.perRowData.lock();
          if (queryResultShaderStorageBufferShPtr) {
            rtn.first->second.ssbo = queryResultShaderStorageBufferShPtr;
          }

          auto queryResultIndirectVboShPtr = tmpDataPtrs.indirectVertexStruct.lock();
          if (queryResultIndirectVboShPtr) {
            rtn.first->second.indvbo = queryResultIndirectVboShPtr;
          }

          if (use_index_buffer) {
            auto queryResultIndexBufferShPtr = tmpDataPtrs.indices.lock();
            if (queryResultIndexBufferShPtr) {
              rtn.first->second.ibo = queryResultIndexBufferShPtr;
            }

            auto queryResultIndirectIboShPtr = tmpDataPtrs.indirectIndexStruct.lock();
            if (queryResultIndirectIboShPtr) {
              rtn.first->second.indibo = queryResultIndirectIboShPtr;
            }
          }
        } else {
          unusedGpus.push_back(item->gpuId);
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
    const rapidjson::Value& data_obj_value) {
  auto dataObj = data_obj_value.GetObject();
  auto itr1 = dataObj.FindMember("format");
  if (itr1 == dataObj.MemberEnd() || itr1->value.IsString()) {
    // no "format" or it's a string means in-situ
    return ::QueryRenderer::QueryDataLayout::LayoutType::INTERLEAVED;
  }
  auto formatObj = itr1->value.GetObject();
  auto itr2 = formatObj.FindMember("layout");
  if (itr2 != formatObj.MemberEnd()) {
    if (itr2->value.GetString() == std::string("sequential")) {
      return ::QueryRenderer::QueryDataLayout::LayoutType::SEQUENTIAL;
    }
  }
  return ::QueryRenderer::QueryDataLayout::LayoutType::INTERLEAVED;
}

SqlQueryLineJSONParser::LineVertexQueryTargetInfo
SqlQueryLineJSONParser::SetVertexQueryTargets(
    const rapidjson::Value& data_obj_value,
    const QueryColumnInfoMap& query_column_info_map) {
  std::unordered_map<unsigned int,
                     ::QueryRenderer::SqlQueryLineJSONParser::LineVertexColumnInfo>
      vertex_target_map;
  // Separate query targets by rendering buffer
  std::vector<unsigned int> primary_vertex_query_indices;
  std::vector<unsigned int> secondary_vertex_query_indices;

  auto vertex_layout = SetVertexLayout(data_obj_value);

  auto GetIndexForTargetColumn = [&](const std::string col_name) {
    auto query_col_info_map_itr = query_column_info_map.find(col_name);
    if (query_col_info_map_itr == query_column_info_map.end()) {
      THROW_RUNTIME_EX("Can not find vertex column with name \"" + col_name +
                       "\" in the query column name map. All vertex columns must be "
                       "included in the SQL query for "
                       "line rendering.");
    }
    return query_col_info_map_itr->second.first;
  };

  auto GetVertexInfoForColumn = [&](const rapidjson::Value& val) {
    if (val.IsString()) {
      return ::QueryRenderer::SqlQueryLineJSONParser::LineVertexColumnInfo(
          {val.GetString(),
           static_cast<int>(GetIndexForTargetColumn(val.GetString())),
           /*is_reference=*/false});
    } else if (val.IsObject()) {
      auto itr = val.FindMember("from");
      if (itr == val.MemberEnd()) {
        THROW_RUNTIME_EX(
            "Vertex coordinate reference object must contain a \"from\" member and it "
            "must be a string.");
      }
      std::string referenced_col = itr->value.GetString();
      return ::QueryRenderer::SqlQueryLineJSONParser::LineVertexColumnInfo(
          {referenced_col,
           static_cast<int>(GetIndexForTargetColumn(referenced_col)),
           /*is_reference=*/true});
    } else {
      // Note that this check should never be tripped, since both coordinate arrays are
      // checked and validated in SqlQueryLineDataTable
      CHECK(false) << "Error: Unsupported array member type.";
    }
    return ::QueryRenderer::SqlQueryLineJSONParser::LineVertexColumnInfo();
  };

  auto dataObj = data_obj_value.GetObject();
  auto itr = dataObj.FindMember("format");

  // short form?
  if (itr->value.IsString() ||
      (itr->value.IsObject() &&
       itr->value.FindMember("coords") != itr->value.MemberEnd() &&
       itr->value.FindMember("coords")->value.IsString())) {
    // "format" is "lines", or "coords" is a simple string
    // @TODO DEPRECATE SUPPORT FOR COORDS SIMPLE STRING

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
    THROW_RUNTIME_EX("Short-form Line Render only supports LINESTRING");
  }

  auto coordsObj = itr->value.FindMember("coords")->value.GetObject();

  auto x_itr = coordsObj.FindMember("x");
  auto y_itr = coordsObj.FindMember("y");

  const auto x_arr = x_itr->value.GetArray();
  const auto y_arr = y_itr->value.GetArray();

  for (auto x_arr_itr = x_arr.Begin(), y_arr_itr = y_arr.Begin();
       x_arr_itr != x_arr.End() || y_arr_itr != y_arr.End();
       x_arr_itr++, y_arr_itr++) {
    auto x_col_obj = GetVertexInfoForColumn(*x_arr_itr);
    auto y_col_obj = GetVertexInfoForColumn(*y_arr_itr);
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
      THROW_RUNTIME_EX("The x and y vertex column entries cannot both be references.");
    } else {
      // TODO(adb): we could probably remove this limitation. Is there a use case?
      if (x_col_obj.name != y_col_obj.name) {
        THROW_RUNTIME_EX(
            "A referencing column must be in the same position in the coordinates array "
            "as the column it references. "
            "The x column \"" +
            x_col_obj.name + "\" does not match the y column \"" + y_col_obj.name +
            "\".");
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

bool SqlQueryLineJSONParser::ShouldAttemptInSituRender(
    const rapidjson::Value& data_obj_value) {
  auto dataObj = data_obj_value.GetObject();
  auto itr1 = dataObj.FindMember("format");
  if (itr1 == dataObj.MemberEnd()) {
    // no "format"
    return false;
  }
  if (itr1->value.IsString()) {
    // no need to check string value or we wouldn't be here
    // short-form Vega for LINESTRING only
    return true;
  }
  auto formatObj = itr1->value.GetObject();
  auto itr2 = formatObj.FindMember("coords");
  if (itr2 == formatObj.MemberEnd()) {
    // no "coords"
    return true;
  } else if (itr2->value.IsString()) {
    // @TODO DEPRECATE SUPPORT FOR COORDS SIMPLE STRING
    return true;
  }
  // @TODO support in-situ render for long-form Vega coords mapping
  return false;
}

SqlQueryLineDataTableJSON::SqlQueryLineDataTableJSON(const QueryRendererContextShPtr& ctx,
                                                     const std::string& name,
                                                     const rapidjson::Value& obj,
                                                     const rapidjson::Pointer& objPath)
    : BaseQueryLineDataTable(QueryDataTableType::SQLQUERY)
    , BaseQueryDataTableSQLJSON(ctx, name, obj, objPath, RenderQuerySpecialtyType::LINES)
    , _justInitialized(false) {
  _updateFromJSONObj(obj, objPath);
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
  auto itr = _perGpuData.begin();
  if (itr == _perGpuData.end()) {
    return false;
  }

  const auto vbolayout = getVboQueryDataLayout();
  const auto ssbolayout = getSsboQueryDataLayout();
  CHECK(vbolayout);
  CHECK(ssbolayout);
  CHECK(!itr->second.vbo || itr->second.vbo->hasBufferLayout(vbolayout));
  CHECK(!itr->second.ssbo || itr->second.ssbo->hasBufferLayout(ssbolayout));
  return (vbolayout->hasAttribute(attrName)
              ? true
              : (ssbolayout->hasAttribute(attrName) ? true : false));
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

  RUNTIME_EX_ASSERT(itr != _perGpuData.end(),
                    _printInfo(true) + ": Cannot get attribute data buffer for gpu " +
                        std::to_string(gpuId));

  const auto vbolayout = getVboQueryDataLayout();
  const auto ssbolayout = getSsboQueryDataLayout();
  CHECK(vbolayout);
  CHECK(ssbolayout);
  if (itr->second.vbo && itr->second.vbo->hasAttribute(attrName, vbolayout)) {
    return itr->second.vbo;
  } else if (itr->second.ssbo && itr->second.ssbo->hasAttribute(attrName, ssbolayout)) {
    return itr->second.ssbo;
  } else {
    THROW_RUNTIME_EX(_printInfo(true) + " getAttributeDataBuffer(): attribute \"" +
                     attrName + "\" does not exist.");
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
        RUNTIME_EX_ASSERT(!itr.second.ssbo,
                          _printInfo(true) + " getAttributeDataBuffer(): attribute \"" +
                              attrName + "\" does not exist in the line data.");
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
    return vbolayout->getAttrSQLTypeInfo(attrName);
  }

  if (ssbolayout && ssbolayout->hasAttribute(attrName)) {
    return ssbolayout->getAttrSQLTypeInfo(attrName);
  }

  RUNTIME_EX_ASSERT(vbolayout || ssbolayout,
                    _printInfo(true) + ": Cannot get the layout for attribute \"" +
                        attrName + "\". The line vega data table has no data.");
  THROW_RUNTIME_EX(_printInfo(true) + " attribute \"" + attrName +
                   "\" does not exist in the line data.");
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

  RUNTIME_EX_ASSERT(vbolayout || ssbolayout,
                    _printInfo(true) + ": Cannot get attribute type for attribute \"" +
                        attrName + "\" in vega table \"" + getName() +
                        "\". The line table has not been initialized with data yet.");
  THROW_RUNTIME_EX(_printInfo(true) + " attribute \"" + attrName +
                   "\" does not exist in the line data.");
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
                    _printInfo(true) + ": Cannot get the layout for attribute \"" +
                        attrName + "\". The line vega data table has no data.");

  THROW_RUNTIME_EX(_printInfo(true) + " attribute \"" + attrName +
                   "\" does not exist in the line data.");
  return nullptr;
}

int SqlQueryLineDataTableJSON::numRows(const GpuId& gpuId) {
  auto itr = _perGpuData.find(gpuId);

  RUNTIME_EX_ASSERT(
      itr != _perGpuData.end(),
      _printInfo(true) + ": Cannot find line data on gpu " + std::to_string(gpuId));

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
                    _printInfo(true) +
                        ": Cannot get vertex data layout. The line data has no vertex "
                        "results defined in the buffer.");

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

  RUNTIME_EX_ASSERT(itr->second.ssbo != nullptr,
                    _printInfo(true) +
                        ": Cannot get query data layout. The data has no query results "
                        "defined in the buffer.");

  auto resultBuffer =
      dynamic_cast<QueryResultShaderStorageBuffer*>(itr->second.ssbo.get());
  CHECK(resultBuffer);

  return resultBuffer->getQueryDataLayout();
}

SqlQueryLineDataTableJSON::operator std::string() const {
  return _printInfo();
}

std::string SqlQueryLineDataTableJSON::_printInfo(bool useClassSuffix) const {
  std::string rtn = BaseQueryDataTableSQLJSON::_printInfo();

  if (useClassSuffix) {
    rtn = "SqlQueryLineDataTableJSON(" + rtn + ")";
  }

  return rtn;
}

bool SqlQueryLineDataTableJSON::_isInternalCacheUpToDate() {
  if (_perGpuData.size()) {
    if (!_vboQueryDataLayoutPtr) {
      return false;
    }

    for (auto itr = _perGpuData.begin(); itr != _perGpuData.end(); ++itr) {
      if (!itr->second.vbo || !itr->second.vbo->hasBufferLayout(_vboQueryDataLayoutPtr)) {
        return false;
      }
    }
  }

  return true;
}

void SqlQueryLineDataTableJSON::_updateFromJSONObj(const rapidjson::Value& obj,
                                                   const rapidjson::Pointer& objPath,
                                                   const bool force) {
  auto currSql = _sqlQueryStr;
  BaseQueryDataTableSQLJSON::_updateFromJSONObj(obj, objPath, force);

  auto itr = obj.FindMember("format");
  RUNTIME_EX_ASSERT(
      itr != obj.MemberEnd() && (itr->value.IsObject() || itr->value.IsString()),
      RapidJSONUtils::getJsonParseErrorStr(obj,
                                           "Line data object \"" + _name +
                                               "\" must contain a \"format\" property "
                                               "and it must be an object or a string"));

  if (itr->value.IsObject()) {
    auto formatObj = itr->value.GetObject();
    itr = formatObj.FindMember("coords");
    RUNTIME_EX_ASSERT(
        itr != formatObj.MemberEnd() && (itr->value.IsObject() || itr->value.IsString()),
        RapidJSONUtils::getJsonParseErrorStr(obj,
                                             "Line data object \"" + _name +
                                                 "\" must contain a \"coords\" property "
                                                 "and it must be an object or a string"));
    // @TODO DEPRECATE SUPPORT FOR COORDS SIMPLE STRING
    if (itr->value.IsObject()) {
      auto coordsObj = itr->value.GetObject();
      auto x_itr = coordsObj.FindMember("x");
      RUNTIME_EX_ASSERT(
          x_itr != coordsObj.MemberEnd() && x_itr->value.IsArray(),
          RapidJSONUtils::getJsonParseErrorStr(
              obj,
              "Line data object \"" + _name +
                  "\" must contain a coords object consisting of arrays of x "
                  "and y indices."));

      auto y_itr = coordsObj.FindMember("y");
      RUNTIME_EX_ASSERT(
          y_itr != coordsObj.MemberEnd() && y_itr->value.IsArray(),
          RapidJSONUtils::getJsonParseErrorStr(
              obj,
              "Line data object \"" + _name +
                  "\" must contain a coords object consisting of arrays of x "
                  "and y indices."));

      RUNTIME_EX_ASSERT(x_itr->value.GetArray().Size() == y_itr->value.GetArray().Size(),
                        RapidJSONUtils::getJsonParseErrorStr(
                            obj,
                            "Line data object \"" + _name +
                                "\" vertex arrays must both be the same size."));

      const auto x_arr = x_itr->value.GetArray();
      const auto y_arr = y_itr->value.GetArray();
      for (size_t i = 0; i < x_arr.Size(); i++) {
        RUNTIME_EX_ASSERT(
            x_arr[i].IsString() || x_arr[i].IsObject(),
            RapidJSONUtils::getJsonParseErrorStr(
                obj,
                "Line data object \"" + _name +
                    "\" coordinates must be either strings (column references) "
                    "or objeccts (array column references)."));
        RUNTIME_EX_ASSERT(
            y_arr[i].IsString() || y_arr[i].IsObject(),
            RapidJSONUtils::getJsonParseErrorStr(
                obj,
                "Line data object \"" + _name +
                    "\" coordinates must be either strings (column references) "
                    "or objeccts (array column references)."));
      }
    }
  }

  bool executeQuery = (currSql != _sqlQueryStr || force || !_isInternalCacheUpToDate());

  if (executeQuery) {
    _runQueryAndInitResources(_ctx->getRootGpuCache(), true, &obj);
  }
}

bool SqlQueryLineDataTableJSON::_runQueryAndInitResources(
    const RootCacheShPtr& qrmPerGpuDataPtr,
    bool isInitializing,
    const rapidjson::Value* dataObj) {
  auto query_execd = false;
  if (!_justInitialized) {
    // first run the sql query, then initialize the resources
    query_execd = _executeQuery(dataObj);

    bool use_index_buffer = false;  // TODO(adb): read / set from somewhere?

    // now initialize resources
    BaseQueryLineDataTable::_initGpuResourcesFromBuffers(
        qrmPerGpuDataPtr, use_index_buffer, _name);
  }
  _justInitialized = isInitializing;
  return query_execd;
}

bool SqlQueryLineDataTableJSON::_initGpuResources(const RootCacheShPtr& qrmGpuCache) {
  return _runQueryAndInitResources(qrmGpuCache, false);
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

static rapidjson::Value::ConstMemberIterator validateCoordinate(
    const rapidjson::Value& obj,
    const std::string& coordName) {
  rapidjson::Value::ConstMemberIterator mitr = obj.FindMember(coordName.c_str());

  RUNTIME_EX_ASSERT(
      mitr != obj.MemberEnd(),
      RapidJSONUtils::getJsonParseErrorStr(
          obj, "Line data is missing the \"" + coordName + "\" coordinate."));

  RUNTIME_EX_ASSERT(
      mitr->value.IsArray(),
      RapidJSONUtils::getJsonParseErrorStr(
          obj, "Line data for coordinate \"" + coordName + "\" must be an array."));

  RUNTIME_EX_ASSERT(mitr->value.Size() > 0,
                    RapidJSONUtils::getJsonParseErrorStr(
                        obj, "Data for line coordinate \"" + coordName + "\" is empty."));

  const rapidjson::Value* array = &mitr->value;
  const rapidjson::Value& item = mitr->value[0];

  bool isArray;
  RUNTIME_EX_ASSERT((isArray = item.IsArray()) || item.IsNumber(),
                    RapidJSONUtils::getJsonParseErrorStr(
                        obj,
                        "Unsupported type for coordinate \"" + coordName +
                            "\". Coordinates must be arrays of numbers, or arrays of "
                            "arrays of numbers."));

  if (isArray) {
    array = &item;
  }

  RUNTIME_EX_ASSERT(array->Size() >= 2,
                    RapidJSONUtils::getJsonParseErrorStr(
                        obj,
                        "Coordinate \"" + coordName +
                            "\" needs to have at least 2 values to create a line."));

  RUNTIME_EX_ASSERT((*array)[0].IsNumber(),
                    RapidJSONUtils::getJsonParseErrorStr(
                        obj, "Coordinate \"" + coordName + "\" must be a number."));

  return mitr;
}

template <typename T>
static void buildLineFromJSONObj(const rapidjson::Value& xarray,
                                 const rapidjson::Value& yarray,
                                 ArrayData2d<T>& lineData) {
  T x, y;

  // NOTE: xarray & yarray have already been validated (both are arrays and are of the
  // same size)
  lineData.reserve(xarray.Size());

  for (rapidjson::SizeType i = 0; i < xarray.Size(); i++) {
    RUNTIME_EX_ASSERT(
        xarray[i].IsNumber(),
        RapidJSONUtils::getJsonParseErrorStr(
            xarray,
            "Found a non-number at index " + std::to_string(i) +
                " in the \"x\" coord of the line. All coords must be numbers."));

    RUNTIME_EX_ASSERT(
        yarray[i].IsNumber(),
        RapidJSONUtils::getJsonParseErrorStr(
            yarray,
            "Found a non-number at index " + std::to_string(i) +
                " in the \"y\" coord of the line. All coords must be numbers."));

    x = RapidJSONUtils::getNumValFromJSONObj<T>(xarray[i]);
    y = RapidJSONUtils::getNumValFromJSONObj<T>(yarray[i]);

    lineData.x_coords.push_back(x);
    lineData.y_coords.push_back(y);
  }
}

template <>
void TDataColumn<ArrayData2d<double>>::push_back(const std::string& val) {}

template <>
void TDataColumn<ArrayData2d<double>>::_initFromRowMajorJSONObj(
    const rapidjson::Value& dataArrayObj) {
  RUNTIME_EX_ASSERT(dataArrayObj.IsArray(),
                    RapidJSONUtils::getJsonParseErrorStr(
                        dataArrayObj, "Row-major data object is not an array."));

  rapidjson::Value::ConstValueIterator vitr;
  rapidjson::Value::ConstMemberIterator mitrx, mitry;

  for (vitr = dataArrayObj.Begin(); vitr != dataArrayObj.End(); ++vitr) {
    RUNTIME_EX_ASSERT(
        vitr->IsObject(),
        RapidJSONUtils::getJsonParseErrorStr(
            dataArrayObj,
            "Item " + std::to_string(vitr - dataArrayObj.Begin()) +
                "in data array must be an object for row-major-defined data."));

    mitrx = validateCoordinate(*vitr, LineDataTable::xcoordName);
    mitry = validateCoordinate(*vitr, LineDataTable::ycoordName);

    // We know after validation that the objects at mitrx & mitry are arrays > 0
    RUNTIME_EX_ASSERT(mitrx->value.Size() == mitry->value.Size(),
                      RapidJSONUtils::getJsonParseErrorStr(
                          *vitr,
                          "Item " + std::to_string(vitr - dataArrayObj.Begin()) +
                              " in data array has mismatched sizes in the \"x\" & \"y\" "
                              "coords. They must be the same length."));

    if (_columnDataPtr->size()) {
      _columnDataPtr->emplace_back(_columnDataPtr->back().startVert() +
                                   _columnDataPtr->back().numVerts());
    } else {
      _columnDataPtr->emplace_back();
    }
    if (mitrx->value[0].IsArray()) {
      for (rapidjson::SizeType i = 0; i < mitrx->value.Size(); i++) {
        RUNTIME_EX_ASSERT(
            mitrx->value[i].IsArray() && mitry->value[i].IsArray() &&
                mitrx->value[i].Size() == mitry->value[i].Size(),
            RapidJSONUtils::getJsonParseErrorStr(
                *vitr,
                "Item " + std::to_string(i) +
                    " in data array has mismatched types/sizes in the \"x\" & \"y\" "
                    "coords. They must be the same type & same length."));
        buildLineFromJSONObj<double>(
            mitrx->value[i], mitry->value[i], _columnDataPtr->back());
      }
    } else {
      buildLineFromJSONObj<double>(mitrx->value, mitry->value, _columnDataPtr->back());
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

static const rapidjson::Value& getCoordStartItem(
    const rapidjson::Value::ConstMemberIterator& mitr) {
  // NOTE: validation of mitr will have taken place before getting in here
  // via the validateCoordinate() function
  const rapidjson::Value* array = &mitr->value;
  const rapidjson::Value& item = mitr->value[0];

  if (item.IsArray()) {
    array = &item;
  }

  return (*array)[0];
}

std::tuple<DataColumnUqPtr, int, int> createLineDataColumnFromRowMajorObj(
    const std::string& columnName,
    const rapidjson::Value::ConstMemberIterator& x_coord,
    const rapidjson::Value::ConstMemberIterator& y_coord,
    const rapidjson::Value& dataArray) {
  const rapidjson::Value& xitem = getCoordStartItem(x_coord);
  const rapidjson::Value& yitem = getCoordStartItem(y_coord);

  DataColumnUqPtr lineDataColumnPtr;
  if (xitem.IsDouble()) {
    RUNTIME_EX_ASSERT(
        yitem.IsDouble(),
        RapidJSONUtils::getJsonParseErrorStr(
            dataArray, "x and y coordinates of the array are different types."));

    lineDataColumnPtr.reset(new TDataColumn<ArrayData2d<double>>(
        columnName, dataArray, DataColumn::InitType::ROW_MAJOR));
    auto lineDataColumn =
        dynamic_cast<TDataColumn<ArrayData2d<double>>*>(lineDataColumnPtr.get());
    CHECK(lineDataColumn != nullptr);

    int numVerts = getNumVertsInLineColumn(lineDataColumn);
    int numLineSegments = getNumLineSegmentsInLineColumn(lineDataColumn);

    return std::make_tuple(std::move(lineDataColumnPtr), numVerts, numLineSegments);
  } else {
    THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
        xitem,
        "Cannot create line data. The JSON data type for the coordinates is not "
        "supported."));
  }
}

std::string LineDataTable::defaultLineDataColumnName = "__linedata__";

LineDataTable::LineDataTable(const QueryRendererContextShPtr& ctx,
                             const std::string& name,
                             const rapidjson::Value& obj,
                             const rapidjson::Pointer& objPath,
                             QueryDataTableType type,
                             bool buildIdColumn,
                             DataTable::VboType vboType)
    : BaseQueryLineDataTable(type)
    , BaseQueryDataTableJSON(ctx, name, obj, objPath)
    , _vboType(vboType)
    , _numRows(0)
    , _numVerts(0)
    , _numLineSegments(0) {
  _buildLineDataFromJSONObj(obj, objPath, buildIdColumn);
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

  RUNTIME_EX_ASSERT(itr != _perGpuData.end(),
                    std::string(*this) + ": Cannot get attribute data buffer for gpu " +
                        std::to_string(gpuId));

  _initBuffers(itr->second);

  if (itr->second.vbo->hasAttribute(attrName)) {
    return itr->second.vbo;
  } else if (itr->second.ssbo->hasAttribute(attrName)) {
    return itr->second.ssbo;
  } else {
    THROW_RUNTIME_EX(std::string(*this) + " getAttributeDataBuffer(): attribute \"" +
                     attrName + "\" does not exist.");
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
      THROW_RUNTIME_EX(std::string(*this) + " getAttributeDataBuffer(): attribute \"" +
                       attrName + "\" does not exist in table.");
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
    THROW_RUNTIME_EX(std::string(*this) + " attribute \"" + attrName +
                     "\" does not exist in table.");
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
    THROW_RUNTIME_EX(std::string(*this) + " attribute \"" + attrName +
                     "\" does not exist in table.");
  }

  return rtnlayout;
}

DataColumnShPtr LineDataTable::getColumn(const std::string& columnName) {
  RUNTIME_EX_ASSERT(columnName != xcoordName && columnName != ycoordName,
                    std::string(*this) + " getColumn(): " + columnName +
                        " is embedded in a special column specific to the line and is "
                        "not supported for external use yet.");

  ColumnMap_by_name& nameLookup = _columns.get<DataColumn::ColumnName>();

  ColumnMap_by_name::iterator itr;
  RUNTIME_EX_ASSERT(
      (itr = nameLookup.find(columnName)) != nameLookup.end(),
      std::string(*this) + " getColumn(): column \"" + columnName + "\" does not exist.");

  return *itr;
}

LineDataTable::operator std::string() const {
  return "LineDataTable(" + BaseQueryLineDataTable::_printInfo() + ") " +
         BaseQueryDataTableJSON::_printInfo();
}

void LineDataTable::_updateFromJSONObj(const rapidjson::Value& obj,
                                       const rapidjson::Pointer& objPath,
                                       const bool force) {
  CHECK(false) << "LineDataTable::_updateFromJSONObj() has yet to be implemented.";
}

void LineDataTable::_buildLineRowsFromJSONObj(const rapidjson::Value& obj) {
  // NOTE: obj has already been verified to be an array and have at least 1 item

  const rapidjson::Value& item = obj[0];

  RUNTIME_EX_ASSERT(item.IsObject(),
                    RapidJSONUtils::getJsonParseErrorStr(
                        _ctx->getUserWidgetIds(),
                        item,
                        "every row of JSON line data must be defined as an object."));

  rapidjson::Value::ConstMemberIterator mitr, mitrx, mitry;

  mitrx = validateCoordinate(item, xcoordName);
  mitry = validateCoordinate(item, ycoordName);

  RUNTIME_EX_ASSERT(item.FindMember("z") == item.MemberEnd(),
                    RapidJSONUtils::getJsonParseErrorStr(
                        _ctx->getUserWidgetIds(),
                        item,
                        "Z coordinates for lines are currently unsupported."));

  auto dataTuple =
      createLineDataColumnFromRowMajorObj(defaultLineDataColumnName, mitrx, mitry, obj);
  _columns.push_back(std::move(std::get<0>(dataTuple)));
  _numVerts = std::get<1>(dataTuple);
  _numLineSegments = std::get<2>(dataTuple);

  // init all non-coord columns
  for (mitr = item.MemberBegin(); mitr != item.MemberEnd(); ++mitr) {
    if (mitr == mitrx || mitr == mitry) {
      continue;
    }

    std::string colName = mitr->name.GetString();

    // TODO: Support strings? bools? Anything else?
    if (mitr->value.IsNumber()) {
      _columns.push_back(DataTable::createDataColumnFromRowMajorObj(
          mitr->name.GetString(), mitr->value, obj));
    } else if (mitr->value.IsString()) {
      std::string val = mitr->value.GetString();
      RUNTIME_EX_ASSERT(ColorRGBA::isColorString(val),
                        RapidJSONUtils::getJsonParseErrorStr(
                            _ctx->getUserWidgetIds(),
                            item,
                            "Unsupported string for line data column \"" + colName +
                                "\". Only color strings are currently supported."));
      _columns.push_back(
          DataTable::createColorDataColumnFromRowMajorObj(colName, mitr->value, obj));
    } else {
      THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
          _ctx->getUserWidgetIds(),
          item,
          "Unsupported type for line data column \"" +
              std::string(mitr->name.GetString()) + "\""));
    }
  }
}

void LineDataTable::_buildLineDataFromJSONObj(const rapidjson::Value& obj,
                                              const rapidjson::Pointer& objPath,
                                              bool buildIdColumn) {
  RUNTIME_EX_ASSERT(obj.IsObject(),
                    RapidJSONUtils::getJsonParseErrorStr(
                        _ctx->getUserWidgetIds(),
                        obj,
                        "data must be an object. Cannot build data table from JSON."));

  rapidjson::Value::ConstMemberIterator mitr1;
  rapidjson::Value::ConstMemberIterator mitr2;

  RUNTIME_EX_ASSERT(
      (mitr1 = obj.FindMember("format")) != obj.MemberEnd() && mitr1->value.IsObject(),
      RapidJSONUtils::getJsonParseErrorStr(
          _ctx->getUserWidgetIds(),
          obj,
          "Line data must have a \"format\" object property"));

  RUNTIME_EX_ASSERT(
      (mitr2 = mitr1->value.FindMember("type")) != mitr1->value.MemberEnd() &&
          mitr2->value.IsString() && std::string(mitr2->value.GetString()) == "lines",
      RapidJSONUtils::getJsonParseErrorStr(
          _ctx->getUserWidgetIds(),
          obj,
          "Line data \"format\" object property must contain a \"type\" string field "
          "with value \"lines\""));

  if ((mitr1 = obj.FindMember("values")) != obj.MemberEnd()) {
    RUNTIME_EX_ASSERT(mitr1->value.IsArray(),
                      RapidJSONUtils::getJsonParseErrorStr(
                          _ctx->getUserWidgetIds(),
                          obj,
                          "\"values\" property in the json must be an array."));

    // row format in an array

    // TODO(croot) - should we just log a warning if no data is supplied instead?
    RUNTIME_EX_ASSERT(
        !mitr1->value.Empty(),
        RapidJSONUtils::getJsonParseErrorStr(
            _ctx->getUserWidgetIds(), mitr1->value, "there is no line data defined."));

    _buildLineRowsFromJSONObj(mitr1->value);

  } else {
    THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
        _ctx->getUserWidgetIds(),
        obj,
        "JSON data object must contain a \"values\" property."));
  }

  // TODO(croot) - throw a warning instead if no data?
  RUNTIME_EX_ASSERT(
      _columns.size(),
      RapidJSONUtils::getJsonParseErrorStr(
          _ctx->getUserWidgetIds(), obj, "there are no columns in the line data table."));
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
    RootPerGpuDataShPtr qrmGpuData = gpuData.getRootPerGpuData();
    CHECK(qrmGpuData && qrmGpuData->deviceContextPtr);
    ::GfxDriver::DeviceContext::ContextGuard ctx_guard(qrmGpuData->deviceContextPtr.get(),
                                                       false);
    auto rsrcMgr = qrmGpuData->getResourceManagerShPtr().get();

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
  auto qrmGpuCache = _ctx->getRootGpuCache();
  CHECK(qrmGpuCache);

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
          THROW_RUNTIME_EX(std::string(*this) +
                           ": Column type for line data is not supported. Cannot build "
                           "vertex buffer.");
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
          THROW_RUNTIME_EX(std::string(*this) +
                           ": Column type for line data is not supported. Cannot build "
                           "vertex buffer.");
          break;
      }

      return std::make_tuple(vboLayoutPtr, std::move(byteDataPtr), numBytesPerItem);

    } break;
    default:
      THROW_RUNTIME_EX(
          std::string(*this) +
          ": Column type for line data is not supported. Cannot build vertex buffer.");
      break;
  }

  return std::make_tuple(nullptr, nullptr, 0);
}

std::tuple<GLShaderBlockLayoutShPtr, std::unique_ptr<char[]>, size_t>
LineDataTable::_createSSBOData() const {
  auto qrmGpuCache = _ctx->getRootGpuCache();
  CHECK(qrmGpuCache);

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
        THROW_RUNTIME_EX(std::string(*this) + ": Column type for column \"" +
                         (*itr)->columnName + "\" in data table \"" + _name +
                         "\" is not supported. Cannot build vertex buffer.");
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
          std::string(*this) +
          ": Column type for line data is not supported. Cannot build index buffer.");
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
          std::string(*this) +
          ": Column type for line data is not supported. Cannot build vertex buffer.");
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
          std::string(*this) +
          ": Column type for line data is not supported. Cannot build vertex buffer.");
      break;
  }

  return indexData;
}

bool LineDataTable::_initGpuResources(const RootCacheShPtr& qrmGpuCache) {
  BaseQueryLineDataTable::_initGpuResourcesFromBuffers(qrmGpuCache,
                                                       /*use_index_buffer=*/true);
  return false;  // data was not updated here, so returning false
}

};  // namespace QueryRenderer
