#include "BaseMark.h"

#include <GfxDriver/Drivers/GL/GLResourceManager.h>
#include <GfxDriver/Drivers/GL/OpenGLContext.h>

#include "../Projections/Projection.h"
#include "../Scales/Utils.h"
#include "../Utils/ShaderUtils.h"
#include "MarkProjectionShaderPolicy.h"

#include <regex>

namespace QueryRenderer {

using ::GfxDriver::GL::GLResourceManagerShPtr;
using ::GfxDriver::GL::OpenGLContext;
using ::GfxDriver::GL::VboLayoutAttrToShaderAttrMap;

boost::optional<std::string> BaseMark::CoordAttrInfo2d::constructOptFromPropCoord(
    const RenderProperty<float>& coord_prop) {
  const auto& coord_attr = coord_prop.getDataColumnNameRef();
  if (coord_attr.size()) {
    return coord_attr;
  }
  return boost::none;
}

boost::optional<std::string> BaseMark::CoordAttrInfo2d::getXAttr() const {
  if (x_prop) {
    return constructOptFromPropCoord(*x_prop);
  }
  return boost::none;
}
boost::optional<std::string> BaseMark::CoordAttrInfo2d::getYAttr() const {
  if (y_prop) {
    return constructOptFromPropCoord(*y_prop);
  }
  return boost::none;
}

rapidjson::Value::ConstMemberIterator BaseMark::initPropFromJSONObj(
    const QueryRendererContextShPtr& ctx,
    const QueryDataTableShPtr& dataPtr,
    const bool dataChanged,
    const rapidjson::Value& propObj,
    BaseRenderProperty* prop,
    const rapidjson::Pointer& propertiesJsonPath,
    std::function<void(const std::string& propName, const rapidjson::Value&)>
        validateTypeFunc,
    std::function<void(const rapidjson::Value&)> postUpdateFunc,
    std::function<void(const rapidjson::Value&)> postDataUpdateFunc,
    std::function<void(const rapidjson::Value&)> postUpToDateFunc,
    std::function<void(const rapidjson::Value&)> postEmptyFunc) {
  auto propName = prop->getName();
  auto mitr = propObj.FindMember(propName.c_str());

  if (mitr != propObj.MemberEnd()) {
    const auto prevPath = prop->getJsonPath();
    const auto propJsonPath =
        propertiesJsonPath.Append(propName.c_str(), propName.length());
    if (!ctx->isJSONCacheUpToDate(prevPath, mitr->value)) {
      if (validateTypeFunc) {
        validateTypeFunc(propName, mitr->value);
      }
      prop->initializeFromJSONObj(mitr->value, propJsonPath, dataPtr);
      if (postUpdateFunc) {
        postUpdateFunc(mitr->value);
      }
    } else if (dataChanged) {
      prop->initializeFromJSONObj(mitr->value, propJsonPath, dataPtr);
      if (postDataUpdateFunc) {
        postDataUpdateFunc(mitr->value);
      }
    } else {
      prop->updateJsonPath(propJsonPath);
      if (postUpToDateFunc) {
        postUpToDateFunc(mitr->value);
      }
    }
  } else {
    // clear the property of all scale/data references
    prop->clear();
    if (postEmptyFunc) {
      postEmptyFunc(mitr->value);
    }
  }

  return mitr;
}

void BaseMark::initIdPropertyFromJSONObj(BaseMark& mark,
                                         RenderProperty<uint64_t>& id,
                                         const bool dataChanged,
                                         const rapidjson::Value& propObj) {
  if (mark._ctx->doHitTest()) {
    auto propName = id.getName();
    auto mitr = propObj.FindMember(propName.c_str());

    const auto prevPath = id.getJsonPath();
    if (mitr != propObj.MemberEnd()) {
      const auto idJsonPath =
          mark._propertiesJsonPath.Append(propName.c_str(), propName.length());
      if (!mark._ctx->isJSONCacheUpToDate(prevPath, mitr->value)) {
        RUNTIME_EX_ASSERT(mitr->value.IsObject(),
                          RapidJSONUtils::getJsonParseErrorStr(
                              mark._ctx->getRenderSession(),
                              mitr->value,
                              "\"" + propName +
                                  "\" is a special mark property that must be defined by "
                                  "a data reference."));
        id.initializeFromJSONObj(mitr->value, idJsonPath, mark._dataPtr);
      } else if (dataChanged) {
        id.initializeFromJSONObj(mitr->value, idJsonPath, mark._dataPtr);
      } else {
        id.updateJsonPath(idJsonPath);
      }
      RUNTIME_EX_ASSERT(id.getDataTablePtr(),
                        RapidJSONUtils::getJsonParseErrorStr(
                            mark._ctx->getRenderSession(),
                            mitr->value,
                            "\"" + propName +
                                "\" is a special mark property that must be defined by a "
                                "data reference."));
    } else {
      if (prevPath.GetTokenCount() || dataChanged ||
          mark._dataPtr != id.getDataTablePtr()) {
        if (mark._dataPtr != nullptr) {
          id.initializeFromData(DataTable::defaultIdColumnName, mark._dataPtr);
        } else {
          id.initializeValue(0);  // reaching here "should" guarantee that there's only
                                  // 1 row of data
        }
      }
      id.updateJsonPath(rapidjson::Pointer());
    }
  } else {
    // clear out id path
    id.updateJsonPath(rapidjson::Pointer());
    if (id.getDataTablePtr()) {
      id.initializeValue(0);
    }
  }
}

std::function<void(const std::string& propName, const rapidjson::Value& jsonval)>
BaseMark::validateNumPropFunc(BaseMark& mark) {
  return [&mark](const std::string& propName, const rapidjson::Value& jsonval) {
    RUNTIME_EX_ASSERT(
        (jsonval.IsObject() || jsonval.IsNumber()),
        RapidJSONUtils::getJsonParseErrorStr(
            mark._ctx->getRenderSession(),
            jsonval,
            "\"" + propName +
                "\" mark property must be a scale/data reference or a number."));
  };
}

std::function<void(const std::string& propName, const rapidjson::Value& jsonval)>
BaseMark::validateColorPropFunc(BaseMark& mark) {
  return [&mark](const std::string& propName, const rapidjson::Value& jsonval) {
    RUNTIME_EX_ASSERT(
        (jsonval.IsObject() || jsonval.IsString()) || jsonval.IsInt() || jsonval.IsUint(),
        RapidJSONUtils::getJsonParseErrorStr(
            mark._ctx->getRenderSession(),
            jsonval,
            "\"" + propName +
                "\" mark color property must be a scale/data "
                "reference, a string, or a color packed "
                "into a 32-bit int/uint."));
  };
}

std::function<void(const std::string& propName, const rapidjson::Value& jsonval)>
BaseMark::validateEnumPropFunc(BaseMark& mark) {
  return [&mark](const std::string& propName, const rapidjson::Value& jsonval) {
    RUNTIME_EX_ASSERT(
        jsonval.IsInt() || jsonval.IsUint64() || jsonval.IsString(),
        RapidJSONUtils::getJsonParseErrorStr(mark._ctx->getRenderSession(),
                                             jsonval,
                                             "\"" + propName +
                                                 "\" mark enum property must be an enum "
                                                 "value (i.e. an int or a string)."));
  };
}

BaseMark::BaseMark(GeomType geomType,
                   const QueryRendererContextShPtr& ctx,
                   const rapidjson::Value& obj,
                   const rapidjson::Pointer& objPath,
                   QueryDataTableBaseType baseType,
                   bool mustUseDataRef)
    : _type(geomType)
    , _key(this, "key", ctx, true)
    , _invalidKey(std::numeric_limits<int64_t>::max())
    , _dataPtr(nullptr)
    , _perGpuData()
    , _ctx(ctx)
    , _baseType(baseType)
    , _isEmpty(true)
    , _shaderDirty(true)
    , _propsDirty(true)
    , _vboProps()
    , _ssboProps()
    , _uniformProps()
    , _decimalProps()
    ,
    // TODO(croot): let's log a warning and continue onwards if
    // hit testing is asked for, but the input sql data doesn't
    // have an id.
    _id(this, "id", ctx, false)
    , _x(this, "x", ctx)
    , _y(this, "y", ctx)
    , _opacity(this, "opacity", ctx) {
  _initFromJSONObj(obj, objPath, mustUseDataRef);
}

BaseMark::~BaseMark() {
  _unsubscribeFromProjectionEvent();
  _unsubscribeFromDataEvent();
}

const std::unordered_set<QueryDataTableShPtr> BaseMark::getDataRefs() const {
  std::unordered_set<QueryDataTableShPtr> rtn;
  if (_dataPtr) {
    rtn.insert(_dataPtr);
  }
  const auto usedProps = _getUsedProps();
  for (const auto& prop : usedProps) {
    const auto scaleRef = prop->getScale();
    if (scaleRef) {
      const auto dataRefs = scaleRef->getDataRefs();
      for (const auto& dataRef : dataRefs) {
        rtn.insert(dataRef);
      }
    }
  }
  return rtn;
}

const std::unordered_set<ScaleShPtr> BaseMark::getScaleRefs() const {
  std::unordered_set<ScaleShPtr> rtn;
  const auto usedProps = _getUsedProps();
  for (const auto& prop : usedProps) {
    const auto scaleRef = prop->getScale();
    if (scaleRef) {
      rtn.insert(scaleRef);
    }
  }
  return rtn;
}

bool BaseMark::hasAccumulator() const {
  return !_activeAccumulator.expired();
}

std::string BaseMark::getAccumulatorScaleName() const {
  auto scale = _activeAccumulator.lock();
  if (scale) {
    return scale->getName();
  }
  return "";
}

ScaleShPtr BaseMark::getAccumulatorScale() const {
  return _activeAccumulator.lock();
}

void BaseMark::setAccumulatorScale(const ScaleShPtr& scalePtr,
                                   const ScaleRefShPtr& scaleRefPtr) {
  CHECK(scalePtr);
  RUNTIME_EX_ASSERT(_activeAccumulator.expired() ||
                        _activeAccumulator.lock()->getName() == scalePtr->getName(),
                    std::string(*this) + ": An accumulator scale named: \"" +
                        _activeAccumulator.lock()->getName() +
                        "\" is already set active on the mark. Only one accumulator "
                        "scale per mark is currently supported.");

  _activeAccumulator = scalePtr;
}

void BaseMark::clearAccumulatorScale() {
  _activeAccumulator.reset();
}

bool BaseMark::hasProjection() const {
  return (!_activeProjection.expired());
}

ProjectionShPtr BaseMark::getProjection() const {
  return _activeProjection.lock();
}

void BaseMark::setProjection(const std::string& projectionName,
                             ProjectionShPtr projectionPtr) {
  CHECK(projectionPtr);
  RUNTIME_EX_ASSERT(_activeProjection.expired() ||
                        _activeProjection.lock()->getName() == projectionPtr->getName(),
                    std::string(*this) + ": A projection named: \"" +
                        _activeProjection.lock()->getName() +
                        "\" is already set active on the mark. Only one projection per "
                        "mark is currently supported.");
  _activeProjection = projectionPtr;
  _subscribeToProjectionEvent(projectionPtr);

  setShaderDirty();
}

std::string BaseMark::addProjectionFuncRegexToProp(const std::string& propName,
                                                   const std::string& propFuncName) {
  std::regex projectionFuncRegex("get(?:x|y)(?:[\\w]+)?");
  auto projPropStr = propName;
  if (std::regex_match(propFuncName, projectionFuncRegex)) {
    projPropStr = "project" + propName + "\\(" + propName + "\\)";
  }
  return projPropStr;
}

bool BaseMark::_initFromJSONObj(const rapidjson::Value& obj,
                                const rapidjson::Pointer& objPath,
                                bool mustUseDataRef) {
  bool dataRefChanged = false;
  RUNTIME_EX_ASSERT(
      obj.IsObject(),
      RapidJSONUtils::getJsonParseErrorStr(
          _ctx->getRenderSession(), obj, "definition for marks must be an object."));

  rapidjson::Value::ConstMemberIterator mitr;

  // TODO(croot): move the "from" to a const somewhere
  std::string fromProp = "from";
  QueryDataTableShPtr currDataPtr;
  if ((mitr = obj.FindMember(fromProp.c_str())) != obj.MemberEnd()) {
    const rapidjson::Value& fromObj = mitr->value;

    if (!_ctx->isJSONCacheUpToDate(_dataPtrJsonPath, fromObj)) {
      RUNTIME_EX_ASSERT(
          fromObj.IsObject(),
          RapidJSONUtils::getJsonParseErrorStr(_ctx->getRenderSession(),
                                               fromObj,
                                               "mark data reference must be an object."));

      RUNTIME_EX_ASSERT(
          (mitr = fromObj.FindMember("data")) != fromObj.MemberEnd() &&
              mitr->value.IsString(),
          RapidJSONUtils::getJsonParseErrorStr(
              _ctx->getRenderSession(),
              fromObj,
              "mark data reference must contain a \"data\" string property."));

      currDataPtr = _ctx->getDataTable(mitr->value.GetString());

      RUNTIME_EX_ASSERT(currDataPtr,
                        RapidJSONUtils::getJsonParseErrorStr(
                            _ctx->getRenderSession(),
                            fromObj,
                            "Data reference \"" + std::string(mitr->value.GetString()) +
                                "\" does not exist in the vega."));

      RUNTIME_EX_ASSERT(currDataPtr->getType() != QueryDataTableType::SOURCED,
                        RapidJSONUtils::getJsonParseErrorStr(
                            _ctx->getRenderSession(),
                            fromObj,
                            "\"" + std::string(mitr->value.GetString()) + "\" is a " +
                                to_string(currDataPtr->getType()) +
                                " data table. Referencing tables of type " +
                                to_string(currDataPtr->getType()) +
                                " by marks is not currently supported."));

      RUNTIME_EX_ASSERT(currDataPtr->getBaseType() == _baseType,
                        RapidJSONUtils::getJsonParseErrorStr(
                            _ctx->getRenderSession(),
                            fromObj,
                            "mark data table reference is the wrong type. It is a " +
                                to_string(currDataPtr->getBaseType()) + " table but a " +
                                to_string(_baseType) + " table is required."));

      dataRefChanged = (currDataPtr != _dataPtr);
    }
    _dataPtrJsonPath = objPath.Append(fromProp.c_str(), fromProp.length());
  } else {
    dataRefChanged = (_dataPtr != nullptr);
    RUNTIME_EX_ASSERT(!mustUseDataRef,
                      RapidJSONUtils::getJsonParseErrorStr(
                          _ctx->getRenderSession(),
                          obj,
                          "A data reference (i.e. \"" + fromProp +
                              "\") is not defined for mark. It is required."));
  }

  if (dataRefChanged) {
    _updateDataPtr(currDataPtr);
  }

  return dataRefChanged;
}

void BaseMark::_initTransformsFromJSONObj(
    const rapidjson::Value& obj,
    const rapidjson::Pointer& objPath,
    const std::vector<CoordAttrInfo2d>& coord_props) {
  const std::string transformProp = "transform";
  auto mitr = obj.FindMember(transformProp.c_str());
  if (mitr != obj.MemberEnd()) {
    const rapidjson::Value& transformObj = mitr->value;

    if (!_ctx->isJSONCacheUpToDate(_transformPtrJsonPath, transformObj)) {
      RUNTIME_EX_ASSERT(transformObj.IsObject(),
                        RapidJSONUtils::getJsonParseErrorStr(
                            _ctx->getRenderSession(),
                            transformObj,
                            "mark transform reference must be an object."));

      // TODO(adb): should enumerate supported transformations somewhere -- enum or array
      // or somesuch?
      // TODO(adb): this is fine for now. However, once we support more than one type of
      // transform, we will need to ensure that we clear each type of transform
      // independently (if, for example, the user switches from a projection transform to
      // a different type of transform)
      if ((mitr = transformObj.FindMember("projection")) != transformObj.MemberEnd()) {
        RUNTIME_EX_ASSERT(
            mitr->value.IsString(),
            std::string(*this) +
                ": The \"projection\" member of a mark transform must be a string.");
        const auto projectionName = mitr->value.GetString();
        const auto projectionPtr = _ctx->getProjection(projectionName);
        RUNTIME_EX_ASSERT(
            projectionPtr,
            RapidJSONUtils::getJsonParseErrorStr(_ctx->getRenderSession(),
                                                 transformObj,
                                                 "unable to find projection \"" +
                                                     std::string(projectionName) +
                                                     "\" in projections list for mark."));

        // validate the state of the projected attrs. All projections currently require
        // both x/y to be data driven and in the same buffer
        // TODO(croot): handle a validate function on the projection for this for
        // per-projection customization
        for (const auto coord_prop : coord_props) {
          RUNTIME_EX_ASSERT(
              coord_prop.getXAttr(),
              RapidJSONUtils::getJsonParseErrorStr(
                  _ctx->getRenderSession(),
                  mitr->value,
                  "Property \"" + coord_prop.x_prop->getName() + "\" at " +
                      RapidJSONUtils::getPointerPath(coord_prop.x_prop->getJsonPath()) +
                      " must reference a data field to support transform projections"));

          RUNTIME_EX_ASSERT(
              coord_prop.getYAttr(),
              RapidJSONUtils::getJsonParseErrorStr(
                  _ctx->getRenderSession(),
                  mitr->value,
                  "Property \"" + coord_prop.y_prop->getName() + "\" at " +
                      RapidJSONUtils::getPointerPath(coord_prop.y_prop->getJsonPath()) +
                      " must reference a data field to support transform projections"));
        }
        if (hasProjection()) {
          _clearProjection();
        }
        setProjection(projectionName, projectionPtr);
      } else {
        THROW_RUNTIME_EX(
            std::string(*this) +
            ": Unable to find any supported transforms in transform object.");
      }
    }

    _transformPtrJsonPath = objPath.Append(transformProp.c_str(), transformProp.length());
  } else {
    _clearTransforms();
    _transformPtrJsonPath = rapidjson::Pointer();
  }
}

void BaseMark::_updateProps(const std::set<const BaseRenderProperty*>& usedProps,
                            bool force) {
  // Now update which props are vbo-defined, and which will be uniforms
  size_t sum = _vboProps.size() + _ssboProps.size() + _uniformProps.size();
  CHECK(sum == 0 || usedProps.size() == sum ||
        usedProps.size() == sum - 1);  // include the possible use of key

  bool keyAdded = false;

  QueryDataLayoutShPtr vbolayout, ssbolayout;
  QueryDataLayoutShPtr* layoutToUse;
  if (_dataPtr) {
    auto dataPtr = std::dynamic_pointer_cast<BaseQueryDataTableSQLJSON>(_dataPtr);
    if (dataPtr) {
      vbolayout = dataPtr->getVboQueryDataLayout();
      ssbolayout = dataPtr->getSsboQueryDataLayout();
    }
  }

  _isEmpty = false;

  if (force) {
    _vboProps.clear();
    _ssboProps.clear();
    _uniformProps.clear();
    _decimalProps.clear();

    for (const auto& prop : usedProps) {
      layoutToUse = nullptr;
      if (prop->hasVboPtr()) {
        // Polys can have vbos even when they're technically "empty" since their vbo data
        // can be cached.
        // TODO(croot): are there other mark types that need this
        // specification? Should we handle this logic in derived classes?
        CHECK(!_isEmpty || _type == GeomType::POLYS)
            << std::string(*this) << " (isEmpty? " << _isEmpty
            << ") - property: " << prop->getName();
        _vboProps.insert(prop);
        if (!keyAdded) {
          auto keyName = _key.getName();
          auto vboPtr = prop->getVboPtr();
          QueryDataLayoutShPtr vbolayout = nullptr;

          if (vboPtr && vboPtr->getType() == QueryBuffer::BufType::QUERY_RESULT_BUFFER &&
              vboPtr->hasAttribute(keyName, vbolayout)) {
            _key.initializeFromData(keyName, _dataPtr);
            _vboProps.insert(&_key);
            keyAdded = true;
          }
        }
        layoutToUse = &vbolayout;
      } else if (prop->hasSsboPtr()) {
        CHECK(!_isEmpty);
        _ssboProps.insert(prop);
        layoutToUse = &ssbolayout;
      } else {
        if (prop->isUndefined()) {
          // Polys can have vbos even when they're technically "empty" since that data can
          // be cached.
          // TODO(croot): are there other mark types that need this
          // specification? Should we handle this logic in derived classes?
          CHECK(_isEmpty || (_ssboProps.size() == 0 &&
                             (_vboProps.size() == 0 || _type == GeomType::POLYS)))
              << std::string(*this) << " (isEmpty? " << _isEmpty << ") - property: \""
              << prop->getName() << "\", vbo prop size: " << _vboProps.size()
              << ", ssbo prop size: " << _ssboProps.size();
          _isEmpty = true;
        }

        setShaderDirty();
        _uniformProps.insert(prop);
      }

      if (layoutToUse && *layoutToUse &&
          (*layoutToUse)->isDecimalAttr(prop->getDataColumnName())) {
        _decimalProps.insert(prop);
      }
    }

    setShaderDirty();
  } else {
    int vboCnt = 0, ssboCnt = 0;
    for (const auto& prop : usedProps) {
      layoutToUse = nullptr;
      if (prop->hasVboPtr()) {
        // Polys can have vbos even when they're technically "empty" since their vbo data
        // can be cached.
        // TODO(croot): are there other mark types that need this
        // specification? Should we handle this logic in derived classes?
        CHECK(!_isEmpty || _type == GeomType::POLYS)
            << std::string(*this) << " (isEmpty? " << _isEmpty
            << ") - property: " << prop->getName();
        ++vboCnt;

        if (_vboProps.insert(prop).second) {
          setShaderDirty();
          if (!_ssboProps.erase(prop)) {
            _uniformProps.erase(prop);
          }
        }
        if (!keyAdded) {
          auto keyName = _key.getName();
          auto vboPtr = prop->getVboPtr();
          if (vboPtr && vboPtr->getType() == QueryBuffer::BufType::QUERY_RESULT_BUFFER &&
              vboPtr->hasAttribute(keyName, vbolayout)) {
            _key.initializeFromData(keyName, _dataPtr);
            if (_vboProps.insert(&_key).second) {
              setShaderDirty();
            }
            keyAdded = true;
          }
        }
        layoutToUse = &vbolayout;
      } else if (prop->hasSsboPtr()) {
        CHECK(!_isEmpty) << std::string(*this) << " (isEmpty? " << _isEmpty
                         << ") - property: " << prop->getName();
        ++ssboCnt;
        if (_ssboProps.insert(prop).second) {
          setShaderDirty();
          if (!_vboProps.erase(prop)) {
            _uniformProps.erase(prop);
          }
        }
        layoutToUse = &ssbolayout;
      } else {
        if (prop->isUndefined()) {
          // Polys can have vbos even when they're technically "empty" since that data can
          // be cached.
          // TODO(croot): are there other mark types that need this
          // specification? Should we handle this logic in derived classes?
          CHECK(_isEmpty || (!ssboCnt && (!vboCnt || _type == GeomType::POLYS)))
              << std::string(*this) << "(isEmpty? " << _isEmpty << ") - property: \""
              << prop->getName() << "\", vbo prop size: " << vboCnt
              << ", ssbo prop size: " << ssboCnt;
          _isEmpty = true;
        }

        if (_uniformProps.insert(prop).second) {
          setShaderDirty();
          if (!_vboProps.erase(prop)) {
            _ssboProps.erase(prop);
          }
        }
      }

      if (layoutToUse && *layoutToUse &&
          (*layoutToUse)->isDecimalAttr(prop->getDataColumnName())) {
        if (_decimalProps.insert(prop).second) {
          setShaderDirty();
        }
      } else if (_decimalProps.erase(prop)) {
        setShaderDirty();
      }
    }
  }

  if (!keyAdded) {
    _key.initializeValue(0);
    if (_vboProps.erase(&_key)) {
      setShaderDirty();
    }
  }
}

bool BaseMark::updateFromJSONObj(const rapidjson::Value& obj,
                                 const rapidjson::Pointer& objPath) {
  bool rtn = false;
  if (!_ctx->isJSONCacheUpToDate(_jsonPath, obj)) {
    const auto dataChanged = BaseMark::_initFromJSONObj(obj, objPath, false);
    _initPropertiesFromJSONObj(obj, objPath, dataChanged, false);
    _initTransformsFromJSONObj(obj, objPath, getCoordProps());
    _initGpuResources(_ctx.get(), false);
    rtn = true;
  } else if (_jsonPath != objPath) {
    // TODO(croot) - Bug! What if the cache is up-to-date, but the path has changed -- we
    // need to update the paths for this and all sub-objects that manage paths. NOTE: We
    // should never get in here since marks are stored as an array but if we ever change
    // the storage container in the future (i.e. an unordered_map or the like), we'd reach
    // this
    THROW_RUNTIME_EX(std::string(*this) + ": The cache for mark \"" +
                     RapidJSONUtils::getPointerPath(objPath) +
                     "\" is up-to-date, but the path in the JSON has changed from " +
                     RapidJSONUtils::getPointerPath(_jsonPath) + " to " +
                     RapidJSONUtils::getPointerPath(objPath) +
                     ", so the path caches need updating. This "
                     "has yet to be implemented.");
  }

  // TODO(croot): if the obj hasn't changed, but the path has, we need
  // to trickle that path change to all subobjects who cache their
  // json data. How should we handle this?
  _jsonPath = objPath;

  return rtn;
}

void BaseMark::update() {
  std::shared_ptr<SqlQueryDataTableJSON> dataPtr;
  bool force = false, forceFill = false, forceStroke = false;
  if (!_perGpuData.size()) {
    return;
  } else if (!_propsDirty) {
    dataPtr = std::dynamic_pointer_cast<SqlQueryDataTableJSON>(_dataPtr);

    if (!dataPtr ||
        !(force = (dataPtr->hasLayoutChanged() || dataPtr->hasLayoutOffsetChanged()))) {
      for (auto& itr : _perGpuData) {
        if (!forceFill && itr.second.vaoPtr && itr.second.vaoPtr->isDirty()) {
          forceFill = true;
        }

        if (!forceStroke && itr.second.strokeVaoPtr &&
            itr.second.strokeVaoPtr->isDirty()) {
          forceStroke = true;
        }

        if (!forceFill) {
          for (auto& vao : itr.second.extraFillVaos) {
            if (vao != itr.second.vaoPtr && vao->isDirty()) {
              forceFill = true;
              break;
            }
          }
        }

        if (!forceStroke) {
          for (auto& vao : itr.second.extraStrokeVaos) {
            if (vao != itr.second.strokeVaoPtr && vao->isDirty()) {
              forceStroke = true;
              break;
            }
          }
        }

        if (forceFill && forceStroke) {
          break;
        }
      }

      if (!forceFill && !forceStroke && !_shaderDirty) {
        return;
      }
    } else {
      forceFill = forceStroke = force;
    }
  }

  _updateProps(_getUsedProps());
  _updateShader();
  _buildVertexArrayObjectFromProperties(dataPtr, forceFill, forceStroke);
}

std::vector<BaseMark::CoordAttrInfo2d> BaseMark::getCoordProps() const {
  return {{&_x, &_y}};
}

void BaseMark::_insertAccumulationShaderCode(std::string& vertSrc, std::string& fragSrc) {
  if (hasAccumulator()) {
    const std::string colorFuncName = "getFragColor";
    auto funcRange = ShaderUtils::getGLSLFunctionBounds(fragSrc, colorFuncName);

    RUNTIME_EX_ASSERT(!funcRange.empty(),
                      std::string(*this) + ": Cannot find a properly defined \"" +
                          colorFuncName + "\" function in the fragment shader.");

    auto scalePtr = _ctx->getScale(getAccumulatorScaleName());

    std::string accumSrc = scalePtr->getAccumulator1stPassFragSrc();

    boost::replace_range(fragSrc, funcRange, accumSrc);
  }
}

void BaseMark::_setKeyInShaderSrc(std::string& shaderSrc) {
  bool useKey = _key.hasVboPtr();
  boost::replace_first(shaderSrc, "<useKey>", std::to_string(useKey));

  ShaderUtils::setRenderPropertyTypeInShaderSrc(_key, shaderSrc);
}

void BaseMark::_bindUniformProperties(GLShader* activeShader) {
  if (hasProjection()) {
    // bind projection properties separately from viewport, since we need renderer context
    // to bind viewport uniform
    const auto projectionPtr = getProjection();
    RUNTIME_EX_ASSERT(projectionPtr,
                      "Mark references a projection but no projection object was found.");
    projectionPtr->bindUniformsToRenderer(activeShader);
  }
}

void BaseMark::_bindIDPropUniformAttributes(GLShader* activeShader) {
  if (_ctx->doHitTest() && _dataPtr) {
    auto sqlDataPtr = std::dynamic_pointer_cast<BaseQueryDataTableSQL>(_dataPtr);
    auto jsonDataPtr = std::dynamic_pointer_cast<BaseQueryDataTableJSON>(_dataPtr);
    if (sqlDataPtr && jsonDataPtr) {
      auto tableId = sqlDataPtr->getPrimaryTableId();
      auto idx = _ctx->getDataIndex(jsonDataPtr->getNameRef());
      CHECK(idx >= 0 && idx < 31);
      activeShader->setUniformAttribute("uTableId", tableId);
      activeShader->setUniformAttribute("uDataId", idx);
      activeShader->setUniformAttribute("uNodeIdx", static_cast<int>(_ctx->getNodeIdx()));
    }
  }
}

void BaseMark::_bindKeyPropUniformAttributes(GLShader* activeShader) {
  // TODO(croot): create a static invalidKeyAttrName string on the class
  static const std::string invalidKeyAttrName = "invalidKey";
  if (_key.hasVboPtr()) {
    if (activeShader->hasUniformAttribute(invalidKeyAttrName)) {
      auto type = activeShader->getUniformAttributeGLType(invalidKeyAttrName);
      auto vboPtr = _key.getVboPtr();
      CHECK(vboPtr);
      auto queryResultBuffer = dynamic_cast<QueryResultVertexBuffer*>(vboPtr.get());
      if (queryResultBuffer) {
        auto queryDataLayoutPtr = queryResultBuffer->getQueryDataLayout();
        CHECK(queryDataLayoutPtr);
        if (type == gl::GL_INT) {
          activeShader->setUniformAttribute<int>(
              invalidKeyAttrName, static_cast<int>(queryDataLayoutPtr->invalidKey));
        } else if (type == gl::GL_INT64_NV) {
          activeShader->setUniformAttribute<int64_t>(invalidKeyAttrName,
                                                     queryDataLayoutPtr->invalidKey);
        } else {
          THROW_RUNTIME_EX("Unsupported invalid key gl type " +
                           ::GfxDriver::GL::gl_type_to_string(type));
        }
      }
    }
  }
}

// TODO(scb): caller modifiable subroutine naming to allow multiple color conversion subs
// eg. pass in "Color" or "FillColor" and inject that string into the SubroutineMap key
// name "transform*ToRGB" and "unpack*". Alternatively this could be derived from the
// property name
void BaseMark::_setColorConvertSubroutines(GLShader* activeShader,
                                           const ColorRenderProperty& colorProp,
                                           GLShader::SubroutineMap& subroutineMap) {
  std::string unpackName("unpack" + colorProp.getName());
  std::string transformName("transform" + colorProp.getName() + "ToRGB");

  ::GfxDriver::Colors::ColorType colorType = colorProp.getColorType();
  // Note that some GLSL compilers do not optimize out all subroutines. Here we check to
  // see if the unpackColor subroutine still exists in the shader.
  auto unpackColor = colorProp.isColorPacked() || activeShader->hasSubroutine(unpackName);

  switch (colorType) {
    case ::GfxDriver::Colors::ColorType::RGBA:
      subroutineMap[transformName] = "transformRGBtoRGB";
      if (unpackColor) {
        subroutineMap[unpackName] = "unpackRGBAColor";
      }
      break;
    case ::GfxDriver::Colors::ColorType::HSL:
      subroutineMap[transformName] = "transformHSLtoRGB";
      break;
    case ::GfxDriver::Colors::ColorType::LAB:
      subroutineMap[transformName] = "transformLABtoRGB";
      if (unpackColor) {
        subroutineMap[unpackName] = "unpackLABColor";
      }
      break;
    case ::GfxDriver::Colors::ColorType::HCL:
      subroutineMap[transformName] = "transformHCLtoRGB";
      break;
    default:
      THROW_RUNTIME_EX(std::string(*this) + ": unsupported fill color type " +
                       std::to_string(static_cast<int>(colorType)) +
                       ". Cannot bind fill color uniform");
  }
}

void BaseMark::_buildVertexArrayObjectFromProperties(
    const std::shared_ptr<SqlQueryDataTableJSON>& dataPtr,
    const bool forceFill,
    const bool forceStroke) {
  if (!_propsDirty && !forceFill && !forceStroke) {
    return;
  }

  // TODO(croot): make thread safe?
  OpenGLContext* glContext = nullptr;

  RootPerGpuDataShPtr qrmGpuData;
  for (auto& itr : _perGpuData) {
    qrmGpuData = itr.second.getRootPerGpuData();
    CHECK(qrmGpuData);

    glContext = dynamic_cast<OpenGLContext*>(qrmGpuData->deviceContextPtr.get());
    CHECK(glContext != nullptr);
    ::GfxDriver::DeviceContext::ContextGuard ctx_guard(glContext, false);
    GLResourceManagerShPtr rsrcMgr = glContext->getResourceManager();

    bool deleteVao = true;
    if (itr.second.shaderPtr &&
        (!itr.second.vaoPtr || _propsDirty || !dataPtr || forceFill ||
         (deleteVao = dataPtr->hasLayoutOffsetChanged(&itr.first)))) {
      glContext->bindShader(itr.second.shaderPtr);

      // build vertex array object that binds buffers and maps how vertex buffer
      // attributes will be attached to shader attributes
      _buildFillVAO(itr.first, glContext, rsrcMgr, itr.second);
      deleteVao = false;
    } else if (!itr.second.shaderPtr || deleteVao) {
      itr.second.vaoPtr = nullptr;
      itr.second.extraFillVaos.clear();
    }

    if (itr.second.strokeShaderPtr && (!itr.second.strokeVaoPtr || _propsDirty ||
                                       !dataPtr || forceStroke || !deleteVao)) {
      glContext->bindShader(itr.second.strokeShaderPtr);

      _buildStrokeVAO(itr.first, glContext, rsrcMgr, itr.second);
    } else if (!itr.second.strokeShaderPtr || deleteVao) {
      itr.second.strokeVaoPtr = nullptr;
      itr.second.extraStrokeVaos.clear();
    }
  }

  _propsDirty = false;
}

std::set<GpuId> BaseMark::_initUnusedGpus() const {
  std::set<GpuId> unusedGpus;
  for (const auto& kv : _perGpuData) {
    unusedGpus.insert(kv.first);
  }
  return unusedGpus;
}

void BaseMark::_initGpuResources(const QueryRendererContext* ctx, bool initializing) {
  auto qrmPerGpuDataPtr = ctx->getRootGpuCache()->perGpuData;
  CHECK(qrmPerGpuDataPtr);

  int numGpus = _perGpuData.size();
  bool update = (numGpus > 0 && (_perGpuData.begin()->second.shaderPtr ||
                                 _perGpuData.begin()->second.strokeShaderPtr));
  bool createdNewGpuRsrc = false;

  std::set<GpuId> usedGpuIds;
  auto unusedGpus = _initUnusedGpus();

  auto qrmItr = qrmPerGpuDataPtr->begin();

  if (!_dataPtr) {
    usedGpuIds.insert((*qrmItr)->gpuId);
    auto perGpuItr = _perGpuData.find((*qrmItr)->gpuId);
    if (perGpuItr == _perGpuData.end()) {
      auto rtn = _perGpuData.emplace(std::piecewise_construct,
                                     std::forward_as_tuple((*qrmItr)->gpuId),
                                     std::forward_as_tuple(*qrmItr));

      auto& gpuData = rtn.first->second;

      if (update) {
        auto beginItr = _perGpuData.begin();
        if (beginItr == rtn.first) {
          beginItr++;
        }
        CHECK(beginItr != _perGpuData.end());

        // TODO(scb): restore state?
        ::GfxDriver::DeviceContext::ContextGuard ctx_guard(
            beginItr->second.getDeviceContextShPtr().get(), false);

        std::string vertSrc, fragSrc, strokeVertSrc, strokeFragSrc, strokeGeomSrc;

        if (beginItr->second.shaderPtr) {
          vertSrc = beginItr->second.shaderPtr->getVertexSource();
          fragSrc = beginItr->second.shaderPtr->getFragmentSource();
        }

        if (beginItr->second.strokeShaderPtr) {
          strokeVertSrc = beginItr->second.strokeShaderPtr->getVertexSource();
          strokeGeomSrc = beginItr->second.strokeShaderPtr->getGeometrySource();
          strokeFragSrc = beginItr->second.strokeShaderPtr->getFragmentSource();
        }

        std::vector<std::string> vertSrcs, fragSrcs, strokeVertSrcs, strokeFragSrcs,
            strokeGeomSrcs;
        const auto extraFillSize = beginItr->second.extraFillShaders.size();
        vertSrcs.resize(extraFillSize);
        fragSrcs.resize(extraFillSize);

        size_t i(0);
        for (i = 0; i < extraFillSize; ++i) {
          vertSrcs[i] = beginItr->second.extraFillShaders[i]->getVertexSource();
          fragSrcs[i] = beginItr->second.extraFillShaders[i]->getFragmentSource();
        }

        const auto extraStrokeSize = beginItr->second.extraStrokeShaders.size();
        strokeVertSrcs.resize(extraStrokeSize);
        strokeFragSrcs.resize(extraStrokeSize);
        strokeGeomSrcs.resize(extraStrokeSize);

        for (i = 0; i < extraStrokeSize; ++i) {
          strokeVertSrcs[i] = beginItr->second.extraStrokeShaders[i]->getVertexSource();
          strokeFragSrcs[i] = beginItr->second.extraStrokeShaders[i]->getFragmentSource();
          strokeGeomSrcs[i] = beginItr->second.extraStrokeShaders[i]->getGeometrySource();
        }

        auto deviceContext = (*qrmItr)->getDeviceContextShPtr();
        CHECK(deviceContext);
        ctx_guard.activate(deviceContext.get());
        auto rsrcMgr =
            dynamic_cast<OpenGLContext*>(deviceContext.get())->getResourceManager();

        if (beginItr->second.shaderPtr) {
          // TODO(croot): make resource copy constructors which appropriately
          // deal with different contexts, including contexts on different gpus
          gpuData.shaderPtr = rsrcMgr->createShader(vertSrc, fragSrc);
        }

        if (beginItr->second.strokeShaderPtr) {
          gpuData.strokeShaderPtr =
              rsrcMgr->createShader(strokeVertSrc, strokeFragSrc, strokeGeomSrc);
        }

        gpuData.extraFillShaders.resize(extraFillSize);
        for (i = 0; i < extraFillSize; ++i) {
          if (beginItr->second.extraFillShaders[i] == beginItr->second.shaderPtr) {
            gpuData.extraFillShaders[i] = gpuData.shaderPtr;
          } else {
            gpuData.extraFillShaders[i] = rsrcMgr->createShader(vertSrcs[i], fragSrcs[i]);
          }
        }

        gpuData.extraStrokeShaders.resize(extraStrokeSize);
        for (i = 0; i < extraStrokeSize; ++i) {
          if (beginItr->second.extraStrokeShaders[i] ==
              beginItr->second.strokeShaderPtr) {
            gpuData.extraStrokeShaders[i] = gpuData.strokeShaderPtr;
          } else {
            gpuData.extraStrokeShaders[i] = rsrcMgr->createShader(
                strokeVertSrcs[i], strokeFragSrcs[i], strokeGeomSrcs[i]);
          }
        }

        // NOTE: we need to create the VAO after the properties have
        // been updated.
        createdNewGpuRsrc = true;
      }
    }
    unusedGpus.erase((*qrmItr)->gpuId);
  } else {
    usedGpuIds = _dataPtr->getUsedGpuIds();

    for (auto& gpuId : usedGpuIds) {
      auto perGpuItr = _perGpuData.find(gpuId);
      if (perGpuItr == _perGpuData.end()) {
        qrmItr = qrmPerGpuDataPtr->find(gpuId);
        CHECK(qrmItr != qrmPerGpuDataPtr->end());

        auto rtn = _perGpuData.emplace(std::piecewise_construct,
                                       std::forward_as_tuple((*qrmItr)->gpuId),
                                       std::forward_as_tuple(*qrmItr));
        auto& gpuData = rtn.first->second;

        if (update) {
          auto beginItr = _perGpuData.begin();
          if (beginItr == rtn.first) {
            beginItr++;
          }
          CHECK(beginItr != _perGpuData.end() &&
                (beginItr->second.shaderPtr || beginItr->second.strokeShaderPtr));

          // TODO(scb): restore state?
          ::GfxDriver::DeviceContext::ContextGuard ctx_guard(
              beginItr->second.getDeviceContextShPtr().get(), false);

          std::string vertSrc, fragSrc, strokeVertSrc, strokeFragSrc, strokeGeomSrc;

          if (beginItr->second.shaderPtr) {
            vertSrc = beginItr->second.shaderPtr->getVertexSource();
            fragSrc = beginItr->second.shaderPtr->getFragmentSource();
          }

          if (beginItr->second.strokeShaderPtr) {
            strokeVertSrc = beginItr->second.strokeShaderPtr->getVertexSource();
            strokeGeomSrc = beginItr->second.strokeShaderPtr->getGeometrySource();
            strokeFragSrc = beginItr->second.strokeShaderPtr->getFragmentSource();
          }

          std::vector<std::string> vertSrcs, fragSrcs, strokeVertSrcs, strokeFragSrcs,
              strokeGeomSrcs;
          const auto extraFillSize = beginItr->second.extraFillShaders.size();
          vertSrcs.resize(extraFillSize);
          fragSrcs.resize(extraFillSize);

          size_t i(0);
          for (i = 0; i < extraFillSize; ++i) {
            vertSrcs[i] = beginItr->second.extraFillShaders[i]->getVertexSource();
            fragSrcs[i] = beginItr->second.extraFillShaders[i]->getFragmentSource();
          }

          const auto extraStrokeSize = beginItr->second.extraStrokeShaders.size();
          strokeVertSrcs.resize(extraStrokeSize);
          strokeFragSrcs.resize(extraStrokeSize);
          strokeGeomSrcs.resize(extraStrokeSize);

          for (i = 0; i < extraStrokeSize; ++i) {
            strokeVertSrcs[i] = beginItr->second.extraStrokeShaders[i]->getVertexSource();
            strokeFragSrcs[i] =
                beginItr->second.extraStrokeShaders[i]->getFragmentSource();
            strokeGeomSrcs[i] =
                beginItr->second.extraStrokeShaders[i]->getGeometrySource();
          }

          auto deviceContext = (*qrmItr)->getDeviceContextShPtr();
          CHECK(deviceContext);
          ctx_guard.activate(deviceContext.get());

          auto rsrcMgr = (*qrmItr)->getResourceManagerShPtr().get();

          if (beginItr->second.shaderPtr) {
            // TODO(croot): make resource copy constructors which appropriately
            // deal with different contexts, including contexts on different gpus
            gpuData.shaderPtr = rsrcMgr->createShader(vertSrc, fragSrc);
          }

          if (beginItr->second.strokeShaderPtr) {
            gpuData.strokeShaderPtr =
                rsrcMgr->createShader(strokeVertSrc, strokeFragSrc, strokeGeomSrc);
          }

          gpuData.extraFillShaders.resize(extraFillSize);
          for (i = 0; i < extraFillSize; ++i) {
            if (beginItr->second.extraFillShaders[i] == beginItr->second.shaderPtr) {
              gpuData.extraFillShaders[i] = gpuData.shaderPtr;
            } else {
              gpuData.extraFillShaders[i] =
                  rsrcMgr->createShader(vertSrcs[i], fragSrcs[i]);
            }
          }

          gpuData.extraStrokeShaders.resize(extraStrokeSize);
          for (i = 0; i < extraStrokeSize; ++i) {
            if (beginItr->second.extraStrokeShaders[i] ==
                beginItr->second.strokeShaderPtr) {
              gpuData.extraStrokeShaders[i] = gpuData.strokeShaderPtr;
            } else {
              gpuData.extraStrokeShaders[i] = rsrcMgr->createShader(
                  strokeVertSrcs[i], strokeFragSrcs[i], strokeGeomSrcs[i]);
            }
          }

          // NOTE: we need to create the VAO after the properties have
          // been updated.
          createdNewGpuRsrc = true;
        }
      }

      unusedGpus.erase(gpuId);
    }
  }

  for (auto gpuId : unusedGpus) {
    _perGpuData.erase(gpuId);
  }

  if (numGpus && _perGpuData.size() == 0) {
    // TODO(croot): make a makeAllDirty() function
    setShaderDirty();
    setPropsDirty();
  }

  _key.initGpuResources(ctx, usedGpuIds, unusedGpus);

  if (!initializing) {
    _updateRenderPropertyGpuResources(ctx, usedGpuIds, unusedGpus);
  }

  if (createdNewGpuRsrc) {
    for (auto& itr : _perGpuData) {
      if (!itr.second.vaoPtr) {
        auto deviceContext = itr.second.getDeviceContextShPtr();
        CHECK(deviceContext);
        auto glContext = dynamic_cast<OpenGLContext*>(deviceContext.get());
        auto rsrcMgr = glContext->getResourceManager();
        ::GfxDriver::DeviceContext::ContextGuard ctx_guard(glContext, false);

        if (itr.second.shaderPtr) {
          glContext->bindShader(itr.second.shaderPtr);
          _buildFillVAO(itr.first, glContext, rsrcMgr, itr.second);
        } else {
          itr.second.vaoPtr = nullptr;
          itr.second.extraFillVaos.clear();
        }

        if (itr.second.strokeShaderPtr) {
          glContext->bindShader(itr.second.strokeShaderPtr);
          _buildStrokeVAO(itr.first, glContext, rsrcMgr, itr.second);
        } else {
          itr.second.strokeVaoPtr = nullptr;
          itr.second.extraStrokeVaos.clear();
        }
      }
    }
  }
}

void BaseMark::_buildFillVAO(const GpuId& gpuId,
                             ::GfxDriver::GL::OpenGLContext* glContext,
                             ::GfxDriver::GL::GLResourceManagerShPtr& rsrcMgr,
                             PerGpuData& gpuData) {
  CHECK(false) << "Unsupported";
  return;
}

void BaseMark::_buildStrokeVAO(const GpuId& gpuId,
                               ::GfxDriver::GL::OpenGLContext* glContext,
                               ::GfxDriver::GL::GLResourceManagerShPtr& rsrcMgr,
                               PerGpuData& gpuData) {
  CHECK(false) << "Unsupported";
  return;
}

void BaseMark::_unsubscribeFromProjectionEvent() {
  auto projectionPtr = _activeProjection.lock();
  if (projectionPtr && _projectionRefSubscriptionId) {
    _ctx->unsubscribeFromRefEvent(
        RefEventType::ALL, projectionPtr, _projectionRefSubscriptionId);
    _projectionRefSubscriptionId = 0;
  }
}

void BaseMark::_subscribeToProjectionEvent(const ProjectionShPtr& projectionPtr) {
  CHECK_EQ(_projectionRefSubscriptionId, 0);
  auto cb = std::bind(&BaseMark::_projectionRefUpdateCB,
                      this,
                      std::placeholders::_1,
                      std::placeholders::_2);
  _projectionRefSubscriptionId =
      _ctx->subscribeToRefEvent(RefEventType::ALL, projectionPtr, cb);
}

void BaseMark::_projectionRefUpdateCB(RefEventType refEventType,
                                      const RefObjShPtr& refObjPtr) {
  auto projectionPtr = std::dynamic_pointer_cast<Projection>(refObjPtr);
  CHECK(projectionPtr);
  switch (refEventType) {
    case RefEventType::UPDATE: {
      // NOTE(adb): Currently, no need to mark shaders dirty when the mercator projection
      // changes. However, if we add attributes to the projection that require rebuilding
      // the shader, we will need to trigger that action here.
    } break;
    case RefEventType::REPLACE: {
      auto curProjectionPtr = _activeProjection.lock();
      if (curProjectionPtr != projectionPtr) {
        _updateProjectionPtr(projectionPtr);
      }
    } break;
    case RefEventType::REMOVE:
      THROW_RUNTIME_EX(
          std::string(*this) + ": error, projection: " + refObjPtr->getName() +
          " has been removed but is still being referenced by this render property.")
      break;
    default:
      THROW_RUNTIME_EX(std::string(*this) + ": Ref event type: " +
                       std::to_string(static_cast<int>(refEventType)) +
                       " isn't currently supported for projection reference updates.");
  }
}

namespace {

class GLSLAbstractPropWriter {
 public:
  GLSLAbstractPropWriter(const BaseRenderProperty* prop) : prop_(prop), prnt_(nullptr) {}

