#include "QueryPolyDataTable.h"
#include "../QueryDataLayout.h"
#include "../QueryRendererContext.h"

#include "PolyData2d.h"

#include <GfxDriver/Colors/ColorRGBA.h>
#include <GfxDriver/Drivers/GL/Resources/GLBufferLayout.h>
#include <GfxDriver/Drivers/GL/Resources/GLShaderBlockLayout.h>
#include <GfxDriver/Math/AABox.h>

#include <boost/algorithm/string.hpp>
#include <boost/filesystem.hpp>
#include <boost/regex.hpp>

#include <sstream>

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

namespace {
std::string build_poly_render_query(const std::string& polyTableName,
                                    const std::string& factsTableName,
                                    const std::string& filterExpr,
                                    const std::string& aggExpr,
                                    const std::string& factsKey,
                                    const std::string& polysKey) {
  return "SELECT " + polyTableName + ".rowid, " + aggExpr + " FROM " + factsTableName +
         ", " + polyTableName + " WHERE " + filterExpr +
         (filterExpr.empty() ? "" : " AND ") + factsTableName + "." + factsKey + " = " +
         polyTableName + "." + polysKey + " GROUP BY " + polyTableName + ".rowid;";
}

std::string transform_to_poly_render_query(const std::string& query_str,
                                           const std::string& polyTableName,
                                           const std::string& polysKey) {
  auto result = query_str;
  {
    boost::regex aliased_group_expr{R"(\s+([^\s]+)\s+as\s+([^(\s|,)]+))",
                                    boost::regex::extended | boost::regex::icase};
    boost::smatch what;
    std::string what1, what2;
    if (boost::regex_search(result, what, aliased_group_expr)) {
      what1 = std::string(what[1]);
      what2 = std::string(what[2]);
      result.replace(what.position(), what.length(), " " + what1);
    } else {
      what1 = std::string(what[1]);
      what2 = std::string(what[2]);
    }
    boost::ireplace_all(result, what2, what1);
  }
  std::string groupby_expr;
  {
    boost::regex group_expr{R"(group\s+by\s+([^(\s|;|,)]+))",
                            boost::regex::extended | boost::regex::icase};
    boost::smatch what;
    CHECK(boost::regex_search(result, what, group_expr));
    groupby_expr = what[1];
    boost::ireplace_all(result, std::string(what[1]), polyTableName + ".rowid");
  }
  CHECK(!groupby_expr.empty());
  const auto join_filter = groupby_expr + " = " + polyTableName + "." + polysKey;
  {
    boost::regex where_expr(R"(\s+where\s+(.*)\s+group\s+by)",
                            boost::regex::extended | boost::regex::icase);
    boost::smatch what_where;
    boost::regex from_expr{R"(\s+from\s+([^\s]+)\s+)",
                           boost::regex::extended | boost::regex::icase};
    boost::smatch what_from;
    if (boost::regex_search(result, what_where, where_expr)) {
      result.replace(what_where.position(),
                     what_where.length(),
                     " WHERE " + what_where[1] + " AND " + join_filter + " GROUP BY");
      CHECK(boost::regex_search(result, what_from, from_expr));
      result.replace(what_from.position(),
                     what_from.length(),
                     " FROM " + std::string(what_from[1]) + ", " + polyTableName + " ");
    } else {
      CHECK(boost::regex_search(result, what_from, from_expr));
      result.replace(what_from.position(),
                     what_from.length(),
                     " FROM " + std::string(what_from[1]) + ", " + polyTableName +
                         " WHERE " + join_filter + " ");
    }
  }
  return result;
}
}  // namespace

std::string BaseQueryPolyDataTable::xcoordName = "x";
std::string BaseQueryPolyDataTable::ycoordName = "y";

GLVertexBufferWkPtr BaseQueryPolyDataTable::getGLVertexBuffer(const GpuId& gpuId) const {
  auto itr = _perGpuData.find(gpuId);
  RUNTIME_EX_ASSERT(itr != _perGpuData.end(),
                    _printInfo(true) + ": Cannot find gpu id: " + std::to_string(gpuId) +
                        " in per-gpu resources.");

  return (itr->second.vbo ? itr->second.vbo->getGLVertexBufferPtr() : nullptr);
}

GLShaderStorageBufferWkPtr BaseQueryPolyDataTable::getGLShaderStorageBuffer(
    const GpuId& gpuId) const {
  auto itr = _perGpuData.find(gpuId);
  RUNTIME_EX_ASSERT(itr != _perGpuData.end(),
                    _printInfo(true) + ": Cannot find gpu id: " + std::to_string(gpuId) +
                        " in per-gpu resources.");

  return (itr->second.ssbo ? itr->second.ssbo->getGLShaderStorageBufferPtr() : nullptr);
}

GLIndirectDrawVertexBufferWkPtr
BaseQueryPolyDataTable::getGLIndirectDrawVertexBuffer_lines(const GpuId& gpuId) const {
  auto itr = _perGpuData.find(gpuId);
  RUNTIME_EX_ASSERT(itr != _perGpuData.end(),
                    _printInfo(true) + ": Cannot find gpu id: " + std::to_string(gpuId) +
                        " in per-gpu resources.");

  return (itr->second.ivbo_lines ? itr->second.ivbo_lines->getGLIndirectVboPtr()
                                 : nullptr);
}

GLIndirectDrawVertexBufferWkPtr
BaseQueryPolyDataTable::getGLIndirectDrawVertexBuffer_polys(const GpuId& gpuId) const {
  auto itr = _perGpuData.find(gpuId);
  RUNTIME_EX_ASSERT(itr != _perGpuData.end(),
                    _printInfo(true) + ": Cannot find gpu id: " + std::to_string(gpuId) +
                        " in per-gpu resources.");

  return (itr->second.ivbo_polys ? itr->second.ivbo_polys->getGLIndirectVboPtr()
                                 : nullptr);
}

GLIndirectDrawVertexBufferWkPtr
BaseQueryPolyDataTable::getGLIndirectDrawVertexBuffer_bounds(const GpuId& gpuId) const {
  auto itr = _perGpuData.find(gpuId);
  RUNTIME_EX_ASSERT(itr != _perGpuData.end(),
                    _printInfo(true) + ": Cannot find gpu id: " + std::to_string(gpuId) +
                        " in per-gpu resources.");

  return (itr->second.ivbo_bounds ? itr->second.ivbo_bounds->getGLIndirectVboPtr()
                                  : nullptr);
}

void BaseQueryPolyDataTable::setRowsAndPolysPerRenderGroup(
    const GpuId& gpuId,
    const RowsAndPolysPerRenderGroup& rowsAndPolysPerRenderGroup) {
  auto itr = _perGpuData.find(gpuId);
  RUNTIME_EX_ASSERT(itr != _perGpuData.end(),
                    _printInfo(true) + ": Cannot find gpu id: " + std::to_string(gpuId) +
                        " in per-gpu resources.");
  itr->second.rows_and_polys_per_render_group = rowsAndPolysPerRenderGroup;
}

const RowsAndPolysPerRenderGroup& BaseQueryPolyDataTable::getRowsAndPolysPerRenderGroup(
    const GpuId& gpuId) const {
  auto itr = _perGpuData.find(gpuId);
  RUNTIME_EX_ASSERT(itr != _perGpuData.end(),
                    _printInfo(true) + ": Cannot find gpu id: " + std::to_string(gpuId) +
                        " in per-gpu resources.");
  return itr->second.rows_and_polys_per_render_group;
}

std::set<GpuId> BaseQueryPolyDataTable::getUsedGpuIds() const {
  std::set<GpuId> rtn;

  for (auto& itr : _perGpuData) {
    rtn.insert(itr.first);
  }

  return rtn;
}

PolyTableByteData BaseQueryPolyDataTable::getPolyBufferByteData(
    const GpuId& gpuId) const {
  auto itr = _perGpuData.find(gpuId);
  RUNTIME_EX_ASSERT(itr != _perGpuData.end(),
                    _printInfo(true) + ": Cannot find gpu id: " + std::to_string(gpuId) +
                        " in per-gpu resources.");

  return {
      (itr->second.vbo ? static_cast<int>(itr->second.vbo->getNumBytes()) : 0),
      (itr->second.ivbo_lines ? static_cast<int>(itr->second.ivbo_lines->getNumBytes())
                              : 0),
      (itr->second.ivbo_polys ? static_cast<int>(itr->second.ivbo_polys->getNumBytes())
                              : 0),
      (itr->second.ivbo_bounds ? static_cast<int>(itr->second.ivbo_bounds->getNumBytes())
                               : 0),
      (itr->second.ssbo ? static_cast<int>(itr->second.ssbo->getNumBytes()) : 0),
  };
}

PolyTableDataInfo BaseQueryPolyDataTable::getPolyBufferData(const GpuId& gpuId) const {
  auto itr = _perGpuData.find(gpuId);
  RUNTIME_EX_ASSERT(itr != _perGpuData.end(),
                    _printInfo(true) + ": Cannot find gpu id: " + std::to_string(gpuId) +
                        " in per-gpu resources.");

  PolyTableDataInfo bufferData;

  bufferData.numVerts = (itr->second.vbo ? itr->second.vbo->numVertices() : 0);
  bufferData.numLineLoops =
      (itr->second.ivbo_lines ? itr->second.ivbo_lines->numItems() : 0);
  bufferData.numPolys = (itr->second.ivbo_polys ? itr->second.ivbo_polys->numItems() : 0);
  bufferData.numBounds =
      (itr->second.ivbo_bounds ? itr->second.ivbo_bounds->numItems() : 0);
  bufferData.numDataBytes = (itr->second.ssbo ? itr->second.ssbo->getNumUsedBytes() : 0);

  return bufferData;
}

BaseQueryPolyDataTable& BaseQueryPolyDataTable::operator=(
    const BaseQueryPolyDataTable& rhs) {
  _perGpuData = rhs._perGpuData;

  return *this;
}

std::string BaseQueryPolyDataTable::_printInfo(bool useClassSuffix) const {
  std::ostringstream oss;

  auto usedGpus = getUsedGpuIds();

  if (!usedGpus.empty()) {
    auto end = usedGpus.end()--;
    std::copy(usedGpus.begin(), end, std::ostream_iterator<GpuId>(oss, ","));

    oss << *end;
  }

  std::string rtn = BaseQueryDataTable::_printInfo() + ", usedGpus: [" + oss.str() + "]";

  if (useClassSuffix) {
    rtn = "BaseQueryPolyDataTable(" + rtn + ")";
  }

  return rtn;
}

