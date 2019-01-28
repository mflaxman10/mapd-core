#ifndef QUERYRENDERER_SCALES_SCALEREF_H_
#define QUERYRENDERER_SCALES_SCALEREF_H_

#include "../Data/Utils.h"
#include "../Marks/Types.h"
#include "../Types.h"
#include "BaseScale.h"
#include "ScaleDomainRangeData.h"
#include "Types.h"
#include "Utils.h"

#include <GfxDriver/Drivers/GL/Resources/GLShader.h>
#include <GfxDriver/Drivers/GL/TypeGL.h>

#include <QueryEngine/Execute.h>

#include <boost/algorithm/string/replace.hpp>

namespace QueryRenderer {

class BaseScaleRef {
 public:
  BaseScaleRef(const QueryRendererContextShPtr& ctx,
               const ScaleShPtr& scalePtr,
               BaseRenderProperty* rndrProp);

  virtual ~BaseScaleRef() {}

  std::string getName() const;
  const std::string& getNameRef();

  virtual QueryDataType getDomainDataType() const = 0;
  virtual QueryDataType getRangeDataType() const = 0;

  virtual const ::GfxDriver::GL::TypeGLShPtr& getDomainTypeGL();
  virtual const ::GfxDriver::GL::TypeGLShPtr& getRangeTypeGL();

  std::string getDomainGLSLTypeName(const std::string& extraSuffix = "");
  std::string getRangeGLSLTypeName(const std::string& extraSuffix = "");
  std::string getScaleGLSLFuncName(const std::string& extraSuffix = "");

  const ::GfxDriver::GL::TypeGLShPtr& getDomainTypeGL() const;
  const ::GfxDriver::GL::TypeGLShPtr& getRangeTypeGL() const;

  virtual std::string getGLSLCode(const std::string& extraSuffix = "");

  virtual void bindUniformsToRenderer(
      ::GfxDriver::GL::GLShader* activeShader,
      std::unordered_map<std::string, std::string>& subroutineMap,
      const std::string& extraSuffix = "");

  virtual BaseScaleDomainRangeData* getDomainData() = 0;
  virtual BaseScaleDomainRangeData* getRangeData() = 0;

  virtual void updateScaleRef(const ScaleShPtr& scalePtr) = 0;

  ScaleShPtr getScalePtr() { return _scalePtr; }
  const std::unordered_set<QueryDataTableShPtr> getDataRefs() const {
    return (_scalePtr ? _scalePtr->getDataRefs()
                      : std::unordered_set<QueryDataTableShPtr>());
  }

  AccumulatorType getAccumulatorType() const;
  bool hasAccumulator() const;

  virtual operator std::string() const = 0;

 protected:
  void _verifyScalePointer() const;

  std::string _printInfo() const;

  const QueryDataTableShPtr& _getDataTablePtr();
  std::string _getDataColumnName();
  std::string _getRndrPropName();

  void _initScalePtr(const ScaleDomainRangeDataShPtr& domainDataPtr,
                     const ScaleDomainRangeDataShPtr& rangeDataPtr);
  void _deleteScalePtr();

  QueryRendererContextShPtr _ctx;
  ScaleShPtr _scalePtr;

  std::unique_ptr<AnyDataType> _pctCatValPtr;
  std::unique_ptr<AnyDataType> _pctMarginValPtr;

