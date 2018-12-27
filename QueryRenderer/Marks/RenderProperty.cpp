#include "RenderProperty.h"
#include "../Data/BaseQueryDataTable.h"
#include "../Data/QueryDataTable.h"
#include "../Data/QueryLineDataTable.h"
#include "../Data/QueryPolyDataTable.h"
#include "../Scales/Scale.h"
#include "BaseMark.h"

#include <GfxDriver/Drivers/GL/Resources/GLShader.h>

#include <boost/algorithm/string/join.hpp>

namespace QueryRenderer {

using ::GfxDriver::Colors::ColorUnion;
using ::GfxDriver::GL::GLShader;
using ::GfxDriver::GL::TypeGLShPtr;

BaseRenderProperty::~BaseRenderProperty() {
  _unsubscribeFromDataEvent();
  _unsubscribeFromScaleEvent(_scalePtr);
}

void BaseRenderProperty::initializeFromJSONObj(const rapidjson::Value& obj,
                                               const rapidjson::Pointer& objPath,
                                               const QueryDataTableShPtr& dataPtr) {
  if (obj.IsObject()) {
    rapidjson::Value::ConstMemberIterator mitr, scalemitr;

    // TODO(croot): move the following prop strings to a const somewhere
    std::string fieldProp = "field";
    std::string valueProp = "value";
    std::string scaleProp = "scale";

    bool hasData = false;
    bool hasScale = false, updateScale = false;

    if ((scalemitr = obj.FindMember(scaleProp.c_str())) != obj.MemberEnd()) {
      if (!_ctx->isJSONCacheUpToDate(_scaleJsonPath, scalemitr->value)) {
        RUNTIME_EX_ASSERT(
            _useScale,
            RapidJSONUtils::getJsonParseErrorStr(
                _ctx->getRenderSession(),
                obj,
                "render property \"" + _name + "\" does not support scale references."));
        updateScale = true;
      } else if (_scalePtr && _ctx->getScale(_scalePtr->getName()) != _scalePtr) {
        updateScale = true;
      }

      _scaleJsonPath = objPath.Append(scaleProp.c_str(), scaleProp.length());
      hasScale = true;
    } else {
      // need to clear out the _scaleJsonPath
      _scaleJsonPath = rapidjson::Pointer();
    }

    if ((mitr = obj.FindMember(fieldProp.c_str())) != obj.MemberEnd()) {
      // need to clear out the value path
      _valueJsonPath = rapidjson::Pointer();

      if (!_ctx->isJSONCacheUpToDate(_fieldJsonPath, mitr->value) ||
          dataPtr != _dataPtr) {
        RUNTIME_EX_ASSERT(
            dataPtr != nullptr,
            RapidJSONUtils::getJsonParseErrorStr(_ctx->getRenderSession(),
                                                 obj,
                                                 "a data reference for the mark is not "
                                                 "defined. Cannot access \"field\"."));
        RUNTIME_EX_ASSERT(mitr->value.IsString(),
                          RapidJSONUtils::getJsonParseErrorStr(
                              _ctx->getRenderSession(),
                              obj,
                              "\"field\" property for mark must be a string."));

        _internalInitFromData(mitr->value.GetString(), dataPtr, hasScale, updateScale);
      }

      _fieldJsonPath = objPath.Append(fieldProp.c_str(), fieldProp.length());

      hasData = true;
    } else {
      // need to clear out the field path
      _clearFieldPath();
    }

    if ((mitr = obj.FindMember(valueProp.c_str())) != obj.MemberEnd()) {
      if (!_ctx->isJSONCacheUpToDate(_valueJsonPath, mitr->value)) {
        _initValueFromJSONObj(mitr->value, hasScale, !hasData);
      } else if (!hasData && _vboInitType == VboInitType::FROM_DATAREF) {
        if (!hasScale) {
          _resetTypes();
        } else {
          _resetTypes(true, false);
        }
        _validateValue(hasScale);
      }
      _valueJsonPath = objPath.Append(valueProp.c_str(), valueProp.length());

      hasData = true;
    } else {
      _resetValue();
      _valueJsonPath = rapidjson::Pointer();
    }

    if (updateScale) {
      // initialize according to the scale
      _clearScalePtr();

      // NOTE: not resetting the in/out types as they will be set in
      // the following _initScaleFromJSONobj() call

      _initScaleFromJSONObj(scalemitr->value);
      _validateScale();
    }

    if (!hasScale) {
      // need some value source, either by "field" or by "value" if there's no scale
      // reference
      RUNTIME_EX_ASSERT(hasData,
                        RapidJSONUtils::getJsonParseErrorStr(
                            _ctx->getRenderSession(),
                            obj,
                            "invalid mark property object. Must contain a data reference "
                            "via a \"field\" property "
                            "or "
                            "a \"value\" property."));

      _clearScalePtr();
      if (_vboInitType == VboInitType::FROM_SCALEREF) {
        _resetTypes();
        _validateValue(false);
      } else if (_vboInitType == VboInitType::FROM_DATAREF) {
        if (!_outType || !_inType || !_validateOutType(_outType)) {
          if (_flexibleType || !_inType) {
            _outType = _inType;
          } else {
            _outType = _createDefaultType(_ctx->getRootGpuCache());
          }
          _setShaderDirty();
        }
      } else {
        _resetTypes(false, true);
      }
    }

    _initFromJSONObj(obj);

  } else {
    // need to clear out the object paths
    _clearFieldPath();
    _clearScalePtr();

    _valueJsonPath = rapidjson::Pointer();
    _scaleJsonPath = rapidjson::Pointer();
    _initValueFromJSONObj(obj, false, true);
  }
  _json_path = objPath;
}

bool BaseRenderProperty::initializeFromData(const std::string& attrName,
                                            const QueryDataTableShPtr& dataPtr) {
  return _internalInitFromData(attrName, dataPtr, false, false);
}

bool BaseRenderProperty::_internalInitFromData(const std::string& attrName,
                                               const QueryDataTableShPtr& dataPtr,
                                               const bool hasScale,
                                               const bool updatingScale) {
  RUNTIME_EX_ASSERT(dataPtr != nullptr,
                    std::string(*this) + ": Cannot initialize mark property " + _name +
                        " from data. A valid data reference hasn't been initialized.");

  bool dataPtrChanged = dataPtr != _dataPtr;
  if (dataPtrChanged) {
    _unsubscribeFromDataEvent();
  }

  _dataPtr = dataPtr;
  _vboAttrName = attrName;

  RUNTIME_EX_ASSERT(_initBuffers(_dataPtr->getAttributeDataBuffers(attrName)),
                    "Cannot initialize mark property " + _name +
                        " from data. The attr \"" + attrName +
                        "\" does not exist in the data buffers.");
  _vboInitType = VboInitType::FROM_DATAREF;

  bool inchanged, outchanged;
  std::tie(inchanged, outchanged) = _initTypeFromBuffer(hasScale);

  int realColId = -1, realTableId = -1;
  auto layout = getDataLayoutForAttribute(_dataPtr, _vboAttrName);
  if (layout && layout->isKnownAlias(_vboAttrName)) {
    const auto& aliasinfo = layout->getAliasInfo(_vboAttrName);
    realTableId = aliasinfo.tableid;
    realColId = aliasinfo.colid;
  }
  bool realcolchanged = (realColId != _realColId || realTableId != _realTableId);
  _realColId = realColId;
  _realTableId = realTableId;

  if (inchanged || outchanged) {
    if (inchanged && hasScale && !updatingScale && _scalePtr) {
      // need to make sure our scale reference is properly
      // adjusted for a possible new data type
      _updateScalePtr(_scalePtr);
    }
    _setPropsDirty();
  } else if (realcolchanged && hasScale && !updatingScale && _scalePtr &&
             _scalePtr->getPrimaryDomainDataType() == QueryDataType::STRING) {
    // we've got a scenario where the _vboAttrName hasn't changed between queries, but it
    // is an alias and the column it references has changed and it is a dictionary-encoded
    // string column. The scale in this case should be using strings for its domain, so
    // the scale ref needs to be rebuilt to account for the new column so the
    // dictionary-encoded values for the new column are rebuilt
    _updateScalePtr(_scalePtr);
  }

  if (dataPtrChanged) {
    // setup callbacks for data updates
    CHECK_EQ(_dataRefSubscriptionId, 0);
    auto dataJSONPtr = std::dynamic_pointer_cast<BaseQueryDataTableJSON>(dataPtr);
    CHECK(dataJSONPtr);
    auto cb = std::bind(&BaseRenderProperty::_dataRefUpdateCB,
                        this,
                        std::placeholders::_1,
                        std::placeholders::_2);
    _dataRefSubscriptionId =
        _ctx->subscribeToRefEvent(RefEventType::ALL, dataJSONPtr, cb);
  }

  return inchanged || outchanged;
}

int BaseRenderProperty::size(const GpuId& gpuId) const {
  auto itr = _perGpuData.find(gpuId);
  if (itr != _perGpuData.end() && !itr->second.vbo.expired()) {
    auto dataPtr = std::dynamic_pointer_cast<BaseQueryDataTableSQLJSON>(_dataPtr);
    return itr->second.vbo.lock()->numVertices(dataPtr ? dataPtr->getVboQueryDataLayout()
                                                       : nullptr);
  }
  return 0;
}

bool BaseRenderProperty::hasVboPtr() const {
  for (auto& itr : _perGpuData) {
    if (!itr.second.vbo.expired()) {
      return true;
    }
  }
  return false;
}

bool BaseRenderProperty::hasVboPtr(const GpuId& gpuId) const {
  auto itr = _perGpuData.find(gpuId);

  return (itr != _perGpuData.end() && !itr->second.vbo.expired());
}

QueryVertexBufferShPtr BaseRenderProperty::getVboPtr(const GpuId& gpuId) const {
  auto itr = _perGpuData.find(gpuId);
  if (itr != _perGpuData.end()) {
    return itr->second.vbo.lock();
  }

  return nullptr;
}

QueryVertexBufferShPtr BaseRenderProperty::getVboPtr() const {
  auto itr = _perGpuData.begin();
  if (itr != _perGpuData.end()) {
    return itr->second.vbo.lock();
  }

  return nullptr;
}

bool BaseRenderProperty::hasSsboPtr() const {
  for (auto& itr : _perGpuData) {
    if (!itr.second.ssbo.expired()) {
      return true;
    }
  }
  return false;
}

bool BaseRenderProperty::hasSsboPtr(const GpuId& gpuId) const {
  auto itr = _perGpuData.find(gpuId);

  return (itr != _perGpuData.end() && !itr->second.ssbo.expired());
}

QueryShaderStorageBufferShPtr BaseRenderProperty::getSsboPtr(const GpuId& gpuId) const {
  auto itr = _perGpuData.find(gpuId);
  if (itr != _perGpuData.end()) {
    return itr->second.ssbo.lock();
  }

  return nullptr;
}

QueryShaderStorageBufferShPtr BaseRenderProperty::getSsboPtr() const {
  auto itr = _perGpuData.begin();
  if (itr != _perGpuData.end()) {
    return itr->second.ssbo.lock();
  }

  return nullptr;
}

std::string BaseRenderProperty::getInGLSLType() const {
  RUNTIME_EX_ASSERT(_inType != nullptr,
                    std::string(*this) + " getInGLSLType(): input type for \"" + _name +
                        "\" is uninitialized.");

  return _inType->glslType();
}

const ::GfxDriver::GL::TypeGLShPtr& BaseRenderProperty::getInTypeGL() const {
  RUNTIME_EX_ASSERT(_inType != nullptr,
                    std::string(*this) + " getInTypeGL(): input type for \"" + _name +
                        "\" is uninitialized.");

  return _inType;
}

std::string BaseRenderProperty::getOutGLSLType() const {
  if (_scaleConfigPtr) {
    return _scaleConfigPtr->getRangeTypeGL()->glslType();
  } else if (_scalePtr) {
    return _scalePtr->getRangeTypeGL()->glslType();
  }

  RUNTIME_EX_ASSERT(_outType != nullptr,
                    std::string(*this) +
                        " getOutGLSLType(): output type for mark property \"" + _name +
                        "\" is uninitialized.");

  return (_outType->glslType());
}

const ::GfxDriver::GL::TypeGLShPtr& BaseRenderProperty::getOutTypeGL() const {
  if (_scaleConfigPtr) {
    return _scaleConfigPtr->getRangeTypeGL();
  } else if (_scalePtr) {
    return _scalePtr->getRangeTypeGL();
  }

  RUNTIME_EX_ASSERT(_outType != nullptr,
                    std::string(*this) + " getOutTypeGL(): input type for \"" + _name +
                        "\" is uninitialized.");

  return _outType;
}

void BaseRenderProperty::addToVboAttrMap(
    const GpuId& gpuId,
    ::GfxDriver::GL::VboLayoutAttrToShaderAttrMap& attrMap) const {
  auto itr = _perGpuData.find(gpuId);

  CHECK(itr != _perGpuData.end()) << std::string(*this);
  RUNTIME_EX_ASSERT(
      !itr->second.vbo.expired(),
      std::string(*this) +
          " addToVboAttrMap(): A vertex buffer is not defined. Cannot add vbo attrs to "
          "vbo->shader attr map.");

  ::GfxDriver::GL::GLVertexBufferShPtr glVbo =
      itr->second.vbo.lock()->getGLVertexBufferPtr();
  auto dataPtr = std::dynamic_pointer_cast<BaseQueryDataTableSQLJSON>(_dataPtr);
  auto pair =
      std::make_pair(glVbo, (dataPtr ? dataPtr->getVboGLBufferLayout() : nullptr));
  auto attrMapItr = attrMap.find(pair);
  if (attrMapItr == attrMap.end()) {
    attrMap.insert({pair, {{_vboAttrName, _name}}});
  } else {
    attrMapItr->second.emplace_back(_vboAttrName, _name);
  }
}

void BaseRenderProperty::bindUniformScaleToRenderer(
    ::GfxDriver::GL::GLShader* activeShader) const {
  if (_decimalExpScale > 0 && _outType) {
    if (_ctx->supportsInt64()) {
      activeShader->setUniformAttribute<uint64_t>(_name + "_ExpScale", _decimalExpScale);
    } else {
      activeShader->setUniformAttribute<unsigned int>(
          _name + "_ExpScale", static_cast<unsigned int>(_decimalExpScale));
    }
  }
}

bool BaseRenderProperty::initGpuResources(const QueryRendererContext* ctx,
                                          const std::set<GpuId>& usedGpus,
                                          const std::set<GpuId>& unusedGpus) {
  auto& qrmPerGpuData = ctx->getRootGpuCache()->getRootPerGpuData();

  bool reset = false;
  for (auto gpuId : usedGpus) {
    if (_perGpuData.find(gpuId) == _perGpuData.end()) {
      auto qrmItr = qrmPerGpuData.find(gpuId);
      CHECK(qrmItr != qrmPerGpuData.end());
      auto rtn = _perGpuData.emplace(std::piecewise_construct,
                                     std::forward_as_tuple(gpuId),
                                     std::forward_as_tuple(**qrmItr));
      auto& gpuData = rtn.first->second;
      if (_dataPtr) {
        if (_dataPtr->hasAttribute(_vboAttrName)) {
          QueryBufferShPtr bufferPtr =
              _dataPtr->getAttributeDataBuffer(gpuId, _vboAttrName).lock();
          switch (bufferPtr->getGLResourceType()) {
            case ::GfxDriver::GL::GLResourceType::VERTEX_BUFFER:
              gpuData.vbo = std::dynamic_pointer_cast<QueryVertexBuffer>(bufferPtr);
              CHECK(!gpuData.vbo.expired());
              break;
            case ::GfxDriver::GL::GLResourceType::SHADER_STORAGE_BUFFER:
              gpuData.ssbo =
                  std::dynamic_pointer_cast<QueryShaderStorageBuffer>(bufferPtr);
              CHECK(!gpuData.ssbo.expired());
              break;
            default:
              CHECK(false) << "Unsupported resource type "
                           << bufferPtr->getGLResourceType() << " for render properties.";
          }
        } else if (!isUndefined()) {
          // could just be empty data, so only reset if it's not empty data
          // TODO(croot): add an API at the data level to query whether it's empty or not
          // For polygons that could mean a cached ibo/vbo exists, but the ubo would
          // be empty. If that is the preferred route, then need to remove
          // BaseMark::_isEmpty and possibly remove BaseRenderProperty::isUndefined()
          reset = true;
          break;
        }
      }
    }
  }

  for (auto gpuId : unusedGpus) {
    _perGpuData.erase(gpuId);
  }

  if (reset) {
    // reaching this code likely means that there was an attempt to initGpuResources
    // before a complete update was performed, so clearing everything out first.
    LOG(WARNING) << "Possible sync issue when updating render property " << _printInfo();
    _clearFieldPath();
    _clearScalePtr();
    _resetTypes();
  }

  return !reset;
}

void BaseRenderProperty::_setShaderDirty() {
  _prntMark->setShaderDirty();
}

void BaseRenderProperty::_setPropsDirty() {
  _prntMark->setPropsDirty();
}

std::string BaseRenderProperty::_printInfo() const {
  return "(property name: " + _name + ", vbo attr name: \"" + _vboAttrName +
         "\", parent mark type: " + to_string(_prntMark->getType()) + ") " +
         std::string(_ctx->getRenderSession());
}

std::set<GpuId> BaseRenderProperty::_initUnusedGpus(
    const std::map<GpuId, QueryBufferWkPtr>& bufferMap) {
  std::set<GpuId> usedGpus;
  std::set<GpuId> unusedGpus;
  for (const auto& kv : _perGpuData) {
    if (bufferMap.find(kv.first) == bufferMap.end()) {
      unusedGpus.insert(kv.first);
    }
  }
  return unusedGpus;
}

std::set<GpuId> BaseRenderProperty::_initUnusedGpus(const std::set<GpuId>& usedGpus) {
  std::set<GpuId> unusedGpus;
  for (const auto& kv : _perGpuData) {
    if (usedGpus.find(kv.first) == usedGpus.end()) {
      unusedGpus.insert(kv.first);
    }
  }
  return unusedGpus;
}

bool BaseRenderProperty::_initBuffers(
    const std::map<GpuId, QueryBufferWkPtr>& bufferMap) {
  std::set<GpuId> usedGpus;
  for (auto itr : bufferMap) {
    usedGpus.insert(itr.first);
  }
  auto unusedGpus = _initUnusedGpus(bufferMap);

  auto rtn = initGpuResources(_ctx.get(), usedGpus, unusedGpus);
  if (!rtn) {
    return false;
  }
  CHECK(bufferMap.size() == _perGpuData.size());

  if (!bufferMap.size()) {
    return true;
  }

  auto firstItem = bufferMap.begin();
  CHECK(!firstItem->second.expired());
  auto rsrcType = firstItem->second.lock()->getGLResourceType();

  switch (rsrcType) {
    case ::GfxDriver::GL::GLResourceType::VERTEX_BUFFER: {
      QueryVertexBufferShPtr qvbo;
      for (const auto& itr : bufferMap) {
        auto myItr = _perGpuData.find(itr.first);
        CHECK(myItr != _perGpuData.end() && !itr.second.expired());
        auto rsrc = itr.second.lock();
        CHECK(rsrcType == rsrc->getGLResourceType());
        qvbo = std::dynamic_pointer_cast<QueryVertexBuffer>(rsrc);
        CHECK(qvbo);
        myItr->second.vbo = qvbo;
      }
    } break;
    case ::GfxDriver::GL::GLResourceType::SHADER_STORAGE_BUFFER: {
      QueryShaderStorageBufferShPtr qssbo;
      for (const auto& itr : bufferMap) {
        auto myItr = _perGpuData.find(itr.first);
        CHECK(myItr != _perGpuData.end() && !itr.second.expired());
        auto rsrc = itr.second.lock();
        CHECK(rsrcType == rsrc->getGLResourceType());
        qssbo = std::dynamic_pointer_cast<QueryShaderStorageBuffer>(rsrc);
        myItr->second.ssbo = qssbo;
      }
    } break;

    default:
      CHECK(false) << "Unsupported resource type " << rsrcType
                   << " for render properties.";
  }

  return true;
}

void BaseRenderProperty::_dataRefUpdateCB(RefEventType refEventType,
                                          const RefObjShPtr& refObjPtr) {
  auto dataPtr = std::dynamic_pointer_cast<BaseQueryDataTable>(refObjPtr);
  CHECK(dataPtr);
  switch (refEventType) {
    case RefEventType::UPDATE:
      CHECK(dataPtr == _dataPtr);
    // pass thru to the REPLACE code
    case RefEventType::REPLACE: {
      CHECK(_vboAttrName.size());
      const auto* sqlDataPtr = dynamic_cast<BaseQueryDataTableSQLJSON*>(dataPtr.get());
      // TODO(croot): do an improved check here for when we're doing a distributed render?
      // The getResultRows() check here verifies that the query was actually performed
      // on this node, but the chris/vega_xforms branch has some slightly improved ways
      // of determining distributed queries that might be better here.
      if ((!sqlDataPtr || sqlDataPtr->getResultRows()) && dataPtr->hasData() &&
          !dataPtr->hasAttribute(_vboAttrName)) {
        if (_resetOnEmptyDataUpdate) {
          _clearReferences();
        } else {
          auto jsonDataPtr = dynamic_cast<const BaseQueryDataTableJSON*>(dataPtr.get());
          THROW_RUNTIME_EX(
              std::string(*this) + " The data table " +
              (jsonDataPtr ? std::string(*jsonDataPtr) : refObjPtr->getName()) +
              " does not contain the attribute \"" + _vboAttrName +
              "\". Cannot update render property from a " + to_string(refEventType) +
              " data event.");
        }
      } else {
        if (_internalInitFromData(
                _vboAttrName,
                dataPtr,
                _scaleConfigPtr != nullptr || _scalePtr != nullptr,
                (_scalePtr ? _scalePtr->isMarkedForDeletion() : false))) {
          _setShaderDirty();
        }
      }
    } break;
    case RefEventType::REMOVE:
      THROW_RUNTIME_EX(
          std::string(*this) + ": Error, data table " + refObjPtr->getName() +
          " has been removed but is still being referenced by this render property.")
      break;
    default:
      THROW_RUNTIME_EX(std::string(*this) + ": Ref event type: " +
                       std::to_string(static_cast<int>(refEventType)) +
                       " isn't currently supported for data reference updates.");
      break;
  }
}

void BaseRenderProperty::_clearFieldPath() {
  _fieldJsonPath = rapidjson::Pointer();
  _clearDataPtr();
  _vboAttrName = "";
  _decimalExpScale = 0;
}

void BaseRenderProperty::_clearDataPtr() {
  _unsubscribeFromDataEvent();
  _dataPtr = nullptr;
}

void BaseRenderProperty::_clearScalePtr() {
  if (_scaleConfigPtr || _scalePtr) {
    _setShaderDirty();
  }

  _unsubscribeFromScaleEvent(_scalePtr);
  _clearAccumulatorFromScale(_scalePtr);
  _scaleConfigPtr = nullptr;
  _scalePtr = nullptr;
}

void BaseRenderProperty::_clearScalePtrForReplacement(const ScaleShPtr& scalePtr) {
  _unsubscribeFromScaleEvent(scalePtr);
  _clearAccumulatorFromScale(scalePtr);
  _setShaderDirty();
}

bool BaseRenderProperty::_checkAccumulator(const ScaleShPtr& scalePtr) {
  bool scaleAccumulation = scalePtr->hasAccumulator();
  RUNTIME_EX_ASSERT(_allowsAccumulatorScale || !scaleAccumulation,
                    std::string(*this) + " The scale \"" + scalePtr->getName() +
                        "\" is an accumulator scale but " +
                        to_string(_prntMark->getType()) + " mark property \"" + _name +
                        "\" doesn't accept accumulator scales.");
  return scaleAccumulation;
}

void BaseRenderProperty::_setAccumulatorFromScale(const ScaleShPtr& scalePtr) {
  if (scalePtr && scalePtr->hasAccumulator()) {
    // TODO(croot): what if there are two accumulator scales in the
    // same mark properties?
    RUNTIME_EX_ASSERT(!_prntMark->hasAccumulator() ||
                          scalePtr->getName() == _prntMark->getAccumulatorScaleName(),
                      std::string(*_prntMark) +
                          " has more that one accumulator scale attached to it. There "
                          "can only be one accumulator scale per mark.");
    _prntMark->setAccumulatorScale(scalePtr, _scaleConfigPtr);
  }
}

void BaseRenderProperty::_clearAccumulatorFromScale(const ScaleShPtr& scalePtr) {
  if (_prntMark && scalePtr &&
      scalePtr->getName() == _prntMark->getAccumulatorScaleName()) {
    // TODO(croot): what if there are two accumulator scales in the
    // same mark properties?
    _prntMark->clearAccumulatorScale();
  }
}

void BaseRenderProperty::_unsubscribeFromScaleEvent(const ScaleShPtr& scalePtr) {
  if (scalePtr && _scaleRefSubscriptionId) {
    _ctx->unsubscribeFromRefEvent(RefEventType::ALL, scalePtr, _scaleRefSubscriptionId);
    _scaleRefSubscriptionId = 0;
  }
}

void BaseRenderProperty::_unsubscribeFromDataEvent() {
  if (_dataPtr && _dataRefSubscriptionId) {
    auto dataJSONPtr = std::dynamic_pointer_cast<BaseQueryDataTableJSON>(_dataPtr);
    CHECK(dataJSONPtr);
    _ctx->unsubscribeFromRefEvent(RefEventType::ALL, dataJSONPtr, _dataRefSubscriptionId);
    _dataRefSubscriptionId = 0;
  }
}

void BaseRenderProperty::_updateScalePtr(const ScaleShPtr& scalePtr) {
  _scalePtr = scalePtr;
  _setAccumulatorFromScale(scalePtr);
}

template <>
RenderProperty<ColorUnion, 1>::RenderProperty(BaseMark* prntMark,
                                              const std::string& name,
                                              const QueryRendererContextShPtr& ctx,
                                              const bool useScale,
                                              const bool flexibleType,
                                              const bool allowsAccumulatorScale,
                                              const bool allowsNonColorStrings,
                                              const bool resetOnEmptyDataUpdate)
    : BaseRenderProperty(prntMark,
                         name,
                         ctx,
                         useScale,
                         flexibleType,
                         allowsAccumulatorScale,
                         allowsNonColorStrings,
                         resetOnEmptyDataUpdate)
    , _mult()
    , _offset() {
  _resetValue();

  auto rootGpuCache = ctx->getRootGpuCache();
  CHECK(rootGpuCache);
  _inType = ColorUnion::getTypeGLPtr(rootGpuCache->supportsInt64());
  _outType = ColorUnion::getTypeGLPtr(rootGpuCache->supportsInt64());
}

template <>
::GfxDriver::GL::TypeGLShPtr RenderProperty<ColorUnion, 1>::_createDefaultType(
    const RootCacheShPtr& rootGpuCache) const {
  return ColorUnion::getTypeGLPtr(rootGpuCache->supportsInt64());
}

template <>
void RenderProperty<::GfxDriver::Colors::ColorUnion, 1>::_resetValue() {
  _uniformVal.set(QueryDataType::COLOR, ColorUnion());
}

template <>
ColorUnion RenderProperty<ColorUnion, 1>::getUniformValue() const {
  if (_uniformVal.getType() == QueryDataType::COLOR) {
    return _uniformVal.getColorRef<ColorUnion>();
  }

  THROW_RUNTIME_EX(std::string(*this) +
                   " Cannot get the uniform value of the color property \"" + _name +
                   "\". The property is referencing a scale with a domain that is not a "
                   "color type and therefore its "
                   "uniform value is not a color.");

  return ColorUnion();
}

template <>
void RenderProperty<ColorUnion, 1>::bindUniformToRenderer(
    GLShader* activeShader,
    const std::string& uniformAttrName) const {
  if (_inType) {
    if (_vboInitType == VboInitType::FROM_SCALEREF) {
      if (dynamic_cast<::GfxDriver::GL::TypeGL<int, 1>*>(_inType.get())) {
        activeShader->setUniformAttribute<int>(uniformAttrName,
                                               _uniformVal.getVal<int>());
      } else if (dynamic_cast<::GfxDriver::GL::TypeGL<unsigned int, 1>*>(_inType.get())) {
        activeShader->setUniformAttribute<unsigned int>(
            uniformAttrName, _uniformVal.getVal<unsigned int>());
      } else if (dynamic_cast<::GfxDriver::GL::TypeGL<float, 1>*>(_inType.get())) {
        activeShader->setUniformAttribute<float>(uniformAttrName,
                                                 _uniformVal.getVal<float>());
      } else if (dynamic_cast<::GfxDriver::GL::TypeGL<double, 1>*>(_inType.get())) {
        activeShader->setUniformAttribute<double>(uniformAttrName,
                                                  _uniformVal.getVal<double>());
      } else if (dynamic_cast<::GfxDriver::GL::TypeGL<int64_t, 1>*>(_inType.get())) {
        activeShader->setUniformAttribute<int64_t>(uniformAttrName,
                                                   _uniformVal.getVal<int64_t>());
      } else if (dynamic_cast<::GfxDriver::GL::TypeGL<uint64_t, 1>*>(_inType.get())) {
        activeShader->setUniformAttribute<uint64_t>(uniformAttrName,
                                                    _uniformVal.getVal<uint64_t>());
      } else {
        CHECK(false) << "Unsupported type: " << _uniformVal.getType() << " "
                     << std::string(*_inType);
      }
    } else {
      activeShader->setUniformAttribute<std::array<float, 4>>(
          uniformAttrName, _uniformVal.getColorRef<ColorUnion>().getColorArrayRef());
    }
  }
}

void ColorRenderProperty::_initFromJSONObj(const rapidjson::Value& obj) {
  // TODO: what about offsets / mults for colors?

  // NOTE: this function is called by the base class during initialization, so we
  // know at this point that obj is an json Object
  rapidjson::Value::ConstMemberIterator mitr;

  // TODO(croot): move the following prop strings to a const somewhere
  std::string colorSpaceProp = "colorSpace";

  if ((mitr = obj.FindMember(colorSpaceProp.c_str())) != obj.MemberEnd()) {
    auto colorType = ::GfxDriver::Colors::ColorType::RGBA;

    RUNTIME_EX_ASSERT(mitr->value.IsString(),
                      RapidJSONUtils::getJsonParseErrorStr(
                          _ctx->getRenderSession(),
                          mitr->value,
                          "\"" + colorSpaceProp + "\" color property must be a string"));

    auto colorString = std::string(mitr->value.GetString());
    try {
      colorType = ::GfxDriver::Colors::getColorTypeFromColorPrefix(colorString);
    } catch (::GfxDriver::RenderError& err) {
      THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
          _ctx->getRenderSession(),
          mitr->value,
          "The string \"" + colorString +
              "\" is not a valid color space. The supported color spaces are: [" +
              boost::algorithm::join(::GfxDriver::Colors::getAllColorPrefixes(), ",") +
              "]"));
    }

