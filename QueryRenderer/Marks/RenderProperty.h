#ifndef QUERYRENDERER_MARKS_RENDERPROPERTY_H_
#define QUERYRENDERER_MARKS_RENDERPROPERTY_H_

#include "../Data/Types.h"
#include "../Data/Utils.h"
#include "../QueryRenderManager.h"
#include "../QueryRendererContext.h"
#include "../Scales/Scale.h"
#include "../Scales/ScaleRef.h"
#include "../Scales/Types.h"
#include "../Types.h"
#include "Types.h"

#include <GfxDriver/Colors/ColorUnion.h>
#include <GfxDriver/Drivers/GL/Resources/GLVertexArray.h>

#include <boost/any.hpp>
#include <set>

#include "rapidjson/document.h"
#include "rapidjson/pointer.h"

namespace QueryRenderer {

class BaseRenderProperty {
 public:
  BaseRenderProperty(BaseMark* prntMark,
                     const std::string& name,
                     const QueryRendererContextShPtr& ctx,
                     const bool useScale = true,
                     const bool flexibleType = true,
                     const bool allowsAccumulatorScale = false,
                     const bool allowsNonColorStrings = false,
                     const bool resetOnEmptyDataUpdate = false)
      : _prntMark(prntMark)
      , _name(name)
      , _useScale(useScale)
      , _allowsAccumulatorScale(allowsAccumulatorScale)
      , _allowsNonColorStrings(allowsNonColorStrings)
      , _decimalExpScale(0)
      , _vboAttrName("")
      , _realColId(-1)
      , _realTableId(-1)
      , _perGpuData()
      , _vboInitType(VboInitType::UNDEFINED)
      , _dataPtr(nullptr)
      , _ctx(ctx)
      , _inType(nullptr)
      , _outType(nullptr)
      , _scaleConfigPtr(nullptr)
      , _flexibleType(flexibleType)
      , _scaleRefSubscriptionId(0)
      , _dataRefSubscriptionId(0)
      , _resetOnEmptyDataUpdate(resetOnEmptyDataUpdate) {}

  virtual ~BaseRenderProperty();

  void initializeFromJSONObj(const rapidjson::Value& obj,
                             const rapidjson::Pointer& objPath,
                             const QueryDataTableShPtr& dataPtr);

  bool initializeFromData(const std::string& attrName,
                          const QueryDataTableShPtr& dataPtr);

  inline rapidjson::Pointer getJsonPath() const { return _json_path; }
  inline void updateJsonPath(const rapidjson::Pointer& path) { _json_path = path; }

  int size(const GpuId& gpuId) const;

  std::string getName() const { return _name; }

  std::string getGLSLFunc() const { return "get" + _name; }
  std::string getGLSLProjectFunc() const { return "project" + _name; }

  std::string getInGLSLName() const { return "inT" + _name; }
  std::string getInGLSLType() const;
  const ::GfxDriver::GL::TypeGLShPtr& getInTypeGL() const;

  std::string getOutGLSLName() const { return "outT" + _name; }
  std::string getOutGLSLType() const;
  const ::GfxDriver::GL::TypeGLShPtr& getOutTypeGL() const;

  bool hasVboPtr() const;
  bool hasVboPtr(const GpuId& gpuId) const;

  bool hasSsboPtr() const;
  bool hasSsboPtr(const GpuId& gpuId) const;

  bool isDecimal() const { return _decimalExpScale != 0; }

  ::GfxDriver::GL::TypeGLShPtr getDecimalTypeGL() const {
    auto rootGpuCache = _ctx->getRootGpuCache();
    CHECK(rootGpuCache);
    return std::make_shared<::GfxDriver::GL::TypeGL<double, 1>>(true);
  }

  bool isUndefined() const { return !_inType && !_outType; }

  bool isDataDriven() const { return hasVboPtr() || hasSsboPtr() || usesScaleConfig(); }

  void clear() {
    _clearReferences();
    _json_path = rapidjson::Pointer();
  }