 private:
  BaseRenderProperty* _rndrPropPtr;
};

template <class T, class TT, class Enable = void>
struct ConvertDomainRangeData {
  void operator()(const QueryRendererContextShPtr& ctx,
                  std::shared_ptr<ScaleDomainRangeData<T>>& destData,
                  ScaleDomainRangeData<TT>* srcData) {
    std::vector<TT>& srcVec = srcData->getVectorDataRef();

    destData = std::make_shared<ScaleDomainRangeData<T>>(
        nullptr,
        ctx,
        srcData->isDomain(),
        srcData->getName(),
        TypeToQueryDataTypeSelector<T>::getQueryDataType(),
        srcVec.size(),
        srcData->useString());
    std::vector<T>& destVec = destData->getVectorDataRef();
    for (size_t i = 0; i < srcVec.size(); ++i) {
      destVec[i] = static_cast<T>(srcVec[i]);
    }
  }
};

template <class T, class TT>
struct ConvertDomainRangeData<T,
                              TT,
                              typename std::enable_if_t<::GfxDriver::is_color<T>::value &&
                                                        std::is_arithmetic<TT>::value>> {
  void operator()(const QueryRendererContextShPtr& ctx,
                  std::shared_ptr<ScaleDomainRangeData<T>>& destData,
                  ScaleDomainRangeData<TT>* srcData) {
    THROW_RUNTIME_EX("Cannot convert a numeric value (" + std::string(*srcData) +
                     ") to a color" +
                     (destData ? " (" + std::string(*destData) + ")." : "."));
  }
};

template <class T, class TT>
struct ConvertDomainRangeData<T,
                              TT,
                              typename std::enable_if_t<std::is_arithmetic<T>::value &&
                                                        GfxDriver::is_color<TT>::value>> {
  void operator()(const QueryRendererContextShPtr& ctx,
                  std::shared_ptr<ScaleDomainRangeData<T>>& destData,
                  ScaleDomainRangeData<TT>* srcData) {
    THROW_RUNTIME_EX("Cannot convert a color (" + std::string(*srcData) +
                     ") to a numeric value" +
                     (destData ? " (" + std::string(*destData) + ")." : "."));
  }
};

template <class T, class TT>
struct ConvertDomainRangeData<T,
                              TT,
                              typename std::enable_if_t<::GfxDriver::is_color<T>::value &&
                                                        GfxDriver::is_color<TT>::value>> {
  void operator()(const QueryRendererContextShPtr& ctx,
                  std::shared_ptr<ScaleDomainRangeData<T>>& destData,
                  ScaleDomainRangeData<TT>* srcData) {
    std::vector<TT>& srcVec = srcData->getVectorDataRef();

    destData = std::make_shared<ScaleDomainRangeData<T>>(nullptr,
                                                         ctx,
                                                         srcData->isDomain(),
                                                         srcData->getName(),
                                                         QueryDataType::COLOR,
                                                         srcVec.size(),
                                                         srcData->useString());
    std::vector<T>& destVec = destData->getVectorDataRef();
    for (size_t i = 0; i < srcVec.size(); ++i) {
      convertColor(srcVec[i], destVec[i]);
    }
  }
};

template <typename DomainType, typename RangeType>
class ScaleRef : public BaseScaleRef {
 public:
  ScaleRef(const QueryRendererContextShPtr& ctx,
           const ScaleShPtr& scalePtr,
           BaseRenderProperty* rndrProp,
           const QueryDataType domainDataType =
               TypeToQueryDataTypeSelector<DomainType>::getQueryDataType(),
           const QueryDataType rangeDataType =
               TypeToQueryDataTypeSelector<RangeType>::getQueryDataType())
      : BaseScaleRef(ctx, scalePtr, rndrProp)
      , _coercedDomainData(nullptr)
      , _coercedRangeData(nullptr)
      , _coercedDomainDataType(domainDataType)
      , _coercedRangeDataType(rangeDataType)
      , _sorted(false) {
    _updateDomainRange(true, true, true);
    _initScalePtr(_coercedDomainData, _coercedRangeData);
  }

  ~ScaleRef() {}

  QueryDataType getDomainDataType() const final {
    _verifyScalePointer();
    if (_coercedDomainData) {
      return _coercedDomainData->getType();
    }
    return _scalePtr->getDomainDataType();
  }

  QueryDataType getRangeDataType() const final {
    _verifyScalePointer();
    if (_coercedRangeData) {
      return _coercedRangeData->getType();
    }
    return _scalePtr->getRangeDataType();
  }

  const ::GfxDriver::GL::TypeGLShPtr& getDomainTypeGL() {
    _verifyScalePointer();
    if (_coercedDomainData) {
      return _coercedDomainData->getTypeGL();
    }

    return _scalePtr->getDomainTypeGL();
  }

  const ::GfxDriver::GL::TypeGLShPtr& getRangeTypeGL() {
    _verifyScalePointer();
    if (_coercedRangeData) {
      return _coercedRangeData->getTypeGL();
    }

    return _scalePtr->getRangeTypeGL();
  }

