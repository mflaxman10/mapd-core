#ifndef QUERYRENDERER_MARKS_RENDERPROPERTY_H_
#define QUERYRENDERER_MARKS_RENDERPROPERTY_H_

#include "../Data/Types.h"
#include "../Data/Utils.h"
#include "../QueryRenderManager.h"
#include "../QueryRendererContext.h"
#include "../Scales/BaseScale.h"
#include "../Scales/ScaleRef.h"
#include "../Scales/Types.h"
#include "../Types.h"
#include "Types.h"

#include <GfxDriver/Colors/ColorUnion.h>
#include <GfxDriver/Drivers/GL/Resources/GLVertexArray.h>

#include <boost/any.hpp>
#include <set>

namespace QueryRenderer {

class BaseRenderProperty {
 public:
  BaseRenderProperty(BaseMark* prntMark,
                     const std::string& name,
                     QueryRendererContext& ctx,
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
      , _isPackedPixelCoord(false)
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

  void initializeFromJSONObj(const JSONLocation& obj_loc,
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
  const ::GfxDriver::TypeGLSLShPtr& getInTypeGLSL() const;

  std::string getOutGLSLName() const { return "outT" + _name; }
  std::string getOutGLSLType() const;
  const ::GfxDriver::TypeGLSLShPtr& getOutTypeGLSL() const;

  bool hasVboPtr() const;
  bool hasVboPtr(const GpuId& gpuId) const;

  bool hasSsboPtr() const;
  bool hasSsboPtr(const GpuId& gpuId) const;

  bool isDecimal() const { return _decimalExpScale != 0; }
  bool isPackedPixelCoord() const { return _isPackedPixelCoord; }

  ::GfxDriver::TypeGLSLShPtr getDecimalTypeGLSL() const {
    return std::make_shared<::GfxDriver::TypeGLSL<double, 1>>();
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
                       ::GfxDriver::VboLayoutAttrToShaderAttrMap& attrMap) const;

  virtual void bindUniformToRenderer(GfxDriver::Material& activeMaterial,
                                     const std::string& uniformAttrName) const = 0;

  void bindUniformScaleToRenderer(GfxDriver::Material& activeMaterial) const;

  std::string getDataColumnName() const { return _vboAttrName; }
  const std::string& getDataColumnNameRef() const { return _vboAttrName; }
  const QueryDataTableShPtr& getDataTablePtr() { return _dataPtr; }

  bool initGpuResources(const QueryRendererContext& ctx,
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
  bool _isPackedPixelCoord;

  std::string _vboAttrName;
  int _realColId;
  int _realTableId;

  class PerGpuData : public BasePerGpuData {
   public:
    QueryVertexBufferWkPtr vbo;
    QueryShaderStorageBufferWkPtr ssbo;

    explicit PerGpuData(RootPerGpuData& rootData,
                        const QueryVertexBufferShPtr& vbo = nullptr,
                        const QueryShaderStorageBufferShPtr& ssbo = nullptr)
        : BasePerGpuData(rootData), vbo(vbo), ssbo(ssbo) {}

    ~PerGpuData() override {
      // need to make active to properly delete GL resources per-gpu
      // TODO(croot): reset to previously active renderer?
      ::GfxDriver::DeviceContext::ContextGuard ctx_guard(&getDeviceContext(), false);
    }
  };
  using PerGpuDataMap = std::map<GpuId, PerGpuData>;

  PerGpuDataMap _perGpuData;

  VboInitType _vboInitType;
  QueryDataTableShPtr _dataPtr;

  QueryRendererContext& _ctx;

  ::GfxDriver::TypeGLSLShPtr _inType;
  ::GfxDriver::TypeGLSLShPtr _outType;

  ScaleRefShPtr _scaleConfigPtr;
  ScaleShPtr _scalePtr;

  const bool _flexibleType;

  rapidjson::Pointer _fieldJsonPath;
  rapidjson::Pointer _valueJsonPath;
  rapidjson::Pointer _scaleJsonPath;

  RefCallbackId _scaleRefSubscriptionId;
  RefCallbackId _dataRefSubscriptionId;

  virtual void _initScaleFromJSONObj(const JSONLocation& obj_loc) = 0;
  virtual void _initFromJSONObj(const JSONLocation& obj) {}
  virtual void _initValueFromJSONObj(const JSONLocation& obj_loc,
                                     const bool hasScale,
                                     const bool resetTypes = false) = 0;
  virtual void _validateValue(const bool hasScale,
                              const rapidjson::Pointer& value_path) = 0;
  virtual void _resetValue() = 0;
  virtual bool _resetTypes(const bool resetInType = true,
                           const bool resetOutType = true) = 0;
  virtual std::pair<bool, bool> _initTypeFromBuffer(const bool hasScale = false) = 0;
  virtual void _validateScale() = 0;
  virtual void _scaleRefUpdateCB(RefEventType refEventType,
                                 const RefObjShPtr& refObjPtr) = 0;
  virtual void _updateScalePtr(const ScaleShPtr& scalePtr);

  virtual ::GfxDriver::TypeGLSLShPtr _createDefaultType() const = 0;
  virtual bool _validateInType(const ::GfxDriver::TypeGLSLShPtr& type) = 0;
  virtual bool _validateOutType(const ::GfxDriver::TypeGLSLShPtr& type) = 0;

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

  std::set<GpuId> _initUnusedGpus(
      const std::map<GpuId, QueryLayoutBufferWkPtr>& bufferMap);
  std::set<GpuId> _initUnusedGpus(const std::set<GpuId>& usedGpus);
  bool _initBuffers(const std::map<GpuId, QueryLayoutBufferWkPtr>& bufferMap);
  bool _internalInitFromData(const std::string& attrName,
                             const QueryDataTableShPtr& dataPtr,
                             const bool hasScale,
                             const bool updatingScale);

  virtual void _clearReferences() = 0;

  friend class BaseScaleRef;
};

struct RenderPropSetCompare {
  bool operator()(const BaseRenderProperty* lhs, const BaseRenderProperty* rhs) const {
    return lhs->getName() < rhs->getName();
  }
};

using BaseRenderPropertyConstSet =
    std::set<const BaseRenderProperty*, RenderPropSetCompare>;
using BaseRenderPropertySet = std::set<BaseRenderProperty*, RenderPropSetCompare>;

template <typename T, int numComponents = 1>
class RenderProperty : public BaseRenderProperty {
 public:
  // TODO(scb) replace bools with bitflags
  RenderProperty(BaseMark* prntMark,
                 const std::string& name,
                 QueryRendererContext& ctx,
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
    _inType = std::make_shared<::GfxDriver::TypeGLSL<T, numComponents>>();
    _outType = std::make_shared<::GfxDriver::TypeGLSL<T, numComponents>>();
  }

  ~RenderProperty() override {}

  QueryDataType getDataType() const override {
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
    _validateValue(false, rapidjson::Pointer());
  }

  T getUniformValue() const { return _uniformVal.getVal<T>(); };

  void bindUniformToRenderer(GfxDriver::Material& activeMaterial,
                             const std::string& uniformAttrName) const override {
    if (_inType) {
      if (_vboInitType == VboInitType::FROM_SCALEREF) {
        if (dynamic_cast<::GfxDriver::TypeGLSL<int, 1>*>(_inType.get())) {
          activeMaterial.setUniformAttribute<int>(uniformAttrName,
                                                  _uniformVal.getVal<int>());
        } else if (dynamic_cast<::GfxDriver::TypeGLSL<unsigned int, 1>*>(_inType.get())) {
          activeMaterial.setUniformAttribute<unsigned int>(
              uniformAttrName, _uniformVal.getVal<unsigned int>());
        } else if (dynamic_cast<::GfxDriver::TypeGLSL<float, 1>*>(_inType.get())) {
          activeMaterial.setUniformAttribute<float>(uniformAttrName,
                                                    _uniformVal.getVal<float>());
        } else if (dynamic_cast<::GfxDriver::TypeGLSL<double, 1>*>(_inType.get())) {
          activeMaterial.setUniformAttribute<double>(uniformAttrName,
                                                     _uniformVal.getVal<double>());
        } else if (dynamic_cast<::GfxDriver::TypeGLSL<int64_t, 1>*>(_inType.get())) {
          activeMaterial.setUniformAttribute<int64_t>(uniformAttrName,
                                                      _uniformVal.getVal<int64_t>());
        } else if (dynamic_cast<::GfxDriver::TypeGLSL<uint64_t, 1>*>(_inType.get())) {
          activeMaterial.setUniformAttribute<uint64_t>(uniformAttrName,
                                                       _uniformVal.getVal<uint64_t>());
        } else {
          CHECK(false) << "Unsupported type: " << _uniformVal.getType() << " "
                       << _inType->declString();
        }
      } else {
        auto checkptr = dynamic_cast<::GfxDriver::TypeGLSL<T, 1>*>(_inType.get());
        CHECK(checkptr);
        activeMaterial.setUniformAttribute<T>(uniformAttrName, _uniformVal.getVal<T>());
      }
    }
  }

  operator std::string() const final {
    return "RenderProperty<" + std::string(typeid(T).name()) + ", " +
           std::to_string(numComponents) + "> " + _printInfo();
  }

 protected:
  AnyDataType _uniformVal;

  ::GfxDriver::TypeGLSLShPtr _createDefaultType() const final {
    return std::make_shared<::GfxDriver::TypeGLSL<T, numComponents>>();
  }

 private:
  T _mult;
  T _offset;

  void _initScaleFromJSONObj(const JSONLocation& scale_loc) override {
    RUNTIME_EX_ASSERT(
        scale_loc.isString(),
        RapidJSONUtils::createJsonParseError(
            scale_loc,
            "scale reference for mark property \"" + _name + "\" must be a string."));

    RUNTIME_EX_ASSERT(!_scaleConfigPtr && !_scalePtr,
                      RapidJSONUtils::createJsonParseError(
                          scale_loc,
                          "cannot initialize mark property \"" + _name +
                              "\" from a scale. The context is uninitialized or a scale "
                              "is already being referenced."));

    // TODO(croot): We probably need a better way to deal with types. We've got an _inType
    // that is either defined by an incoming data reference or an explicit value (or set
    // of values). The latter is easy. We already have the type in T/numComponents of the
    // template. But the data reference is trickier.

    ScaleShPtr scalePtr = _ctx.getScale(scale_loc.getString());
    RUNTIME_EX_ASSERT(scalePtr != nullptr,
                      RapidJSONUtils::createJsonParseError(
                          scale_loc,
                          "the scale \"" + std::string(scale_loc.getString()) +
                              "\" does not exist in the json."));

    _updateScalePtr(scalePtr);
  }

  void _setupScaleCB(const ScaleShPtr& scalePtr) {
    // setup callbacks for scale updates
    CHECK_EQ(_scaleRefSubscriptionId, RefCallbackId(0));
    auto cb = std::bind(&RenderProperty<T, numComponents>::_scaleRefUpdateCB,
                        this,
                        std::placeholders::_1,
                        std::placeholders::_2);
    _scaleRefSubscriptionId = _ctx.subscribeToRefEvent(RefEventType::ALL, scalePtr, cb);
  }

  void _updateScalePtr(const ScaleShPtr& scalePtr) override {
    CHECK(scalePtr);
    const bool isCurrentScale = (scalePtr == _scalePtr);

    const bool scaleAccumulation = _checkAccumulator(scalePtr);
    auto accumRender = scalePtr->getAccumRender();
    auto accumType =
        (accumRender == nullptr) ? AccumulatorType::kUndefined : accumRender->getType();

    auto inTypeToUse = _inType;
    if (inTypeToUse) {
      if (!_scaleConfigPtr) {
        _setShaderDirty();
      }

      if (_vboInitType != VboInitType::FROM_DATAREF) {
        // FIXME(scb): accum renderer should handle this logic
        if (scaleAccumulation && accumType == AccumulatorType::kPct) {
          inTypeToUse = accumRender->getPercentTypeGLSL();
        } else {
          inTypeToUse = scalePtr->getDomainTypeGLSL();
        }
        CHECK(inTypeToUse);
        if (_inType != inTypeToUse && (*_inType) != (*inTypeToUse)) {
          _setShaderDirty();
        }
        _inType = inTypeToUse;
        _vboInitType = VboInitType::FROM_SCALEREF;
        _validateValue(
            true,
            RapidJSONUtils::isValidPath(_valueJsonPath) ? _valueJsonPath : _json_path);
      }

      if (isDecimal()) {
        _scaleConfigPtr = std::make_shared<ScaleRef<double, T>>(_ctx, scalePtr, this);
      } else if (dynamic_cast<::GfxDriver::TypeGLSL<unsigned int, 1>*>(
                     inTypeToUse.get())) {
        _scaleConfigPtr =
            std::make_shared<ScaleRef<unsigned int, T>>(_ctx, scalePtr, this);
      } else if (dynamic_cast<::GfxDriver::TypeGLSL<int, 1>*>(inTypeToUse.get())) {
        _scaleConfigPtr = std::make_shared<ScaleRef<int, T>>(_ctx, scalePtr, this);
      } else if (dynamic_cast<::GfxDriver::TypeGLSL<float, 1>*>(inTypeToUse.get())) {
        _scaleConfigPtr = std::make_shared<ScaleRef<float, T>>(_ctx, scalePtr, this);
      } else if (dynamic_cast<::GfxDriver::TypeGLSL<double, 1>*>(inTypeToUse.get())) {
        _scaleConfigPtr = std::make_shared<ScaleRef<double, T>>(_ctx, scalePtr, this);
      } else if (dynamic_cast<::GfxDriver::TypeGLSL<int64_t, 1>*>(inTypeToUse.get())) {
        _scaleConfigPtr = std::make_shared<ScaleRef<int64_t, T>>(_ctx, scalePtr, this);
      } else if (dynamic_cast<::GfxDriver::TypeGLSL<uint64_t, 1>*>(inTypeToUse.get())) {
        _scaleConfigPtr = std::make_shared<ScaleRef<uint64_t, T>>(_ctx, scalePtr, this);
      } else {
        const bool scaleDensityPctAccumulation =
            (scaleAccumulation && (accumType == AccumulatorType::kDensity ||
                                   accumType == AccumulatorType::kPct));
        RUNTIME_EX_ASSERT(scaleDensityPctAccumulation,
                          std::string(*this) + ": Scale domain with shader type \"" +
                              scalePtr->getDomainTypeGLSL()->declString() +
                              "\" and data with shader type \"" +
                              inTypeToUse->declString() +
                              "\" are not supported to work together.");

        switch (scalePtr->getDomainDataType()) {
          case QueryDataType::DOUBLE:
            _scaleConfigPtr = std::make_shared<ScaleRef<double, T>>(_ctx, scalePtr, this);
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

  void _initFromJSONObj(const JSONLocation& obj_loc) override {
    // this is internally called at the appropriate time from
    // the base class's initialization function, so there's
    // no need to check that obj is valid since that should've
    // already been done.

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

  bool _resetTypes(const bool resetInType = true,
                   const bool resetOutType = true) override {
    bool rtn = false;

    if (resetInType && _vboInitType != VboInitType::FROM_VALUE) {
      auto newInType = _createDefaultType();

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
      auto newOutType = _createDefaultType();

      if (!_outType || (*_outType) != (*newOutType)) {
        _setShaderDirty();
        _outType = newOutType;
        rtn = true;
      }
    }

    return rtn;
  }

  void _initValueFromJSONObj(const JSONLocation& obj_loc,
                             const bool hasScale,
                             const bool resetTypes = false) final {
    if (resetTypes) {
      _resetTypes();
    }
    _uniformVal = RapidJSONUtils::getAnyDataFromJSONObj(obj_loc, _allowsNonColorStrings);
    _validateValue(hasScale, obj_loc.getPathRef());
  }

  void _validateValue(const bool hasScale,
                      const rapidjson::Pointer& value_path) override {}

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

    QueryLayoutBufferShPtr bufToUse =
        (!itr->second.vbo.expired()
             ? std::dynamic_pointer_cast<QueryLayoutBuffer>(itr->second.vbo.lock())
             : std::dynamic_pointer_cast<QueryLayoutBuffer>(itr->second.ssbo.lock()));
    RUNTIME_EX_ASSERT(bufToUse != nullptr,
                      std::string(*this) +
                          ": Vertex/uniform buffer is uninitialized. Cannot initialize "
                          "type for mark property \"" +
                          _name + "\".");

    auto layout = getDataLayoutForAttribute(_dataPtr, _vboAttrName);
    auto vboType = bufToUse->getAttributeTypeGLSL(_vboAttrName, layout);
    auto typeToUse = vboType;
    auto prevIsDecimal = isDecimal();
    auto prevIsPackedPixelCoord = isPackedPixelCoord();

    _decimalExpScale = 0;
    _isPackedPixelCoord = false;
    if (!_flexibleType && (!_useScale || !hasScale)) {
      // if _flexibleType is false, then the render property is rigid,
      // meaning it cannot accept certain types. So validate the type of the attribute
      // in the vbo is appropriate. If validations succeeds, then make sure the
      // in/out types match the vbo
      RUNTIME_EX_ASSERT(_validateInType(vboType),
                        std::string(*this) + ": The vertex buffer type " +
                            (vboType ? vboType->declString() : "\"null\"") +
                            " is not a valid input type for the mark property \"" +
                            _name + ".");
      typeToUse = _createDefaultType();
    } else if (layout && layout->isDecimalAttr(_vboAttrName)) {
      typeToUse = std::make_shared<::GfxDriver::TypeGLSL<double, 1>>();

      // NOTE: decimal types are only determined via data buffers.
      _decimalExpScale = layout->getDecimalExp(_vboAttrName);
    } else if (layout && layout->isPackedPixelCoordAttr(_vboAttrName)) {
      // @TODO(se)
      // Overriding typeToUse as with Decimal is supposed to fix
      // the types in the shader so that the function chaining
      // still works, but it doesn't seem to have any effect
      // For now just set this flag so that we know to use a
      // PackedPixelCoordWriter to modify the function chain
      _isPackedPixelCoord = true;
    }

    if (!_inType || *_inType != *vboType || prevIsDecimal != isDecimal() ||
        prevIsPackedPixelCoord != isPackedPixelCoord()) {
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

  bool _validateInType(const ::GfxDriver::TypeGLSLShPtr& type) override {
    auto typeToUse = (_outType ? _outType : _createDefaultType());
    CHECK(type && typeToUse) << "comparing type: " << (type ? type->declString() : "null")
                             << " = " << (typeToUse ? typeToUse->declString() : "null")
                             << " for " << _name << " property";
    return (*typeToUse) == (*type);
  }

  bool _validateOutType(const ::GfxDriver::TypeGLSLShPtr& type) override {
    CHECK(type && _inType) << "comparing type: " << (type ? type->declString() : "null")
                           << " = " << (_inType ? _inType->declString() : "null")
                           << " for " << _name << " property";

    if (_flexibleType) {
      return (*type) == (*_inType);
    } else {
      return (*type) == (*_createDefaultType());
    }
  }

  void _validateScale() override {}

  void _scaleRefUpdateCB(RefEventType refEventType,
                         const RefObjShPtr& refObjPtr) override {
    auto scalePtr = std::dynamic_pointer_cast<BaseScale>(refObjPtr);
    CHECK(scalePtr);
    switch (refEventType) {
      case RefEventType::UPDATE: {
        RUNTIME_EX_ASSERT(_allowsAccumulatorScale || !scalePtr->hasAccumulator(),
                          std::string(*this) + ": scale \"" + scalePtr->getName() +
                              "\" has an accumulator scale, but this property "
                              "doesn't allow for accumulator scales.");

        if (_scaleConfigPtr) {
          _scaleConfigPtr->updateScaleRef(scalePtr);
        }
        // TODO(croot): should we do something here if there is no _scaleConfigPtr?
        // Should we check if the data has changed or something?
        if (_scalePtr->isShaderDirty()) {
          _setShaderDirty();
        }
        break;
      }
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
RenderProperty<::GfxDriver::ColorUnion, 1>::RenderProperty(
    BaseMark* prntMark,
    const std::string& name,
    QueryRendererContext& ctx,
    const bool useScale,
    // TODO(croot): perhaps remove flexibleType? it
    // ultimately is saying whether or not we can use a
    // scale, right, which we have defined with useScale?
    const bool flexibleType,
    const bool allowsAccumulatorScale,
    const bool allowsNonColorStrings,
    const bool resetOnEmptyDataUpdate);

template <>
::GfxDriver::ColorUnion RenderProperty<::GfxDriver::ColorUnion, 1>::getUniformValue()
    const;

template <>
void RenderProperty<::GfxDriver::ColorUnion, 1>::bindUniformToRenderer(
    GfxDriver::Material& activeMaterial,
    const std::string& uniformAttrName) const;

template <>
void RenderProperty<::GfxDriver::ColorUnion, 1>::_updateScalePtr(
    const ScaleShPtr& scalePtr);

template <>
::GfxDriver::TypeGLSLShPtr
RenderProperty<::GfxDriver::ColorUnion, 1>::_createDefaultType() const;

template <>
void RenderProperty<::GfxDriver::ColorUnion, 1>::_resetValue();

template <>
bool RenderProperty<::GfxDriver::ColorUnion, 1>::_validateInType(
    const ::GfxDriver::TypeGLSLShPtr& type);

template <>
void RenderProperty<::GfxDriver::ColorUnion, 1>::_validateScale();

class ColorRenderProperty : public RenderProperty<::GfxDriver::ColorUnion> {
 public:
  ColorRenderProperty(BaseMark* prntMark,
                      const std::string& name,
                      QueryRendererContext& ctx,
                      const bool useScale = true,
                      const bool allowsAccumulatorScale = true,
                      const bool resetOnEmptyDataUpdate = false)
      : RenderProperty<::GfxDriver::ColorUnion>(prntMark,
                                                name,
                                                ctx,
                                                useScale,
                                                false,
                                                allowsAccumulatorScale,
                                                resetOnEmptyDataUpdate) {}

  ~ColorRenderProperty() override {}

  ::GfxDriver::ColorType getColorType() const;
  bool isColorPacked() const;
  bool hasAccumulator() const;

 private:
  enum class ColorInitType { FROM_STRING = 0, FROM_PACKED_UINT };
  ColorInitType _colorInitType;

  static bool isPackedColorType(const SQLTypeInfo& attr_type);

  void _initFromJSONObj(const JSONLocation& obj_loc) final;
  void _validateValue(const bool hasScale, const rapidjson::Pointer& value_path) final;
};

class KeyRenderProperty : public RenderProperty<int64_t> {
 public:
  KeyRenderProperty(BaseMark* prntMark,
                    const std::string& name,
                    QueryRendererContext& ctx,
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
  bool _validateInType(const ::GfxDriver::TypeGLSLShPtr& type) final {
    // NOTE(adb): The key property can be either int64_t or int32_t depending on whether
    // the underlying graphics hardware supports 64-bit integers as vertex buffer
    // attributes. Here, we simply ensure that the glsl types match, as an int64_t key
    // will automatically be converted to int32_t when the vertex buffer layout is
    // converted (if the underlying hardware does not support int64_t vertex attributes).
    auto typeToUse = (_outType ? _outType : _createDefaultType());
    return (*type == *typeToUse);
  }
};

class EnumRenderProperty : public RenderProperty<int> {
 public:
  EnumRenderProperty(BaseMark* prntMark,
                     const std::string& name,
                     const QueryDataType enumDataType,
                     QueryRendererContext& ctx,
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

  ~EnumRenderProperty() override {}

  QueryDataType getDataType() const final { return _enumDataType; }

 private:
  QueryDataType _enumDataType;
  std::function<int(const std::string&)> _stringConvertFunc;
  void _validateValue(const bool hasScale, const rapidjson::Pointer& value_path) final;
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_MARKS_RENDERPROPERTY_H_
