#include "QueryRenderer/Data/QueryDataTable.h"

#include <sstream>

#include <boost/algorithm/string.hpp>
#include <boost/filesystem.hpp>

#include "GfxDriver/RenderLogger.h"
#include "GfxDriver/Resources/BufferLayout.h"
#include "QueryEngine/Execute.h"
#include "QueryRenderer/Data/Utils.h"
#include "QueryRenderer/GlobalRenderContext.h"
#include "QueryRenderer/QueryRendererContext.h"
#include "QueryRenderer/Utils/StringUtils.h"

namespace QueryRenderer {

using ::GfxDriver::BufferAttrType;
using ::GfxDriver::BufferLayoutShPtr;
using ::GfxDriver::ColorHCL;
using ::GfxDriver::ColorHSL;
using ::GfxDriver::ColorLAB;
using ::GfxDriver::ColorRGBA;
using ::GfxDriver::ColorUnion;
using ::GfxDriver::InterleavedBufferLayout;
using ::GfxDriver::SequentialBufferLayout;

std::set<GpuId> BaseQueryDataTableVBO::getUsedGpuIds() const {
  std::set<GpuId> rtn;

  for (auto& itr : _perGpuData) {
    rtn.insert(itr.first);
  }
  RENDER_LOG_SCOPE_P(rtn);

  return rtn;
}

void BaseQueryDataTableVBO::_initGpuResourcesFromBuffers(
    const GlobalRenderContext& globalContext,
    const QueryDataLayoutShPtr& layoutPtr) {
  RENDER_LOG_SCOPE();
  // TODO(croot): collapse this function into a parent class as it is nearly identical
  // to BaseQueryPolyDataTable::_initGpuResourcesFromBuffers()

  std::vector<GpuId> unusedGpus;
  switch (getType()) {
    case QueryDataTableType::EMBEDDED:
    case QueryDataTableType::URL: {
      // forcing these tables to always be on the first gpu
      auto& qrm_per_gpu_data = globalContext.getRootPerGpuData();
      auto itr = qrm_per_gpu_data.begin();
      if (_perGpuData.find((*itr)->getGpuId()) == _perGpuData.end()) {
        _perGpuData.emplace(std::piecewise_construct,
                            std::forward_as_tuple((*itr)->getGpuId()),
                            std::forward_as_tuple(**itr));
      }

      for (++itr; itr != qrm_per_gpu_data.end(); ++itr) {
        unusedGpus.push_back((*itr)->getGpuId());
      }

      break;
    }
    case QueryDataTableType::SQLQUERY: {
      // Must have a layout. If not, there's no data from the query.
      if (layoutPtr) {
        for (const auto& item : globalContext.getRootPerGpuData()) {
          auto used_bytes = item->getQueryResultBuffer()->getNumUsedBytes(layoutPtr);
          RENDER_LOG() << "gpu " << item->getGpuId() << " result buffer " << used_bytes
                       << " bytes";
          if (used_bytes > 0) {
            if (_perGpuData.find(item->getGpuId()) == _perGpuData.end()) {
              auto rtn = _perGpuData.emplace(std::piecewise_construct,
                                             std::forward_as_tuple(item->getGpuId()),
                                             std::forward_as_tuple(*item));
              rtn.first->second.vbo = item->getQueryResultBufferShPtr();
            }
          } else {
            RENDER_LOG() << "unusedGpu - " << item->getGpuId();
            unusedGpus.push_back(item->getGpuId());
          }
        }
      } else {
        RENDER_LOG() << "no layout, clearing perGpuData map";
        _perGpuData.clear();
      }
      break;
    }
    default:
      THROW_RUNTIME_EX("Unsupported data table type for mult-gpu configuration: " +
                       std::to_string(static_cast<int>(getType())));
  }

  RENDER_LOG() << "erasing per gpu data for " << unusedGpus.size() << " gpus";
  for (auto gpuId : unusedGpus) {
    _perGpuData.erase(gpuId);
  }
}

SqlQueryDataTableJSON::SqlQueryDataTableJSON(QueryRendererContext& ctx,
                                             const std::string& name,
                                             const JSONLocation& json_loc)
    : BaseQueryDataTableVBO(QueryDataTableType::SQLQUERY)
    , BaseQueryDataTableSQLJSON(ctx, name, json_loc, RenderQuerySpecialtyType::NONE)
    , _justInitialized(false) {
  _updateFromJSONObj(json_loc);
}

bool SqlQueryDataTableJSON::hasData() const {
  auto vbolayout = getVboQueryDataLayout();
  for (auto& item : _perGpuData) {
    if (item.second.vbo && item.second.vbo->numVertices(vbolayout)) {
      return true;
    }
  }
  return false;
}

bool SqlQueryDataTableJSON::hasAttribute(const std::string& attrName) const {
  const auto layout = getVboQueryDataLayout();
  return (layout ? layout->hasAttribute(attrName) : false);
}

std::set<std::string> SqlQueryDataTableJSON::getAllAttrNames() const {
  const auto layout = getVboQueryDataLayout();
  if (layout) {
    const auto attrs = layout->getAllAttrNames();
    return std::set<std::string>(attrs.begin(), attrs.end());
  }
  return {};
}

QueryLayoutBufferWkPtr SqlQueryDataTableJSON::getAttributeDataBuffer(
    const GpuId& gpuId,
    const std::string& attrName) {
  auto itr = _perGpuData.find(gpuId);

  RUNTIME_EX_ASSERT(
      itr != _perGpuData.end(),
      createJSONRefError("Cannot find data VBO for gpu " + std::to_string(gpuId) +
                         ". Used gpus: " + to_string(getUsedGpuIds())));

  RUNTIME_EX_ASSERT(
      itr->second.vbo,
      createJSONRefError("Cannot get the data buffer for " + attrName + " in table " +
                         getPrimaryTableName() +
                         ". The table's vbo has not been initialized yet."));

  auto layout = getVboQueryDataLayout();
  CHECK(layout);
  RUNTIME_EX_ASSERT(
      itr->second.vbo->hasAttribute(attrName, layout.get()),
      createJSONRefError("Attribute \"" + attrName + "\" does not exist in VBO."));

  return itr->second.vbo;
}

std::map<GpuId, QueryLayoutBufferWkPtr> SqlQueryDataTableJSON::getAttributeDataBuffers(
    const std::string& attrName) {
  std::map<GpuId, QueryLayoutBufferWkPtr> rtn;

  for (auto& itr : _perGpuData) {
    rtn.insert({itr.first, itr.second.vbo});
  }

  return rtn;
}

SQLTypeInfo SqlQueryDataTableJSON::getAttributeTypeInfo(
    const std::string& attrName) const {
  auto layout = getVboQueryDataLayout();
  RUNTIME_EX_ASSERT(
      layout,
      createJSONRefError("Cannot get the layout for attribute \"" + attrName +
                         "\". The vega data table has no data."));
  return layout->getAttrSQLTypeInfoRef(attrName);
}

QueryDataType SqlQueryDataTableJSON::getAttributeType(const std::string& attrName) const {
  return convertToQueryDataType(getAttributeGLType(attrName));
}

BufferAttrType SqlQueryDataTableJSON::getAttributeGLType(
    const std::string& attrName) const {
  const auto layout = getVboQueryDataLayout();
  RUNTIME_EX_ASSERT(
      layout,
      createJSONRefError("Cannot get attribute type for attribute \"" + attrName +
                         "\" in vega table \"" + getName() +
                         "\". The table has not been initialized with data yet."));

  return layout->getBufferLayout()->getAttributeType(attrName);
}

BufferLayoutShPtr SqlQueryDataTableJSON::getAttributeGLDataLayout(
    const std::string& attrName) {
  auto layout = getVboQueryDataLayout();
  RUNTIME_EX_ASSERT(
      layout,
      createJSONRefError("Cannot get the layout for attribute \"" + attrName +
                         "\". The vega data table has no data."));
  RUNTIME_EX_ASSERT(layout->hasAttribute(attrName),
                    createJSONRefError("Cannot find a layout for the attribute \"" +
                                       attrName + "\" in the vega data table."));
  return layout->getBufferLayout();
}

int SqlQueryDataTableJSON::numRows(const GpuId& gpuId) {
  auto itr = _perGpuData.find(gpuId);

  RUNTIME_EX_ASSERT(
      itr != _perGpuData.end(),
      createJSONRefError("Cannot find number of rows for column data VBO on gpu " +
                         std::to_string(gpuId)));

  return itr->second.vbo->numVertices(_vboQueryDataLayoutPtr);
}

QueryDataLayoutShPtr SqlQueryDataTableJSON::getVboQueryDataLayout() const {
  auto rtn = BaseQueryDataTableSQLJSON::getVboQueryDataLayout();
  if (rtn) {
    return rtn;
  }

  if (_perGpuData.empty()) {
    return nullptr;
  }

  auto itr = _perGpuData.begin();

  RUNTIME_EX_ASSERT(itr->second.vbo != nullptr,
                    createJSONRefError("Cannot get query data layout. The data has no "
                                       "query results defined in the buffer."));

  auto resultBuffer = dynamic_cast<QueryVertexBuffer*>(itr->second.vbo.get());
  CHECK(resultBuffer);

  return resultBuffer->getQueryDataLayout();
}

bool SqlQueryDataTableJSON::_isInternalCacheUpToDate() {
  RENDER_LOG_SCOPE();
  if (_perGpuData.size()) {
    RENDER_LOG() << "_perGpuData.size = " << _perGpuData.size();
    if (!_vboQueryDataLayoutPtr) {
      RENDER_LOG() << "_vboQueryDataLayoutPtr == null";
      return false;
    }

    for (auto itr = _perGpuData.begin(); itr != _perGpuData.end(); ++itr) {
      if (!itr->second.vbo->hasBufferLayout(_vboQueryDataLayoutPtr)) {
        RENDER_LOG() << "missing buffer layout for gpu: " << itr->second.getGpuId();
        return false;
      }
    }
  }

  return true;
}

void SqlQueryDataTableJSON::_updateFromJSONObj(const JSONLocation& json_loc,
                                               const bool force) {
  RENDER_LOG_SCOPE();
  auto currSql = _sqlQueryStr;
  auto currRenderOpts = _queryOpts;
  BaseQueryDataTableSQLJSON::_updateFromJSONObj(json_loc, force);

  if (currSql != _sqlQueryStr || currRenderOpts != _queryOpts || force ||
      !_isInternalCacheUpToDate()) {
    RENDER_LOG() << "** sql changed, rerunning query **";
    // sql changed, re-run the query
    _runQueryAndInitResources(_ctx.getGlobalContext(), true, &json_loc);
  }
}

bool SqlQueryDataTableJSON::_runQueryAndInitResources(
    const GlobalRenderContext& globalContext,
    const bool isInitializing,
    const JSONLocation* json_loc) {
  RENDER_LOG_SCOPE();
  bool query_execd = false;
  if (!_justInitialized) {
    // first run the sql query, then initialize resources
    query_execd = _executeQuery(json_loc);
    if (!query_execd) {
      // the query/results didn't change, so we can clear the byte offset state
      _currBufOffsetBytes.clear();
    }

    auto currLayout = _vboQueryDataLayoutPtr;

    // now initialize resources
    BaseQueryDataTableVBO::_initGpuResourcesFromBuffers(globalContext, currLayout);

    if (!currLayout && _perGpuData.size()) {
      currLayout = getVboQueryDataLayout();
    }

    for (auto itr = _currBufOffsetBytes.begin(); itr != _currBufOffsetBytes.end();) {
      if (_perGpuData.find(itr->first) == _perGpuData.end()) {
        itr = _currBufOffsetBytes.erase(itr);
      } else {
        itr++;
      }
    }

    std::for_each(_perGpuData.begin(), _perGpuData.end(), [&](const auto& pitr) {
      auto offset = pitr.second.vbo->getLayoutOffsetBytes(currLayout);
      auto itr = _currBufOffsetBytes.find(pitr.first);
      if (itr == _currBufOffsetBytes.end()) {
        _currBufOffsetBytes.emplace(pitr.first, offset);
      } else if (itr->second != offset) {
        itr->second = offset;
        _layoutChangedFlags |= QDTLayoutChangedFlags::kVboOffset;
      }
    });
  }

  _justInitialized = isInitializing;
  return query_execd;
}

bool SqlQueryDataTableJSON::_initGpuResources(const GlobalRenderContext& globalContext) {
  RENDER_LOG_SCOPE();
  bool data_updated = false;
  if (!_justInitialized) {
    if (!_isInternalCacheUpToDate()) {
      data_updated = _runQueryAndInitResources(globalContext, false);
    }
  } else {
    _justInitialized = false;
  }
  RENDER_LOG() << "data updated: " << (data_updated ? "true" : "false");
  return data_updated;
}

const std::string DataTable::defaultIdColumnName = "rowid";

DataColumnUqPtr DataTable::createDataColumnFromRowMajorObj(
    const std::string& columnName,
    const JSONLocation& row_item_loc,
    const JSONLocation& array_loc) {
  if (row_item_loc.isInt()) {
    return DataColumnUqPtr(
        new TDataColumn<int>(columnName, array_loc, DataColumn::InitType::ROW_MAJOR));
  } else if (row_item_loc.isUint()) {
    return DataColumnUqPtr(new TDataColumn<unsigned int>(
        columnName, array_loc, DataColumn::InitType::ROW_MAJOR));
  } else if (row_item_loc.isDouble()) {
    // TODO(croot): How do we properly handle floats?
    return DataColumnUqPtr(
        new TDataColumn<double>(columnName, array_loc, DataColumn::InitType::ROW_MAJOR));
  } else if (row_item_loc.isBool()) {
    // TODO(croot): How do we properly handle bools?
    return DataColumnUqPtr(new TDataColumn<unsigned int>(
        columnName, array_loc, DataColumn::InitType::ROW_MAJOR));
  } else {
    THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
        row_item_loc,
        "Cannot create data column for column \"" + columnName +
            "\". The JSON data for the column is not supported."));
  }
  return nullptr;
}