  QueryVertexBufferShPtr getVboPtr(const GpuId& gpuId) const;
  QueryVertexBufferShPtr getVboPtr() const;

  QueryShaderStorageBufferShPtr getSsboPtr(const GpuId& gpuId) const;
  QueryShaderStorageBufferShPtr getSsboPtr() const;

  bool usesScaleConfig() const {
    return (_scaleConfigPtr != nullptr || _scalePtr != nullptr);
  }
  ScaleShPtr getScale() const {
    return (_scalePtr ? _scalePtr
                      : (_scaleConfigPtr ? _scaleConfigPtr->getScalePtr() : nullptr));
  }

  const ScaleRefShPtr& getScaleReference() const { return _scaleConfigPtr; }
  bool hasAccumulatorScale() const {
    return (_scaleConfigPtr ? _scaleConfigPtr->hasAccumulator() : false);
  }

  void addToVboAttrMap(const GpuId& gpuId,
                       ::GfxDriver::GL::VboLayoutAttrToShaderAttrMap& attrMap) const;

  virtual void bindUniformToRenderer(::GfxDriver::GL::GLShader* activeShader,
                                     const std::string& uniformAttrName) const = 0;

  void bindUniformScaleToRenderer(::GfxDriver::GL::GLShader* activeShader) const;

  std::string getDataColumnName() const { return _vboAttrName; }
  const std::string& getDataColumnNameRef() const { return _vboAttrName; }
  const QueryDataTableShPtr& getDataTablePtr() { return _dataPtr; }

  bool initGpuResources(const QueryRendererContext* ctx,
                        const std::set<GpuId>& usedGpus,
                        const std::set<GpuId>& unusedGpus);

  virtual QueryDataType getDataType() const = 0;
  virtual operator std::string() const = 0;

 protected:
  enum class VboInitType { FROM_VALUE = 0, FROM_DATAREF, FROM_SCALEREF, UNDEFINED };

  BaseMark* _prntMark;
  std::string _name;
  rapidjson::Pointer _json_path;
  const bool _useScale;
  const bool _allowsAccumulatorScale;
  const bool _allowsNonColorStrings;
  uint64_t _decimalExpScale;

  std::string _vboAttrName;
  int _realColId;
  int _realTableId;

  struct PerGpuData : BasePerGpuData {
    QueryVertexBufferWkPtr vbo;
    QueryShaderStorageBufferWkPtr ssbo;

    PerGpuData() : BasePerGpuData() {}
    explicit PerGpuData(const RootPerGpuDataShPtr& rootData,
                        const QueryVertexBufferShPtr& vbo = nullptr,
                        const QueryShaderStorageBufferShPtr& ssbo = nullptr)
        : BasePerGpuData(rootData), vbo(vbo), ssbo(ssbo) {}

    explicit PerGpuData(const BasePerGpuData& perGpuData,
                        const QueryVertexBufferShPtr& vbo = nullptr,
                        const QueryShaderStorageBufferShPtr& ssbo = nullptr)
        : BasePerGpuData(perGpuData), vbo(vbo), ssbo(ssbo) {}
    PerGpuData(const PerGpuData& data)
        : BasePerGpuData(data), vbo(data.vbo), ssbo(data.ssbo) {}
    PerGpuData(PerGpuData&& data)
        : BasePerGpuData(std::move(data))
        , vbo(std::move(data.vbo))
        , ssbo(std::move(data.ssbo)) {}

    ~PerGpuData() {
      // need to make active to properly delete GL resources per-gpu
      // TODO(croot): reset to previously active renderer?
      ::GfxDriver::DeviceContext::ContextGuard ctx_guard(getDeviceContextShPtr().get(),
                                                         false);
    }
  };
  typedef std::map<GpuId, PerGpuData> PerGpuDataMap;

  PerGpuDataMap _perGpuData;

  VboInitType _vboInitType;
  QueryDataTableShPtr _dataPtr;

  QueryRendererContextShPtr _ctx;