  std::string getGLSLCode(const std::string& extraSuffix = "") {
    _verifyScalePointer();

    const bool coerceDomain = (_coercedDomainData != nullptr);
    const bool coerceRange = (_coercedRangeData != nullptr);
    const bool overridePctAccum =
        (_scalePtr->getAccumulatorType() == AccumulatorType::PCT && _pctCatValPtr);

    // force to ignore the domain of the original scale
    std::string shaderCode =
        _scalePtr->getGLSLCode(extraSuffix, coerceDomain, coerceRange, overridePctAccum);

    if (overridePctAccum) {
      BaseScale::updatePctAccumulatorShaderSrc(
          shaderCode, _scalePtr.get(), _pctCatValPtr, _pctMarginValPtr);
    }

    if (coerceDomain) {
      boost::replace_first(
          shaderCode, "<domainType>", _coercedDomainData->getTypeGL()->glslType());
      boost::replace_all(shaderCode,
                         "<domainTypeEnum>",
                         std::to_string(static_cast<int>(
                             _coercedDomainData->getTypeGL()->glslGLType())));
    }

    if (coerceRange) {
      boost::replace_first(
          shaderCode, "<rangeType>", _coercedRangeData->getTypeGL()->glslType());
      boost::replace_all(
          shaderCode,
          "<rangeTypeEnum>",
          std::to_string(static_cast<int>(_coercedRangeData->getTypeGL()->glslGLType())));
    }

    return shaderCode;
  }

  void updateScaleRef(const ScaleShPtr& scalePtr) {
    if (scalePtr != _scalePtr) {
      // TODO(croot): does we ever reach this code? As of 02/09/2017 it seems this
      // function is only called by a render property during a scale update event cb,
      // which means the scale isn't being replaced, but updated. By that logic, scalePtr
      // should always equal _scalePtr in the above if (). I don't recall why I put this
      // in in the first place. There was a special case, but perhaps that special case is
      // now treated differently? Need to investigate this.
      _deleteScalePtr();
      _scalePtr = scalePtr;
    }

    _updateDomainRange(_scalePtr->hasDomainDataChanged(),
                       _scalePtr->hasRangeDataChanged(),
                       _scalePtr->hasPctAccumChanged());

    // if we get to this point, that means the scale is going to be used by a mark.
    // So we'll initialize any gpu resources the scale may use now.
    _initScalePtr(_coercedDomainData, _coercedRangeData);
  }

  void bindUniformsToRenderer(::GfxDriver::GL::GLShader* activeShader,
                              std::unordered_map<std::string, std::string>& subroutineMap,
                              const std::string& extraSuffix = "") {
    _verifyScalePointer();

    auto accumType = _scalePtr->getAccumulatorType();
    bool coerceDomain =
        (accumType != AccumulatorType::DENSITY && accumType != AccumulatorType::PCT &&
         _coercedDomainData != nullptr);
    bool coerceRange =
        (accumType == AccumulatorType::UNDEFINED && _coercedRangeData != nullptr);

    const SQLTypeInfo* sql_type_info = nullptr;
    const auto column_name = _getDataColumnName();
    if (column_name.length()) {
      auto layout_ptr = getDataLayoutForAttribute(_getDataTablePtr(), column_name);
      if (layout_ptr) {
        sql_type_info = layout_ptr->getAttrSQLTypeInfoPtr(column_name);
      }
    }

    if (coerceDomain) {
      activeShader->setUniformAttribute(
          _scalePtr->getDomainGLSLUniformName() + extraSuffix,
          _coercedDomainData->getVectorDataRef());

      auto domainUniformData =
          _scalePtr->getDomainTypeUniforms(extraSuffix, sql_type_info);
      auto& domainType = domainUniformData.first;
      auto& uniformMap = domainUniformData.second;
      const auto ignore_null_conversion = true;

      for (auto& itr : uniformMap) {
        activeShader->setUniformAttribute(
            itr.first,
            convertType<DomainType>(domainType, itr.second, ignore_null_conversion));
      }
    }

    bool ignoreAccum = false;
    if (accumType == AccumulatorType::PCT && _pctCatValPtr) {
      BaseScale::bindPctAccumulatorUniforms(
          activeShader, _scalePtr.get(), extraSuffix, _pctCatValPtr, _pctMarginValPtr);
      ignoreAccum = true;
    }

    if (coerceRange) {
      activeShader->setUniformAttribute(
          _scalePtr->getRangeGLSLUniformName() + extraSuffix,
          _coercedRangeData->getVectorDataRef());

      auto rangeUniformData = _scalePtr->getRangeTypeUniforms(extraSuffix);
      auto& rangeType = rangeUniformData.first;
      auto& uniformMap = rangeUniformData.second;

      for (auto& itr : uniformMap) {
        activeShader->setUniformAttribute(itr.first,
                                          convertType<RangeType>(rangeType, itr.second));
      }
    }

    _scalePtr->bindUniformsToRenderer(activeShader,
                                      subroutineMap,
                                      extraSuffix,
                                      coerceDomain,
                                      coerceRange,
                                      ignoreAccum,
                                      false,
                                      sql_type_info);
  }