DataColumnUqPtr DataTable::createColorDataColumnFromRowMajorObj(
    const std::string& columnName,
    const JSONLocation& row_item_loc,
    const JSONLocation& array_loc) {
  RUNTIME_EX_ASSERT(
      row_item_loc.isString(),
      RapidJSONUtils::createJsonParseError(row_item_loc,
                                           "Cannot create color column \"" + columnName +
                                               "\". Colors must be defined as strings."));

  auto colorType = ::GfxDriver::getColorTypeFromColorString(row_item_loc.getString());
  switch (colorType) {
    case ::GfxDriver::ColorType::RGBA:
      return DataColumnUqPtr(new TDataColumn<ColorRGBA>(
          columnName, array_loc, DataColumn::InitType::ROW_MAJOR));
      break;
    case ::GfxDriver::ColorType::HSL:
      return DataColumnUqPtr(new TDataColumn<ColorHSL>(
          columnName, array_loc, DataColumn::InitType::ROW_MAJOR));
      break;
    case ::GfxDriver::ColorType::LAB:
      return DataColumnUqPtr(new TDataColumn<ColorLAB>(
          columnName, array_loc, DataColumn::InitType::ROW_MAJOR));
      break;
    case ::GfxDriver::ColorType::HCL:
      return DataColumnUqPtr(new TDataColumn<ColorHCL>(
          columnName, array_loc, DataColumn::InitType::ROW_MAJOR));
      break;
    default:
      THROW_RUNTIME_EX("Color type " + std::to_string(static_cast<int>(colorType)) +
                       " is not a supported data table column type");
      break;
  }
  return nullptr;
}