  GLSLAbstractPropWriter(std::unique_ptr<GLSLAbstractPropWriter>&& prnt)
      : prop_(prnt->prop_), prnt_(std::move(prnt)) {}

  virtual ~GLSLAbstractPropWriter() {}
  virtual std::string getTemplateStr() const = 0;
  virtual std::string getFinalStr() const = 0;

 protected:
  const BaseRenderProperty* prop_;
  const std::unique_ptr<GLSLAbstractPropWriter> prnt_;
};

class PropArgWriter : public GLSLAbstractPropWriter {
 public:
  PropArgWriter(const BaseRenderProperty* prop, const std::string* ssboInstanceName)
      : GLSLAbstractPropWriter(prop), ssboInstanceName_(ssboInstanceName) {
    CHECK(!ssboInstanceName || prop->getDataColumnNameRef().length() > 0)
        << "prop " << prop->getName() << " isn't initialized with buffer data";
  }

  std::string getTemplateStr() const final {
    return (ssboInstanceName_
                ? *ssboInstanceName_ + "[iSSBOIndex].<" + prop_->getName() + ">"
                : prop_->getName());
  }

  std::string getFinalStr() const final {
    return (ssboInstanceName_
                ? *ssboInstanceName_ + "[iSSBOIndex]." + prop_->getDataColumnName()
                : prop_->getName());
  }

