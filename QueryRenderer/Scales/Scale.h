#ifndef QUERYRENDERER_SCALES_SCALE_H_
#define QUERYRENDERER_SCALES_SCALE_H_

#include "BaseScale.h"

#include <GfxDriver/ShaderCompiler/Builder.h>
#include <boost/algorithm/string/replace.hpp>

// Controls use of base (non-templated) or derived (templated) classs
// for DomainRangeData. Enables tracking API leakage via compile errors.
#define USE_BASE_SCALE_DOMAIN_RANGE_DATA 0

namespace QueryRenderer {

ScaleInterpType getScaleInterpTypeFromJSONObj(const QueryRendererContext& ctx,
                                              const JSONLocation& json_loc);

template <typename DomainType, typename RangeType>
class Scale : public BaseScale {
 public:
  Scale(const JSONLocation& json_loc,
        QueryRendererContext& ctx,
        const QueryDataType domainDataType,
        const QueryDataType rangeDataType,
        const std::string& name = "",
        ScaleType type = ScaleType::UNDEFINED,
        bool allowsAccumulator = false,
        uint8_t accumTypeMask = static_cast<uint8_t>(AccumulatorType::ALL))
      : BaseScale(json_loc, ctx, name, type, allowsAccumulator, accumTypeMask)
      , _nullVal() {
    // TODO(scb): move back to initializer list after things settle down
    _domainDataPtr = std::make_unique<ScaleDomainRangeData<DomainType>>(
        this, ctx, true, "domain", domainDataType, false);
    _rangeDataPtr = std::make_unique<ScaleDomainRangeData<RangeType>>(
        this, ctx, false, "range", rangeDataType, true);
    _initGLTypes();
  }

  ~Scale() override {}

  const BaseScaleDomainRangeData* getDomainData(
      const bool getOrig = false) const override {
    if (!getOrig && _domainOverrideData.dataPtr) {
      return _domainOverrideData.dataPtr.get();
    }
    return _domainDataPtr.get();
  };

  const BaseScaleDomainRangeData* getRangeData(
      const bool getOrig = false) const override {
    if (!getOrig && _rangeOverrideData) {
      return _rangeOverrideData.get();
    }
    return _rangeDataPtr.get();
  };

  QueryDataType getDomainDataType() const final { return _domainDataPtr->getType(); }

  QueryDataType getRangeDataType() const final { return _rangeDataPtr->getType(); }

  ::GfxDriver::ColorType getRangeColorType() const final {
    return _getRangeColorTypeInternal();
  }

  std::pair<QueryDataType, std::unordered_map<std::string, boost::any>>
  getRangeTypeUniforms(const std::string& extraSuffix) const override {
    std::pair<QueryDataType, std::unordered_map<std::string, boost::any>> rtn(
        _rangeDataPtr->getType(), std::unordered_map<std::string, boost::any>());

    if (_useNullVal) {
      rtn.second.emplace("nullRangeVal_" + this->_name + extraSuffix, _nullVal);
    }

    return rtn;
  }