DataTable::DataTable(QueryRendererContext& ctx,
                     const std::string& name,
                     const JSONLocation& json_loc,
                     QueryDataTableType type,
                     bool buildIdColumn,
                     VboType vboType)
    : BaseQueryDataTableVBO(type)
    , BaseQueryDataTableJSON(ctx, name, json_loc)
    , _vboType(vboType)
    , _numRows(0) {
  _initGpuResources(ctx.getGlobalContext());
  _buildColumnsFromJSONObj(json_loc, buildIdColumn);
}

void DataTable::_readFromCsvFile(const std::string& filename) {
  // // typedef boost::escaped_list_separator<char> char_separator;
  // // typedef boost::tokenizer<char_separator> tokenizer;

  // typedef std::regex_token_iterator<std::string::iterator> tokenizer;

  // // static const std::regex sep("\\b\\s*,*\\s*\\b");
  // static const std::regex sep("\\b[\\s,]+");
  // // static const std::regex sep("\\s+");

  // std::string line;
  // std::ifstream inFile(filename.c_str());

  // // TODO: check for errors and throw exceptions on bad reads, eofs, etc.

  // // get the first line. There needs to be header info in the first line:
  // std::getline(inFile, line);

  // tokenizer tok_itr, tok_end;

  // // TODO: use a set in order to error on same column name
  // std::vector<std::string> colNames;

  // for (tok_itr = tokenizer(line.begin(), line.end(), sep, -1); tok_itr != tok_end;
  // ++tok_itr) {
  //   colNames.push_back(*tok_itr);
  // }

  // // Now iterate through the first line of data to determine types
  // std::getline(inFile, line);

  // int idx = 0;
  // for (idx = 0, tok_itr = tokenizer(line.begin(), line.end(), sep, -1); tok_itr !=
  // tok_end; ++tok_itr, ++idx) {
  //   // TODO: what if there are not enough or too many tokens in this line?
  //   _columns.push_back(createDataColumnFromString(colNames[idx], *tok_itr));
  // }

  // // now get the rest of the data
  // int linecnt = 2;
  // while (std::getline(inFile, line)) {
  //   for (idx = 0, tok_itr = tokenizer(line.begin(), line.end(), sep, -1); tok_itr !=
  //   tok_end; ++tok_itr, ++idx) {
  //     // TODO: what if there are not enough or too many tokens in this line?
  //     _columns[idx]->push_back(*tok_itr);
  //   }
  //   ++linecnt;

  //   if (linecnt % 5000 == 0) {
  //     std::cout << "line cnt update: " << linecnt << std::endl;
  //   }
  // }

  // inFile.close();
}