void BaseQueryPolyDataTable::_initGpuResourcesFromBuffers(
    const RootCacheShPtr& qrmGpuCache,
    const std::string& vega_data_table_name) {
  // TODO(croot/simon): collapse this function into BQDT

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
                            "Unable to find name for poly data table when attempting to "
                            "initialize from buffers.");
      for (const auto& item : *(qrmGpuCache->perGpuData)) {
        auto itr = item->_tmpPolyBufferWkPtrMap.find(vega_data_table_name);
        if (itr != item->_tmpPolyBufferWkPtrMap.end()) {
          auto rtn = _perGpuData.emplace(std::piecewise_construct,
                                         std::forward_as_tuple(item->gpuId),
                                         std::forward_as_tuple(item));

          auto tmpDataPtrs = itr->second;

          auto queryResultVertexBufferShPtr = tmpDataPtrs.verts.lock();
          if (queryResultVertexBufferShPtr) {
            rtn.first->second.vbo = queryResultVertexBufferShPtr;
          }

          auto queryResultLineDrawStructShPtr = tmpDataPtrs.lineDrawStruct.lock();
          if (queryResultLineDrawStructShPtr) {
            rtn.first->second.ivbo_lines = queryResultLineDrawStructShPtr;
          }

          auto queryResultPolyDrawStructShPtr = tmpDataPtrs.polyDrawStruct.lock();
          if (queryResultPolyDrawStructShPtr) {
            rtn.first->second.ivbo_polys = queryResultPolyDrawStructShPtr;
          }

          auto queryResultBoundsDrawStructShPtr = tmpDataPtrs.boundsDrawStruct.lock();
          if (queryResultBoundsDrawStructShPtr) {
            rtn.first->second.ivbo_bounds = queryResultBoundsDrawStructShPtr;
          }

          auto queryResultShaderStorageBufferShPtr = tmpDataPtrs.perRowData.lock();
          if (queryResultShaderStorageBufferShPtr) {
            rtn.first->second.ssbo = queryResultShaderStorageBufferShPtr;
          }

          // also find the matching temp RowsAndPolysPerRenderGroup for this data table
          auto itr2 = item->_tmpRowsAndPolysPerRenderGroupMap.find(vega_data_table_name);
          if (itr2 != item->_tmpRowsAndPolysPerRenderGroupMap.end()) {
            // and move it over (avoid copy)
            rtn.first->second.rows_and_polys_per_render_group = std::move(itr2->second);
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

void BaseQueryPolyDataTable::_cleanupGpuResources() {
  for (auto& _perGpuDataItem : _perGpuData) {
    _perGpuDataItem.second.vbo = nullptr;
    _perGpuDataItem.second.ssbo = nullptr;
    _perGpuDataItem.second.ivbo_lines = nullptr;
    _perGpuDataItem.second.ivbo_polys = nullptr;
    _perGpuDataItem.second.ivbo_bounds = nullptr;
    _perGpuDataItem.second.rows_and_polys_per_render_group.clear();
  }
}

std::set<GpuId> SqlQueryPolyDataTableCache::getUsedGpuIds() const {
  std::set<GpuId> rtn;

  CHECK(_cachedVboQueryDataLayoutPtr);
  CHECK(_cachedSsboQueryDataLayoutPtr);
  for (auto& itr : _perGpuData) {
    if (itr.second.vbo && itr.second.vbo->numVertices(_cachedVboQueryDataLayoutPtr) &&
        itr.second.ssbo &&
        itr.second.ssbo->getNumUsedBytes(_cachedSsboQueryDataLayoutPtr)) {
      rtn.insert(itr.first);
    }
  }

  return rtn;
}

bool SqlQueryPolyDataTableCache::hasData() const {
  CHECK(_cachedVboQueryDataLayoutPtr);
  CHECK(_cachedSsboQueryDataLayoutPtr);
  for (auto& item : _perGpuData) {
    if (item.second.vbo && item.second.vbo->numVertices(_cachedVboQueryDataLayoutPtr) &&
        item.second.ssbo &&
        item.second.ssbo->getNumUsedBytes(_cachedSsboQueryDataLayoutPtr)) {
      return true;
    }
  }
  return false;
}

bool SqlQueryPolyDataTableCache::hasAttribute(const std::string& attrName) const {
  auto itr = _perGpuData.begin();
  if (itr == _perGpuData.end()) {
    return false;
  }

  CHECK(_cachedVboQueryDataLayoutPtr);
  CHECK(_cachedSsboQueryDataLayoutPtr);
  CHECK(!itr->second.vbo ||
        itr->second.vbo->hasBufferLayout(_cachedVboQueryDataLayoutPtr));
  CHECK(!itr->second.ssbo ||
        itr->second.ssbo->hasBufferLayout(_cachedSsboQueryDataLayoutPtr));
  return (_cachedVboQueryDataLayoutPtr->hasAttribute(attrName)
              ? true
              : (_cachedSsboQueryDataLayoutPtr->hasAttribute(attrName) ? true : false));
}

std::set<std::string> SqlQueryPolyDataTableCache::getAllAttrNames() const {
  std::set<std::string> rtn;
  auto itr = _perGpuData.begin();
  if (itr == _perGpuData.end()) {
    return rtn;
  }

  CHECK(_cachedVboQueryDataLayoutPtr);
  CHECK(_cachedSsboQueryDataLayoutPtr);
  CHECK(!itr->second.vbo ||
        itr->second.vbo->hasBufferLayout(_cachedVboQueryDataLayoutPtr));
  auto attrs = _cachedVboQueryDataLayoutPtr->getAllAttrNames();
  std::copy(attrs.begin(), attrs.end(), std::inserter(rtn, rtn.end()));

  CHECK(!itr->second.ssbo ||
        itr->second.ssbo->hasBufferLayout(_cachedSsboQueryDataLayoutPtr));
  attrs = _cachedSsboQueryDataLayoutPtr->getAllAttrNames();
  std::copy(attrs.begin(), attrs.end(), std::inserter(rtn, rtn.end()));

  return rtn;
}

QueryBufferWkPtr SqlQueryPolyDataTableCache::getAttributeDataBuffer(
    const GpuId& gpuId,
    const std::string& attrName) {
  auto itr = _perGpuData.find(gpuId);

  RUNTIME_EX_ASSERT(itr != _perGpuData.end(),
                    printInfo(true) + ": Cannot get attribute data buffer for gpu " +
                        std::to_string(gpuId));

  CHECK(_cachedVboQueryDataLayoutPtr);
  CHECK(_cachedSsboQueryDataLayoutPtr);
  if (itr->second.vbo &&
      itr->second.vbo->hasAttribute(attrName, _cachedVboQueryDataLayoutPtr)) {
    return itr->second.vbo;
  } else if (itr->second.ssbo &&
             itr->second.ssbo->hasAttribute(attrName, _cachedSsboQueryDataLayoutPtr)) {
    return itr->second.ssbo;
  } else {
    THROW_RUNTIME_EX(printInfo(true) + " getAttributeDataBuffer(): attribute \"" +
                     attrName + "\" does not exist.");
  }

  return QueryBufferWkPtr();
}

std::map<GpuId, QueryBufferWkPtr> SqlQueryPolyDataTableCache::getAttributeDataBuffers(
    const std::string& attrName) {
  std::map<GpuId, QueryBufferWkPtr> rtn;
  std::map<GpuId, QueryBufferWkPtr>::iterator insertedItr;

  if (hasData()) {
    // Note: not checking that the data layout ptrs exist here because that would already
    // be done in hasData()
    for (auto& itr : _perGpuData) {
      if (itr.second.vbo &&
          itr.second.vbo->hasAttribute(attrName, _cachedVboQueryDataLayoutPtr)) {
        insertedItr = rtn.insert({itr.first, itr.second.vbo}).first;
      } else if (itr.second.ssbo &&
                 itr.second.ssbo->hasAttribute(attrName, _cachedSsboQueryDataLayoutPtr)) {
        insertedItr = rtn.insert({itr.first, itr.second.ssbo}).first;
      } else {
        RUNTIME_EX_ASSERT(!itr.second.ssbo,
                          printInfo(true) + " getAttributeDataBuffer(): attribute \"" +
                              attrName + "\" does not exist in the poly data.");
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

SQLTypeInfo SqlQueryPolyDataTableCache::getAttributeTypeInfo(
    const std::string& attrName) const {
  auto itr = _perGpuData.begin();
  // all buffers should have the same set of attributes, so only need to check the first
  // one.
  RUNTIME_EX_ASSERT(itr != _perGpuData.end(),
                    printInfo(true) + ": Cannot get attribute type info for attribute " +
                        attrName + ". There is no poly data defined.");

  CHECK(_cachedVboQueryDataLayoutPtr);
  CHECK(_cachedSsboQueryDataLayoutPtr);
  if (_cachedVboQueryDataLayoutPtr->hasAttribute(attrName)) {
    CHECK(!itr->second.vbo ||
          itr->second.vbo->hasBufferLayout(_cachedVboQueryDataLayoutPtr));
    return _cachedVboQueryDataLayoutPtr->getAttrSQLTypeInfoRef(attrName);
  }

  if (_cachedSsboQueryDataLayoutPtr->hasAttribute(attrName)) {
    CHECK(!itr->second.ssbo ||
          itr->second.ssbo->hasBufferLayout(_cachedSsboQueryDataLayoutPtr));
    return _cachedSsboQueryDataLayoutPtr->getAttrSQLTypeInfoRef(attrName);
  }

  THROW_RUNTIME_EX(printInfo(true) + " attribute \"" + attrName +
                   "\" does not exist in the poly data.");
  return SQLTypeInfo();
}

QueryDataType SqlQueryPolyDataTableCache::getAttributeType(
    const std::string& attrName) const {
  return convertToQueryDataType(getAttributeGLType(attrName));
}

GLBufferAttrType SqlQueryPolyDataTableCache::getAttributeGLType(
    const std::string& attrName) const {
  // all buffers should have the same set of attributes, so only need to check the first
  // one.
  auto itr = _perGpuData.begin();
  RUNTIME_EX_ASSERT(itr != _perGpuData.end(),
                    printInfo(true) + ": Cannot get attribute type for attribute " +
                        attrName + ". There is no poly data defined.");

  bool invbo = false;
  CHECK(_cachedVboQueryDataLayoutPtr);
  CHECK(_cachedSsboQueryDataLayoutPtr);
  const auto gllayout = ((invbo = _cachedVboQueryDataLayoutPtr->hasAttribute(attrName))
                             ? _cachedVboQueryDataLayoutPtr->getBufferLayout()
                             : (_cachedSsboQueryDataLayoutPtr->hasAttribute(attrName)
                                    ? _cachedSsboQueryDataLayoutPtr->getBufferLayout()
                                    : nullptr));
  if (gllayout) {
    if (invbo) {
      CHECK(!itr->second.vbo ||
            itr->second.vbo->hasBufferLayout(_cachedVboQueryDataLayoutPtr));
    } else {
      CHECK(!itr->second.ssbo ||
            itr->second.ssbo->hasBufferLayout(_cachedSsboQueryDataLayoutPtr));
    }
    return gllayout->getAttributeType(attrName);
  }

  THROW_RUNTIME_EX(printInfo(true) + " attribute \"" + attrName +
                   "\" does not exist in the poly data.");
  return GLBufferAttrType::INT;
}

GLBufferLayoutShPtr SqlQueryPolyDataTableCache::getAttributeGLDataLayout(
    const std::string& attrName) {
  // all buffers should have the same set of attributes, so only need to check the first
  // one.
  auto itr = _perGpuData.begin();
  RUNTIME_EX_ASSERT(itr != _perGpuData.end(),
                    printInfo(true) + ": Cannot get layout for attribute \"" + attrName +
                        "\". There is no poly data defined.");
  bool invbo = false;
  CHECK(_cachedVboQueryDataLayoutPtr);
  CHECK(_cachedSsboQueryDataLayoutPtr);
  const auto gllayout = ((invbo = _cachedVboQueryDataLayoutPtr->hasAttribute(attrName))
                             ? _cachedVboQueryDataLayoutPtr->getBufferLayout()
                             : (_cachedSsboQueryDataLayoutPtr->hasAttribute(attrName)
                                    ? _cachedSsboQueryDataLayoutPtr->getBufferLayout()
                                    : nullptr));
  if (gllayout) {
    if (invbo) {
      CHECK(!itr->second.vbo ||
            itr->second.vbo->hasBufferLayout(_cachedVboQueryDataLayoutPtr));
    } else {
      CHECK(!itr->second.ssbo ||
            itr->second.ssbo->hasBufferLayout(_cachedSsboQueryDataLayoutPtr));
    }
    return gllayout;
  }

  THROW_RUNTIME_EX(printInfo(true) + " attribute \"" + attrName +
                   "\" does not exist in the poly data.");
  return nullptr;
}

int SqlQueryPolyDataTableCache::numRows(const GpuId& gpuId) {
  auto itr = _perGpuData.find(gpuId);

  RUNTIME_EX_ASSERT(
      itr != _perGpuData.end(),
      printInfo(true) + ": Cannot find poly data on gpu " + std::to_string(gpuId));

  return (itr->second.ivbo_polys
              ? itr->second.ivbo_polys->numItems()
              : 0);  // @TODO does this need to be numPolys or numBounds?
}

BaseQueryPolyDataTable::PerGpuData& SqlQueryPolyDataTableCache::getQueryBuffers(
    const GpuId& gpuId) {
  auto itr = _perGpuData.find(gpuId);
  RUNTIME_EX_ASSERT(
      itr != _perGpuData.end(),
      printInfo(true) + ": Cannot find poly data on gpu " + std::to_string(gpuId));

  return itr->second;
}

BaseQueryPolyDataTable::PerGpuData& SqlQueryPolyDataTableCache::setUsedGpu(
    const RootPerGpuDataShPtr& rootData) {
  // NOTE: currently only supports rendering polys on a single gpu
  // TODO(croot): support multi-gpu poly rendering?
  auto itr = _perGpuData.find(rootData->gpuId);
  if (itr != _perGpuData.end()) {
    return itr->second;
  }

  _perGpuData.clear();
  auto insertItr = _perGpuData.emplace(std::piecewise_construct,
                                       std::forward_as_tuple(rootData->gpuId),
                                       std::forward_as_tuple(rootData));
  CHECK(insertItr.second);
  return insertItr.first->second;
}

void SqlQueryPolyDataTableCache::clear() {
  _perGpuData.clear();
  _resultRows.reset();
  _rowSetMemOwner.reset();
  _cachedVboQueryDataLayoutPtr.reset();
  _cachedSsboQueryDataLayoutPtr.reset();
}

bool SqlQueryPolyDataTableCache::isCleared() const {
  return !_perGpuData.size() && !_resultRows && !_rowSetMemOwner &&
         !_cachedVboQueryDataLayoutPtr && !_cachedSsboQueryDataLayoutPtr;
}

#ifdef HAVE_CUDA
PolyCudaHandles SqlQueryPolyDataTableCache::getCudaHandlesPreQuery(const GpuId& gpuId) {
  auto itr = _perGpuData.find(gpuId);
  RUNTIME_EX_ASSERT(
      itr != _perGpuData.end(),
      printInfo(true) + ": Cannot find poly data on gpu " + std::to_string(gpuId));

  PolyCudaHandles rtn;

  if (itr->second.vbo) {
    rtn.verts = itr->second.vbo->getCudaHandlePreQuery();
  }

  if (itr->second.ssbo) {
    rtn.perRowData = itr->second.ssbo->getCudaHandlePreQuery();
  }

  if (itr->second.ivbo_lines) {
    rtn.lineDrawStruct = itr->second.ivbo_lines->getCudaHandlePreQuery();
  }

  if (itr->second.ivbo_polys) {
    rtn.polyDrawStruct = itr->second.ivbo_polys->getCudaHandlePreQuery();
  }

  if (itr->second.ivbo_bounds) {
    rtn.boundsDrawStruct = itr->second.ivbo_bounds->getCudaHandlePreQuery();
  }

  return rtn;
}
#endif  // HAVE_CUDA

PolyBufferPtrs SqlQueryPolyDataTableCache::getBufferPtrsPreQuery(const GpuId& gpuId) {
  auto itr = _perGpuData.find(gpuId);
  RUNTIME_EX_ASSERT(
      itr != _perGpuData.end(),
      printInfo(true) + ": Cannot find poly data on gpu " + std::to_string(gpuId));
  PolyBufferPtrs rtn;
  rtn.verts = itr->second.vbo;
  rtn.lineDrawStruct = itr->second.ivbo_lines;
  rtn.polyDrawStruct = itr->second.ivbo_polys;
  rtn.boundsDrawStruct = itr->second.ivbo_bounds;
  rtn.perRowData = itr->second.ssbo;
  return rtn;
}
void SqlQueryPolyDataTableCache::updatePostQuery(
    const GpuId& gpuId,
    const QueryDataLayoutShPtr& vertLayoutPtr,
    const QueryDataLayoutShPtr& ssboLayoutPtr) {
  auto qrmGpuCache = _qrmGpuCache.lock();
  CHECK(qrmGpuCache);
  auto itr = _perGpuData.find(gpuId);
  RUNTIME_EX_ASSERT(
      itr != _perGpuData.end(),
      printInfo(true) + ": Cannot find poly data on gpu " + std::to_string(gpuId));

  // NOTE: it is assumed that all the bytes allocated are used
  if (itr->second.vbo) {
    auto usedBytes = itr->second.vbo->getNumBytes();
    itr->second.vbo->updatePostQuery(usedBytes);

    if (vertLayoutPtr) {
      itr->second.vbo->setBufferLayout(
          vertLayoutPtr->convertToBufferLayout(qrmGpuCache->useInt64), usedBytes, 0);
    }
  }

  if (itr->second.ssbo) {
    auto usedBytes = itr->second.ssbo->getNumBytes();
    itr->second.ssbo->updatePostQuery(usedBytes);

    if (ssboLayoutPtr) {
      itr->second.ssbo->setBufferLayout(
          ssboLayoutPtr->convertToSSBOLayout(qrmGpuCache->useInt64), usedBytes, 0);
    }
  }

  if (itr->second.ivbo_lines) {
    itr->second.ivbo_lines->updatePostQuery(itr->second.ivbo_lines->getNumBytes());
  }

  if (itr->second.ivbo_polys) {
    itr->second.ivbo_polys->updatePostQuery(itr->second.ivbo_polys->getNumBytes());
  }

  if (itr->second.ivbo_bounds) {
    itr->second.ivbo_bounds->updatePostQuery(itr->second.ivbo_bounds->getNumBytes());
  }
}

bool SqlQueryPolyDataTableCache::_initGpuResources(const RootCacheShPtr& qrmGpuCache) {
  // this does nothing as this class is used as a cache and is updated by the
  // manager of the cache where appropriate.
  return false;
}

void SqlQueryPolyDataTableCache::setVboLayout(const QueryDataLayoutShPtr& vboLayout) {
  CHECK(vboLayout);
  _cachedVboQueryDataLayoutPtr = vboLayout;
  if (!_cachedVboQueryDataLayoutPtr->hasBeenConverted()) {
    auto qrmGpuCache = _qrmGpuCache.lock();
    CHECK(qrmGpuCache);
    _cachedVboQueryDataLayoutPtr->convertToBufferLayout(qrmGpuCache->useInt64);
  }
}

void SqlQueryPolyDataTableCache::setSsboLayout(const QueryDataLayoutShPtr& ssboLayout) {
  CHECK(ssboLayout);
  _cachedSsboQueryDataLayoutPtr = ssboLayout;
  if (!_cachedSsboQueryDataLayoutPtr->hasBeenConverted()) {
    auto qrmGpuCache = _qrmGpuCache.lock();
    CHECK(qrmGpuCache);
    _cachedSsboQueryDataLayoutPtr->convertToSSBOLayout(qrmGpuCache->useInt64);
  }
}

SqlQueryPolyDataTableJSON::SqlQueryPolyDataTableJSON(const QueryRendererContextShPtr& ctx,
                                                     const std::string& name,
                                                     const rapidjson::Value& obj,
                                                     const rapidjson::Pointer& objPath)
    : BaseQueryPolyDataTable(QueryDataTableType::SQLQUERY)
    , BaseQueryDataTableSQLJSON(ctx, name, obj, objPath, RenderQuerySpecialtyType::POLYS)
    , _justInitialized(false)
    , _rootCachePtr(ctx->getRootGpuCache()) {
  _updateFromJSONObj(obj, objPath);
}

SqlQueryPolyDataTableJSON::~SqlQueryPolyDataTableJSON() {
  if (_sqlCache) {
    _rootCachePtr->polyCacheMap->notifyCacheRelease(_sqlCache);
  }
}

bool SqlQueryPolyDataTableJSON::hasData() const {
  if (_query_was_in_situ) {
    auto vbolayout = getVboQueryDataLayout();
    CHECK(vbolayout);
    for (auto& item : _perGpuData) {
      if (item.second.vbo && item.second.vbo->numVertices(vbolayout)) {
        return true;
      }
    }
    return false;
  }
  return (_sqlCache ? _sqlCache->hasData() : false);
}

bool SqlQueryPolyDataTableJSON::hasAttribute(const std::string& attrName) const {
  if (_query_was_in_situ) {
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
    if (vbolayout->hasAttribute(attrName)) {
      return true;
    }
    if (ssbolayout->hasAttribute(attrName)) {
      return true;
    }
    return false;
  }
  return (_sqlCache ? _sqlCache->hasAttribute(attrName) : false);
}

std::set<std::string> SqlQueryPolyDataTableJSON::getAllAttrNames() const {
  if (_query_was_in_situ) {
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
  if (!_sqlCache) {
    return {};
  }
  return _sqlCache->getAllAttrNames();
}

QueryBufferWkPtr SqlQueryPolyDataTableJSON::getAttributeDataBuffer(
    const GpuId& gpuId,
    const std::string& attrName) {
  if (_query_was_in_situ) {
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
  RUNTIME_EX_ASSERT(_sqlCache,
                    "Cannot get attribute data buffer for attr \"" + attrName +
                        "\". The poly cache is undefined.");

  CHECK(!_vboQueryDataLayoutPtr ||
        _vboQueryDataLayoutPtr == _sqlCache->_cachedVboQueryDataLayoutPtr);
  CHECK(_ssboQueryDataLayoutPtr == _sqlCache->_cachedSsboQueryDataLayoutPtr);
  return _sqlCache->getAttributeDataBuffer(gpuId, attrName);
}

std::map<GpuId, QueryBufferWkPtr> SqlQueryPolyDataTableJSON::getAttributeDataBuffers(
    const std::string& attrName) {
  if (_query_was_in_situ) {
    std::map<GpuId, QueryBufferWkPtr> rtn;
    std::map<GpuId, QueryBufferWkPtr>::iterator insertedItr;
    if (hasData()) {
      // Note: not checking that the data layout ptrs exist here because that would
      // already be done in hasData()
      const auto vbolayout = getVboQueryDataLayout();
      const auto ssbolayout = getSsboQueryDataLayout();
      CHECK(vbolayout);
      CHECK(ssbolayout);
      for (auto& itr : _perGpuData) {
        if (itr.second.vbo && itr.second.vbo->hasAttribute(attrName, vbolayout)) {
          insertedItr = rtn.insert({itr.first, itr.second.vbo}).first;
        } else if (itr.second.ssbo &&
                   itr.second.ssbo->hasAttribute(attrName, ssbolayout)) {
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
  RUNTIME_EX_ASSERT(_sqlCache,
                    "Cannot get attribute data buffers for attr \"" + attrName +
                        "\". The poly cache is undefined.");

  CHECK(!_vboQueryDataLayoutPtr ||
        _vboQueryDataLayoutPtr == _sqlCache->_cachedVboQueryDataLayoutPtr);
  CHECK(_ssboQueryDataLayoutPtr == _sqlCache->_cachedSsboQueryDataLayoutPtr);
  return _sqlCache->getAttributeDataBuffers(attrName);
}

SQLTypeInfo SqlQueryPolyDataTableJSON::getAttributeTypeInfo(
    const std::string& attrName) const {
  if (_query_was_in_situ) {
    auto itr = _perGpuData.begin();
    // all buffers should have the same set of attributes, so only need to check the first
    // one.
    RUNTIME_EX_ASSERT(itr != _perGpuData.end(),
                      _printInfo(true) +
                          ": Cannot get attribute type info for attribute " + attrName +
                          ". There is no line data defined.");
    const auto vbolayout = getVboQueryDataLayout();
    const auto ssbolayout = getSsboQueryDataLayout();
    CHECK(vbolayout);
    CHECK(ssbolayout);
    if (vbolayout->hasAttribute(attrName)) {
      CHECK(!itr->second.vbo || itr->second.vbo->hasBufferLayout(vbolayout));
      return vbolayout->getAttrSQLTypeInfoRef(attrName);
    }
    if (ssbolayout->hasAttribute(attrName)) {
      CHECK(!itr->second.ssbo || itr->second.ssbo->hasBufferLayout(ssbolayout));
      return ssbolayout->getAttrSQLTypeInfoRef(attrName);
    }
    THROW_RUNTIME_EX(_printInfo(true) + " attribute \"" + attrName +
                     "\" does not exist in the line data.");
    return SQLTypeInfo();
  }
  RUNTIME_EX_ASSERT(_sqlCache,
                    "Cannot get attribute type for attr \"" + attrName +
                        "\". The poly cache is undefined.");
  CHECK(!_vboQueryDataLayoutPtr ||
        _vboQueryDataLayoutPtr == _sqlCache->_cachedVboQueryDataLayoutPtr);
  CHECK(_ssboQueryDataLayoutPtr == _sqlCache->_cachedSsboQueryDataLayoutPtr);
  return _sqlCache->getAttributeTypeInfo(attrName);
}

QueryDataType SqlQueryPolyDataTableJSON::getAttributeType(
    const std::string& attrName) const {
  if (_query_was_in_situ) {
    return convertToQueryDataType(getAttributeGLType(attrName));
  }
  RUNTIME_EX_ASSERT(_sqlCache,
                    "Cannot get attribute type for attr \"" + attrName +
                        "\". The poly cache is undefined.");
  CHECK(!_vboQueryDataLayoutPtr ||
        _vboQueryDataLayoutPtr == _sqlCache->_cachedVboQueryDataLayoutPtr);
  CHECK(_ssboQueryDataLayoutPtr == _sqlCache->_cachedSsboQueryDataLayoutPtr);
  return _sqlCache->getAttributeType(attrName);
}

GLBufferAttrType SqlQueryPolyDataTableJSON::getAttributeGLType(
    const std::string& attrName) const {
  if (_query_was_in_situ) {
    // all buffers should have the same set of attributes, so only need to check the first
    // one.
    auto itr = _perGpuData.begin();
    RUNTIME_EX_ASSERT(itr != _perGpuData.end(),
                      _printInfo(true) + ": Cannot get attribute type for attribute " +
                          attrName + ". There is no poly data defined.");
    bool invbo = false;
    const auto vbolayout = getVboQueryDataLayout();
    const auto ssbolayout = getSsboQueryDataLayout();
    CHECK(vbolayout);
    CHECK(ssbolayout);
    const auto gllayout =
        ((invbo = vbolayout->hasAttribute(attrName))
             ? vbolayout->getBufferLayout()
             : (ssbolayout->hasAttribute(attrName) ? ssbolayout->getBufferLayout()
                                                   : nullptr));
    if (gllayout) {
      if (invbo) {
        CHECK(!itr->second.vbo || itr->second.vbo->hasBufferLayout(vbolayout));
      } else {
        CHECK(!itr->second.ssbo || itr->second.ssbo->hasBufferLayout(ssbolayout));
      }
      return gllayout->getAttributeType(attrName);
    }
    THROW_RUNTIME_EX(_printInfo(true) + " attribute \"" + attrName +
                     "\" does not exist in the poly data.");
    return GLBufferAttrType::INT;
  }
  RUNTIME_EX_ASSERT(_sqlCache,
                    "Cannot get attribute type for attr \"" + attrName +
                        "\". The poly cache is undefined.");
  CHECK(!_vboQueryDataLayoutPtr ||
        _vboQueryDataLayoutPtr == _sqlCache->_cachedVboQueryDataLayoutPtr);
  CHECK(_ssboQueryDataLayoutPtr == _sqlCache->_cachedSsboQueryDataLayoutPtr);
  return _sqlCache->getAttributeGLType(attrName);
}

GLBufferLayoutShPtr SqlQueryPolyDataTableJSON::getAttributeGLDataLayout(
    const std::string& attrName) {
  if (_query_was_in_situ) {
    // all buffers should have the same set of attributes, so only need to check the first
    // one.
    auto itr = _perGpuData.begin();
    RUNTIME_EX_ASSERT(itr != _perGpuData.end(),
                      _printInfo(true) + ": Cannot get layout for attribute \"" +
                          attrName + "\". There is no poly data defined.");
    bool invbo = false;
    const auto vbolayout = getVboQueryDataLayout();
    const auto ssbolayout = getSsboQueryDataLayout();
    CHECK(vbolayout);
    CHECK(ssbolayout);
    const auto gllayout =
        ((invbo = vbolayout->hasAttribute(attrName))
             ? vbolayout->getBufferLayout()
             : (ssbolayout->hasAttribute(attrName) ? ssbolayout->getBufferLayout()
                                                   : nullptr));
    if (gllayout) {
      if (invbo) {
        CHECK(!itr->second.vbo || itr->second.vbo->hasBufferLayout(vbolayout));
      } else {
        CHECK(!itr->second.ssbo || itr->second.ssbo->hasBufferLayout(ssbolayout));
      }
      return gllayout;
    }
    THROW_RUNTIME_EX(_printInfo(true) + " attribute \"" + attrName +
                     "\" does not exist in the poly data.");
    return nullptr;
  }
  RUNTIME_EX_ASSERT(
      _sqlCache,
      "Cannot get layout for attr \"" + attrName + "\". The poly cache is undefined.");
  CHECK(!_vboQueryDataLayoutPtr ||
        _vboQueryDataLayoutPtr == _sqlCache->_cachedVboQueryDataLayoutPtr);
  CHECK(_ssboQueryDataLayoutPtr == _sqlCache->_cachedSsboQueryDataLayoutPtr);
  return _sqlCache->getAttributeGLDataLayout(attrName);
}

int SqlQueryPolyDataTableJSON::numRows(const GpuId& gpuId) {
  if (_query_was_in_situ) {
    auto itr = _perGpuData.find(gpuId);
    RUNTIME_EX_ASSERT(
        itr != _perGpuData.end(),
        _printInfo(true) + ": Cannot find poly data on gpu " + std::to_string(gpuId));
    return (itr->second.ivbo_bounds ? itr->second.ivbo_bounds->numItems() : 0);
  }
  if (!_sqlCache) {
    return 0;
  }
  return _sqlCache->numRows(gpuId);
}

std::set<GpuId> SqlQueryPolyDataTableJSON::getUsedGpuIds() const {
  if (_query_was_in_situ) {
    std::set<GpuId> rtn;
    for (auto& itr : _perGpuData) {
      rtn.insert(itr.first);
    }
    return rtn;
  }
  RUNTIME_EX_ASSERT(_sqlCache, "Cannot get used gpus. The poly cache is undefined.");
  return _sqlCache->getUsedGpuIds();
}

SqlQueryPolyDataTableJSON::operator std::string() const {
  return _printInfo();
}

void SqlQueryPolyDataTableJSON::setRowsAndPolysPerRenderGroup(
    const GpuId& gpuId,
    const RowsAndPolysPerRenderGroup& rowsAndPolysPerRenderGroup) {
  if (_query_was_in_situ) {
    auto itr = _perGpuData.find(gpuId);
    RUNTIME_EX_ASSERT(
        itr != _perGpuData.end(),
        _printInfo(true) + ": Cannot find poly data on gpu " + std::to_string(gpuId));
    itr->second.rows_and_polys_per_render_group = rowsAndPolysPerRenderGroup;
    return;
  }
  CHECK(_sqlCache);
  _sqlCache->setRowsAndPolysPerRenderGroup(gpuId, rowsAndPolysPerRenderGroup);
}

const RowsAndPolysPerRenderGroup&
SqlQueryPolyDataTableJSON::getRowsAndPolysPerRenderGroup(const GpuId& gpuId) const {
  if (_query_was_in_situ) {
    auto itr = _perGpuData.find(gpuId);
    RUNTIME_EX_ASSERT(
        itr != _perGpuData.end(),
        _printInfo(true) + ": Cannot find poly data on gpu " + std::to_string(gpuId));
    return itr->second.rows_and_polys_per_render_group;
  }
  CHECK(_sqlCache);
  return _sqlCache->getRowsAndPolysPerRenderGroup(gpuId);
}

std::string SqlQueryPolyDataTableJSON::_printInfo(bool useClassSuffix) const {
  if (_query_was_in_situ) {
    return BaseQueryPolyDataTable::_printInfo();
  }
  std::string rtn = (_sqlCache ? _sqlCache->printInfo() + ", " : "") +
                    BaseQueryDataTableSQLJSON::_printInfo();

  if (useClassSuffix) {
    rtn = "SqlQueryPolyDataTableJSON(" + rtn + ")";
  }

  return rtn;
}

bool SqlQueryPolyDataTableJSON::_isInternalCacheUpToDate() {
  if (_query_was_in_situ) {
    return false;
  }
  const auto primaryTableName = getPrimaryTableName();
  const auto sqlStrToUsePtr = _getSqlStrToUse();
  auto rtn = _rootCachePtr->hasPolyTableGpuCache(primaryTableName, *sqlStrToUsePtr);
  if (rtn) {
    // Need to tell the poly cache manager that this cache will be used. This is necessary
    // in a scenario such as this:
    // There is a multi-layer render done with 2 poly layers. In between two renders,
    // 5 minutes passes (which is the cutoff time to consider a cache up-to-date or not).
    // The sql for the first layer doesn't change between renders, but the second does
    // and it references a different poly table which isn't cached yet. When the 2nd
    // layer's sql is executed, the cache for the first layer is considered unused and is
    // removed even tho it would be used here potentially.
    //
    // In the reverse scenario where the first layer changes, but the second layer doesn't
    // is ok because even tho the cache for the 2nd would be cleared when the 1st layer's
    // sql is executed, the 2nd layer would follow, realize it's cache doesn't exist,
    // and would re-run.
    //
    // TODO(croot): This could be improved by letting the cache manager know before any
    // data updates are performed of all the sql that will be used to render, and it would
    // hold on to those caches (or update all of them) before any queries are run. This is
    // a little tricky tho. This is the easiest fix for now and is generally a rare
    // instance.
    _rootCachePtr->polyCacheMap->notifyCacheToBeUsed(primaryTableName, *sqlStrToUsePtr);

    if (_sqlCache) {
      // now make sure we're pointing at a reasonable cache. If we have a scenario where
      // we're looking at overflow buffers that another layer is also using, the sqlCache
      // here could be cleared from the previous render, but rtn is true because the
      // overflow buffers exist from the other layer.
      rtn = rtn && !_sqlCache->isCleared();
    }
  }
  return rtn;
}

void SqlQueryPolyDataTableJSON::_updateFromJSONObj(const rapidjson::Value& obj,
                                                   const rapidjson::Pointer& objPath,
                                                   const bool force) {
  auto currSql = _sqlQueryStr;
  auto currTableInfo =
      _allTableInfo;  // copies the table info before they are changed in the following
                      // BaseQueryDataTableSQLJSON::_updateFromJSONObj()
                      // Used for extra validation.
                      // NOTE: this is copying a shared ptr. The original shared_ptr is
                      // being reset in the following
                      // BaseQueryDataTableSQLJSON::_updateFromJSONObj() so this should
                      // still be ok.
                      // TODO(croot): remove this if we parse/validate the sql in
                      // BaseQueryDataTableSQLJSON::_updateFromJSONObj()
  CHECK(currTableInfo);
  BaseQueryDataTableSQLJSON::_updateFromJSONObj(obj, objPath, force);
  CHECK(_allTableInfo);

  bool executeQuery = (currSql != _sqlQueryStr);

  auto itr = obj.FindMember("polysKey");
  if (itr != obj.MemberEnd()) {
    RUNTIME_EX_ASSERT(
        itr->value.IsString(),
        RapidJSONUtils::getJsonParseErrorStr(obj,
                                             "Poly data object \"" + _name +
                                                 "\" has a \"polysKey\" property, but it "
                                                 "is not a string. It must be a string"));
    if (!executeQuery) {
      executeQuery = _polysKey != itr->value.GetString();
    }
    _polysKey = itr->value.GetString();

    RUNTIME_EX_ASSERT(!_allTableInfo->empty() && !(*_allTableInfo)[0].tableName.empty(),
                      RapidJSONUtils::getJsonParseErrorStr(
                          obj,
                          "Poly data object \"" + _name +
                              "\" has a \"polysKey\" property and therefore requires a "
                              "\"dbTableName\" string property."));

  } else {
    if (_polysKey.size()) {
      executeQuery = true;
    }
    _polysKey = "";
  }

  // A "factsKey" indicates options to build up your query in the json
  // TODO(croot): deperecate this?
  itr = obj.FindMember("factsKey");
  if (itr != obj.MemberEnd()) {
    RUNTIME_EX_ASSERT(!_polysKey.empty(),
                      RapidJSONUtils::getJsonParseErrorStr(
                          obj,
                          "Poly data object \"" + _name +
                              "\" has a \"factsKey\" property and therefore requires a "
                              "\"polyKeys\" string property."));

    RUNTIME_EX_ASSERT(
        itr->value.IsString(),
        RapidJSONUtils::getJsonParseErrorStr(obj,
                                             "Poly data object \"" + _name +
                                                 "\" has a \"factsKey\" property, but it "
                                                 "is not a string. It must be a string"));
    if (!executeQuery) {
      executeQuery = _factsKey != itr->value.GetString();
    }
    _factsKey = itr->value.GetString();

    RUNTIME_EX_ASSERT((itr = obj.FindMember("factsTableName")) != obj.MemberEnd() &&
                          itr->value.IsString(),
                      RapidJSONUtils::getJsonParseErrorStr(
                          obj,
                          "Poly data object \"" + _name +
                              "\" has a \"factsKey\" property and therefore requires a "
                              "\"factsTableName\" string property."));
    if (!executeQuery) {
      executeQuery = _factsTableName != itr->value.GetString();
    }
    _factsTableName = itr->value.GetString();

    itr = obj.FindMember("aggExpr");
    if (itr != obj.MemberEnd()) {
      RUNTIME_EX_ASSERT(itr->value.IsString(),
                        RapidJSONUtils::getJsonParseErrorStr(
                            obj,
                            "Poly data object \"" + _name +
                                "\" has a \"aggExpr\" property, but it is not a string. "
                                "It must be a string."));
      if (!executeQuery) {
        executeQuery = _aggExpr != itr->value.GetString();
      }
      _aggExpr = itr->value.GetString();
    } else {
      if (_aggExpr.size()) {
        executeQuery = true;
      }
      _aggExpr = "";
    }

    itr = obj.FindMember("filterExpr");
    if (itr != obj.MemberEnd()) {
      RUNTIME_EX_ASSERT(itr->value.IsString(),
                        RapidJSONUtils::getJsonParseErrorStr(
                            obj,
                            "Poly data object \"" + _name +
                                "\" has a \"filterExpr\" property, but it is not a "
                                "string. It must be a string."));
      if (!executeQuery) {
        executeQuery = _filterExpr != itr->value.GetString();
      }
      _filterExpr = itr->value.GetString();
    } else {
      if (_filterExpr.size()) {
        executeQuery = true;
      }
      _filterExpr = "";
    }

  } else {
    if (_factsKey.size()) {
      executeQuery = true;
    }
    _factsKey = "";
    _aggExpr = "";
    _filterExpr = "";
    _factsTableName = "";
  }

  if (executeQuery) {
    // TODO(croot): do we only need to build the override sql
    // when executeQuery is true, or do we need to build it when
    // (force || !_isInternalCacheUpToDate()) also?
    // I think it only needs to be built only when executeQuery is true
    if (_hasExecutableSql() && !_polysKey.empty()) {
      if (!_factsKey.empty()) {
        _sqlQueryStrOverride = build_poly_render_query(getPrimaryTableName(),
                                                       _factsTableName,
                                                       _filterExpr,
                                                       _aggExpr,
                                                       _factsKey,
                                                       _polysKey);
      } else {
        _sqlQueryStrOverride = transform_to_poly_render_query(
            _sqlQueryStr, getPrimaryTableName(), _polysKey);
      }
    } else {
      _sqlQueryStrOverride = "";
    }

    // now parse the query to extract the table names. This is needed
    // before the _runQueryAndInitResources() call below to check that
    // the query and it's associated poly table is properly cached.

    // TODO(croot): eventually move this up into
    // BaseQueryDataTableSQLJSON::_updateFromJSONObj but polys are currently the only mark
    // that needs to do this in order to verify the cache.
    auto executor = _ctx->getExecutor();
    auto parseCB = _ctx->getQueryParseFunc();
    if (executor && parseCB) {
      auto renderTimerPtr = _ctx->getRenderTimer();
      auto sqlStrToUse = _getSqlStrToUse();
      auto renderParseInfo =
          parseCB(*renderTimerPtr, executor, *sqlStrToUse, &obj, _renderQueryType);

      auto& tableInfo = renderParseInfo.referenced_tables;
      CHECK(tableInfo.size() > 0);
      CHECK(_allTableInfo);
      LOG_IF(WARNING,
             !_allTableInfo->empty() &&
                 (*_allTableInfo)[0].tableName != tableInfo[0].tableName)
          << "The primary table to render \"" << tableInfo[0].tableName
          << "\" does not match the dbTableName json attribute: "
          << (*_allTableInfo)[0].tableName
          << ". Using the table referenced in the query.";

      _allTableInfo = std::make_shared<std::vector<DBTableInfo>>(std::move(tableInfo));

      if (!force && _isInternalCacheUpToDate()) {
        // grab data from existing poly cache rather than re-running query
        const auto sqlStrToUse = _getSqlStrToUse();
        _sqlCache = _rootCachePtr->polyCacheMap->getPolyTableCache(getPrimaryTableName(),
                                                                   *sqlStrToUse);
        CHECK(_sqlCache);
        const auto layouts = _sqlCache->getPolyBufferLayoutData();
        _vboQueryDataLayoutPtr = layouts.vboLayout;
        _ssboQueryDataLayoutPtr = layouts.ssboLayout;

        // now make sure the non-in-situ result set cache is up to date and we're pointing
        // to the right one.
        _resultRows = _sqlCache->getResultSet();
        _rowSetMemOwner = _sqlCache->getRowSetMemOwner();
        if (_resultRows) {
          // non-in-situ data, update cache
          _queryCachePtr = BaseQueryDataTableSQLJSON::_addNonInSituResultsToHitTestCache(
              _ctx->getRootGpuCache(),
              _resultRows,
              *sqlStrToUse,
              std::move(renderParseInfo.target_meta_info),
              _allTableInfo,
              _sqlCache->couldRunInSitu());
        } else {
          // no ResultRows so probably in-situ data
          // no cache
          _queryCachePtr = nullptr;
        }
      } else {
        _runQueryAndInitResources(_ctx->getRootGpuCache(), true, &obj);
      }
    } else {
      _runQueryAndInitResources(_ctx->getRootGpuCache(), true, &obj);
    }
  } else {
    LOG_IF(WARNING, _allTableInfo->size() && *_allTableInfo != *currTableInfo)
        << "The primary poly table to render \"" << (*currTableInfo)[0].tableName
        << "\" does not match the \"dbTableName\" json attribute: "
        << (*_allTableInfo)[0].tableName << ". Using the table referenced in the query.";
    _allTableInfo = currTableInfo;

    if (force || !_isInternalCacheUpToDate()) {
      // TODO(croot): validate the query here?
      // sql changed, re-run the query
      _runQueryAndInitResources(_ctx->getRootGpuCache(), true, &obj);
    }
  }
}

const std::string* SqlQueryPolyDataTableJSON::_getSqlStrToUse() const {
  return (_sqlQueryStrOverride.length() ? &_sqlQueryStrOverride : &_sqlQueryStr);
}

bool SqlQueryPolyDataTableJSON::_runQueryAndInitResources(
    const RootCacheShPtr& qrmPerGpuDataPtr,
    bool isInitializing,
    const rapidjson::Value* dataObj) {
  bool query_execd = false;
  if (!_justInitialized) {
    // first run the sql query, then initialize resources
    bool resetCache = false;
    auto sqlStrToUse = _getSqlStrToUse();
    std::string currPrimaryTableName = (_sqlCache ? getPrimaryTableName() : "");
    if (!_sqlCache || _sqlCache->isCleared() ||
        (currPrimaryTableName.size() &&
         _sqlCache->getPolyTableNameRef() != currPrimaryTableName) ||
        (resetCache = _sqlCache->getSqlQueryStrRef() != *sqlStrToUse) ||
        !_rootCachePtr->hasPolyTableGpuCache(_sqlCache->getPolyTableNameRef(),
                                             *sqlStrToUse)) {
      if (_sqlCache) {
        _rootCachePtr->polyCacheMap->notifyCacheRelease(
            _sqlCache, resetCache ? sqlStrToUse : nullptr);
      }
      resetCache = true;
    }

    _query_was_in_situ = false;

    query_execd = _executeQuery(dataObj, _sqlQueryStrOverride);

    if (_query_was_in_situ) {
      BaseQueryPolyDataTable::_initGpuResourcesFromBuffers(qrmPerGpuDataPtr, _name);
      // forget any cache from previous query
      _sqlCache = nullptr;
    } else if (resetCache) {
      _sqlCache = _rootCachePtr->polyCacheMap->getPolyTableCache(getPrimaryTableName(),
                                                                 *sqlStrToUse);
    }
  }

  _justInitialized = isInitializing;
  return query_execd;
}

bool SqlQueryPolyDataTableJSON::_initGpuResources(const RootCacheShPtr& qrmGpuCache) {
  // TODO(croot): only need to execute the query when
  // the query has changed -- which is currently handled in the _updateFromJSONObj method
  // but what if the tables themselves have changed? Should re-run query in that case
  // here.
  bool data_updated = false;
  if (!_isInternalCacheUpToDate()) {
    data_updated = _runQueryAndInitResources(qrmGpuCache, false);
  } else {
    _justInitialized = false;
  }
  return data_updated;
}

static rapidjson::Value::ConstMemberIterator validateCoordinate(
    const rapidjson::Value& obj,
    const std::string& coordName) {
  rapidjson::Value::ConstMemberIterator mitr = obj.FindMember(coordName.c_str());

  RUNTIME_EX_ASSERT(
      mitr != obj.MemberEnd(),
      RapidJSONUtils::getJsonParseErrorStr(
          obj, "Polygonal data is missing the \"" + coordName + "\" coordinate."));

  RUNTIME_EX_ASSERT(
      mitr->value.IsArray(),
      RapidJSONUtils::getJsonParseErrorStr(
          obj, "Polygonal data for coordinate \"" + coordName + "\" must be an array."));

  RUNTIME_EX_ASSERT(
      mitr->value.Size() > 0,
      RapidJSONUtils::getJsonParseErrorStr(
          obj, "Data for polygonal coordinate \"" + coordName + "\" is empty."));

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

  RUNTIME_EX_ASSERT(array->Size() >= 3,
                    RapidJSONUtils::getJsonParseErrorStr(
                        obj,
                        "Coordinate \"" + coordName +
                            "\" needs to have at least 3 values to create a polygon."));

  RUNTIME_EX_ASSERT((*array)[0].IsNumber(),
                    RapidJSONUtils::getJsonParseErrorStr(
                        obj, "Coordinate \"" + coordName + "\" must be a number."));

  return mitr;
}

template <typename T>
static void buildPolygonFromJSONObj(const rapidjson::Value& xarray,
                                    const rapidjson::Value& yarray,
                                    T& polyData) {
  typename T::datatype x, y;
  double x_d, y_d;

  polyData.beginRing();

  // NOTE: xarray & yarray have already been validated (both are arrays and are of the
  // same size)
  for (rapidjson::SizeType i = 0; i < xarray.Size(); i++) {
    RUNTIME_EX_ASSERT(
        xarray[i].IsNumber(),
        RapidJSONUtils::getJsonParseErrorStr(
            xarray,
            "Found a non-number at index " + std::to_string(i) +
                " in the \"x\" coord of the polygon. All coords must be numbers."));

    RUNTIME_EX_ASSERT(
        yarray[i].IsNumber(),
        RapidJSONUtils::getJsonParseErrorStr(
            yarray,
            "Found a non-number at index " + std::to_string(i) +
                " in the \"y\" coord of the polygon. All coords must be numbers."));

    x = RapidJSONUtils::getNumValFromJSONObj<typename T::datatype>(xarray[i]);
    y = RapidJSONUtils::getNumValFromJSONObj<typename T::datatype>(yarray[i]);

    // TODO(croot): provide some transform functions?
    // x_d = lon2x_d(x);
    // y_d = lat2y_d(y);

    x_d = static_cast<double>(x);
    y_d = static_cast<double>(y);

    polyData.addPoint(x_d, y_d);
  }

  polyData.endRing();
}

template <>
void TDataColumn<PolyData2dDS>::push_back(const std::string& val) {}

template <>
void TDataColumn<PolyData2dDS>::_initFromRowMajorJSONObj(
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

    mitrx = validateCoordinate(*vitr, PolyDataTable::xcoordName);
    mitry = validateCoordinate(*vitr, PolyDataTable::ycoordName);

    // We know after validation that the objects at mitrx & mitry are arrays > 0
    RUNTIME_EX_ASSERT(mitrx->value.Size() == mitry->value.Size(),
                      RapidJSONUtils::getJsonParseErrorStr(
                          *vitr,
                          "Item " + std::to_string(vitr - dataArrayObj.Begin()) +
                              " in data array has mismatched sizes in the \"x\" & \"y\" "
                              "coords. They must be the same length."));

    _columnDataPtr->emplace_back();
    if (mitrx->value[0].IsArray()) {
      _columnDataPtr->back().beginPoly();
      for (rapidjson::SizeType i = 0; i < mitrx->value.Size(); i++) {
        RUNTIME_EX_ASSERT(
            mitrx->value[i].IsArray() && mitry->value[i].IsArray() &&
                mitrx->value[i].Size() == mitry->value[i].Size(),
            RapidJSONUtils::getJsonParseErrorStr(
                *vitr,
                "Item " + std::to_string(i) +
                    " in data array has mismatched types/sizes in the \"x\" & \"y\" "
                    "coords. They must be the same type & same length."));

        buildPolygonFromJSONObj<PolyData2dDS>(
            mitrx->value[i], mitry->value[i], _columnDataPtr->back());
      }
      _columnDataPtr->back().endPoly();
    } else {
      _columnDataPtr->back().beginPoly();
      buildPolygonFromJSONObj<PolyData2dDS>(
          mitrx->value, mitry->value, _columnDataPtr->back());
      _columnDataPtr->back().endPoly();
    }
  }
}

template <>
QueryDataType TDataColumn<PolyData2dDS>::getColumnType() {
  return QueryDataType::POLYGON_DOUBLE;
}

template <typename T, bool INTERLEAVED>
static int populatePolyData(std::unique_ptr<char[]>& byteDataPtr,
                            TDataColumn<T>* polyDataCol) {
  // data size
  int dataSz = sizeof(typename T::datatype);

  // separator value
  const auto SEPARATOR_VAL = std::numeric_limits<typename T::datatype>::lowest();

  // the PolyData
  std::vector<T>* polyDataVec = polyDataCol->getColumnData().get();
  CHECK(polyDataVec);

  // first pass
  // count verts and determine expansion for repeats and separators
  int numTotalVerts = 0;
  for (const auto& pd : *polyDataVec) {
    // how many raw verts
    int numRawVerts = pd.numVerts();
    CHECK_GT(numRawVerts, 0);
    // how many rings
    int numRings = pd.ring_sizes.size();
    CHECK_GT(numRings, 0);
    // now we know how many repeats and separators will be inserted
    int numRepeatVerts = numRings * 3;
    int numSeparatorVerts = numRings - 1;
    // how many bounds verts
    int numBoundsVerts = 4;
    // total
    numTotalVerts += (numRawVerts + numRepeatVerts + numSeparatorVerts + numBoundsVerts);
  }

  // how many total bytes
  int numTotalBytes = numTotalVerts * dataSz * 2;

  // now we can make the output buffer
  byteDataPtr = std::make_unique<char[]>(numTotalBytes);
  char* byteData = byteDataPtr.get();
  CHECK(byteData);
  memset(byteData, 0x0, numTotalBytes);

  // second pass
  // copy in the verts, with repeats and separators
  if (INTERLEAVED) {
    // interleaved version
    int startBytes = 0;
    for (const auto& pd : *polyDataVec) {
      size_t numRings = pd.ring_sizes.size();
      CHECK_GE(numRings, 0);
      size_t lastRing = numRings - 1;
      int startVert = 0;
      for (size_t ring = 0; ring < numRings; ring++) {
        int rs = pd.ring_sizes[ring];
        CHECK_GE(rs, 3);
        // copy raw verts
        for (int i = 0; i < rs; ++i) {
          CHECK_LT(startBytes, numTotalBytes);
          memcpy(byteData + startBytes, &pd.x_coords[startVert + i], dataSz);
          startBytes += dataSz;
          CHECK_LT(startBytes, numTotalBytes);
          memcpy(byteData + startBytes, &pd.y_coords[startVert + i], dataSz);
          startBytes += dataSz;
        }
        // repeat first three verts
        for (int i = 0; i < 3; ++i) {
          CHECK_LT(startBytes, numTotalBytes);
          memcpy(byteData + startBytes, &pd.x_coords[startVert + i], dataSz);
          startBytes += dataSz;
          CHECK_LT(startBytes, numTotalBytes);
          memcpy(byteData + startBytes, &pd.y_coords[startVert + i], dataSz);
          startBytes += dataSz;
        }
        // separator between rings only
        if (ring < lastRing) {
          // separator
          CHECK_LT(startBytes, numTotalBytes);
          memcpy(byteData + startBytes, &SEPARATOR_VAL, dataSz);
          startBytes += dataSz;
          CHECK_LT(startBytes, numTotalBytes);
          memcpy(byteData + startBytes, &SEPARATOR_VAL, dataSz);
          startBytes += dataSz;
        }
        // next ring
        startVert += rs;
      }
      // bounds
      typename T::datatype bounds[8] = {pd.bounds.getMinPoint()[0],  // LL
                                        pd.bounds.getMinPoint()[1],
                                        pd.bounds.getMinPoint()[0],  // UL
                                        pd.bounds.getMaxPoint()[1],
                                        pd.bounds.getMaxPoint()[0],  // UR
                                        pd.bounds.getMaxPoint()[1],
                                        pd.bounds.getMaxPoint()[0],  // LR
                                        pd.bounds.getMinPoint()[1]};
      CHECK_LT(startBytes, numTotalBytes);
      memcpy(byteData + startBytes, &bounds, dataSz * 8);
      startBytes += dataSz * 8;
    }
    CHECK_EQ(startBytes, numTotalBytes);
  } else {
    // sequential version
    int startBytesX = 0;
    int startBytesY = numTotalVerts * dataSz;
    const size_t numBytes3 = 3 * dataSz;
    for (const auto& pd : *polyDataVec) {
      // x and y must be the same size
      CHECK(pd.x_coords.size() == pd.y_coords.size());
      size_t numRings = pd.ring_sizes.size();
      size_t lastRing = numRings - 1;
      int startVert = 0;
      for (size_t ring = 0; ring < numRings; ring++) {
        int rs = pd.ring_sizes[ring];
        CHECK_GE(rs, 3);
        // copy x and y raw verts
        const size_t numBytesRaw = rs * dataSz;
        CHECK_LT(startBytesX, numTotalBytes);
        CHECK_LT(startBytesY, numTotalBytes);
        memcpy(byteData + startBytesX, &pd.x_coords[startVert], numBytesRaw);
        memcpy(byteData + startBytesY, &pd.y_coords[startVert], numBytesRaw);
        // step
        startBytesX += numBytesRaw;
        startBytesY += numBytesRaw;
        // repeat and and y first three verts
        CHECK_LT(startBytesX, numTotalBytes);
        CHECK_LT(startBytesY, numTotalBytes);
        memcpy(byteData + startBytesX, &pd.x_coords[startVert], numBytes3);
        memcpy(byteData + startBytesY, &pd.y_coords[startVert], numBytes3);
        // step
        startBytesX += numBytes3;
        startBytesY += numBytes3;
        // separator between rings only
        if (ring < lastRing) {
          // separator
          CHECK_LT(startBytesX, numTotalBytes);
          CHECK_LT(startBytesY, numTotalBytes);
          memcpy(byteData + startBytesX, &SEPARATOR_VAL, dataSz);
          memcpy(byteData + startBytesY, &SEPARATOR_VAL, dataSz);
          // step
          startBytesX += dataSz;
          startBytesY += dataSz;
        }
        // next ring
        startVert += rs;
      }
      // bounds
      typename T::datatype boundsX[4] = {pd.bounds.getMinPoint()[0],   // LLX
                                         pd.bounds.getMinPoint()[0],   // ULX
                                         pd.bounds.getMaxPoint()[0],   // URX
                                         pd.bounds.getMaxPoint()[0]};  // LRX
      typename T::datatype boundsY[4] = {pd.bounds.getMinPoint()[1],   // LLY
                                         pd.bounds.getMaxPoint()[1],   // ULY
                                         pd.bounds.getMaxPoint()[1],   // URY
                                         pd.bounds.getMinPoint()[1]};  // LRY
      CHECK_LT(startBytesX, numTotalBytes);
      CHECK_LT(startBytesY, numTotalBytes);
      memcpy(byteData + startBytesX, &boundsX, dataSz * 4);
      memcpy(byteData + startBytesY, &boundsY, dataSz * 4);
      startBytesX += dataSz * 4;
      startBytesY += dataSz * 4;
    }
    CHECK_EQ(startBytesX, numTotalVerts * dataSz);
    CHECK_EQ(startBytesY, numTotalBytes);
  }

  // done
  return numTotalBytes;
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

DataColumnUqPtr createPolyDataColumnFromRowMajorObj(
    const std::string& columnName,
    const rapidjson::Value::ConstMemberIterator& x_coord,
    const rapidjson::Value::ConstMemberIterator& y_coord,
    const rapidjson::Value& dataArray) {
  const rapidjson::Value& xitem = getCoordStartItem(x_coord);
  const rapidjson::Value& yitem = getCoordStartItem(y_coord);
  // if (xitem.IsInt()) {
  //   RUNTIME_EX_ASSERT(
  //       yitem.IsInt(),
  //       RapidJSONUtils::getJsonParseErrorStr(dataArray, "x and y coordinates of the
  //       array are different types."));
  //   return DataColumnUqPtr(new TDataColumn<PolyData2d<int>>(columnName, dataArray,
  //   DataColumn::InitType::ROW_MAJOR));
  // } else if (xitem.IsUint()) {
  //   RUNTIME_EX_ASSERT(
  //       yitem.IsUint(),
  //       RapidJSONUtils::getJsonParseErrorStr(dataArray, "x and y coordinates of the
  //       array are different types."));
  //   return DataColumnUqPtr(
  //       new TDataColumn<PolyData2d<unsigned int>>(columnName, dataArray,
  //       DataColumn::InitType::ROW_MAJOR));
  // }
  DataColumnUqPtr polyDataColumnPtr;
  if (xitem.IsDouble()) {
    RUNTIME_EX_ASSERT(
        yitem.IsDouble(),
        RapidJSONUtils::getJsonParseErrorStr(
            dataArray, "x and y coordinates of the array are different types."));
    // TODO(croot): How do we properly handle floats?
    polyDataColumnPtr = std::make_unique<TDataColumn<PolyData2dDS>>(
        columnName, dataArray, DataColumn::InitType::ROW_MAJOR);
    auto polyDataColumn =
        dynamic_cast<TDataColumn<PolyData2dDS>*>(polyDataColumnPtr.get());
    CHECK(polyDataColumn != nullptr);
    return polyDataColumnPtr;
  } else {
    THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
        xitem,
        "Cannot create poly data. The JSON data type for the coordinates is not "
        "supported."));
  }
}

std::string PolyDataTable::defaultPolyDataColumnName = "__polydata__";

PolyDataTable::PolyDataTable(const QueryRendererContextShPtr& ctx,
                             const std::string& name,
                             const rapidjson::Value& obj,
                             const rapidjson::Pointer& objPath,
                             QueryDataTableType type,
                             bool buildIdColumn,
                             DataTable::VboType vboType)
    : BaseQueryPolyDataTable(type)
    , BaseQueryDataTableJSON(ctx, name, obj, objPath)
    , _vboType(vboType)
    , _numRows(0) {
  _buildPolyDataFromJSONObj(obj, objPath, buildIdColumn);
  _initGpuResources(ctx->getRootGpuCache());
}

PolyDataTable::~PolyDataTable() {}

bool PolyDataTable::hasData() const {
  // only need to check for vbo data here. If that doesn't exist, there would be no
  // geom to render
  for (auto& item : _perGpuData) {
    if (item.second.vbo && item.second.vbo->numVertices()) {
      return true;
    }
  }
  return false;
}

bool PolyDataTable::hasAttribute(const std::string& attrName) const {
  if (attrName == xcoordName || attrName == ycoordName) {
    return true;
  } else {
    const auto& nameLookup = _columns.get<DataColumn::ColumnName>();
    return (nameLookup.find(attrName) != nameLookup.end());
  }
}

std::set<std::string> PolyDataTable::getAllAttrNames() const {
  std::set<std::string> rtn = {xcoordName, ycoordName};
  for (auto& column : _columns) {
    rtn.insert(column->columnName);
  }
  return rtn;
}

QueryBufferWkPtr PolyDataTable::getAttributeDataBuffer(const GpuId& gpuId,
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

std::map<GpuId, QueryBufferWkPtr> PolyDataTable::getAttributeDataBuffers(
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

SQLTypeInfo PolyDataTable::getAttributeTypeInfo(const std::string& attrName) const {
  return QueryDataLayout::render_type_to_sql_type(getAttributeGLType(attrName));
}

QueryDataType PolyDataTable::getAttributeType(const std::string& attrName) const {
  return convertToQueryDataType(getAttributeGLType(attrName));
}

GLBufferAttrType PolyDataTable::getAttributeGLType(const std::string& attrName) const {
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
    THROW_RUNTIME_EX(std::string(*this) + ": attribute \"" + attrName +
                     "\" does not exist in table.");
  }

  return attrType;
}

GLBufferLayoutShPtr PolyDataTable::getAttributeGLDataLayout(const std::string& attrName) {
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
    THROW_RUNTIME_EX(std::string(*this) + ": attribute \"" + attrName +
                     "\" does not exist in table.");
  }

  return rtnlayout;
}

DataColumnShPtr PolyDataTable::getColumn(const std::string& columnName) {
  RUNTIME_EX_ASSERT(columnName != xcoordName && columnName != ycoordName,
                    std::string(*this) + " getColumn(): " + columnName +
                        " is embedded in a special column specific to the polygon and is "
                        "not supported for external use yet.");

  ColumnMap_by_name& nameLookup = _columns.get<DataColumn::ColumnName>();

  ColumnMap_by_name::iterator itr;
  RUNTIME_EX_ASSERT(
      (itr = nameLookup.find(columnName)) != nameLookup.end(),
      std::string(*this) + " getColumn(): column \"" + columnName + "\" does not exist.");

  return *itr;
}

PolyDataTable::operator std::string() const {
  return "PolyDataTable(" + BaseQueryPolyDataTable::_printInfo() + ") " +
         BaseQueryDataTableJSON::_printInfo();
}

void PolyDataTable::_updateFromJSONObj(const rapidjson::Value& obj,
                                       const rapidjson::Pointer& objPath,
                                       const bool force) {
  CHECK(false) << "PolyDataTable::_updateFromJSONObj() has yet to be implemented.";
}

void PolyDataTable::_readDataFromFile(const std::string& filename) {
  boost::filesystem::path p(filename);  // avoid repeated path construction below

  RUNTIME_EX_ASSERT(boost::filesystem::exists(p),
                    RapidJSONUtils::getJsonParseErrorStr(
                        _ctx->getUserWidgetIds(),
                        std::string(*this) + ": File " + filename + " does not exist."));

  RUNTIME_EX_ASSERT(
      boost::filesystem::is_regular_file(p),
      RapidJSONUtils::getJsonParseErrorStr(_ctx->getUserWidgetIds(),
                                           std::string(*this) + ": File " + filename +
                                               " is not a regular file. Cannot read "
                                               "contents to build a poly data table."));

  RUNTIME_EX_ASSERT(
      p.has_extension(),
      RapidJSONUtils::getJsonParseErrorStr(_ctx->getUserWidgetIds(),
                                           std::string(*this) + ": File " + filename +
                                               " does not have an extension. Cannot read "
                                               "contents to build a poly data table."));

  std::string ext = p.extension().string();
  boost::to_lower(ext);

  // TODO(croot): import from shapefile/geojson here

  THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
      _ctx->getUserWidgetIds(),
      std::string(*this) + ": File " + filename + " with extension \"" + ext +
          "\" is not a supported poly data file."));
}

void PolyDataTable::_buildPolyRowsFromJSONObj(const rapidjson::Value& obj) {
  // NOTE: obj has already been verified to be an array and have at least 1 item

  const rapidjson::Value& item = obj[0];

  RUNTIME_EX_ASSERT(item.IsObject(),
                    RapidJSONUtils::getJsonParseErrorStr(
                        _ctx->getUserWidgetIds(),
                        item,
                        "every row of JSON polygon data must be defined as an object."));

  rapidjson::Value::ConstMemberIterator mitr, mitrx, mitry;

  mitrx = validateCoordinate(item, xcoordName);
  mitry = validateCoordinate(item, ycoordName);

  RUNTIME_EX_ASSERT(item.FindMember("z") == item.MemberEnd(),
                    RapidJSONUtils::getJsonParseErrorStr(
                        _ctx->getUserWidgetIds(),
                        item,
                        "Z coordinates for polygons are currently unsupported."));

  _columns.push_back(
      createPolyDataColumnFromRowMajorObj(defaultPolyDataColumnName, mitrx, mitry, obj));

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
                            "Unsupported string for polygonal data column \"" + colName +
                                "\". Only color strings are currently supported."));
      _columns.push_back(
          DataTable::createColorDataColumnFromRowMajorObj(colName, mitr->value, obj));
    } else {
      THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
          _ctx->getUserWidgetIds(),
          item,
          "Unsupported type for polygonal data column \"" +
              std::string(mitr->name.GetString()) + "\""));
    }
  }
}

void PolyDataTable::_buildPolyDataFromJSONObj(const rapidjson::Value& obj,
                                              const rapidjson::Pointer& objPath,
                                              bool buildIdColumn) {
  RUNTIME_EX_ASSERT(obj.IsObject(),
                    RapidJSONUtils::getJsonParseErrorStr(
                        _ctx->getUserWidgetIds(),
                        obj,
                        "data must be an object. Cannot build data table from JSON."));

  rapidjson::Value::ConstMemberIterator mitr1;

  RUNTIME_EX_ASSERT(
      (mitr1 = obj.FindMember("format")) != obj.MemberEnd() && mitr1->value.IsString() &&
          std::string(mitr1->value.GetString()) == "polys",
      RapidJSONUtils::getJsonParseErrorStr(_ctx->getUserWidgetIds(),
                                           obj,
                                           "polygon data must have a \"format\" string "
                                           "property that is set to \"polys\""));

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
            _ctx->getUserWidgetIds(), mitr1->value, "there is no polygon data defined."));

    _buildPolyRowsFromJSONObj(mitr1->value);

  } else if ((mitr1 = obj.FindMember("url")) != obj.MemberEnd()) {
    RUNTIME_EX_ASSERT(
        mitr1->value.IsString(),
        RapidJSONUtils::getJsonParseErrorStr(
            _ctx->getUserWidgetIds(), obj, "\"url\" property must be a string."));

    _readDataFromFile(mitr1->value.GetString());
  } else {
    THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
        _ctx->getUserWidgetIds(),
        obj,
        "JSON data object must contain either a \"values\" or \"url\" property."));
  }

  // TODO(croot) - throw a warning instead if no data?
  RUNTIME_EX_ASSERT(
      _columns.size(),
      RapidJSONUtils::getJsonParseErrorStr(
          _ctx->getUserWidgetIds(), obj, "there are no columns in the poly data table."));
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