 protected:
  std::string _getGLSLCode(const std::string& extraSuffix,
                           const bool ignoreDomain,
                           const bool ignoreRange,
                           const bool ignoreAccumAttrs,
                           const bool ignoreAccum,
                           const BaseScale::ScaleShaderType scaleShader) {
    CHECK(!_domainOverrideData.dataPtr ||
          _domainOverrideData.dataPtr->size() == _domainDataPtr->size());
    RUNTIME_EX_ASSERT(_domainDataPtr->size() > 0 && _rangeDataPtr->size() > 0,
                      std::string(*this) + " getGLSLCode(): domain/range of scale \"" +
                          _name + "\" has no value.");

    bool hasAccum = (ignoreAccum ? false : hasAccumulator());
    bool hasPctAccum = hasAccum && getAccumulatorType() == AccumulatorType::PCT;

    std::string shaderCode;
    if (hasPctAccum) {
      shaderCode =
          _ctx.getShaderBuilder()->getTemplate("Scales/accumulatorScalePct_1stPass.vert");

      if (!ignoreAccumAttrs) {
        updatePctAccumulatorShaderSrc(
            shaderCode, this, getPctAccumCategoryVal(), getPctAccumMargin());
      }

      if (!ignoreRange) {
        // TODO(croot): Right now, since PCT accumulation is the only accumulation
        // type requiring a specific shader such as this, we can get by with
        // this logic, but if other accumulation types come along, we
        // probably need to designate between domain-related accumAttrs and
        // range-related accumAttrs, so two flags:
        // ignoreDomainAccumAttrs and ignoreRangeAccumAttrs
        boost::replace_first(shaderCode, "<rangeType>", _rangeTypeGL->glslType());
        boost::replace_all(shaderCode,
                           "<rangeTypeEnum>",
                           std::to_string(static_cast<int>(_rangeTypeGL->glslGLType())));
      }
    } else {
      switch (scaleShader) {
        case ScaleShaderType::QUANTITATIVE:
          shaderCode = _ctx.getShaderBuilder()->getTemplate(
              "Scales/quantitativeScaleTemplate.vert");
          break;
        case ScaleShaderType::ORDINAL:
          shaderCode =
              _ctx.getShaderBuilder()->getTemplate("Scales/ordinalScaleTemplate.vert");
          break;
        case ScaleShaderType::QUANTIZE:
          shaderCode =
              _ctx.getShaderBuilder()->getTemplate("Scales/quantizeScaleTemplate.vert");
          break;
        case ScaleShaderType::THRESHOLD:
          shaderCode =
              _ctx.getShaderBuilder()->getTemplate("Scales/thresholdScaleTemplate.vert");
          break;
        default:
          THROW_RUNTIME_EX(std::string(*this) +
                           " getGLSLCode(): scale type is not supported.");
      }
    }

    std::ostringstream ss;

    if (!hasPctAccum) {
      if (!ignoreDomain) {
        auto typeGLToUse = _domainTypeGL;
        if (_domainOverrideData.dataPtr) {
          typeGLToUse = _domainOverrideData.dataPtr->getTypeGL();
        }

        CHECK(typeGLToUse);
        boost::replace_first(shaderCode, "<domainType>", typeGLToUse->glslType());
        boost::replace_all(shaderCode,
                           "<domainTypeEnum>",
                           std::to_string(static_cast<int>(typeGLToUse->glslGLType())));
      }

      if (!ignoreRange) {
        // NOTE: not using the range override data here because it should
        // be the same type as the original range data
        boost::replace_first(shaderCode, "<rangeType>", _rangeTypeGL->glslType());
        boost::replace_all(shaderCode,
                           "<rangeTypeEnum>",
                           std::to_string(static_cast<int>(_rangeTypeGL->glslGLType())));
      }

      ss << _domainDataPtr->size();
      boost::replace_first(shaderCode, "<numDomains>", ss.str());

      ss.str("");
      ss << _rangeDataPtr->size();
      boost::replace_first(shaderCode, "<numRanges>", ss.str());
      boost::replace_all(shaderCode, "<doAccum>", std::to_string(hasAccum));
    }

    boost::replace_all(shaderCode, "<name>", _name + extraSuffix);

    shaderCode += '\n';

    return shaderCode;
  }

  std::pair<bool, bool> _updateFromJSONObj(
      const JSONLocation& json_loc,
      ValidateFuncT<DomainType> domainValidateFunc = nullptr,
      ValidateFuncT<RangeType> rangeValidateFunc = nullptr) {
    bool domainRangeUpdated = false;
    bool cacheUpdated = false;

    if (!_ctx.isJSONCacheUpToDate(_jsonPath, json_loc)) {
      cacheUpdated = true;
      RUNTIME_EX_ASSERT(
          json_loc.isObject(),
          RapidJSONUtils::createJsonParseError(json_loc, "Scale items must be objects."));

      _domainDataPtr->initializeFromJSONObj(
          json_loc, _type, _domainSizeChanged, _domainValsChanged, domainValidateFunc);
      _rangeDataPtr->initializeFromJSONObj(
          json_loc, _type, _rangeSizeChanged, _rangeValsChanged, rangeValidateFunc);

      domainRangeUpdated = hasDomainDataChanged() || hasRangeDataChanged();

      if (hasDomainDataChanged()) {
        _domainOverrideData.reset();
      }

      if (hasRangeDataChanged()) {
        _rangeOverrideData.reset();
      }

      const auto nullval_loc = json_loc.getMember(JSONSchema_v1::Scales::kNullValueProp);
      if (nullval_loc.isValid()) {
        const auto itemType = RapidJSONUtils::getDataTypeFromJSONObj(nullval_loc);
        RUNTIME_EX_ASSERT(areTypesCompatible(_rangeDataPtr->getType(), itemType),
                          RapidJSONUtils::createJsonParseError(
                              nullval_loc,
                              "The scale \"" + this->_name + "\" has a range of type " +
                                  to_string(_rangeDataPtr->getType()) +
                                  " which is not compatible with a \"" +
                                  std::string(JSONSchema_v1::Scales::kNullValueProp) +
                                  "\" of type " + to_string(itemType) + "."));

        _nullVal = this->_rangeDataPtr->getDataValueFromJSONObj(nullval_loc);
        _useNullVal = true;
      } else {
        // set an undefined default
        _nullVal = RangeType();
        _useNullVal = false;
      }

      if (_allowsAccumulator) {
        const bool accumUpdated = _updateAccumulatorFromJSONObj(json_loc);
        domainRangeUpdated = domainRangeUpdated || accumUpdated;
        QueryDataType dtype = getDomainDataType();
        RUNTIME_EX_ASSERT(
            getAccumulatorType() != AccumulatorType::DENSITY ||
                dtype == QueryDataType::FLOAT || dtype == QueryDataType::DOUBLE,
            RapidJSONUtils::createJsonParseError(
                json_loc,
                "Density accumulator scales must have floats/doubles as its domain "
                "values which are used as percentages of the final accumulation "
                "counts."));
      }
    } else if (_jsonPath != json_loc.getPathRef()) {
      _domainSizeChanged = _domainValsChanged = _rangeSizeChanged = _rangeValsChanged =
          false;
      _domainDataPtr->updateJSONPath(json_loc.getPathRef(), false);
      _rangeDataPtr->updateJSONPath(json_loc.getPathRef(), false);
    }

    return std::make_pair(domainRangeUpdated, cacheUpdated);
  }