void DataTable::_readDataFromFile(const std::string& filename) {
  boost::filesystem::path p(filename);  // avoid repeated path construction below

  RUNTIME_EX_ASSERT(boost::filesystem::exists(p),
                    createJSONRefError("File " + filename + " does not exist."));

  RUNTIME_EX_ASSERT(
      boost::filesystem::is_regular_file(p),
      createJSONRefError(
          "File " + filename +
          " is not a regular file. Cannot read contents to build a data table."));

  RUNTIME_EX_ASSERT(
      p.has_extension(),
      createJSONRefError(
          "File " + filename +
          " does not have an extension. Cannot read contents to build a data table."));

  std::string ext = p.extension().string();
  boost::to_lower(ext);

  if (ext == ".csv") {
    _readFromCsvFile(filename);
  } else {
    THROW_RUNTIME_EX(createJSONRefError("File " + filename + " with extension \"" + ext +
                                        "\" is not a supported data file."));
  }
}

void DataTable::_buildColumnsFromJSONObj(const JSONLocation& json_loc,
                                         bool buildIdColumn) {
  RUNTIME_EX_ASSERT(
      json_loc.isObject(),
      RapidJSONUtils::createJsonParseError(
          json_loc, "Data must be an object. Cannot build data table from JSON."));

  bool isObject = false;
  auto data_loc = json_loc.getMember(JSONSchema_v1::Data::kValuesProp);
  if (data_loc.isValid()) {
    RUNTIME_EX_ASSERT((isObject = data_loc.isObject()) || data_loc.isArray(),
                      RapidJSONUtils::createJsonParseError(
                          data_loc,
                          "\"" + std::string(JSONSchema_v1::Data::kValuesProp) +
                              "\" property in the json must be an object or an array."));

    if (isObject) {
      // in column format
      // TODO: fill out
      THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
          data_loc, "Column format not supported yet."));
    } else {
      // in row format in an array

      // TODO(croot) - should we just log a warning if no data is supplied instead?
      RUNTIME_EX_ASSERT(
          data_loc.size() > 0,
          RapidJSONUtils::createJsonParseError(data_loc, "There is no data defined."));

      const auto values_item_loc = data_loc[0];
      RUNTIME_EX_ASSERT(
          values_item_loc.isObject(),
          RapidJSONUtils::createJsonParseError(
              values_item_loc, "Every row of JSON data must be defined as an object."));

      for (const auto& member_name : values_item_loc.getMemberNames()) {
        const auto prop_loc = values_item_loc[member_name];
        // TODO: Support strings? bools? Anything else?
        if (prop_loc.isNumber()) {
          _columns.push_back(
              createDataColumnFromRowMajorObj(member_name, prop_loc, data_loc));
        } else if (prop_loc.isString()) {
          const std::string val = prop_loc.getString();
          if (::GfxDriver::isColorString(val)) {
            _columns.push_back(
                createColorDataColumnFromRowMajorObj(member_name, prop_loc, data_loc));
          } else {
            THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
                prop_loc,
                "Currently only color strings are supported in embedded data tables. \"" +
                    val + "\" is not a valid color string."));
          }
        } else if (prop_loc.isBool()) {
          _columns.push_back(
              createDataColumnFromRowMajorObj(member_name, prop_loc, data_loc));
        }
      }
    }
  } else if ((data_loc = json_loc.getMember(JSONSchema_v1::Data::kUrlProp)).isValid()) {
    RUNTIME_EX_ASSERT(data_loc.isString(),
                      RapidJSONUtils::createJsonParseError(
                          data_loc,
                          "\"" + std::string(JSONSchema_v1::Data::kUrlProp) +
                              "\" property must be a string."));

    _readDataFromFile(data_loc.getString());
  } else {
    THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
        json_loc,
        "JSON data object must contain either a \"" +
            std::string(JSONSchema_v1::Data::kValuesProp) + "\" or \"" +
            std::string(JSONSchema_v1::Data::kUrlProp) + "\" property."));
  }

  // TODO(croot) - throw a warning instead if no data?
  RUNTIME_EX_ASSERT(_columns.size(),
                    RapidJSONUtils::createJsonParseError(
                        data_loc, "There are no columns in the data table."));
  _numRows = (*_columns.begin())->size();

  if (buildIdColumn) {
    TDataColumn<unsigned int>* idColumn =
        new TDataColumn<unsigned int>(defaultIdColumnName, _numRows);

    for (int i = 0; i < _numRows; ++i) {
      (*idColumn)[i] = i;
    }

    _columns.push_back(DataColumnUqPtr(idColumn));
  }
}