DataColumnShPtr PolyDataTable::_getPolyDataColumn() const {
  const auto& nameLookup = _columns.get<DataColumn::ColumnName>();
  auto polyitr = nameLookup.find(defaultPolyDataColumnName);
  CHECK(polyitr != nameLookup.end());

  return *polyitr;
}

void PolyDataTable::_initBuffers(BaseQueryPolyDataTable::PerGpuData& gpuData) const {
  if (gpuData.vbo == nullptr) {
    RootPerGpuDataShPtr qrmGpuData = gpuData.getRootPerGpuData();
    CHECK(qrmGpuData && qrmGpuData->deviceContextPtr);
    ::GfxDriver::DeviceContext::ContextGuard ctx_guard(qrmGpuData->deviceContextPtr.get(),
                                                       false);
    auto rsrcMgr = qrmGpuData->getResourceManagerShPtr().get();

    auto vboData = _createVBOData();
    gpuData.vbo = std::make_shared<QueryVertexBuffer>(rsrcMgr);
    gpuData.vbo->create(
        std::get<1>(vboData).get(), std::get<2>(vboData), std::get<0>(vboData));

    auto ssboData = _createSSBOData();
    gpuData.ssbo = std::make_shared<QueryShaderStorageBuffer>(rsrcMgr);
    gpuData.ssbo->create(
        std::get<1>(ssboData).get(), std::get<2>(ssboData), std::get<0>(ssboData));

    auto lineData = _createLineDrawData();
    gpuData.ivbo_lines = std::make_shared<QueryIndirectVbo>(rsrcMgr, lineData);

    auto polyData = _createPolyDrawData();
    gpuData.ivbo_polys = std::make_shared<QueryIndirectVbo>(rsrcMgr, polyData);

    auto boundsData = _createBoundsDrawData();
    gpuData.ivbo_bounds = std::make_shared<QueryIndirectVbo>(rsrcMgr, boundsData);
  }
}