  void _bindUniformsToRenderer(
      ::GfxDriver::GL::GLShader* activeShader,
      std::unordered_map<std::string, std::string>& subroutineMap,
      const std::string& extraSuffix,
      // TODO(scb): These all seem to relate to accumulation so need to be extracted with
      // it. Also, negative options are very unintuitive and more difficult to mentally
      // parse, reframe all these options as enable* flags
      const bool ignoreDomain,
      const bool ignoreRange,
      const bool ignoreAccumAttrs,
      const bool ignoreAccum,
      const bool ignoreNull,
      const SQLTypeInfo* sql_type_info_ptr,
      ConvertFuncT<DomainType> domainValConvert = nullptr) {
    const bool isPctAccum = getAccumulatorType() == AccumulatorType::PCT;
    if (!ignoreDomain && (!isPctAccum || ignoreAccum == isPctAccum)) {
      // call _bindDomainUniformsOnRenderer from BaseScale

      auto overridePtr = _domainOverrideData.dataPtr.get();
      if (overridePtr) {
        // NOTE: an overridePtr should only be set when strings are used in the domain
        // and accumulation rendering is activated. So there's no need to do any value
        // conversion
        CHECK(!domainValConvert);

        // TODO(scb): replace dynamic_cast<> with type_info check
        if (auto uintDomain =
                dynamic_cast<ScaleDomainRangeData<unsigned int>*>(overridePtr)) {
          _bindDomainUniformsToRenderer(activeShader,
                                        extraSuffix,
                                        uintDomain->getVectorDataRef(),
                                        sql_type_info_ptr);
        } else if (auto intDomain =
                       dynamic_cast<ScaleDomainRangeData<int>*>(overridePtr)) {
          _bindDomainUniformsToRenderer(activeShader,
                                        extraSuffix,
                                        intDomain->getVectorDataRef(),
                                        sql_type_info_ptr);
        } else if (auto floatDomain =
                       dynamic_cast<ScaleDomainRangeData<float>*>(overridePtr)) {
          _bindDomainUniformsToRenderer(activeShader,
                                        extraSuffix,
                                        floatDomain->getVectorDataRef(),
                                        sql_type_info_ptr);
        } else if (auto doubleDomain =
                       dynamic_cast<ScaleDomainRangeData<double>*>(overridePtr)) {
          _bindDomainUniformsToRenderer(activeShader,
                                        extraSuffix,
                                        doubleDomain->getVectorDataRef(),
                                        sql_type_info_ptr);
        } else {
          THROW_RUNTIME_EX("Override domain type " + to_string(overridePtr->getType()) +
                           " not supported.");
        }
      } else {
        _bindDomainUniformsToRenderer(
            activeShader,
            extraSuffix,
            domainValConvert ? _domainDataPtr->getVectorData(domainValConvert)
                             : _domainDataPtr->getVectorDataRef(),
            sql_type_info_ptr);
      }
    }

    if (!ignoreRange) {
      if (_rangeOverrideData) {
        auto overrideData = std::dynamic_pointer_cast<ScaleDomainRangeData<RangeType>>(
            _rangeOverrideData);
        CHECK(overrideData);
        activeShader->setUniformAttribute(getRangeGLSLUniformName() + extraSuffix,
                                          overrideData->getVectorDataRef());
      } else {
        activeShader->setUniformAttribute(getRangeGLSLUniformName() + extraSuffix,
                                          _rangeDataPtr->getVectorDataRef());
      }

      if (_useNullVal) {
        activeShader->setUniformAttribute("nullRangeVal_" + this->_name + extraSuffix,
                                          _nullVal);
      }
    }

    // NOTE: when rendering the final accumulation pass, the null val func
    // can be turned off.
    // TODO(croot): Should we find a better way to deactive null vals for
    // accumulation passes?
    if (!ignoreNull && (!isPctAccum || ignoreAccum == isPctAccum)) {
      if (_useNullVal && !ignoreAccum) {
        subroutineMap["isNullValFunc_" + this->_name + extraSuffix] =
            "isNullVal_" + this->_name + extraSuffix;
      } else {
        subroutineMap["isNullValFunc_" + this->_name + extraSuffix] =
            "isNullValPassThru_" + this->_name + extraSuffix;
      }
    } else if (activeShader->hasSubroutine("isNullValFunc_" + this->_name +
                                           extraSuffix)) {
      subroutineMap["isNullValFunc_" + this->_name + extraSuffix] =
          "isNullValPassThru_" + this->_name + extraSuffix;
    }

    BaseScale::_bindUniformsToRenderer(
        activeShader, subroutineMap, extraSuffix, ignoreAccumAttrs, ignoreAccum);
  }