  BaseScaleDomainRangeData* getDomainData() final {
    _verifyScalePointer();
    if (_coercedDomainData) {
      return _coercedDomainData.get();
    }

    return _scalePtr->getDomainData();
  }

  BaseScaleDomainRangeData* getRangeData() final {
    _verifyScalePointer();
    if (_coercedRangeData) {
      return _coercedRangeData.get();
    }

    return _scalePtr->getRangeData();
  }

  operator std::string() const final {
    return "ScaleRef<" + std::string(typeid(DomainType).name()) + ", " +
           std::string(typeid(RangeType).name()) + "> " + _printInfo();
  }

 private:
  std::shared_ptr<ScaleDomainRangeData<DomainType>> _coercedDomainData;
  std::shared_ptr<ScaleDomainRangeData<RangeType>> _coercedRangeData;
  const QueryDataType _coercedDomainDataType;
  const QueryDataType _coercedRangeDataType;

  bool _sorted;

  void _updateDomainRange(const bool updateDomain,
                          const bool updateRange,
                          const bool updateAccum = false,
                          const bool force = false) {
    CHECK(_scalePtr != nullptr);

    ScaleDomainRangeData<unsigned int>* uintDomain;
    ScaleDomainRangeData<int>* intDomain;
    ScaleDomainRangeData<float>* floatDomain;
    ScaleDomainRangeData<uint64_t>* uint64Domain;
    ScaleDomainRangeData<int64_t>* int64Domain;
    ScaleDomainRangeData<double>* doubleDomain;
    ScaleDomainRangeData<std::string>* stringDomain;
    ScaleDomainRangeData<::GfxDriver::ColorRGBA>* colorRGBADomain;
    ScaleDomainRangeData<::GfxDriver::ColorHSL>* colorHSLDomain;
    ScaleDomainRangeData<::GfxDriver::ColorLAB>* colorLABDomain;
    ScaleDomainRangeData<::GfxDriver::ColorHCL>* colorHCLDomain;

    bool prevSorted = _sorted, doSort = false;

    // reset the sort flag
    _sorted = false;

    const bool isQuantScale = isQuantitativeScale(_scalePtr->getType());
    const bool isPctAccum = _scalePtr->getAccumulatorType() == AccumulatorType::PCT;
    if (updateDomain && !isPctAccum) {
      BaseScaleDomainRangeData* domainDataPtr = _scalePtr->getDomainData(true);
      const auto& theirDomainType = domainDataPtr->getTypeInfo();
      const auto& ourDomainType = typeid(DomainType);
      if (force || (!isQuantScale && theirDomainType != ourDomainType) ||
          (isQuantScale && !areTypesCompatible(theirDomainType, ourDomainType))) {
        if ((uintDomain =
                 dynamic_cast<ScaleDomainRangeData<unsigned int>*>(domainDataPtr))) {
          ConvertDomainRangeData<DomainType, unsigned int>()(
              _ctx, _coercedDomainData, uintDomain);
        } else if ((intDomain =
                        dynamic_cast<ScaleDomainRangeData<int>*>(domainDataPtr))) {
          ConvertDomainRangeData<DomainType, int>()(_ctx, _coercedDomainData, intDomain);
        } else if ((floatDomain =
                        dynamic_cast<ScaleDomainRangeData<float>*>(domainDataPtr))) {
          ConvertDomainRangeData<DomainType, float>()(
              _ctx, _coercedDomainData, floatDomain);
        } else if ((uint64Domain =
                        dynamic_cast<ScaleDomainRangeData<uint64_t>*>(domainDataPtr))) {
          ConvertDomainRangeData<DomainType, uint64_t>()(
              _ctx, _coercedDomainData, uint64Domain);
        } else if ((int64Domain =
                        dynamic_cast<ScaleDomainRangeData<int64_t>*>(domainDataPtr))) {
          ConvertDomainRangeData<DomainType, int64_t>()(
              _ctx, _coercedDomainData, int64Domain);
        } else if ((doubleDomain =
                        dynamic_cast<ScaleDomainRangeData<double>*>(domainDataPtr))) {
          ConvertDomainRangeData<DomainType, double>()(
              _ctx, _coercedDomainData, doubleDomain);
        } else if ((stringDomain = dynamic_cast<ScaleDomainRangeData<std::string>*>(
                        domainDataPtr))) {
          _doStringToDataConversion(stringDomain);
          doSort = true;
        } else {
          THROW_RUNTIME_EX(std::string(*this) +
                           ": Cannot create scale reference - unsupported domain type.");
        }
      } else {
        _coercedDomainData = nullptr;
      }
    }

    if (updateAccum && isPctAccum) {
      const auto& theirPctCat = _scalePtr->getPctAccumCategoryVal();
      CHECK(theirPctCat);
      const auto theirPctType = theirPctCat->getType();
      const auto ourPctType = TypeToQueryDataTypeSelector<DomainType>::getQueryDataType();

      if (force || (!isQuantScale && theirPctType != ourPctType) ||
          (isQuantScale && !areTypesCompatible(theirPctType, ourPctType))) {
        if (!_pctCatValPtr) {
          _pctCatValPtr = std::make_unique<AnyDataType>();
        }

        (*_pctCatValPtr) = (*theirPctCat);
        if (theirPctType == QueryDataType::STRING) {
          _doStringToDataConversion(nullptr, _pctCatValPtr.get());
        } else {
          _pctCatValPtr->convertToType(ourPctType);
        }

        const auto& theirPctMargin = _scalePtr->getPctAccumMargin();
        if (theirPctMargin) {
          if (!_pctMarginValPtr) {
            _pctMarginValPtr = std::make_unique<AnyDataType>();
          }

          (*_pctMarginValPtr) = (*theirPctMargin);
          _pctMarginValPtr->convertToType(ourPctType);
        } else {
          _pctMarginValPtr.reset();
        }
      }
    } else if (!isPctAccum) {
      _pctCatValPtr.reset();
      _pctMarginValPtr.reset();
    }

    // make sure to un-sort the range if it was previously sorted
    if (updateRange || (!doSort && prevSorted)) {
      BaseScaleDomainRangeData* rangeDataPtr = _scalePtr->getRangeData(true);
      if (force || rangeDataPtr->getTypeInfo() != typeid(RangeType)) {
        if ((uintDomain =
                 dynamic_cast<ScaleDomainRangeData<unsigned int>*>(rangeDataPtr))) {
          ConvertDomainRangeData<RangeType, unsigned int>()(
              _ctx, _coercedRangeData, uintDomain);
        } else if ((intDomain = dynamic_cast<ScaleDomainRangeData<int>*>(rangeDataPtr))) {
          ConvertDomainRangeData<RangeType, int>()(_ctx, _coercedRangeData, intDomain);
        } else if ((floatDomain =
                        dynamic_cast<ScaleDomainRangeData<float>*>(rangeDataPtr))) {
          ConvertDomainRangeData<RangeType, float>()(
              _ctx, _coercedRangeData, floatDomain);
        } else if ((uint64Domain =
                        dynamic_cast<ScaleDomainRangeData<uint64_t>*>(rangeDataPtr))) {
          ConvertDomainRangeData<RangeType, uint64_t>()(
              _ctx, _coercedRangeData, uint64Domain);
        } else if ((int64Domain =
                        dynamic_cast<ScaleDomainRangeData<int64_t>*>(rangeDataPtr))) {
          ConvertDomainRangeData<RangeType, int64_t>()(
              _ctx, _coercedRangeData, int64Domain);
        } else if ((doubleDomain =
                        dynamic_cast<ScaleDomainRangeData<double>*>(rangeDataPtr))) {
          ConvertDomainRangeData<RangeType, double>()(
              _ctx, _coercedRangeData, doubleDomain);
        }
        // TODO(croot): support other strings?
        else if ((colorRGBADomain =
                      dynamic_cast<ScaleDomainRangeData<::GfxDriver::ColorRGBA>*>(
                          rangeDataPtr))) {
          ConvertDomainRangeData<RangeType, ::GfxDriver::ColorRGBA>()(
              _ctx, _coercedRangeData, colorRGBADomain);
        } else if ((colorHSLDomain =
                        dynamic_cast<ScaleDomainRangeData<::GfxDriver::ColorHSL>*>(
                            rangeDataPtr))) {
          ConvertDomainRangeData<RangeType, ::GfxDriver::ColorHSL>()(
              _ctx, _coercedRangeData, colorHSLDomain);
        } else if ((colorLABDomain =
                        dynamic_cast<ScaleDomainRangeData<::GfxDriver::ColorLAB>*>(
                            rangeDataPtr))) {
          ConvertDomainRangeData<RangeType, ::GfxDriver::ColorLAB>()(
              _ctx, _coercedRangeData, colorLABDomain);
        } else if ((colorHCLDomain =
                        dynamic_cast<ScaleDomainRangeData<::GfxDriver::ColorHCL>*>(
                            rangeDataPtr))) {
          ConvertDomainRangeData<RangeType, ::GfxDriver::ColorHCL>()(
              _ctx, _coercedRangeData, colorHCLDomain);
        } else {
          THROW_RUNTIME_EX(std::string(*this) +
                           ": Cannot create scale reference - unsupported range type.");
        }
      } else {
        _coercedRangeData = nullptr;
      }
    }
  }