bool DataTable::hasData() const {
  for (auto& item : _perGpuData) {
    if (item.second.vbo && item.second.vbo->numVertices()) {
      return true;
    }
  }
  return false;
}

std::set<std::string> DataTable::getAllAttrNames() const {
  std::set<std::string> rtn;
  for (auto& item : _columns) {
    rtn.insert(item->columnName);
  }
  return rtn;
}

SQLTypeInfo DataTable::getAttributeTypeInfo(const std::string& attrName) const {
  return QueryDataLayout::render_type_to_sql_type(getAttributeGLType(attrName));
}

QueryDataType DataTable::getAttributeType(const std::string& attrName) const {
  const auto& nameLookup = _columns.get<DataColumn::ColumnName>();

  ColumnMap_by_name::iterator itr;
  RUNTIME_EX_ASSERT((itr = nameLookup.find(attrName)) != nameLookup.end(),
                    createJSONRefError("Cannot get attribute type for column \"" +
                                       attrName + "\". Column does not exist."));

  return (*itr)->getColumnType();
}

BufferAttrType DataTable::getAttributeGLType(const std::string& attrName) const {
  // all vbos should have the same set of columns, so only need to check the first one.
  auto itr = _perGpuData.begin();
  CHECK(itr != _perGpuData.end());
  _initBuffers(itr->second);
  return itr->second.vbo->getAttributeType(attrName);
}