 protected:
  const std::string* ssboInstanceName_;
};

class DecimalWriter : public GLSLAbstractPropWriter {
 public:
  DecimalWriter(std::unique_ptr<GLSLAbstractPropWriter>&& prnt)
      : GLSLAbstractPropWriter(std::move(prnt)) {}

  std::string getTemplateStr() const final { return prnt_->getTemplateStr(); }

  std::string getFinalStr() const final {
    return "convertDecimalToDouble(" + prnt_->getFinalStr() + ", " + prop_->getName() +
           "_ExpScale)";
  }
};

class ProjectWriter : public GLSLAbstractPropWriter {
 public:
  ProjectWriter(std::unique_ptr<GLSLAbstractPropWriter>&& prnt, const bool has_proj)
      : GLSLAbstractPropWriter(std::move(prnt)), has_proj_(has_proj) {}

  std::string getTemplateStr() const final {
    return "project" + prop_->getName() + "(" + prnt_->getTemplateStr() + ")";
  }

  std::string getFinalStr() const final {
    return (has_proj_ ? "project" + prop_->getName() + "(" + prnt_->getFinalStr() + ")"
                      : prnt_->getFinalStr());
  }

 private:
  const bool has_proj_;
};

class CastWriter : public GLSLAbstractPropWriter {
 public:
  CastWriter(std::unique_ptr<GLSLAbstractPropWriter>&& prnt, const std::string& cast_str)
      : GLSLAbstractPropWriter(std::move(prnt)), cast_str_(cast_str) {}