  void _doStringToDataConversion(ScaleDomainRangeData<std::string>* domainData = nullptr,
                                 AnyDataType* pctAccumData = nullptr) {
    CHECK(domainData || pctAccumData);
    const Executor* const executor = _ctx->getExecutor();

    RUNTIME_EX_ASSERT(
        executor != nullptr,
        std::string(*this) +
            ": An executor is not defined. Cannot numerically convert a string column.");

    auto& dataTable = _getDataTablePtr();
    RUNTIME_EX_ASSERT(
        dataTable != nullptr,
        std::string(*this) + ": A data table is not referenced by render property \"" +
            _getRndrPropName() + "\". Cannot numerically convert a string column.");

    auto sqlDataTable = dynamic_cast<BaseQueryDataTableSQLJSON*>(dataTable.get());
    RUNTIME_EX_ASSERT(
        sqlDataTable != nullptr,
        std::string(*this) + ": The data table referenced by render property \"" +
            _getRndrPropName() +
            "\" is not an sql data table. Cannot numerically convert a string column");

    const auto& tableInfo = sqlDataTable->getAllTableInfoRef();
    RUNTIME_EX_ASSERT(tableInfo.size() > 0,
                      std::string(*this) +
                          "The sql data table referenced by render property \"" +
                          _getRndrPropName() +
                          "\" is not properly initialized. It is either missing a "
                          "\"dbTableName\" property or the "
                          "query wasn't executed. Cannot numerically "
                          "convert a string column");

    std::string colName = _getDataColumnName();
    RUNTIME_EX_ASSERT(colName.length() != 0,
                      std::string(*this) + ": The render property \"" +
                          _getRndrPropName() +
                          "\" is missing a column name to reference in the data. Cannot "
                          "numerically convert a string column.");

    QueryDataLayoutShPtr queryDataLayoutPtr = sqlDataTable->getVboQueryDataLayout();
    // TODO(croot): check whether the colName exists in the layout
    if (!queryDataLayoutPtr || !queryDataLayoutPtr->hasAttribute(colName)) {
      queryDataLayoutPtr = sqlDataTable->getSsboQueryDataLayout();
      if (!queryDataLayoutPtr) {
        // We can run into a scenario where there still exists a referenced data ptr, but
        // that data ptr has nothing in it. We handle that case by just returning here,
        // but this scale ref should/will not do anything in the future (like init a
        // shader or bind uniforms) We can reach here and ultimately not render thanks to
        // a scale update in QueryRenderer::_initFromJSON
        return;
      }

      RUNTIME_EX_ASSERT(
          queryDataLayoutPtr->hasAttribute(colName),
          "The vega data \"" +
              RapidJSONUtils::getPointerPath(sqlDataTable->getJsonPathRef()) +
              " does not have a layout that contains the attribute \"" + colName + "\"");
    }

    if (domainData) {
      auto& vec = domainData->getVectorDataRef();
      _coercedDomainData =
          std::make_shared<ScaleDomainRangeData<DomainType>>(nullptr,
                                                             _ctx,
                                                             true,
                                                             domainData->getName(),
                                                             _coercedDomainDataType,
                                                             vec.size(),
                                                             domainData->useString());

      // get data from the executor
      std::vector<DomainType>& coercedVec = _coercedDomainData->getVectorDataRef();
      auto stringIds = executor->getStringIds(colName,
                                              vec,
                                              queryDataLayoutPtr.get(),
                                              sqlDataTable->getResultRows(),
                                              sqlDataTable->getRowSetMemoryOwner(),
                                              true);
      CHECK(vec.size() == stringIds.size() && vec.size() == coercedVec.size());
      for (size_t i = 0; i < stringIds.size(); ++i) {
        coercedVec[i] = static_cast<DomainType>(stringIds[i]);
      }
    }

    if (pctAccumData) {
      CHECK(pctAccumData->getType() == QueryDataType::STRING);
      const auto newType = TypeToQueryDataTypeSelector<DomainType>::getQueryDataType();
      auto stringIds = executor->getStringIds(colName,
                                              {pctAccumData->getStringVal()},
                                              queryDataLayoutPtr.get(),
                                              sqlDataTable->getResultRows(),
                                              sqlDataTable->getRowSetMemoryOwner());
      pctAccumData->set(newType, static_cast<DomainType>(stringIds[0]));
    }
  }