std::tuple<GLBufferLayoutShPtr, std::unique_ptr<char[]>, size_t>
PolyDataTable::_createVBOData() const {
  auto qrmGpuCache = _ctx->getRootGpuCache();
  CHECK(qrmGpuCache);

  GLBufferLayoutShPtr vboLayoutPtr;
  QueryVertexBufferShPtr vbo;

  auto polyDataColumn = _getPolyDataColumn();

  switch (_vboType) {
    case DataTable::VboType::SEQUENTIAL: {
      vboLayoutPtr = std::make_shared<GLSequentialBufferLayout>();
      auto vboLayout = dynamic_cast<GLSequentialBufferLayout*>(vboLayoutPtr.get());

      // build up the layout of the vertex buffer

      // TODO(croot): We need to add per-vertex attributes here if we
      // support them ever, like fill/stroke color defined per vertex,
      // or varying stroke widths

      int numBytes = 0;

      std::unique_ptr<char[]> byteDataPtr;

      switch (polyDataColumn->getColumnType()) {
        case QueryDataType::POLYGON_DOUBLE: {
          vboLayout->addAttribute(xcoordName, GLBufferAttrType::DOUBLE);
          vboLayout->addAttribute(ycoordName, GLBufferAttrType::DOUBLE);

          auto tPolyDataColumn =
              dynamic_cast<TDataColumn<PolyData2dDS>*>(polyDataColumn.get());
          numBytes = populatePolyData<PolyData2dDS, false>(byteDataPtr, tPolyDataColumn);

        } break;
        default:
          THROW_RUNTIME_EX(std::string(*this) +
                           ": Column type for polygonal data is not supported. Cannot "
                           "build vertex buffer.");
          break;
      }

      return std::make_tuple(vboLayoutPtr, std::move(byteDataPtr), numBytes);

    } break;

    case DataTable::VboType::INTERLEAVED: {
      vboLayoutPtr = std::make_shared<GLInterleavedBufferLayout>();
      auto vboLayout = dynamic_cast<GLInterleavedBufferLayout*>(vboLayoutPtr.get());

      // build up the layout of the vertex buffer

      // TODO(croot): We need to add per-vertex attributes here if we
      // support them ever, like fill/stroke color defined per vertex,
      // or varying stroke widths

      int numBytes = 0;

      std::unique_ptr<char[]> byteDataPtr;

      switch (polyDataColumn->getColumnType()) {
        case QueryDataType::POLYGON_DOUBLE: {
          vboLayout->addAttribute(xcoordName, GLBufferAttrType::DOUBLE);
          vboLayout->addAttribute(ycoordName, GLBufferAttrType::DOUBLE);

          auto tPolyDataColumn =
              dynamic_cast<TDataColumn<PolyData2dDS>*>(polyDataColumn.get());
          numBytes = populatePolyData<PolyData2dDS, true>(byteDataPtr, tPolyDataColumn);

        } break;
        default:
          THROW_RUNTIME_EX(std::string(*this) +
                           ": Column type for polygonal data is not supported. Cannot "
                           "build vertex buffer.");
          break;
      }

      return std::make_tuple(vboLayoutPtr, std::move(byteDataPtr), numBytes);

    } break;
    case DataTable::VboType::INDIVIDUAL:
      // TODO: What kind of data structure should we do in this case? Should we do
      // one big unordered map, but there's only one item in the SEQUENTIAL &
      // INTERLEAVED case?
      THROW_RUNTIME_EX(
          std::string(*this) +
          ": Individual buffers for the poly data has yet to be implemented.")
      break;
  }

  return std::make_tuple(nullptr, nullptr, 0);
}