    if (_vboInitType == VboInitType::FROM_VALUE) {
      auto& uniformColor = _uniformVal.getColorRef<ColorUnion>();
      if (_colorInitType == ColorInitType::FROM_PACKED_UINT) {
        // re-initialize the color based on this new space
        if (colorType != uniformColor.getType()) {
          auto packedColor = uniformColor.getPackedColor();
          try {
            uniformColor.initFromPackedUInt(packedColor, colorType);
          } catch (::GfxDriver::RenderError& err) {
            THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
                _ctx->getRenderSession(),
                obj,
                "The packed color " + std::to_string(packedColor) +
                    " is not a valid packed color. " + err.getDetails()));
          }
        }
      } else {
        RUNTIME_EX_ASSERT(
            uniformColor.getType() == colorType,
            RapidJSONUtils::getJsonParseErrorStr(
                _ctx->getRenderSession(),
                obj,
                "The color space \"" + colorString + "\" does not match the " +
                    ::GfxDriver::Colors::to_string(uniformColor.getType()) +
                    " color space defined by value"));
      }
    } else if (_vboInitType == VboInitType::FROM_DATAREF) {
      CHECK(_inType);

      if (ColorUnion::isPackedTypeGL(_inType)) {
        // verify that the color type is valid
        RUNTIME_EX_ASSERT(
            ColorUnion::isValidPackedType(colorType),
            RapidJSONUtils::getJsonParseErrorStr(
                _ctx->getRenderSession(),
                obj,
                "The data attribute \"" + _vboAttrName +
                    "\" is being used as a packed color, but the color space \"" +
                    colorString +
                    "\" is not a valid packed color type. The supported packed color "
                    "types are [" +
                    boost::algorithm::join(ColorUnion::getPackedColorPrefixes(), ",") +
                    "]"));
      }

      // TODO(croot)
      _uniformVal.set(QueryDataType::COLOR,
                      ColorUnion(0.0f, 0.0f, 0.0f, 1.0f, colorType));
    }
  }
}