  ::GfxDriver::GL::TypeGLShPtr _inType;
  ::GfxDriver::GL::TypeGLShPtr _outType;

  ScaleRefShPtr _scaleConfigPtr;
  ScaleShPtr _scalePtr;

  const bool _flexibleType;

  rapidjson::Pointer _fieldJsonPath;
  rapidjson::Pointer _valueJsonPath;
  rapidjson::Pointer _scaleJsonPath;

  RefCallbackId _scaleRefSubscriptionId;
  RefCallbackId _dataRefSubscriptionId;

  virtual void _initScaleFromJSONObj(const rapidjson::Value& obj) = 0;
  virtual void _initFromJSONObj(const rapidjson::Value& obj) {}
  virtual void _initValueFromJSONObj(const rapidjson::Value& obj,
                                     const bool hasScale,
                                     const bool resetTypes = false) = 0;
  virtual void _validateValue(const bool hasScale) = 0;
  virtual void _resetValue() = 0;
  virtual bool _resetTypes(const bool resetInType = true,
                           const bool resetOutType = true) = 0;
  virtual std::pair<bool, bool> _initTypeFromBuffer(const bool hasScale = false) = 0;
  virtual void _validateScale() = 0;
  virtual void _scaleRefUpdateCB(RefEventType refEventType,
                                 const RefObjShPtr& refObjPtr) = 0;
  virtual void _updateScalePtr(const ScaleShPtr& scalePtr);

  virtual ::GfxDriver::GL::TypeGLShPtr _createDefaultType(
      const RootCacheShPtr& rootGpuCache) const = 0;
  virtual bool _validateInType(const ::GfxDriver::GL::TypeGLShPtr& type) = 0;
  virtual bool _validateOutType(const ::GfxDriver::GL::TypeGLShPtr& type) = 0;

  virtual void _dataRefUpdateCB(RefEventType refEventType, const RefObjShPtr& refObjPtr);
  void _clearFieldPath();
  void _clearDataPtr();
  void _clearScalePtr();
  void _clearScalePtrForReplacement(const ScaleShPtr& scalePtr);

  bool _checkAccumulator(const ScaleShPtr& scalePtr);
  void _setAccumulatorFromScale(const ScaleShPtr& scalePtr);
  void _clearAccumulatorFromScale(const ScaleShPtr& scalePtr);
  void _unsubscribeFromScaleEvent(const ScaleShPtr& scalePtr);
  void _unsubscribeFromDataEvent();
  void _setShaderDirty();
  void _setPropsDirty();

  std::string _printInfo() const;

 private:
  const bool _resetOnEmptyDataUpdate;

  std::set<GpuId> _initUnusedGpus(const std::map<GpuId, QueryBufferWkPtr>& bufferMap);
  std::set<GpuId> _initUnusedGpus(const std::set<GpuId>& usedGpus);
  bool _initBuffers(const std::map<GpuId, QueryBufferWkPtr>& bufferMap);
  bool _internalInitFromData(const std::string& attrName,
                             const QueryDataTableShPtr& dataPtr,
                             const bool hasScale,
                             const bool updatingScale);

  virtual void _clearReferences() = 0;

  friend class BaseScaleRef;
};

using BaseRenderPropertyConstSet = std::set<const BaseRenderProperty*>;
using BaseRenderPropertySet = std::set<BaseRenderProperty*>;

template <typename T, int numComponents = 1>
class RenderProperty : public BaseRenderProperty {
 public:
  RenderProperty(BaseMark* prntMark,
                 const std::string& name,
                 const QueryRendererContextShPtr& ctx,
                 const bool useScale = true,
                 const bool flexibleType = true,
                 const bool allowsAccumulatorScale = false,
                 const bool allowsNonColorStrings = false,
                 const bool resetOnEmptyDataUpdate = false)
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
    _inType.reset(new ::GfxDriver::GL::TypeGL<T, numComponents>(rootGpuCache->useInt64));
    _outType.reset(new ::GfxDriver::GL::TypeGL<T, numComponents>(rootGpuCache->useInt64));
  }