std::tuple<GLShaderBlockLayoutShPtr, std::unique_ptr<char[]>, size_t>
PolyDataTable::_createSSBOData() const {
  auto qrmGpuCache = _ctx->getRootGpuCache();
  CHECK(qrmGpuCache);

  GLShaderBlockLayoutShPtr blockLayoutPtr = std::make_shared<GLShaderBlockLayout>(
      GLBufferType::SHADER_STORAGE_BUFFER, ShaderBlockLayoutType::STD430);

  ColumnMap::iterator itr;

  // don't include the polydata column
  std::vector<std::pair<TypelessColumnData, int>> columnData(_columns.size() - 1);

  int idx = 0;
  blockLayoutPtr->beginAddingAttrs();
  for (itr = _columns.begin(); itr != _columns.end(); ++itr) {
    if ((*itr)->columnName == defaultPolyDataColumnName) {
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

  std::unique_ptr<char[]> byteDataPtr = std::make_unique<char[]>(numBytes);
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

  return std::make_tuple(blockLayoutPtr, std::move(byteDataPtr), numBytes);
}

std::vector<IndirectDrawVertexData> PolyDataTable::_createLineDrawData() const {
  std::vector<IndirectDrawVertexData> data;
  auto polyDataColumn = _getPolyDataColumn();

  switch (polyDataColumn->getColumnType()) {
    case QueryDataType::POLYGON_DOUBLE: {
      auto tPolyDataColumn =
          dynamic_cast<TDataColumn<PolyData2dDS>*>(polyDataColumn.get());
      std::vector<PolyData2dDS>* polyDataVec = tPolyDataColumn->getColumnData().get();

      unsigned int firstIndex = 0U;
      for (const auto& pd : *polyDataVec) {
        // all lines for row together
        unsigned int count = 0U;
        for (auto rs : pd.ring_sizes) {
          // ring plus three repeated points plus separator
          count += rs + 4;
        }
        // no separator after last ring of row
        count--;
        // store
        data.emplace_back(count, firstIndex);
        // next row
        firstIndex += count;
        // skip bounds
        firstIndex += 4;
      }

    } break;
    default:
      THROW_RUNTIME_EX(std::string(*this) +
                       ": Column type for polygonal data is not supported. Cannot build "
                       "vertex buffer.");
      break;
  }

  return data;
}

std::vector<IndirectDrawVertexData> PolyDataTable::_createPolyDrawData() const {
  std::vector<IndirectDrawVertexData> data;
  auto polyDataColumn = _getPolyDataColumn();

  switch (polyDataColumn->getColumnType()) {
    case QueryDataType::POLYGON_DOUBLE: {
      auto tPolyDataColumn =
          dynamic_cast<TDataColumn<PolyData2dDS>*>(polyDataColumn.get());
      std::vector<PolyData2dDS>* polyDataVec = tPolyDataColumn->getColumnData().get();

      unsigned int firstIndex = 0U;
      for (const auto& pd : *polyDataVec) {
        // all polys for row individually
        size_t numRings = pd.ring_sizes.size();
        size_t lastRing = numRings - 1;
        for (size_t ring = 0; ring < numRings; ring++) {
          // ring only
          unsigned int count = pd.ring_sizes[ring];
          data.emplace_back(count, firstIndex);
          // skip repeated points
          firstIndex += count + 3;
          // skip separator?
          if (ring < lastRing) {
            firstIndex++;
          }
        }
        // skip bounds
        firstIndex += 4;
      }

    } break;
    default:
      THROW_RUNTIME_EX(std::string(*this) +
                       ": Column type for polygonal data is not supported. Cannot build "
                       "vertex buffer.");
      break;
  }

  return data;
}

std::vector<IndirectDrawVertexData> PolyDataTable::_createBoundsDrawData() const {
  std::vector<IndirectDrawVertexData> data;
  auto polyDataColumn = _getPolyDataColumn();

  switch (polyDataColumn->getColumnType()) {
    case QueryDataType::POLYGON_DOUBLE: {
      auto tPolyDataColumn =
          dynamic_cast<TDataColumn<PolyData2dDS>*>(polyDataColumn.get());
      std::vector<PolyData2dDS>* polyDataVec = tPolyDataColumn->getColumnData().get();

      unsigned int firstIndex = 0U;
      for (const auto& pd : *polyDataVec) {
        // all lines for row together
        unsigned int count = 0U;
        for (auto rs : pd.ring_sizes) {
          // ring plus three repeated points plus separator
          count += rs + 4;
        }
        // no separator after last ring of row
        count--;
        // next four are the bounds
        data.emplace_back(4, firstIndex + count);
        // next row
        firstIndex += count;
        // skip bounds
        firstIndex += 4;
      }

    } break;
    default:
      THROW_RUNTIME_EX(std::string(*this) +
                       ": Column type for polygonal data is not supported. Cannot build "
                       "vertex buffer.");
      break;
  }

  return data;
}

bool PolyDataTable::_initGpuResources(const RootCacheShPtr& qrmGpuCache) {
  BaseQueryPolyDataTable::_initGpuResourcesFromBuffers(qrmGpuCache);
  return false;  // the actual data was not updated here, so returning false
}

}  // namespace QueryRenderer