void ColorRenderProperty::_validateValue(const bool hasScale) {
  if (!hasScale) {
    auto type = _uniformVal.getType();
    RUNTIME_EX_ASSERT(type == QueryDataType::COLOR || type == QueryDataType::INT ||
                          type == QueryDataType::UINT,
                      RapidJSONUtils::getJsonParseErrorStr(
                          _ctx->getRenderSession(),
                          "value for color property \"" + _name +
                              "\" must be a string or a color packed into an int/uint."));

    if (type == QueryDataType::INT || type == QueryDataType::UINT) {
      ColorUnion color;
      auto num = _uniformVal.getVal<uint32_t>();
      try {
        color.initFromPackedUInt(num);
      } catch (::GfxDriver::RenderError& err) {
        THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
            _ctx->getRenderSession(),
            "The packed color " + std::to_string(num) + " is not a valid packed color. " +
                err.what()));
      }
      _colorInitType = ColorInitType::FROM_PACKED_UINT;
      _uniformVal.set(QueryDataType::COLOR, color);
    }
  }
}

template <typename T>
static ScaleRefShPtr createColorScaleRef(const ::GfxDriver::Colors::ColorType colorType,
                                         const QueryRendererContextShPtr& ctx,
                                         const ScaleShPtr& scalePtr,
                                         BaseRenderProperty* rndrProp) {
  switch (colorType) {
    case ::GfxDriver::Colors::ColorType::RGBA:
      return ScaleRefShPtr(
          new ScaleRef<T, ::GfxDriver::Colors::ColorRGBA>(ctx, scalePtr, rndrProp));
      break;
    case ::GfxDriver::Colors::ColorType::HSL:
      return ScaleRefShPtr(
          new ScaleRef<T, ::GfxDriver::Colors::ColorHSL>(ctx, scalePtr, rndrProp));
      break;
    case ::GfxDriver::Colors::ColorType::LAB:
      return ScaleRefShPtr(
          new ScaleRef<T, ::GfxDriver::Colors::ColorLAB>(ctx, scalePtr, rndrProp));
      break;
    case ::GfxDriver::Colors::ColorType::HCL:
      return ScaleRefShPtr(
          new ScaleRef<T, ::GfxDriver::Colors::ColorHCL>(ctx, scalePtr, rndrProp));
      break;
    default:
      THROW_RUNTIME_EX(
          "Unsupported color type: " + std::to_string(static_cast<int>(colorType)) +
          ". Cannot create a color scale ref.");
  }

  return nullptr;
}