BufferLayoutShPtr DataTable::getAttributeGLDataLayout(const std::string& attrName) {
  auto itr = _perGpuData.begin();
  CHECK(itr != _perGpuData.end());
  _initBuffers(itr->second);
  auto glbuffer = itr->second.vbo->getVertexBufferPtr();
  auto layout = glbuffer->getLayoutManager().getBufferLayoutAtIndex(0);
  RUNTIME_EX_ASSERT(
      layout,
      createJSONRefError("Cannot get the layout for attribute \"" + attrName +
                         "\". The vega data table has no data."));
  RUNTIME_EX_ASSERT(layout->hasAttribute(attrName),
                    createJSONRefError("Cannot find a layout for the attribute \"" +
                                       attrName + "\" in the vega data table."));
  return layout;
}

DataColumnShPtr DataTable::getColumn(const std::string& columnName) {
  ColumnMap_by_name& nameLookup = _columns.get<DataColumn::ColumnName>();

  ColumnMap_by_name::iterator itr;
  RUNTIME_EX_ASSERT((itr = nameLookup.find(columnName)) != nameLookup.end(),
                    createJSONRefError("Column \"" + columnName +
                                       "\" does not exist. Cannot get column."));

  return *itr;
}

void DataTable::_initBuffers(BaseQueryDataTableVBO::PerGpuData& perGpuData) const {
  if (perGpuData.vbo == nullptr) {
    ::GfxDriver::DeviceContext::ContextGuard ctx_guard(&perGpuData.getDeviceContext(),
                                                       false);

    std::pair<BufferLayoutShPtr, std::pair<std::unique_ptr<char[]>, size_t>> vboData =
        _createVBOData();

    perGpuData.vbo = std::make_shared<QueryVertexBuffer>(perGpuData.getResourceManager());
    perGpuData.vbo->create(
        vboData.second.first.get(), _numRows * vboData.second.second, vboData.first);
  }
}