  void _toJSONInternal(rapidjson::Value& obj,
                       rapidjson::Document::AllocatorType& allocator) const override {
    BaseScale::_toJSONInternal(obj, allocator);
    if (_useNullVal) {
      // TODO(croot): expose "nullValue" as a constant somewhere;
      obj.AddMember(
          "nullValue", RapidJSONUtils::valToJSON(_nullVal, allocator), allocator);
    }
  }

  std::string _printInfo() const {
    return "<" + std::string(typeid(DomainType).name()) + ", " +
           std::string(typeid(RangeType).name()) + ">" + BaseScale::_printInfo();
  }

#if USE_BASE_SCALE_DOMAIN_RANGE_DATA
  BaseScaleDomainRangeDataUqPtr _domainDataPtr;
  BaseScaleDomainRangeDataUqPtr _rangeDataPtr;
#else
  std::unique_ptr<ScaleDomainRangeData<DomainType>> _domainDataPtr;
  std::unique_ptr<ScaleDomainRangeData<RangeType>> _rangeDataPtr;
#endif
  RangeType _nullVal;

 private:
  void _getDomainTypeUniformsInternal(
      std::pair<QueryDataType, std::unordered_map<std::string, boost::any>>& uniform_data,
      const std::string& extra_suffix,
      const SQLTypeInfo* sql_type_info_ptr) const final {
    if (!sql_type_info_ptr) {
      using OutputBufferType =
          typename TypeToQueryDataTypeSelector<DomainType>::BufferType;
      CHECK_EQ(uniform_data.second.size(), 0);
      uniform_data.first =
          TypeToQueryDataTypeSelector<OutputBufferType>::getQueryDataType();
      if (_useNullVal) {
        uniform_data.second.emplace(_getNullGLSLAttrName(extra_suffix),
                                    getNullValue<OutputBufferType>());
      }
    }
  }

  void _pushDomainItem(const JSONLocation& json_loc);
  void _pushRangeItem(const JSONLocation& json_loc);

  void _initGLTypes() {
    _domainTypeGL = _domainDataPtr->getTypeGL();
    _rangeTypeGL = _rangeDataPtr->getTypeGL();
  }

  template <typename T = RangeType,
            typename std::enable_if_t<::GfxDriver::is_color<T>::value>* = nullptr>
  ::GfxDriver::ColorType _getRangeColorTypeInternal() const {
    return ::GfxDriver::getColorType<T>();
  }

  template <typename T = RangeType,
            typename std::enable_if_t<std::is_arithmetic<T>::value>* = nullptr>
  ::GfxDriver::ColorType _getRangeColorTypeInternal() const {
    THROW_RUNTIME_EX(std::string(*this) + " The range values are not color types.");
    return ::GfxDriver::ColorType::RGBA;
  }
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_SCALES_SCALE_H_