template <>
void RenderProperty<::GfxDriver::Colors::ColorUnion, 1>::_updateScalePtr(
    const ScaleShPtr& scalePtr) {
  CHECK(scalePtr);
  const bool isCurrentScale = (scalePtr == _scalePtr);

  const bool scaleAccumulation = _checkAccumulator(scalePtr);
  const bool scaleDensityPctAccumulation =
      (scaleAccumulation && (scalePtr->getAccumulatorType() == AccumulatorType::DENSITY ||
                             scalePtr->getAccumulatorType() == AccumulatorType::PCT));

  auto inTypeToUse = _inType;
  if (inTypeToUse) {
    if (!_scaleConfigPtr) {
      _setShaderDirty();
    }

    if (_vboInitType != VboInitType::FROM_DATAREF) {
      if (scaleAccumulation && scalePtr->getAccumulatorType() == AccumulatorType::PCT) {
        inTypeToUse = scalePtr->getPctAccumTypeGL();
      } else {
        inTypeToUse = scalePtr->getDomainTypeGL();
      }
      CHECK(inTypeToUse);
      if (_inType != inTypeToUse && (*_inType) != (*inTypeToUse)) {
        _setShaderDirty();
      }
      _inType = inTypeToUse;
      _vboInitType = VboInitType::FROM_SCALEREF;
      _validateValue(true);
    }

    auto* rangeData = scalePtr->getRangeData();

    ::GfxDriver::Colors::ColorType colorType = ::GfxDriver::Colors::ColorType::RGBA;
    if (dynamic_cast<ScaleDomainRangeData<::GfxDriver::Colors::ColorRGBA>*>(rangeData)) {
      colorType = ::GfxDriver::Colors::ColorType::RGBA;
    } else if (dynamic_cast<ScaleDomainRangeData<::GfxDriver::Colors::ColorHSL>*>(
                   rangeData)) {
      colorType = ::GfxDriver::Colors::ColorType::HSL;
    } else if (dynamic_cast<ScaleDomainRangeData<::GfxDriver::Colors::ColorLAB>*>(
                   rangeData)) {
      colorType = ::GfxDriver::Colors::ColorType::LAB;
    } else if (dynamic_cast<ScaleDomainRangeData<::GfxDriver::Colors::ColorHCL>*>(
                   rangeData)) {
      colorType = ::GfxDriver::Colors::ColorType::HCL;
    } else {
      THROW_RUNTIME_EX(
          std::string(*this) +
          ": Trying to add a color scale with an unsupported color type for its range.");
    }

    if (isDecimal()) {
      _scaleConfigPtr = createColorScaleRef<double>(colorType, _ctx, scalePtr, this);
    } else if (dynamic_cast<::GfxDriver::GL::TypeGL<unsigned int, 1>*>(
                   inTypeToUse.get())) {
      _scaleConfigPtr =
          createColorScaleRef<unsigned int>(colorType, _ctx, scalePtr, this);
    } else if (dynamic_cast<::GfxDriver::GL::TypeGL<int, 1>*>(inTypeToUse.get())) {
      _scaleConfigPtr = createColorScaleRef<int>(colorType, _ctx, scalePtr, this);
    } else if (dynamic_cast<::GfxDriver::GL::TypeGL<float, 1>*>(inTypeToUse.get())) {
      _scaleConfigPtr = createColorScaleRef<float>(colorType, _ctx, scalePtr, this);
    } else if (dynamic_cast<::GfxDriver::GL::TypeGL<double, 1>*>(inTypeToUse.get())) {
      _scaleConfigPtr = createColorScaleRef<double>(colorType, _ctx, scalePtr, this);
    } else if (dynamic_cast<::GfxDriver::GL::TypeGL<int64_t, 1>*>(inTypeToUse.get())) {
      _scaleConfigPtr = createColorScaleRef<int64_t>(colorType, _ctx, scalePtr, this);
    } else if (dynamic_cast<::GfxDriver::GL::TypeGL<uint64_t, 1>*>(inTypeToUse.get())) {
      _scaleConfigPtr = createColorScaleRef<uint64_t>(colorType, _ctx, scalePtr, this);
    } else {
      RUNTIME_EX_ASSERT(scaleDensityPctAccumulation,
                        std::string(*this) + ": Scale domain with shader type \"" +
                            scalePtr->getDomainTypeGL()->glslType() +
                            "\" and data with shader type \"" + inTypeToUse->glslType() +
                            "\" are not supported to work together.");

      switch (scalePtr->getDomainDataType()) {
        case QueryDataType::DOUBLE:
          _scaleConfigPtr = createColorScaleRef<double>(colorType, _ctx, scalePtr, this);
          break;
        default:
          THROW_RUNTIME_EX(
              std::string(*this) +
              ": Unsupported density accumulator scale with domain of type " +
              to_string(scalePtr->getDomainDataType()));
      }
    }
  } else {
    if (_scaleConfigPtr) {
      _setShaderDirty();
    }
    _scaleConfigPtr = nullptr;
  }

  if (!isCurrentScale) {
    _clearScalePtrForReplacement(_scalePtr);
  }
  BaseRenderProperty::_updateScalePtr(scalePtr);
  if (!isCurrentScale) {
    _setupScaleCB(scalePtr);
  }
}