std::pair<BufferLayoutShPtr, std::pair<std::unique_ptr<char[]>, size_t>>
DataTable::_createVBOData() const {
  BufferLayoutShPtr vboLayoutPtr;
  QueryVertexBufferShPtr vbo;

  switch (_vboType) {
    case VboType::SEQUENTIAL: {
      SequentialBufferLayout* vboLayout = new SequentialBufferLayout();

      ColumnMap::iterator itr;
      int numBytes = 0;
      int numBytesPerItem = 0;

      // build up the layout of the vertex buffer
      for (itr = _columns.begin(); itr != _columns.end(); ++itr) {
        switch ((*itr)->getColumnType()) {
          case QueryDataType::UINT:
            vboLayout->addAttribute((*itr)->columnName, BufferAttrType::kUint);
            break;
          case QueryDataType::INT:
            vboLayout->addAttribute((*itr)->columnName, BufferAttrType::kInt);
            break;
          case QueryDataType::FLOAT:
            vboLayout->addAttribute((*itr)->columnName, BufferAttrType::kFloat);
            break;
          case QueryDataType::DOUBLE:
            vboLayout->addAttribute((*itr)->columnName, BufferAttrType::kDouble);
            break;
          case QueryDataType::COLOR:
            vboLayout->addAttribute((*itr)->columnName, BufferAttrType::kVec4f);
            break;
          default:
            THROW_RUNTIME_EX(createJSONRefError(
                "Column type for column \"" + (*itr)->columnName + "\" in data table \"" +
                _name + "\" is not supported. Cannot build vertex buffer."));
            break;
        }

        TypelessColumnData data = (*itr)->getTypelessColumnData();
        numBytes += data.numItems * data.numBytesPerItem;
        numBytesPerItem += data.numBytesPerItem;
      }

      // now cpy the column data into one big buffer, sequentially, and
      // buffer it all to the gpu via the VBO.
      // char byteData[numBytes];
      std::unique_ptr<char[]> byteDataPtr = std::make_unique<char[]>(numBytes);
      char* byteData = byteDataPtr.get();

      // float byteData[numBytes/sizeof(float)];
      // memset(byteData, 0x0, numBytes);
      // memset(&byteData[0], 0x0, numBytes);
      memset(byteData, 0x0, numBytes);

      int startIdx = 0;
      for (itr = _columns.begin(); itr != _columns.end(); ++itr) {
        TypelessColumnData data = (*itr)->getTypelessColumnData();
        memcpy(&byteData[startIdx], data.data, data.numItems * data.numBytesPerItem);

        startIdx += data.numItems * data.numBytesPerItem;
        // startIdx += data.numItems;
      }

      vboLayoutPtr.reset(vboLayout);

      return std::make_pair(vboLayoutPtr,
                            std::make_pair(std::move(byteDataPtr), numBytesPerItem));

      break;
    }

    case VboType::INTERLEAVED: {
      InterleavedBufferLayout* vboLayout = new InterleavedBufferLayout();

      ColumnMap::iterator itr;
      int numBytes = 0;

      std::vector<TypelessColumnData> columnData(_columns.size());

      // build up the layout of the vertex buffer
      for (itr = _columns.begin(); itr != _columns.end(); ++itr) {
        switch ((*itr)->getColumnType()) {
          case QueryDataType::UINT:
            vboLayout->addAttribute((*itr)->columnName, BufferAttrType::kUint);
            break;
          case QueryDataType::INT:
            vboLayout->addAttribute((*itr)->columnName, BufferAttrType::kInt);
            break;
          case QueryDataType::FLOAT:
            vboLayout->addAttribute((*itr)->columnName, BufferAttrType::kFloat);
            break;
          case QueryDataType::DOUBLE:
            vboLayout->addAttribute((*itr)->columnName, BufferAttrType::kDouble);
            break;
          case QueryDataType::COLOR:
            vboLayout->addAttribute((*itr)->columnName, BufferAttrType::kVec4f);
            break;
          default:
            THROW_RUNTIME_EX(createJSONRefError(
                "Column type for column \"" + (*itr)->columnName + "\" in data table \"" +
                _name + "\" is not supported. Cannot build vertex buffer."));
            break;
        }

        int idx = itr - _columns.begin();
        columnData[idx] = (*itr)->getTypelessColumnData();
        numBytes += columnData[idx].numItems * columnData[idx].numBytesPerItem;
      }

      // now cpy the column data into one big buffer, interleaving the data, and
      // buffer it all to the gpu via the VBO.
      // char byteData[numBytes];
      std::unique_ptr<char[]> byteDataPtr = std::make_unique<char[]>(numBytes);
      char* byteData = byteDataPtr.get();
      memset(byteData, 0x0, numBytes);

      int startIdx = 0;
      for (int i = 0; i < _numRows; ++i) {
        for (size_t j = 0; j < columnData.size(); ++j) {
          int bytesPerItem = columnData[j].numBytesPerItem;
          memcpy(&byteData[startIdx],
                 static_cast<char*>(columnData[j].data) + (i * bytesPerItem),
                 bytesPerItem);
          startIdx += bytesPerItem;
        }
      }

      vboLayoutPtr.reset(vboLayout);

      return std::make_pair(
          vboLayoutPtr,
          std::make_pair(std::move(byteDataPtr), vboLayout->getNumBytesPerItem()));

      break;
    }
    case VboType::INDIVIDUAL:
      // TODO: What kind of data structure should we do in this case? Should we do
      // one big unordered map, but there's only one item in the SEQUENTIAL &
      // INTERLEAVED case?
      break;
  }

  return std::make_pair(nullptr, std::make_pair(nullptr, 0));
}

bool DataTable::_initGpuResources(const GlobalRenderContext& globalContext) {
  BaseQueryDataTableVBO::_initGpuResourcesFromBuffers(globalContext);
  return false;  // the data has not been updated at this point, so returning false
}

QueryLayoutBufferWkPtr DataTable::getAttributeDataBuffer(const GpuId& gpuId,
                                                         const std::string& attrName) {
  auto itr = _perGpuData.find(gpuId);

  RUNTIME_EX_ASSERT(
      itr != _perGpuData.end(),
      createJSONRefError("Cannot get column data for gpu " + std::to_string(gpuId)));

  _initBuffers(itr->second);
  CHECK(itr->second.vbo);

  RUNTIME_EX_ASSERT(itr->second.vbo->hasAttribute(attrName),
                    createJSONRefError("Cannot get buffer for attribute \"" + attrName +
                                       "\". Attribute does not exist."));

  return itr->second.vbo;
}

std::map<GpuId, QueryLayoutBufferWkPtr> DataTable::getAttributeDataBuffers(
    const std::string& attrName) {
  std::map<GpuId, QueryLayoutBufferWkPtr> rtn;
  std::pair<BufferLayoutShPtr, std::pair<std::unique_ptr<char[]>, size_t>> vboData;

  for (auto& itr : _perGpuData) {
    _initBuffers(itr.second);
    CHECK(itr.second.vbo);

    rtn.insert({itr.first, itr.second.vbo});
  }

  return rtn;
}

void DataTable::_updateFromJSONObj(const JSONLocation& json_loc, const bool force) {
  THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
      json_loc, "Updating a JSON-embedded data table is not yet supported."));
}

template <>
void TDataColumn<ColorRGBA>::push_back(const std::string& val) {
  _columnDataPtr->push_back(ColorRGBA(val));
}