  virtual ~RenderProperty() {}

  virtual QueryDataType getDataType() const {
    return TypeToQueryDataTypeSelector<T>::getQueryDataType();
  }

  void _clearReferences() final {
    _clearFieldPath();
    _clearScalePtr();
    _resetTypes();
    _resetValue();
  }

  void initializeValue(const T& val) {
    // TODO: this is a public function.. should I protect from already existing data?
    _clearFieldPath();
    _clearScalePtr();
    _resetTypes();
    _uniformVal.set(getDataType(), val);
    _validateValue(false);
  }

  T getUniformValue() const { return _uniformVal.getVal<T>(); };

  void bindUniformToRenderer(::GfxDriver::GL::GLShader* activeShader,
                             const std::string& uniformAttrName) const {
    if (_inType) {
      if (_vboInitType == VboInitType::FROM_SCALEREF) {
        if (dynamic_cast<::GfxDriver::GL::TypeGL<int, 1>*>(_inType.get())) {
          activeShader->setUniformAttribute<int>(uniformAttrName,
                                                 _uniformVal.getVal<int>());
        } else if (dynamic_cast<::GfxDriver::GL::TypeGL<unsigned int, 1>*>(
                       _inType.get())) {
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
        auto checkptr = dynamic_cast<::GfxDriver::GL::TypeGL<T, 1>*>(_inType.get());
        CHECK(checkptr);
        activeShader->setUniformAttribute<T>(uniformAttrName, _uniformVal.getVal<T>());
      }
    }
  }

  operator std::string() const final {
    return "RenderProperty<" + std::string(typeid(T).name()) + ", " +
           std::to_string(numComponents) + "> " + _printInfo();
  }

 protected:
  AnyDataType _uniformVal;

  ::GfxDriver::GL::TypeGLShPtr _createDefaultType(
      const RootCacheShPtr& rootGpuCache) const final {
    return ::GfxDriver::GL::TypeGLShPtr(
        new ::GfxDriver::GL::TypeGL<T, numComponents>(rootGpuCache->useInt64));
  }

 private:
  T _mult;
  T _offset;

  void _initScaleFromJSONObj(const rapidjson::Value& obj) {
    RUNTIME_EX_ASSERT(
        obj.IsString(),
        RapidJSONUtils::getJsonParseErrorStr(
            _ctx->getRenderSession(),
            obj,
            "scale reference for mark property \"" + _name + "\" must be a string."));

    RUNTIME_EX_ASSERT(_ctx != nullptr && !_scaleConfigPtr && !_scalePtr,
                      RapidJSONUtils::getJsonParseErrorStr(
                          _ctx->getRenderSession(),
                          obj,
                          "cannot initialize mark property \"" + _name +
                              "\" from a scale. The context is uninitialized or a scale "
                              "is already being referenced."));

    // TODO(croot): We probably need a better way to deal with types. We've got an _inType
    // that is either defined by an incoming data reference or an explicit value (or set
    // of values). The latter is easy. We already have the type in T/numComponents of the
    // template. But the data reference is trickier.

    ScaleShPtr scalePtr = _ctx->getScale(obj.GetString());
    RUNTIME_EX_ASSERT(scalePtr != nullptr,
                      RapidJSONUtils::getJsonParseErrorStr(
                          _ctx->getRenderSession(),
                          obj,
                          "the scale \"" + std::string(obj.GetString()) +
                              "\" does not exist in the json."));

    _updateScalePtr(scalePtr);
  }

  void _setupScaleCB(const ScaleShPtr& scalePtr) {
    // setup callbacks for scale updates
    CHECK_EQ(_scaleRefSubscriptionId, 0);
    auto cb = std::bind(&RenderProperty<T, numComponents>::_scaleRefUpdateCB,
                        this,
                        std::placeholders::_1,
                        std::placeholders::_2);
    _scaleRefSubscriptionId = _ctx->subscribeToRefEvent(RefEventType::ALL, scalePtr, cb);
  }

  void _updateScalePtr(const ScaleShPtr& scalePtr) {
    CHECK(scalePtr);
    const bool isCurrentScale = (scalePtr == _scalePtr);

    const bool scaleAccumulation = _checkAccumulator(scalePtr);
    const bool scaleDensityPctAccumulation =
        (scaleAccumulation &&
         (scalePtr->getAccumulatorType() == AccumulatorType::DENSITY ||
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

      if (isDecimal()) {
        _scaleConfigPtr.reset(new ScaleRef<double, T>(_ctx, scalePtr, this));
      } else if (dynamic_cast<::GfxDriver::GL::TypeGL<unsigned int, 1>*>(
                     inTypeToUse.get())) {
        _scaleConfigPtr.reset(new ScaleRef<unsigned int, T>(_ctx, scalePtr, this));
      } else if (dynamic_cast<::GfxDriver::GL::TypeGL<int, 1>*>(inTypeToUse.get())) {
        _scaleConfigPtr.reset(new ScaleRef<int, T>(_ctx, scalePtr, this));
      } else if (dynamic_cast<::GfxDriver::GL::TypeGL<float, 1>*>(inTypeToUse.get())) {
        _scaleConfigPtr.reset(new ScaleRef<float, T>(_ctx, scalePtr, this));
      } else if (dynamic_cast<::GfxDriver::GL::TypeGL<double, 1>*>(inTypeToUse.get())) {
        _scaleConfigPtr.reset(new ScaleRef<double, T>(_ctx, scalePtr, this));
      } else if (dynamic_cast<::GfxDriver::GL::TypeGL<int64_t, 1>*>(inTypeToUse.get())) {
        _scaleConfigPtr.reset(new ScaleRef<int64_t, T>(_ctx, scalePtr, this));
      } else if (dynamic_cast<::GfxDriver::GL::TypeGL<uint64_t, 1>*>(inTypeToUse.get())) {
        _scaleConfigPtr.reset(new ScaleRef<uint64_t, T>(_ctx, scalePtr, this));
      } else {
        RUNTIME_EX_ASSERT(scaleDensityPctAccumulation,
                          std::string(*this) + ": Scale domain with shader type \"" +
                              scalePtr->getDomainTypeGL()->glslType() +
                              "\" and data with shader type \"" +
                              inTypeToUse->glslType() +
                              "\" are not supported to work together.");

        switch (scalePtr->getDomainDataType()) {
          case QueryDataType::DOUBLE:
            _scaleConfigPtr.reset(new ScaleRef<double, T>(_ctx, scalePtr, this));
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

  virtual void _initFromJSONObj(const rapidjson::Value& obj) {
    // this is internally called at the appropriate time from
    // the base class's initialization function, so there's
    // no need to check that obj is valid since that should've
    // already been done.
    rapidjson::Value::ConstMemberIterator mitr;

    // TODO(croot) - fill this in with mult/offset json path caches.
    // These values will ultimately act as uniforms, so modifications
    // to them should not force a full shader build/compile.
    // if ((mitr = obj.FindMember("mult")) != obj.MemberEnd()) {
    //   _mult = RapidJSONUtils::getNumValFromJSONObj<T>(mitr->value);
    // }

    // if ((mitr = obj.FindMember("offset")) != obj.MemberEnd()) {
    //   _offset = RapidJSONUtils::getNumValFromJSONObj<T>(mitr->value);
    // }
  }

  bool _resetTypes(const bool resetInType = true, const bool resetOutType = true) {
    bool rtn = false;
    auto rootGpuCache = _ctx->getRootGpuCache();
    CHECK(rootGpuCache);

    if (resetInType && _vboInitType != VboInitType::FROM_VALUE) {
      auto newInType = _createDefaultType(rootGpuCache);

      for (auto& itr : _perGpuData) {
        itr.second.vbo.reset();
        itr.second.ssbo.reset();
      }

      if (_vboInitType == VboInitType::FROM_DATAREF) {
        _setPropsDirty();
      }
      _vboInitType = VboInitType::FROM_VALUE;

      if (!_inType || (*_inType) != (*newInType)) {
        _setShaderDirty();
        _inType = newInType;
        rtn = true;
      }
    }

    if (resetOutType) {
      auto newOutType = _createDefaultType(rootGpuCache);

      if (!_outType || (*_outType) != (*newOutType)) {
        _setShaderDirty();
        _outType = newOutType;
        rtn = true;
      }
    }

    return rtn;
  }

  void _initValueFromJSONObj(const rapidjson::Value& obj,
                             const bool hasScale,
                             const bool resetTypes = false) final {
    if (resetTypes) {
      _resetTypes();
    }
    _uniformVal = RapidJSONUtils::getAnyDataFromJSONObj(obj, _allowsNonColorStrings);
    _validateValue(hasScale);
  }

  virtual void _validateValue(const bool hasScale) {}

  void _resetValue() final { _uniformVal.set(getDataType(), T()); }

  std::pair<bool, bool> _initTypeFromBuffer(const bool hasScale = false) final {
    bool inchanged = false, outchanged = false;
    auto itr = _perGpuData.begin();
    if (itr == _perGpuData.end()) {
      // there's nothing in the data ptr
      if (_inType) {
        inchanged = true;
      }

      if (_outType) {
        outchanged = true;
      }

      _inType = nullptr;
      _outType = nullptr;

      return std::make_pair(inchanged, outchanged);
    }

    QueryBufferShPtr bufToUse =
        (!itr->second.vbo.expired()
             ? std::dynamic_pointer_cast<QueryBuffer>(itr->second.vbo.lock())
             : std::dynamic_pointer_cast<QueryBuffer>(itr->second.ssbo.lock()));
    RUNTIME_EX_ASSERT(bufToUse != nullptr,
                      std::string(*this) +
                          ": Vertex/uniform buffer is uninitialized. Cannot initialize "
                          "type for mark property \"" +
                          _name + "\".");

    auto layout = getDataLayoutForAttribute(_dataPtr, _vboAttrName);
    auto vboType = bufToUse->getAttributeTypeGL(_vboAttrName, layout);
    auto typeToUse = vboType;

    _decimalExpScale = 0;
    auto rootGpuCache = _ctx->getRootGpuCache();
    if (!_flexibleType && (!_useScale || !hasScale)) {
      // if _flexibleType is false, then the render property is rigid,
      // meaning it cannot accept certain types. So validate the type of the attribute
      // in the vbo is appropriate. If validations succeeds, then make sure the
      // in/out types match the vbo
      RUNTIME_EX_ASSERT(_validateInType(vboType),
                        std::string(*this) + ": The vertex buffer type " +
                            (vboType ? std::string(*vboType) : "\"null\"") +
                            " is not a valid input type for the mark property \"" +
                            _name + ".");
      typeToUse = _createDefaultType(rootGpuCache);
    } else {
      if (layout && layout->isDecimalAttr(_vboAttrName)) {
        typeToUse.reset(
            new ::GfxDriver::GL::TypeGL<double, 1>(rootGpuCache->useInt64, false, false));

        // NOTE: decimal types are only determined via data buffers.
        _decimalExpScale = layout->getDecimalExp(_vboAttrName);
      }
    }

    if (!_inType || *_inType != *vboType) {
      inchanged = true;
    }
    _inType = vboType;

    if (!hasScale) {
      if (!_outType || *_outType != *typeToUse) {
        outchanged = true;
      }
      _outType = typeToUse;
    }

    return std::make_pair(inchanged, outchanged);
  }

  bool _validateInType(const ::GfxDriver::GL::TypeGLShPtr& type) {
    auto typeToUse = (_outType ? _outType : _createDefaultType(_ctx->getRootGpuCache()));
    CHECK(type && typeToUse) << "comparing type: " << (type ? std::string(*type) : "null")
                             << " = " << (typeToUse ? std::string(*typeToUse) : "null")
                             << " for " << _name << " property";
    return (*typeToUse) == (*type);
  }

  bool _validateOutType(const ::GfxDriver::GL::TypeGLShPtr& type) {
    CHECK(type && _inType) << "comparing type: " << (type ? std::string(*type) : "null")
                           << " = " << (_inType ? std::string(*_inType) : "null")
                           << " for " << _name << " property";

    if (_flexibleType) {
      return (*type) == (*_inType);
    } else {
      return (*type) == (*_createDefaultType(_ctx->getRootGpuCache()));
    }
  }

  void _validateScale() {}

  void _scaleRefUpdateCB(RefEventType refEventType, const RefObjShPtr& refObjPtr) {
    auto scalePtr = std::dynamic_pointer_cast<BaseScale>(refObjPtr);
    CHECK(scalePtr);
    switch (refEventType) {
      case RefEventType::UPDATE: {
        const bool accumulatorChanged = scalePtr->hasAccumulatorTypeChanged() ||
                                        scalePtr->hasNumAccumulatorTexturesChanged();
        RUNTIME_EX_ASSERT(
            !accumulatorChanged || _allowsAccumulatorScale || !scalePtr->hasAccumulator(),
            std::string(*this) + ": scale \"" + scalePtr->getName() +
                "\" has been updated into an accumulator scale, but this property "
                "doesn't allow for "
                "accumulator scales.");

        if (_scaleConfigPtr) {
          _scaleConfigPtr->updateScaleRef(scalePtr);
        }
        // TODO(croot): should we do something here if there is no _scaleConfigPtr?
        // Should we check if the data has changed or something?

        if (accumulatorChanged || scalePtr->hasPropertiesChanged() ||
            scalePtr->hasDomainChangedInSize() || scalePtr->hasRangeChangedInSize()) {
          _setShaderDirty();
        }
      } break;
      case RefEventType::REPLACE:
        if (scalePtr != _scalePtr) {
          _updateScalePtr(scalePtr);
        }
        break;
      case RefEventType::REMOVE:
        THROW_RUNTIME_EX(
            std::string(*this) + ": Error, scale: " + refObjPtr->getName() +
            " has been removed but is still being referenced by this render property.")
        break;
      default:
        THROW_RUNTIME_EX(std::string(*this) + ": Ref event type: " +
                         std::to_string(static_cast<int>(refEventType)) +
                         " isn't currently supported for scale reference updates.");
        break;
    }
  }
};

template <>
RenderProperty<::GfxDriver::Colors::ColorUnion, 1>::RenderProperty(
    BaseMark* prntMark,
    const std::string& name,
    const QueryRendererContextShPtr& ctx,
    const bool useScale,
    // TODO(croot): perhaps remove flexibleType? it
    // ultimately is saying whether or not we can use a
    // scale, right, which we have defined with useScale?
    const bool flexibleType,
    const bool allowsAccumulatorScale,
    const bool allowsNonColorStrings,
    const bool resetOnEmptyDataUpdate);

template <>
::GfxDriver::Colors::ColorUnion
RenderProperty<::GfxDriver::Colors::ColorUnion, 1>::getUniformValue() const;

template <>
void RenderProperty<::GfxDriver::Colors::ColorUnion, 1>::bindUniformToRenderer(
    ::GfxDriver::GL::GLShader* activeShader,
    const std::string& uniformAttrName) const;

template <>
void RenderProperty<::GfxDriver::Colors::ColorUnion, 1>::_updateScalePtr(
    const ScaleShPtr& scalePtr);

template <>
::GfxDriver::GL::TypeGLShPtr
RenderProperty<::GfxDriver::Colors::ColorUnion, 1>::_createDefaultType(
    const RootCacheShPtr& rootGpuCache) const;

template <>
void RenderProperty<::GfxDriver::Colors::ColorUnion, 1>::_resetValue();

template <>
bool RenderProperty<::GfxDriver::Colors::ColorUnion, 1>::_validateInType(
    const ::GfxDriver::GL::TypeGLShPtr& type);

template <>
void RenderProperty<::GfxDriver::Colors::ColorUnion, 1>::_validateScale();

class ColorRenderProperty : public RenderProperty<::GfxDriver::Colors::ColorUnion> {
 public:
  ColorRenderProperty(BaseMark* prntMark,
                      const std::string& name,
                      const QueryRendererContextShPtr& ctx,
                      const bool useScale = true,
                      const bool allowsAccumulatorScale = true,
                      const bool resetOnEmptyDataUpdate = false)
      : RenderProperty<::GfxDriver::Colors::ColorUnion>(prntMark,
                                                        name,
                                                        ctx,
                                                        useScale,
                                                        false,
                                                        allowsAccumulatorScale,
                                                        resetOnEmptyDataUpdate) {}

  ~ColorRenderProperty() {}

  ::GfxDriver::Colors::ColorType getColorType() const;
  bool isColorPacked() const;
  bool hasAccumulator() const;

 private:
  enum class ColorInitType { FROM_STRING = 0, FROM_PACKED_UINT };
  ColorInitType _colorInitType;

  void _initFromJSONObj(const rapidjson::Value& obj) final;
  void _validateValue(const bool hasScale) final;
};

class KeyRenderProperty : public RenderProperty<int64_t> {
 public:
  KeyRenderProperty(BaseMark* prntMark,
                    const std::string& name,
                    const QueryRendererContextShPtr& ctx,
                    const bool resetOnEmptyDataUpdate = true)
      : RenderProperty<int64_t>(prntMark,
                                name,
                                ctx,
                                false,
                                false,
                                false,
                                false,
                                resetOnEmptyDataUpdate) {}

 private:
  bool _validateInType(const ::GfxDriver::GL::TypeGLShPtr& type) final {
    // NOTE(adb): The key property can be either int64_t or int32_t depending on whether
    // the underlying graphics hardware supports 64-bit integers as vertex buffer
    // attributes. Here, we simply ensure that the glsl types match, as an int64_t key
    // will automatically be converted to int32_t when the vertex buffer layout is
    // converted (if the underlying hardware does not support int64_t vertex attributes).
    auto typeToUse = (_outType ? _outType : _createDefaultType(_ctx->getRootGpuCache()));

    return (type->glslGLType() == typeToUse->glslGLType());
  }
};

class EnumRenderProperty : public RenderProperty<int> {
 public:
  EnumRenderProperty(BaseMark* prntMark,
                     const std::string& name,
                     const QueryDataType enumDataType,
                     const QueryRendererContextShPtr& ctx,
                     const bool useScale = true,
                     const bool flexibleType = true,
                     const bool resetOnEmptyDataUpdate = false,
                     std::function<int(const std::string&)> stringConvertFunc = nullptr)
      : RenderProperty<int>(prntMark,
                            name,
                            ctx,
                            useScale,
                            flexibleType,
                            false,
                            true,
                            resetOnEmptyDataUpdate)
      , _enumDataType(enumDataType)
      , _stringConvertFunc(stringConvertFunc) {}

  ~EnumRenderProperty() {}

  QueryDataType getDataType() const final { return _enumDataType; }

 private:
  QueryDataType _enumDataType;
  std::function<int(const std::string&)> _stringConvertFunc;
  void _validateValue(const bool hasScale) final;
};

// template <typename T>
// struct JsonRndrProp {
//   T prop;
//   rapidjson::Pointer jsonPath;
// };

// typedef JsonRndrProp<RenderProperty<float>> JsonRndrPropf;
// typedef JsonRndrProp<RenderProperty<uint64_t>> JsonRndrPropui64;
// typedef JsonRndrProp<ColorRenderProperty> JsonRndrPropColor;
// typedef JsonRndrProp<EnumRenderProperty> JsonRndrPropEnum;

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_MARKS_RENDERPROPERTY_H_