template <>
bool RenderProperty<ColorUnion, 1>::_validateInType(
    const ::GfxDriver::GL::TypeGLShPtr& type) {
  auto& uniformColor = _uniformVal.getColorRef<ColorUnion>();
  return uniformColor.isValidTypeGL(type);
}

template <>
void RenderProperty<ColorUnion, 1>::_validateScale() {
  RUNTIME_EX_ASSERT(_scaleConfigPtr != nullptr || _scalePtr != nullptr,
                    std::string(*this) + ": Cannot verify scale for mark property \"" +
                        _name + "\". Scale reference is uninitialized.");

  // colors need to be a specific type
  auto* rangeData =
      (_scaleConfigPtr ? _scaleConfigPtr->getRangeData() : _scalePtr->getRangeData());

  RUNTIME_EX_ASSERT(
      dynamic_cast<ScaleDomainRangeData<::GfxDriver::Colors::ColorRGBA>*>(rangeData) ||
          dynamic_cast<ScaleDomainRangeData<::GfxDriver::Colors::ColorHSL>*>(rangeData) ||
          dynamic_cast<ScaleDomainRangeData<::GfxDriver::Colors::ColorLAB>*>(rangeData) ||
          dynamic_cast<ScaleDomainRangeData<::GfxDriver::Colors::ColorHCL>*>(rangeData),
      std::string(*this) + ": The scale \"" +
          (_scaleConfigPtr ? _scaleConfigPtr->getName() : _scalePtr->getName()) +
          " does not have a range with a valid color type for mark property \"" + _name +
          "\".");
}