template <>
void TDataColumn<ColorRGBA>::_initFromRowMajorJSONObj(const JSONLocation& json_loc) {
  RUNTIME_EX_ASSERT(json_loc.isArray(),
                    RapidJSONUtils::createJsonParseError(
                        json_loc, "Row-major data object is not an array."));

  ColorRGBA color;
  for (size_t i = 0; i < json_loc.size(); ++i) {
    const auto array_item_loc = json_loc[i];
    RUNTIME_EX_ASSERT(
        array_item_loc.isObject(),
        RapidJSONUtils::createJsonParseError(
            array_item_loc,
            "Item " + std::to_string(i) +
                "in data array must be an object for row-major-defined data."));

    const auto col_loc = array_item_loc.getMember(columnName);
    RUNTIME_EX_ASSERT(
        col_loc.isValid(),
        RapidJSONUtils::createJsonParseError(
            array_item_loc,
            "column \"" + columnName +
                "\" does not exist in row-major-defined data item " + std::to_string(i)));

    color.initFromCSSString(col_loc.getString());
    _columnDataPtr->push_back(color);
  }
}

template <>
void TDataColumn<ColorHSL>::push_back(const std::string& val) {
  _columnDataPtr->push_back(ColorHSL(val));
}

template <>
void TDataColumn<ColorHSL>::_initFromRowMajorJSONObj(const JSONLocation& json_loc) {
  RUNTIME_EX_ASSERT(json_loc.isArray(),
                    RapidJSONUtils::createJsonParseError(
                        json_loc, "Row-major data object is not an array."));

  ColorHSL color;
  for (size_t i = 0; i < json_loc.size(); ++i) {
    const auto array_item_loc = json_loc[i];
    RUNTIME_EX_ASSERT(
        array_item_loc.isObject(),
        RapidJSONUtils::createJsonParseError(
            array_item_loc,
            "Item " + std::to_string(i) +
                "in data array must be an object for row-major-defined data."));

    const auto col_loc = array_item_loc.getMember(columnName);
    RUNTIME_EX_ASSERT(
        col_loc.isValid(),
        RapidJSONUtils::createJsonParseError(
            array_item_loc,
            "column \"" + columnName +
                "\" does not exist in row-major-defined data item " + std::to_string(i)));

    color.initFromCSSString(col_loc.getString());

    _columnDataPtr->push_back(color);
  }
}

template <>
void TDataColumn<ColorLAB>::push_back(const std::string& val) {
  _columnDataPtr->push_back(ColorLAB(val));
}

template <>
void TDataColumn<ColorLAB>::_initFromRowMajorJSONObj(const JSONLocation& json_loc) {
  RUNTIME_EX_ASSERT(json_loc.isArray(),
                    RapidJSONUtils::createJsonParseError(
                        json_loc, "Row-major data object is not an array."));

  ColorLAB color;
  for (size_t i = 0; i < json_loc.size(); ++i) {
    const auto array_item_loc = json_loc[i];
    RUNTIME_EX_ASSERT(
        array_item_loc.isObject(),
        RapidJSONUtils::createJsonParseError(
            array_item_loc,
            "Item " + std::to_string(i) +
                "in data array must be an object for row-major-defined data."));

    const auto col_loc = array_item_loc.getMember(columnName);
    RUNTIME_EX_ASSERT(
        col_loc.isValid(),
        RapidJSONUtils::createJsonParseError(
            array_item_loc,
            "column \"" + columnName +
                "\" does not exist in row-major-defined data item " + std::to_string(i)));

    color.initFromCSSString(col_loc.getString());

    _columnDataPtr->push_back(color);
  }
}

template <>
void TDataColumn<ColorHCL>::push_back(const std::string& val) {
  _columnDataPtr->push_back(ColorHCL(val));
}

template <>
void TDataColumn<ColorHCL>::_initFromRowMajorJSONObj(const JSONLocation& json_loc) {
  RUNTIME_EX_ASSERT(json_loc.isArray(),
                    RapidJSONUtils::createJsonParseError(
                        json_loc, "Row-major data object is not an array."));

  ColorHCL color;
  for (size_t i = 0; i < json_loc.size(); ++i) {
    const auto array_item_loc = json_loc[i];
    RUNTIME_EX_ASSERT(
        array_item_loc.isObject(),
        RapidJSONUtils::createJsonParseError(
            array_item_loc,
            "Item " + std::to_string(i) +
                "in data array must be an object for row-major-defined data."));

    const auto col_loc = array_item_loc.getMember(columnName);
    RUNTIME_EX_ASSERT(
        col_loc.isValid(),
        RapidJSONUtils::createJsonParseError(
            array_item_loc,
            "column \"" + columnName +
                "\" does not exist in row-major-defined data item " + std::to_string(i)));

    color.initFromCSSString(col_loc.getString());

    _columnDataPtr->push_back(color);
  }
}

// template <typename T>
// std::pair<T, T> TDataColumn<T>::getExtrema() {
//     T min, max;

//     return std::make_pair(min, max);
// }

}  // namespace QueryRenderer