  void _sort(bool domainUpdated, bool rangeUpdated) {
    _verifyScalePointer();

    bool hasDomain = (domainUpdated && _coercedDomainData != nullptr);
    bool hasRange = (rangeUpdated && _coercedRangeData != nullptr);

    // force a copy of both the domain and range to sort
    _updateDomainRange(!hasDomain, !hasRange, false, true);

    // TODO(croot): somehow do a sort in place? Not sure how to do this without
    // creating an iterator class on the ScaleRef objects (which might be nice
    // to do in the future). So, for now, I'm just copying all the domain/range
    // data as pairs into a vector, sorting that vector based on the domain, and
    // placing the results back. Very hacky, but since domains/ranges should on the
    // whole be small, this shouldn't be a big bottle neck.

    // TODO(croot): Possible bug -- the size of the domains/ranges don't have to
    // be equal. You can have more domains than ranges and vice-versa. So we need
    // to sort by the smaller of the two and leave the hanging items alone.

    std::vector<DomainType>& domainVec = _coercedDomainData->getVectorDataRef();
    std::vector<RangeType>& rangeVec = _coercedRangeData->getVectorDataRef();

    int numDomains = domainVec.size();
    int numRanges = rangeVec.size();

    if (numRanges < numDomains) {
      // NOTE: this is a bug as the range colors don't follow along with the domains.
      // The problem is this - _sort() is currently only called when the domain of a
      // scale is driven by a string-encoded dict column, which requires a sort since
      // the GLSL shader used needs the domain in ascending order to do a binary
      // search through the domain values.
      // There is no concept of a hash-table (or map) inherent in GLSL so a
      // binary search is used for O(log n) speed. This means the domain needs
      // to be sorted. But in this case the range values don't follow along.
      // That was decided because usually when the user has more domain values than
      // range values, the intent is to use a subset of colors, but that the color
      // chosen for each category can be random. So not sorting here.
      //
      // NOTE: as of 9/7/17 the shader is not just doing a linear search.
      // It tends to be slightly faster at smaller number of domains and
      // solves this problem so that it works appropriately.
      // We're keeping the _sort function around for possible future use
      // but it is as of now unused.
      std::sort(domainVec.begin(), domainVec.end());
    } else {
      std::vector<std::pair<DomainType, RangeType>> sortVec(numDomains);
      for (int i = 0; i < numDomains; ++i) {
        sortVec[i] = std::make_pair(domainVec[i], rangeVec[i]);
      }

      std::sort(
          sortVec.begin(),
          sortVec.end(),
          [](const std::pair<DomainType, RangeType>& a,
             const std::pair<DomainType, RangeType>& b) { return a.first < b.first; });

      for (int i = 0; i < numDomains; ++i) {
        domainVec[i] = sortVec[i].first;
        rangeVec[i] = sortVec[i].second;
      }
    }

    _sorted = true;
  }
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_SCALES_SCALEREF_H_