::GfxDriver::Colors::ColorType ColorRenderProperty::getColorType() const {
  if (_scaleConfigPtr || _scalePtr) {
    auto* rangeData =
        (_scaleConfigPtr ? _scaleConfigPtr->getRangeData() : _scalePtr->getRangeData());

    if (dynamic_cast<ScaleDomainRangeData<::GfxDriver::Colors::ColorRGBA>*>(rangeData)) {
      return ::GfxDriver::Colors::ColorType::RGBA;
    } else if (dynamic_cast<ScaleDomainRangeData<::GfxDriver::Colors::ColorHSL>*>(
                   rangeData)) {
      return ::GfxDriver::Colors::ColorType::HSL;
    } else if (dynamic_cast<ScaleDomainRangeData<::GfxDriver::Colors::ColorLAB>*>(
                   rangeData)) {
      return ::GfxDriver::Colors::ColorType::LAB;
    } else if (dynamic_cast<ScaleDomainRangeData<::GfxDriver::Colors::ColorHCL>*>(
                   rangeData)) {
      return ::GfxDriver::Colors::ColorType::HCL;
    } else {
      THROW_RUNTIME_EX(
          std::string(*this) +
          ": Trying to add a color scale with an unsupported color type for its range.");
    }
  } else if (_dataPtr) {
    auto embeddedData = std::dynamic_pointer_cast<DataTable>(_dataPtr);
    if (embeddedData) {
      auto column = embeddedData->getColumn(_vboAttrName);
      if (std::dynamic_pointer_cast<TDataColumn<::GfxDriver::Colors::ColorRGBA>>(
              column)) {
        return ::GfxDriver::Colors::ColorType::RGBA;
      } else if (std::dynamic_pointer_cast<TDataColumn<::GfxDriver::Colors::ColorHSL>>(
                     column)) {
        return ::GfxDriver::Colors::ColorType::HSL;
      } else if (std::dynamic_pointer_cast<TDataColumn<::GfxDriver::Colors::ColorLAB>>(
                     column)) {
        return ::GfxDriver::Colors::ColorType::LAB;
      } else if (std::dynamic_pointer_cast<TDataColumn<::GfxDriver::Colors::ColorHCL>>(
                     column)) {
        return ::GfxDriver::Colors::ColorType::HCL;
      } else if (std::dynamic_pointer_cast<TDataColumn<int>>(column) ||
                 std::dynamic_pointer_cast<TDataColumn<unsigned int>>(column)) {
        // The color is packed into an int here, so the type of the packed color will be
        // determined by the uniform, which holds the type of the color
        auto& uniformColor = _uniformVal.getColorRef<ColorUnion>();
        return uniformColor.getType();
      } else {
        THROW_RUNTIME_EX(std::string(*this) +
                         ": Trying to use a color embedded in the data with an "
                         "unsupported color type.");
      }
    }

    // NOTE: if a color is provided via a SQL query, it is defined by either a packed
    // uint, or a vec4f. In either case, we don't know what color space this color is
    // defined in. This is determined in Vega like so:
    //
    // fillColor: {
    //     field: "color",    // the name of the attr from the resulting sql
    //     colorSpace: "rgb"  // the space the color is defined in, in this case "rgb".
    //                        // Can also be "hsl", "lab", or "hcl"
    // },
    //
    // So the actual space will be determined in the _uniformVal that will be set to the
    // appropriate space already.
  }

  auto& uniformColor = _uniformVal.getColorRef<ColorUnion>();
  return uniformColor.getType();
}

bool ColorRenderProperty::isColorPacked() const {
  if (_scaleConfigPtr || _scalePtr) {
    // TODO(croot): support packed colors in scales?
    return false;
  }
  CHECK(_inType);
  return ColorUnion::isPackedTypeGL(_inType);
}

bool ColorRenderProperty::hasAccumulator() const {
  if (_scaleConfigPtr) {
    return _scaleConfigPtr->hasAccumulator();
  }
  if (_scalePtr) {
    return _scalePtr->hasAccumulator();
  }
  return false;
}

void EnumRenderProperty::_validateValue(const bool hasScale) {
  int val = 0;
  if (_uniformVal.getType() == QueryDataType::STRING) {
    RUNTIME_EX_ASSERT(_stringConvertFunc != nullptr,
                      std::string(*this) + ": Enum property does not support strings.");

    auto strval = _uniformVal.getStringVal();
    val = _stringConvertFunc(strval);

    RUNTIME_EX_ASSERT(
        val >= 0, std::string(*this) + ": Enum value " + strval + " is not supported.");
  } else {
    val = _uniformVal.getVal<int>();
  }

  _uniformVal.set(QueryDataType::INT, val);
}

}  // namespace QueryRenderer