  std::string getTemplateStr() const final {
    // there should be no casting done in the templatized shaders
    return prnt_->getTemplateStr();
  }

  std::string getFinalStr() const final {
    return cast_str_ + "(" + prnt_->getFinalStr() + ")";
  }

 private:
  const std::string cast_str_;
};  // namespace

class ScaleFunctionWriter : public GLSLAbstractPropWriter {
 public:
  ScaleFunctionWriter(std::unique_ptr<GLSLAbstractPropWriter>&& prnt,
                      const std::string& orig_func_name,
                      const std::string& alt_func_name = "")
      : GLSLAbstractPropWriter(std::move(prnt))
      , orig_func_name_(orig_func_name)
      , alt_func_name_(alt_func_name) {}

  std::string getTemplateStr() const final {
    return orig_func_name_ + "(" + prnt_->getTemplateStr() + ")";
  }

  std::string getFinalStr() const final {
    return (alt_func_name_.size() ? alt_func_name_ + "(" + prnt_->getFinalStr() + ")"
                                  : orig_func_name_ + "(" + prnt_->getFinalStr() + ")");
  }

 private:
  const std::string orig_func_name_;
  std::string alt_func_name_;
};  // namespace

}  // namespace

void BaseMark::_insertPropertyCodeInShaderSrcs(
    std::vector<std::string>& shaderSrcs,
    const BaseRenderPropertyConstSet props,

    const MarkProjectionShaderPolicy& projection_policy,
    const std::string* ssboName,
    const std::string* ssboInstanceName) {
  std::string propName, projPropRegexName;
  ShaderUtils::str_itr_range funcRange;

  ////////////////////////////////////////////////////////////////////////////////////////
  //
  // This function injects render property-related code into the templatized shader
  // strings. The shader templates follow fairly strict syntax rules for this injection to
  // work correctly. The general property rules in the templates are as follows:
  //
  // As an example, we'll discuss the following rules using a render property x, which is
  // a positional property that can be 2d projected (i.e. lat/lon to mercator)
  //
  // 1) The following macros for defining the property type (input type & type enum,
  //    output type & type enum) and use case (uniform or buffer attr,
  //    input type and type enum, & output type and type enum) defined at the head of the
  //    shader. Note that if a property is to always be uniform or buffer defined, the
  //    useU<propname> macro is excluded. Also note that the type enum is used for
  //    possible type-related macros at other points in the shader:
  //       useU<propname>
  //       inT<propname>
  //       inT<propname>Enum
  //       outT<propname>
  //       outT<propname>Enum
  //
  //    So, using the example, the x property would defined like so:
  //      #define useUx <useUx>
  //      #define inTx <inTxType>
  //      #define inTxEnum <inTxEnum>
  //      #define outTx <outTxType>
  //      #define outTxEnum <outTxEnum>
  //
  // 2) The property is the defined using structure like the following:
  //    #if useUx == 1
  //      uniform inTx x;
  //    #else
  //      in inTx x;
  //    #endif
  //      uniform EXP_TYPE x_ExpScale;
  //
  //    The x_ExpScale is an additional scale used by decimal attributes. Decimals are
  //    defined as int64_t with a scale to convert that int into a floating-point value.
  //    So if x is a decimal, the x_ExpScale would be set to convert the int to a float.
  //
  // 3) Every property (other than special properties id & key) have dummy getters such as
  //    this:
  //
  //    outTx getx(in inTx x) {
  //      #if inTxEnum == outTxEnum
  //        return x;
  //      #else
  //        return outTx(x);
  //      #endif
  //    }
  //
  //    These dummy getters are swapped out for other transform functions that may be
  //    defined by scales. The functions by default act as a pass-thru. If no scales are
  //    defined by the prop, these functions are left alone.
  //
  // 4) If a property is a position property that can be 2D projected, then a project
  //    function is also needed:
  //
  //    inTx projectx(in inTx x) {
  //      return x;
  //    }
  //
  //    Again, this is just a dummy function that gets replaced with projection code if a
  //    projection is defined. If not, this dummy function is left as is.
  //
  // 5) Finally, when a property is first used in the shader, it should be retrieved with
  //    code such as the following:
  //
  //    getx(projectx(x));
  //
  ////////////////////////////////////////////////////////////////////////////////////////

  // update all the property types first
  // This updates this macro property block:
  //      #define inTx <inTxType>
  //      #define inTxEnum <inTxEnum>
  //      #define outTx <outTxType>
  //      #define outTxEnum <outTxEnum>
  // To look like this (if x is a double without a scale):
  //      #define inTx double
  //      #define inTxEnum 5130
  //      #define outTx double
  //      #define outTxEnum 5130
  //
  // The enum is the gl type enum (i.e. GL_DOUBLE) cast as an int
  for (const auto& prop : props) {
    for (auto& shaderSrc : shaderSrcs) {
      ShaderUtils::setRenderPropertyTypeInShaderSrc(*prop, shaderSrc);
    }
  }

  // update SSBO use flag..
  // This flag, if active, will define the properties using an ssbo interface block
  // struct, so properties that can be potentially defined via ssbos can have a different
  // input source. See: https://www.khronos.org/opengl/wiki/Interface_Block_(GLSL) for
  // more on interface block structures if curious
  const bool useSSBO = (ssboName && ssboInstanceName && _ssboProps.size() > 0);
  for (auto& shaderSrc : shaderSrcs) {
    boost::replace_first(shaderSrc, "<useSSBO>", std::to_string(useSSBO));
  }
  if (useSSBO) {
    // double check the ssbo block layout
    // matches that in the shader
    CHECK(_dataPtr);
    auto ssbo = (_perGpuData.size()
                     ? (*_ssboProps.begin())->getSsboPtr(_perGpuData.begin()->first)
                     : nullptr);
    CHECK(ssbo);

    auto glSsbo = ssbo->getGLShaderStorageBufferPtr();
    CHECK_EQ(glSsbo->getNumBufferLayouts(), 1);
    auto shaderBlockLayout = glSsbo->getBufferLayoutAtIndex(0);

    std::string shaderBlockCode = shaderBlockLayout->buildShaderBlockCode(
        *ssboName, *ssboInstanceName, ::GfxDriver::GL::StorageQualifier::BUFFER);

    for (auto& shaderSrc : shaderSrcs) {
      boost::replace_first(shaderSrc, "<" + *ssboInstanceName + ">", shaderBlockCode);
    }
  }

  // set the uniform flag for all vbo props to false
  // i.e. #define useUx <useUx> is set to #define useUx 0
  for (auto& prop : _vboProps) {
    for (auto& shaderSrc : shaderSrcs) {
      ShaderUtils::setRenderPropertyAttrTypeInShaderSrc(*prop, shaderSrc, false);
    }
  }

  // set the uniform flag for all ssbo props to false
  // i.e. #define useUx <useUx> is set to #define useUx 0
  for (auto& prop : _ssboProps) {
    for (auto& shaderSrc : shaderSrcs) {
      ShaderUtils::setRenderPropertyAttrTypeInShaderSrc(*prop, shaderSrc, false);
    }
  }

  // set the uniform flag for all uniform props to true
  // i.e. #define useUx <useUx> is set to #define useUx 1
  for (auto& prop : _uniformProps) {
    for (auto& shaderSrc : shaderSrcs) {
      ShaderUtils::setRenderPropertyAttrTypeInShaderSrc(*prop, shaderSrc, true);
    }
  }

  // add the color convert subroutines to the shaders, where applicable
  for (auto& shaderSrc : shaderSrcs) {
    boost::replace_first(
        shaderSrc,
        "<colorConvertSubroutines>",
        _ctx->getShaderBuilder()->getTemplate("Marks/colorConvertSubroutines.glsl"));
  }

  // now update id property, which is not generally found in the
  // _vboProps/_ssboProps/_uniformProps structs
  bool useUniformId = true;
  if (_ctx->doHitTest()) {
    useUniformId = !(_id.hasVboPtr() || _id.hasSsboPtr());
  }
  for (auto& shaderSrc : shaderSrcs) {
    ShaderUtils::setRenderPropertyTypeInShaderSrc(_id, shaderSrc);
    ShaderUtils::setRenderPropertyAttrTypeInShaderSrc(_id, shaderSrc, useUniformId);
  }

  // now inject extra function calls on the property. This can be done either via
  // scales, projections, decimal-to-double conversion, and/or casting.
  for (auto prop : props) {
    std::unique_ptr<GLSLAbstractPropWriter> prop_writer = std::make_unique<PropArgWriter>(
        prop,
        (ssboInstanceName && _ssboProps.find(prop) != _ssboProps.end() ? ssboInstanceName
                                                                       : nullptr));

    const auto is_decimal = prop->isDecimal();
    if (is_decimal) {
      // adds the decimal conversion function convertDecimalToDouble() around the
      // property. So:
      //   getx(projectx(x)) would now be getx(projectx(convertDecimalToDouble(x,
      //   x_ExpScale)))
      prop_writer = std::make_unique<DecimalWriter>(std::move(prop_writer));
    }

    propName = prop->getName();
    if (projection_policy.isProjectionProp(prop)) {
      // if a projection property, add "projectx" to the getter
      prop_writer =
          std::make_unique<ProjectWriter>(std::move(prop_writer), hasProjection());
    }

    const std::string propFuncName = prop->getGLSLFunc();
    const ScaleRefShPtr& scalePtr = prop->getScaleReference();
    if (scalePtr != nullptr) {
      // Replace the getter function with the appropriate scale function. Note these are
      // generally found in the vertex shader, but they can be found in other shaders, so
      // we need to loop through them all.
      //
      // So: getx(projectx(x)) would now be
      // getQuantitativeScale_x_x(projectx(x)) if a quantitative scale is used, for
      // example.
      //
      // NOTE: Because the domains of scales can be coerced into
      // the render property's type, we need to provide a new
      // set of GLSL code for each scale reference, even tho
      // it is possible to reference the same scale multiple times.

      // TODO(croot): there are ways we can reduce the amount of
      // shader code here. Domains of certain scales can be coerced,
      // but not all scales, so we can find some optimizations there.
      // Also, ranges can not be coerced, so optimizations can be
      // done there as well, but it is likely rare that the same
      // scale be referenced many times at this point (11/9/15), so
      // it's probably not worth the effort to optimize.
      std::string suffix = "_" + propName;
      std::string scaleCode = scalePtr->getGLSLCode(suffix);
      std::string domainType = scalePtr->getDomainGLSLTypeName(suffix);
      const std::string funcName = scalePtr->getScaleGLSLFuncName(suffix);

      if ((!is_decimal && *prop->getInTypeGL() != *scalePtr->getDomainTypeGL()) ||
          (is_decimal && *prop->getDecimalTypeGL() != *scalePtr->getDomainTypeGL())) {
        prop_writer = std::make_unique<CastWriter>(std::move(prop_writer), domainType);
      }

      prop_writer = std::make_unique<ScaleFunctionWriter>(
          std::move(prop_writer), propFuncName, funcName);

      bool found = false;
      for (auto& shaderSrc : shaderSrcs) {
        if (!shaderSrc.length()) {
          continue;
        }

        funcRange = ShaderUtils::getGLSLFunctionBounds(shaderSrc, propFuncName);
        if (!funcRange.empty()) {
          found = true;
          boost::replace_range(shaderSrc, funcRange, scaleCode);
          boost::replace_all(
              shaderSrc, prop_writer->getTemplateStr(), prop_writer->getFinalStr());
        }
      }

      RUNTIME_EX_ASSERT(found,
                        std::string(*this) + ": Cannot find a properly defined \"" +
                            propFuncName + "\" function in the shader.");
    } else {
      if (propName != "id") {
        // the id prop is the only property that can't be given a scale and isn't
        // defined within a 'getid(id)' function in the shaders, so don't add the
        // function writer
        // TODO(croot): if other properties can be defined without a get<propname>()
        // in the shader, we should consider a more dynamic way to handle that here.
        prop_writer =
            std::make_unique<ScaleFunctionWriter>(std::move(prop_writer), propFuncName);
      }
      const auto templateProp = prop_writer->getTemplateStr();
      const auto finalProp = prop_writer->getFinalStr();
      if (templateProp != finalProp) {
        for (auto& shaderSrc : shaderSrcs) {
          boost::replace_all(shaderSrc, templateProp, finalProp);
        }
      }
    }
  }

  // now inject the projection code:
  // replace projectx {} with the true projection function
  if (hasProjection()) {
    const auto projectionPtr = getProjection();
    RUNTIME_EX_ASSERT(
        projectionPtr,
        "Mark " + std::string(*this) +
            " references a projection but projection object is uninitialized.");
    for (auto& shaderSrc : shaderSrcs) {
      projectionPtr->updateShader(shaderSrc, projection_policy);
    }
  }

  // Now inject any accumulation functionality into the shader
  BaseMark::_insertAccumulationShaderCode(shaderSrcs[0], shaderSrcs[1]);
}  // namespace QueryRenderer

void BaseMark::_updateProjectionPtr(ProjectionShPtr projectionPtr) {
  _unsubscribeFromProjectionEvent();

  _activeProjection = projectionPtr;
  _subscribeToProjectionEvent(projectionPtr);
  setShaderDirty();
}

void BaseMark::_clearProjection() {
  _unsubscribeFromProjectionEvent();

  _activeProjection.reset();
  setShaderDirty();
}

void BaseMark::_clearTransforms() {
  _clearProjection();
}

void BaseMark::_dataRefUpdateCB(RefEventType refEventType, const RefObjShPtr& refObjPtr) {
  // noop: let derived classes override if needed
}

void BaseMark::_updateDataPtr(QueryDataTableShPtr& dataPtr) {
  if (dataPtr != _dataPtr) {
    _unsubscribeFromDataEvent();
    _dataPtr = dataPtr;
    if (dataPtr) {
      _subscribeToDataEvent();
    }
  }
}

void BaseMark::_unsubscribeFromDataEvent() {
  if (_dataPtr && _dataRefSubscriptionId) {
    auto dataJSONPtr = std::dynamic_pointer_cast<BaseQueryDataTableJSON>(_dataPtr);
    CHECK(dataJSONPtr);
    _ctx->unsubscribeFromRefEvent(RefEventType::ALL, dataJSONPtr, _dataRefSubscriptionId);
    _dataRefSubscriptionId = 0;
  }
}

void BaseMark::_subscribeToDataEvent() {
  // setup callbacks for data updates
  CHECK_EQ(_dataRefSubscriptionId, 0);
  auto dataJSONPtr = std::dynamic_pointer_cast<BaseQueryDataTableJSON>(_dataPtr);
  CHECK(dataJSONPtr);
  auto cb = std::bind(
      &BaseMark::_dataRefUpdateCB, this, std::placeholders::_1, std::placeholders::_2);
  _dataRefSubscriptionId = _ctx->subscribeToRefEvent(RefEventType::ALL, dataJSONPtr, cb);
}

}  // namespace QueryRenderer
