#ifndef QUERYRENDERER_SCALES_SCALE_H_
#define QUERYRENDERER_SCALES_SCALE_H_

#include "../Data/Types.h"
#include "../Types.h"
#include "ScaleDomainRangeData.h"
#include "Types.h"

#include "../PerGpuData.h"

#include <Rendering/Renderer/GL/Resources/GLShader.h>
#include <Rendering/Renderer/GL/Resources/Types.h>
#include <Rendering/Renderer/GL/TypeGL.h>

#include <Rendering/ShaderCompiler/Library.h>

#include <cmath>
#include <string>
#include <vector>

#include "rapidjson/document.h"
#include "rapidjson/pointer.h"

#include <boost/algorithm/string/join.hpp>
#include <boost/algorithm/string/regex.hpp>
#include <boost/algorithm/string/replace.hpp>
#include <boost/any.hpp>

#include <cerrno>
#include <cfenv>

namespace QueryRenderer {

ScaleInterpType getScaleInterpTypeFromJSONObj(const rapidjson::Value& obj);

struct RenderAccumStats;

class BaseScale : public JSONRefObject {
 public:
  static const size_t maxAccumTextures;
  static size_t convertNumAccumValsToNumAccumTextures(const size_t numAccumVals,
                                                      const AccumulatorType accumType);
  static size_t convertNumAccumTexturesToNumAccumVals(const size_t numAccumTxts,
                                                      const AccumulatorType accumType);
  static ::Rendering::GL::TypeGLShPtr getPctAccumulatorTypeGL(
      BaseScale* scalePtr,
      const std::unique_ptr<AnyDataType>& pctCatValPtr);
  static void updatePctAccumulatorShaderSrc(
      std::string& shaderCode,
      BaseScale* scalePtr,
      const std::unique_ptr<AnyDataType>& pctCatValPtr,
      const std::unique_ptr<AnyDataType>& pctMarginValPtr);
  static void bindPctAccumulatorUniforms(
      ::Rendering::GL::Resources::GLShader* activeShader,
      BaseScale* scalePtr,
      const std::string& extraSuffix,
      const std::unique_ptr<AnyDataType>& pctCatValPtr,
      const std::unique_ptr<AnyDataType>& pctMarginValPtr);

  enum class ScaleShaderType { QUANTITATIVE = 0, ORDINAL, QUANTIZE, THRESHOLD };

  BaseScale(const rapidjson::Value& obj,
            const rapidjson::Pointer& objPath,
            const QueryRendererContextShPtr& ctx,
            const std::string& name = "",
            const ScaleType type = ScaleType::UNDEFINED,
            const bool allowsAccumulator = false,
            const uint8_t accumTypeMask = static_cast<uint8_t>(AccumulatorType::ALL));

  virtual ~BaseScale();

  ScaleType getType() { return _type; }
  AccumulatorType getAccumulatorType() const { return _accumType; }
  bool hasAccumulator() const { return _accumType != AccumulatorType::UNDEFINED; }
  int getNumAccumulatorValues() const { return _numAccumulatorVals; }
  size_t getNumAccumulatorTextures() const {
    return convertNumAccumValsToNumAccumTextures(_numAccumulatorVals, _accumType);
  }

  virtual QueryDataType getDomainDataType() const = 0;
  virtual QueryDataType getRangeDataType() const = 0;
  virtual ::Rendering::Colors::ColorType getRangeColorType() const = 0;
  QueryDataType getPrimaryDomainDataType() const {
    if (_accumType == AccumulatorType::PCT && _pctCatValPtr) {
      return _pctCatValPtr->getType();
    }
    return getDomainDataType();
  }

  const ::Rendering::GL::TypeGLShPtr& getDomainTypeGL();
  const ::Rendering::GL::TypeGLShPtr& getRangeTypeGL();

  bool hasDataRef() const;
  const std::unordered_set<QueryDataTableShPtr> getDataRefs() const;

  std::string getScaleGLSLFuncName(const std::string& extraSuffix = "",
                                   const bool ignoreAccumulator = false);
  std::string getAccumulator1stPassFragSrc() const;

  virtual std::string getGLSLCode(const std::string& extraSuffix = "",
                                  const bool ignoreDomain = false,
                                  const bool ignoreRange = false,
                                  const bool ignoreAccumAttrs = false,
                                  const bool ignoreAccum = false) = 0;

  std::string getDomainGLSLTypeName(const std::string& extraSuffix = "") {
    return "domainType_" + _name + extraSuffix;
  }
  std::string getRangeGLSLTypeName(const std::string& extraSuffix = "") {
    return "rangeType_" + _name + extraSuffix;
  }

  std::string getDomainGLSLUniformName() { return "uDomains_" + _name; }
  std::string getRangeGLSLUniformName() { return "uRanges_" + _name; }

  virtual void bindUniformsToRenderer(
      ::Rendering::GL::Resources::GLShader* activeShader,
      std::unordered_map<std::string, std::string>& subroutineMap,
      const std::string& extraSuffix = "",
      bool ignoreDomain = false,
      bool ignoreRange = false,
      bool ignoreAccumAttrs = false,
      bool ignoreAccum = false) = 0;

  virtual const BaseScaleDomainRangeData* getDomainData(
      const bool getOrig = false) const = 0;
  virtual const BaseScaleDomainRangeData* getRangeData(
      const bool getOrig = false) const = 0;
  BaseScaleDomainRangeData* getDomainData(const bool getOrig = false) {
    return const_cast<BaseScaleDomainRangeData*>(
        static_cast<const BaseScale&>(*this).getDomainData(getOrig));
  }
  BaseScaleDomainRangeData* getRangeData(const bool getOrig = false) {
    return const_cast<BaseScaleDomainRangeData*>(
        static_cast<const BaseScale&>(*this).getRangeData(getOrig));
  }

  std::string getPctAccumCategoryUniformName() const { return "uPctVal_" + _name; }
  std::string getPctAccumMarginUniformName() const { return "uPctMargin_" + _name; }
  ::Rendering::GL::TypeGLShPtr getPctAccumTypeGL() {
    return getPctAccumulatorTypeGL(this, _pctCatValPtr);
  }
  const std::unique_ptr<AnyDataType>& getPctAccumCategoryVal() const {
    return _pctCatValPtr;
  }
  const std::unique_ptr<AnyDataType>& getPctAccumMargin() const {
    return _pctMarginValPtr;
  }

  virtual bool updateFromJSONObj(const rapidjson::Value& obj,
                                 const rapidjson::Pointer& objPath) = 0;

  virtual bool hasPropertiesChanged() const { return false; }
  bool hasDomainChangedInSize() const { return _domainSizeChanged; }
  bool hasDomainValsChanged() const { return _domainValsChanged; }
  bool hasDomainDataChanged() const { return _domainSizeChanged || _domainValsChanged; }
  bool hasRangeChangedInSize() const { return _rangeSizeChanged; }
  bool hasRangeValsChanged() const { return _rangeValsChanged; }
  bool hasRangeDataChanged() const { return _rangeSizeChanged || _rangeValsChanged; }
  bool hasAccumulatorTypeChanged() const { return _accumTypeChanged; }
  bool hasNumAccumulatorTexturesChanged() const { return _numAccumulatorTxtsChanged; }
  bool hasPctAccumChanged() const { return _pctAccumChanged; }

  bool isMarkedForDeletion() const { return _markedForDeletion; }

  virtual std::pair<QueryDataType, std::unordered_map<std::string, boost::any>>
  getDomainTypeUniforms(const std::string& extraSuffix,
                        const ScaleDomainRangeData<int>* domainOverride) const = 0;

  virtual std::pair<QueryDataType, std::unordered_map<std::string, boost::any>>
  getDomainTypeUniforms(
      const std::string& extraSuffix,
      const ScaleDomainRangeData<unsigned int>* domainOverride) const = 0;

  virtual std::pair<QueryDataType, std::unordered_map<std::string, boost::any>>
  getDomainTypeUniforms(const std::string& extraSuffix,
                        const ScaleDomainRangeData<float>* domainOverride) const = 0;

  virtual std::pair<QueryDataType, std::unordered_map<std::string, boost::any>>
  getDomainTypeUniforms(const std::string& extraSuffix,
                        const ScaleDomainRangeData<double>* domainOverride) const = 0;

  virtual std::pair<QueryDataType, std::unordered_map<std::string, boost::any>>
  getDomainTypeUniforms(const std::string& extraSuffix,
                        const ScaleDomainRangeData<int64_t>* domainOverride) const = 0;

  virtual std::pair<QueryDataType, std::unordered_map<std::string, boost::any>>
  getDomainTypeUniforms(const std::string& extraSuffix,
                        const ScaleDomainRangeData<uint64_t>* domainOverride) const = 0;

  virtual std::pair<QueryDataType, std::unordered_map<std::string, boost::any>>
  getDomainTypeUniforms(const std::string& extraSuffix) const = 0;
  virtual std::pair<QueryDataType, std::unordered_map<std::string, boost::any>>
  getRangeTypeUniforms(const std::string& extraSuffix) const = 0;

  virtual operator std::string() const = 0;

  void accumulationPreRender(const GpuId& gpuId);
  void accumulationPostRender(const GpuId& gpuId);
  void renderAccumulation(
      ::Rendering::GL::GLRenderer* glRenderer,
      const GpuId& gpuId,
      const ::Rendering::GL::Resources::GLTexture2dArrayShPtr& compTxArrayPtr = nullptr);

  const std::vector<::Rendering::GL::Resources::GLTexture2dShPtr>&
  getAccumulatorTextureArrayRef(const GpuId& gpuId);

  virtual void bindAccumulatorColors(::Rendering::GL::Resources::GLShaderShPtr& shaderPtr,
                                     const std::string& attrName,
                                     bool checkFullSize = true);

 protected:
  ScaleType _type;

  // TODO(croot): somehow consolidate all the types and use typeid() or the like
  // to handle type-ness.
  ::Rendering::GL::TypeGLShPtr _domainTypeGL;
  bool _domainSizeChanged;
  bool _domainValsChanged;

  ::Rendering::GL::TypeGLShPtr _rangeTypeGL;
  bool _rangeSizeChanged;
  bool _rangeValsChanged;

  QueryRendererContextShPtr _ctx;

  bool _allowsAccumulator;

  std::string _printInfo() const;

  bool _updateAccumulatorFromJSONObj(const rapidjson::Value& obj,
                                     const rapidjson::Pointer& objPath);
  void _setNumAccumulatorVals(const int numAccumulatorVals,
                              const AccumulatorType prevAccumType);
  void _bindUniformsToRenderer(
      ::Rendering::GL::Resources::GLShader* activeShader,
      std::unordered_map<std::string, std::string>& subroutineMap,
      const std::string& extraSuffix,
      const bool ignoreAccumAttrs,
      const bool ignoreAccum);

  bool hasNumAccumulatorValsChanged() const { return _numAccumulatorValsChanged; }

  struct OverrideData {
    ScaleDomainRangeDataShPtr dataPtr;
    QueryDataTableSqlShPtr dataTablePtr;

    void reset() {
      dataPtr = nullptr;
      dataTablePtr = nullptr;
    }
  };

  OverrideData _domainOverrideData;
  ScaleDomainRangeDataShPtr _rangeOverrideData;

  void _updateState(const rapidjson::Pointer& objPath, const bool updated) {
    _jsonPath = objPath;
  }

  virtual void _evalToJSONInternal(
      rapidjson::Writer<rapidjson::StringBuffer>& writer) const;

 private:
  struct PerGpuData : BasePerGpuData {
    std::vector<::Rendering::GL::Resources::GLTexture2dShPtr> accumulatorTexPtrArray;

    ::Rendering::GL::Resources::GLShaderShPtr accumulator2ndPassShaderPtr;
    ::Rendering::GL::Resources::GLVertexBufferShPtr rectvbo;
    ::Rendering::GL::Resources::GLVertexArrayShPtr vao;

    PerGpuData() : BasePerGpuData() {}
    explicit PerGpuData(
        const RootPerGpuDataShPtr& rootData,
        const ::Rendering::GL::Resources::GLShaderShPtr& accumulator2ndPassShaderPtr =
            nullptr,
        const ::Rendering::GL::Resources::GLVertexBufferShPtr& rectvbo = nullptr,
        const ::Rendering::GL::Resources::GLVertexArrayShPtr& vao = nullptr)
        : BasePerGpuData(rootData)
        , accumulator2ndPassShaderPtr(accumulator2ndPassShaderPtr)
        , rectvbo(rectvbo)
        , vao(vao) {}
    explicit PerGpuData(
        const BasePerGpuData& data,
        const ::Rendering::GL::Resources::GLShaderShPtr& accumulator2ndPassShaderPtr =
            nullptr,
        const ::Rendering::GL::Resources::GLVertexBufferShPtr& rectvbo = nullptr,
        const ::Rendering::GL::Resources::GLVertexArrayShPtr& vao = nullptr)
        : BasePerGpuData(data)
        , accumulator2ndPassShaderPtr(accumulator2ndPassShaderPtr)
        , rectvbo(rectvbo)
        , vao(vao) {}

    ~PerGpuData() {
      // need to make active to properly delete gpu resources
      ::Rendering::Renderer::ContextGuard ctx_guard(getRendererShPtr().get(), false);
    }
  };
  typedef std::map<GpuId, PerGpuData> PerGpuDataMap;

  PerGpuDataMap _perGpuData;
  AccumulatorType _accumType;
  bool _accumTypeChanged;
  int16_t _accumTypeMask;

  int _numAccumulatorVals;
  bool _numAccumulatorValsChanged;
  bool _numAccumulatorTxtsChanged;

  uint8_t _numMinStdDev;
  uint32_t _minDensity;
  bool _findMinDensity;

  uint8_t _numMaxStdDev;
  uint32_t _maxDensity;
  bool _findMaxDensity;
  bool _findStdDev;
  std::unique_ptr<RenderAccumStats> _accumStats;

  std::unique_ptr<AnyDataType> _pctCatValPtr;
  std::unique_ptr<AnyDataType> _pctMarginValPtr;
  bool _pctAccumChanged;

  // using this bool to determine whether the gpu resources for an accumulator
  // scale were just built in the current render configuration update.
  // _initGpuResources() can be called from 2 locations, in BaseScaleRef and
  // QueryRendererContext classes. The former builds the gpu resources because
  // we know at that point whether a scale is used by a mark or not - we don't
  // want to build the resources if the scale isn't used by a mark anywhere.
  // QueryRendererContext updates the gpu resources (rebuilds shaders or
  // resizes). _justBuilt is a flag used solely for saying whether the
  // resources were build in the same update loop to prevent possible
  // duplication of effort.
  bool _justBuilt;
  bool _markedForDeletion;

  void _initGpuResources(QueryRendererContext* ctx, bool initializing);
  void _postJSONUpdate();

  ::Rendering::GL::Resources::GLShaderShPtr _buildAccumulatorShader(
      ::Rendering::GL::GLResourceManagerShPtr& rsrcMgr,
      size_t numTextures);

  void _setDomainOverride(const ScaleDomainRangeDataShPtr& domainOverridePtr,
                          const QueryDataTableSqlShPtr& domainOverrideTablePtr);
  void _setRangeOverride(const ScaleDomainRangeDataShPtr& rangeOverridePtr);
  bool _hasDomainOverride() const;
  bool _hasRangeOverride() const;
  std::string _getDomainOverrideTableName() const;

  void _clearResources();
  virtual void _markForDeletion() {
    auto domainPtr = getDomainData();
    if (domainPtr) {
      domainPtr->_markForDeletion();
    }
    auto rangePtr = getRangeData();
    if (rangePtr) {
      rangePtr->_markForDeletion();
    }
    _markedForDeletion = true;
  }

  virtual void validateDomainRangeSizes() {
    // no-op
  }

  void setDomainSizeChanged() { _domainSizeChanged = true; }
  void setDomainValsChanged() { _domainValsChanged = true; }
  void setRangeSizeChanged() { _rangeSizeChanged = true; }
  void setRangeValsChanged() { _rangeValsChanged = true; }

  friend class QueryRenderer;
  friend class QueryRendererContext;
  friend class BaseScaleRef;
  friend class DistributedRenderBufferCompositor;
  friend class BaseScaleDomainRangeData;
};

template <typename DomainType, typename RangeType>
class Scale : public BaseScale {
 public:
  Scale(const rapidjson::Value& obj,
        const rapidjson::Pointer& objPath,
        const QueryRendererContextShPtr& ctx,
        const QueryDataType domainDataType,
        const QueryDataType rangeDataType,
        const std::string& name = "",
        ScaleType type = ScaleType::UNDEFINED,
        bool allowsAccumulator = false,
        uint8_t accumTypeMask = static_cast<uint8_t>(AccumulatorType::ALL))
      : BaseScale(obj, objPath, ctx, name, type, allowsAccumulator, accumTypeMask)
      , _domainPtr(this, ctx, true, "domain", domainDataType, false)
      , _rangePtr(this, ctx, false, "range", rangeDataType, true)
      , _nullVal()
      , _useNullVal(false) {
    _initGLTypes();
  }

  virtual ~Scale() {}

  const BaseScaleDomainRangeData* getDomainData(const bool getOrig = false) const {
    if (!getOrig && _domainOverrideData.dataPtr) {
      return _domainOverrideData.dataPtr.get();
    }
    return &_domainPtr;
  };

  const BaseScaleDomainRangeData* getRangeData(const bool getOrig = false) const {
    if (!getOrig && _rangeOverrideData) {
      return _rangeOverrideData.get();
    }
    return &_rangePtr;
  };

  QueryDataType getDomainDataType() const final { return _domainPtr.getType(); }

  QueryDataType getRangeDataType() const final { return _rangePtr.getType(); }

  ::Rendering::Colors::ColorType getRangeColorType() const final {
    return _getRangeColorTypeInternal();
  }

  virtual std::pair<QueryDataType, std::unordered_map<std::string, boost::any>>
  getDomainTypeUniforms(const std::string& extraSuffix,
                        const ScaleDomainRangeData<int>* domainOverride) const {
    return _getDomainTypeUniforms<int>(extraSuffix, domainOverride);
  }

  virtual std::pair<QueryDataType, std::unordered_map<std::string, boost::any>>
  getDomainTypeUniforms(const std::string& extraSuffix,
                        const ScaleDomainRangeData<unsigned int>* domainOverride) const {
    return _getDomainTypeUniforms<unsigned int>(extraSuffix, domainOverride);
  }

  virtual std::pair<QueryDataType, std::unordered_map<std::string, boost::any>>
  getDomainTypeUniforms(const std::string& extraSuffix,
                        const ScaleDomainRangeData<float>* domainOverride) const {
    return _getDomainTypeUniforms<float>(extraSuffix, domainOverride);
  }

  virtual std::pair<QueryDataType, std::unordered_map<std::string, boost::any>>
  getDomainTypeUniforms(const std::string& extraSuffix,
                        const ScaleDomainRangeData<double>* domainOverride) const {
    return _getDomainTypeUniforms<double>(extraSuffix, domainOverride);
  }

  virtual std::pair<QueryDataType, std::unordered_map<std::string, boost::any>>
  getDomainTypeUniforms(const std::string& extraSuffix,
                        const ScaleDomainRangeData<int64_t>* domainOverride) const {
    return _getDomainTypeUniforms<int64_t>(extraSuffix, domainOverride);
  }

  virtual std::pair<QueryDataType, std::unordered_map<std::string, boost::any>>
  getDomainTypeUniforms(const std::string& extraSuffix,
                        const ScaleDomainRangeData<uint64_t>* domainOverride) const {
    return _getDomainTypeUniforms<uint64_t>(extraSuffix, domainOverride);
  }

  virtual std::pair<QueryDataType, std::unordered_map<std::string, boost::any>>
  getDomainTypeUniforms(const std::string& extraSuffix) const {
    auto overridePtr = _domainOverrideData.dataPtr;
    if (overridePtr) {
      auto uintDomain =
          std::dynamic_pointer_cast<ScaleDomainRangeData<unsigned int>>(overridePtr);
      if (uintDomain) {
        return _getDomainTypeUniforms<unsigned int>(extraSuffix, uintDomain.get());
      }
      auto intDomain = std::dynamic_pointer_cast<ScaleDomainRangeData<int>>(overridePtr);
      if (intDomain) {
        return _getDomainTypeUniforms<int>(extraSuffix, intDomain.get());
      }
      auto floatDomain =
          std::dynamic_pointer_cast<ScaleDomainRangeData<float>>(overridePtr);
      if (floatDomain) {
        return _getDomainTypeUniforms<float>(extraSuffix, floatDomain.get());
      }
      auto doubleDomain =
          std::dynamic_pointer_cast<ScaleDomainRangeData<double>>(overridePtr);
      if (doubleDomain) {
        return _getDomainTypeUniforms<double>(extraSuffix, doubleDomain.get());
      }
      auto stringDomain =
          std::dynamic_pointer_cast<ScaleDomainRangeData<std::string>>(overridePtr);
      if (stringDomain) {
        return _getDomainTypeUniforms<std::string>(extraSuffix, stringDomain.get());
      }
      auto colorRGBADomain =
          std::dynamic_pointer_cast<ScaleDomainRangeData<::Rendering::Colors::ColorRGBA>>(
              overridePtr);
      if (colorRGBADomain) {
        return _getDomainTypeUniforms<::Rendering::Colors::ColorRGBA>(
            extraSuffix, colorRGBADomain.get());
      }
      auto colorHSLDomain =
          std::dynamic_pointer_cast<ScaleDomainRangeData<::Rendering::Colors::ColorHSL>>(
              overridePtr);
      if (colorHSLDomain) {
        return _getDomainTypeUniforms<::Rendering::Colors::ColorHSL>(
            extraSuffix, colorHSLDomain.get());
      }
      auto colorLABDomain =
          std::dynamic_pointer_cast<ScaleDomainRangeData<::Rendering::Colors::ColorLAB>>(
              overridePtr);
      if (colorLABDomain) {
        return _getDomainTypeUniforms<::Rendering::Colors::ColorLAB>(
            extraSuffix, colorLABDomain.get());
      }
      auto colorHCLDomain =
          std::dynamic_pointer_cast<ScaleDomainRangeData<::Rendering::Colors::ColorHCL>>(
              overridePtr);
      if (colorHCLDomain) {
        return _getDomainTypeUniforms<::Rendering::Colors::ColorHCL>(
            extraSuffix, colorHCLDomain.get());
      }

      THROW_RUNTIME_EX("Override domain type not supported.");
    }

    return _getDomainTypeUniforms<DomainType>(extraSuffix, &_domainPtr);
  }

  virtual std::pair<QueryDataType, std::unordered_map<std::string, boost::any>>
  getRangeTypeUniforms(const std::string& extraSuffix) const {
    std::pair<QueryDataType, std::unordered_map<std::string, boost::any>> rtn(
        _rangePtr.getType(), std::unordered_map<std::string, boost::any>());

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
          _domainOverrideData.dataPtr->size() == _domainPtr.size());
    RUNTIME_EX_ASSERT(_domainPtr.size() > 0 && _rangePtr.size() > 0,
                      std::string(*this) + " getGLSLCode(): domain/range of scale \"" +
                          _name + "\" has no value.");

    bool hasAccum = (ignoreAccum ? false : hasAccumulator());
    bool hasPctAccum = hasAccum && getAccumulatorType() == AccumulatorType::PCT;

    std::string shaderCode;
    if (hasPctAccum) {
      shaderCode =
          _ctx->getShaderLibrary()->get("Scales/accumulatorScalePct_1stPass.vert");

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
          shaderCode =
              _ctx->getShaderLibrary()->get("Scales/quantitativeScaleTemplate.vert");
          break;
        case ScaleShaderType::ORDINAL:
          shaderCode = _ctx->getShaderLibrary()->get("Scales/ordinalScaleTemplate.vert");
          break;
        case ScaleShaderType::QUANTIZE:
          shaderCode = _ctx->getShaderLibrary()->get("Scales/quantizeScaleTemplate.vert");
          break;
        case ScaleShaderType::THRESHOLD:
          shaderCode =
              _ctx->getShaderLibrary()->get("Scales/thresholdScaleTemplate.vert");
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

      ss << _domainPtr.size();
      boost::replace_first(shaderCode, "<numDomains>", ss.str());

      ss.str("");
      ss << _rangePtr.size();
      boost::replace_first(shaderCode, "<numRanges>", ss.str());
      boost::replace_all(shaderCode, "<doAccum>", std::to_string(hasAccum));
    }

    boost::replace_all(shaderCode, "<name>", _name + extraSuffix);

    shaderCode += '\n';

    return shaderCode;
  }

  std::pair<bool, bool> _updateFromJSONObj(
      const rapidjson::Value& obj,
      const rapidjson::Pointer& objPath,
      std::function<void(const DomainType&)> domainValidateFunc = nullptr,
      std::function<void(const RangeType&)> rangeValidateFunc = nullptr) {
    bool domainRangeUpdated = false;
    bool cacheUpdated = false;

    if (!_ctx->isJSONCacheUpToDate(_jsonPath, obj)) {
      cacheUpdated = true;
      RUNTIME_EX_ASSERT(
          obj.IsObject(),
          RapidJSONUtils::getJsonParseErrorStr(
              _ctx->getUserWidgetIds(), obj, "scale items must be objects."));

      _domainPtr.initializeFromJSONObj(obj,
                                       objPath,
                                       _type,
                                       _domainSizeChanged,
                                       _domainValsChanged,
                                       domainValidateFunc);
      _rangePtr.initializeFromJSONObj(
          obj, objPath, _type, _rangeSizeChanged, _rangeValsChanged, rangeValidateFunc);

      domainRangeUpdated = hasDomainDataChanged() || hasRangeDataChanged();

      if (hasDomainDataChanged()) {
        _domainOverrideData.reset();
      }

      if (hasRangeDataChanged()) {
        _rangeOverrideData.reset();
      }

      // TODO(croot): expose "nullValue" as a constant somewhere;
      std::string nullstr = "nullValue";
      rapidjson::Value::ConstMemberIterator mitr;

      if ((mitr = obj.FindMember(nullstr.c_str())) != obj.MemberEnd()) {
        QueryDataType itemType = RapidJSONUtils::getDataTypeFromJSONObj(mitr->value);

        RUNTIME_EX_ASSERT(areTypesCompatible(_rangePtr.getType(), itemType),
                          RapidJSONUtils::getJsonParseErrorStr(
                              this->_ctx->getUserWidgetIds(),
                              mitr->value,
                              "the scale \"" + this->_name + "\" has a range of type " +
                                  to_string(_rangePtr.getType()) +
                                  " which is not compatible with a \"" + nullstr +
                                  "\" of type " + to_string(itemType) + "."));

        _nullVal = this->_rangePtr.getDataValueFromJSONObj(mitr->value);
        _useNullVal = true;
      } else {
        // set an undefined default
        _nullVal = RangeType();
        _useNullVal = false;
      }

      if (_allowsAccumulator) {
        bool accumUpdated = _updateAccumulatorFromJSONObj(obj, objPath);

        domainRangeUpdated = domainRangeUpdated || accumUpdated;

        QueryDataType dtype = getDomainDataType();
        RUNTIME_EX_ASSERT(
            getAccumulatorType() != AccumulatorType::DENSITY ||
                dtype == QueryDataType::FLOAT || dtype == QueryDataType::DOUBLE,
            RapidJSONUtils::getJsonParseErrorStr(
                _ctx->getUserWidgetIds(),
                obj,
                "density accumulator scales must have floats/doubles as its domain "
                "values which are used as percentages of the final accumulation "
                "counts."));
      }
    } else if (_jsonPath != objPath) {
      _domainSizeChanged = _domainValsChanged = _rangeSizeChanged = _rangeValsChanged =
          false;
      _domainPtr.updateJSONPath(objPath, false);
      _rangePtr.updateJSONPath(objPath, false);
    }

    return std::make_pair(domainRangeUpdated, cacheUpdated);
  }

  void _bindUniformsToRenderer(
      ::Rendering::GL::Resources::GLShader* activeShader,
      std::unordered_map<std::string, std::string>& subroutineMap,
      const std::string& extraSuffix,
      const bool ignoreDomain,
      const bool ignoreRange,
      const bool ignoreAccumAttrs,
      const bool ignoreAccum,
      const bool ignoreNull = false,
      std::function<DomainType(const DomainType&)> domainValConvert = nullptr) {
    const bool isPctAccum = getAccumulatorType() == AccumulatorType::PCT;
    if (!ignoreDomain && (!isPctAccum || ignoreAccum == isPctAccum)) {
      auto overridePtr = _domainOverrideData.dataPtr;
      if (overridePtr) {
        // NOTE: an overridePtr should only be set when strings are used in the domain and
        // accumulation rendering is activated.
        // So there's no need to do any value conversion
        CHECK(!domainValConvert);
        auto uintDomain =
            std::dynamic_pointer_cast<ScaleDomainRangeData<unsigned int>>(overridePtr);
        if (uintDomain) {
          activeShader->setUniformAttribute(getDomainGLSLUniformName() + extraSuffix,
                                            uintDomain->getVectorDataRef());
          if (_useNullVal) {
            activeShader->setUniformAttribute(
                "nullDomainVal_" + this->_name + extraSuffix, uintDomain->getNullValue());
          }
        }
        auto intDomain =
            std::dynamic_pointer_cast<ScaleDomainRangeData<int>>(overridePtr);
        if (intDomain) {
          activeShader->setUniformAttribute(getDomainGLSLUniformName() + extraSuffix,
                                            intDomain->getVectorDataRef());
          if (_useNullVal) {
            activeShader->setUniformAttribute(
                "nullDomainVal_" + this->_name + extraSuffix, intDomain->getNullValue());
          }
        }
        auto floatDomain =
            std::dynamic_pointer_cast<ScaleDomainRangeData<float>>(overridePtr);
        if (floatDomain) {
          activeShader->setUniformAttribute(getDomainGLSLUniformName() + extraSuffix,
                                            floatDomain->getVectorDataRef());
          if (_useNullVal) {
            activeShader->setUniformAttribute(
                "nullDomainVal_" + this->_name + extraSuffix,
                floatDomain->getNullValue());
          }
        }
        auto doubleDomain =
            std::dynamic_pointer_cast<ScaleDomainRangeData<double>>(overridePtr);
        if (doubleDomain) {
          activeShader->setUniformAttribute(getDomainGLSLUniformName() + extraSuffix,
                                            doubleDomain->getVectorDataRef());
          if (_useNullVal) {
            activeShader->setUniformAttribute(
                "nullDomainVal_" + this->_name + extraSuffix,
                doubleDomain->getNullValue());
          }
        }
        auto stringDomain =
            std::dynamic_pointer_cast<ScaleDomainRangeData<std::string>>(overridePtr);
        if (stringDomain) {
          activeShader->setUniformAttribute(getDomainGLSLUniformName() + extraSuffix,
                                            stringDomain->getVectorDataRef());
          if (_useNullVal) {
            activeShader->setUniformAttribute(
                "nullDomainVal_" + this->_name + extraSuffix,
                stringDomain->getNullValue());
          }
        }
        auto colorRGBADomain = std::dynamic_pointer_cast<
            ScaleDomainRangeData<::Rendering::Colors::ColorRGBA>>(overridePtr);
        if (colorRGBADomain) {
          activeShader->setUniformAttribute(getDomainGLSLUniformName() + extraSuffix,
                                            colorRGBADomain->getVectorDataRef());
          if (_useNullVal) {
            activeShader->setUniformAttribute(
                "nullDomainVal_" + this->_name + extraSuffix,
                colorRGBADomain->getNullValue());
          }
        }

        auto colorHSLDomain = std::dynamic_pointer_cast<
            ScaleDomainRangeData<::Rendering::Colors::ColorHSL>>(overridePtr);
        if (colorHSLDomain) {
          activeShader->setUniformAttribute(getDomainGLSLUniformName() + extraSuffix,
                                            colorHSLDomain->getVectorDataRef());
          if (_useNullVal) {
            activeShader->setUniformAttribute(
                "nullDomainVal_" + this->_name + extraSuffix,
                colorHSLDomain->getNullValue());
          }
        }

        auto colorLABDomain = std::dynamic_pointer_cast<
            ScaleDomainRangeData<::Rendering::Colors::ColorLAB>>(overridePtr);
        if (colorLABDomain) {
          activeShader->setUniformAttribute(getDomainGLSLUniformName() + extraSuffix,
                                            colorLABDomain->getVectorDataRef());
          if (_useNullVal) {
            activeShader->setUniformAttribute(
                "nullDomainVal_" + this->_name + extraSuffix,
                colorLABDomain->getNullValue());
          }
        }

        auto colorHCLDomain = std::dynamic_pointer_cast<
            ScaleDomainRangeData<::Rendering::Colors::ColorHCL>>(overridePtr);
        if (colorHCLDomain) {
          activeShader->setUniformAttribute(getDomainGLSLUniformName() + extraSuffix,
                                            colorHCLDomain->getVectorDataRef());
          if (_useNullVal) {
            activeShader->setUniformAttribute(
                "nullDomainVal_" + this->_name + extraSuffix,
                colorHCLDomain->getNullValue());
          }
        }

        THROW_RUNTIME_EX("Override domain type not supported.");
      } else {
        activeShader->setUniformAttribute(getDomainGLSLUniformName() + extraSuffix,
                                          _domainPtr.getVectorData(domainValConvert));

        if (_useNullVal) {
          activeShader->setUniformAttribute("nullDomainVal_" + this->_name + extraSuffix,
                                            _domainPtr.getNullValue());
        }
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
                                          _rangePtr.getVectorDataRef());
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

  virtual void _evalToJSONInternal(
      rapidjson::Writer<rapidjson::StringBuffer>& writer) const {
    BaseScale::_evalToJSONInternal(writer);
    if (_useNullVal) {
      // TODO(croot): expose "nullValue" as a constant somewhere;
      writer.Key("nullValue");
      RapidJSONUtils::writeValToJSON(writer, _nullVal);
    }
  }

  std::string _printInfo() const {
    return "<" + std::string(typeid(DomainType).name()) + ", " +
           std::string(typeid(RangeType).name()) + ">" + BaseScale::_printInfo();
  }

  ScaleDomainRangeData<DomainType> _domainPtr;
  ScaleDomainRangeData<RangeType> _rangePtr;
  RangeType _nullVal;
  bool _useNullVal;

 private:
  void _pushDomainItem(const rapidjson::Value& obj);
  void _pushRangeItem(const rapidjson::Value& obj);

  void _initGLTypes() {
    _domainTypeGL = _domainPtr.getTypeGL();
    _rangeTypeGL = _rangePtr.getTypeGL();
  }

  template <typename T>
  std::pair<QueryDataType, std::unordered_map<std::string, boost::any>>
  _getDomainTypeUniforms(const std::string& extraSuffix,
                         const ScaleDomainRangeData<T>* domainPtr) const {
    std::pair<QueryDataType, std::unordered_map<std::string, boost::any>> rtn(
        domainPtr->getType(), std::unordered_map<std::string, boost::any>());

    if (_useNullVal) {
      rtn.second.emplace("nullDomainVal_" + this->_name + extraSuffix,
                         domainPtr->getNullValue());
    }

    return rtn;
  }

  template <
      typename Q = RangeType,
      typename std::enable_if<::Rendering::Colors::is_color<Q>::value>::type* = nullptr>
  ::Rendering::Colors::ColorType _getRangeColorTypeInternal() const {
    return ::Rendering::Colors::getColorType<Q>();
  }

  template <typename Q = RangeType,
            typename std::enable_if<std::is_arithmetic<Q>::value>::type* = nullptr>
  ::Rendering::Colors::ColorType _getRangeColorTypeInternal() const {
    THROW_RUNTIME_EX(std::string(*this) + " The range values are not color types.");
  }
};

template <typename DomainType, typename RangeType>
class QuantitativeScale : public Scale<DomainType, RangeType> {
 public:
  QuantitativeScale(const rapidjson::Value& obj,
                    const rapidjson::Pointer& objPath,
                    const QueryRendererContextShPtr& ctx,
                    const QueryDataType domainDataType,
                    const QueryDataType rangeDataType,
                    const std::string& name,
                    const ScaleType scaleType,
                    const ScaleInterpType interpType = ScaleInterpType::UNDEFINED)
      : Scale<DomainType, RangeType>(obj,
                                     objPath,
                                     ctx,
                                     domainDataType,
                                     rangeDataType,
                                     name,
                                     scaleType,
                                     true,
                                     static_cast<uint8_t>(AccumulatorType::DENSITY) |
                                         static_cast<uint8_t>(AccumulatorType::PCT))
      , _useClamp(false)
      , _interpType(interpType) {}

  virtual ~QuantitativeScale() {}

  bool hasPropertiesChanged() const final { return hasClampChanged(); }
  bool hasClampChanged() const { return _clampChanged; }

  void _bindQuantitativeUniformsToRenderer(
      ::Rendering::GL::Resources::GLShader* activeShader,
      std::unordered_map<std::string, std::string>& subroutineMap,
      const std::string& extraSuffix,
      bool ignoreDomain,
      bool ignoreRange,
      const bool ignoreAccumAttrs,
      const bool ignoreAccum,
      std::function<DomainType(const DomainType&)> domainValConvert) {
    bool doAccum = false;
    if (!ignoreAccum && this->hasAccumulator()) {
      ignoreDomain = true;
      ignoreRange = true;
      doAccum = true;
    }
    this->_bindUniformsToRenderer(activeShader,
                                  subroutineMap,
                                  extraSuffix,
                                  ignoreDomain,
                                  ignoreRange,
                                  ignoreAccumAttrs,
                                  ignoreAccum,
                                  doAccum,
                                  domainValConvert);

    if (!doAccum) {
      // TODO(croot): cache these name bindings so we're not building up these strings
      // every time.

      std::string transformFunc;
      std::string interpFunc;
      switch (this->_type) {
        case ScaleType::LINEAR:
          transformFunc = "passThruTransform";
          break;
        case ScaleType::LOG:
          transformFunc = "logTransform";
          break;
        case ScaleType::POW:
          transformFunc = "powTransform";
          break;
        case ScaleType::SQRT:
          transformFunc = "sqrtTransform";
          break;
        default:
          THROW_RUNTIME_EX("ScaleType " + to_string(this->_type) +
                           " does not have a supported glsl transform func.");
      }

      switch (_interpType) {
        case ScaleInterpType::InterpolateHsl:
        case ScaleInterpType::InterpolateHcl:
          interpFunc = "colorInterpHslHcl";
          break;
        case ScaleInterpType::InterpolateHslLong:
        case ScaleInterpType::InterpolateHclLong:
          interpFunc = "colorInterpHslHclLong";
          break;
        default:
          interpFunc = "defaultInterp";
          break;
      }

      transformFunc += "_" + this->_name + extraSuffix;
      interpFunc += "_" + this->_name + extraSuffix;

      subroutineMap["quantTransform_" + this->_name + extraSuffix] = transformFunc;
      subroutineMap["quantInterp_" + this->_name + extraSuffix] = interpFunc;
    }
  }

  virtual void bindUniformsToRenderer(
      ::Rendering::GL::Resources::GLShader* activeShader,
      std::unordered_map<std::string, std::string>& subroutineMap,
      const std::string& extraSuffix = "",
      bool ignoreDomain = false,
      bool ignoreRange = false,
      bool ignoreAccumAttrs = false,
      bool ignoreAccum = false) {
    _bindQuantitativeUniformsToRenderer(activeShader,
                                        subroutineMap,
                                        extraSuffix,
                                        ignoreDomain,
                                        ignoreRange,
                                        ignoreAccumAttrs,
                                        ignoreAccum,
                                        nullptr);
  }

  std::string getGLSLCode(const std::string& extraSuffix = "",
                          const bool ignoreDomain = false,
                          const bool ignoreRange = false,
                          const bool ignoreAccumAttrs = false,
                          const bool ignoreAccum = false) final {
    std::string shaderCode = this->_getGLSLCode(extraSuffix,
                                                ignoreDomain,
                                                ignoreRange,
                                                ignoreAccumAttrs,
                                                ignoreAccum,
                                                BaseScale::ScaleShaderType::QUANTITATIVE);

    std::ostringstream ss;
    ss << _useClamp;
    boost::replace_all(shaderCode, "<useClamp>", ss.str());

    return shaderCode;
  }

  bool _updateQuantitativeFromJSONObj(
      const rapidjson::Value& obj,
      const rapidjson::Pointer& objPath,
      std::function<void(const DomainType&)> domainValidateFunc = nullptr) {
    bool drUpdated, cacheUpdated;
    const auto prevAccumType = this->getAccumulatorType();
    std::tie(drUpdated, cacheUpdated) =
        this->_updateFromJSONObj(obj, objPath, domainValidateFunc);

    if (drUpdated || cacheUpdated) {
      rapidjson::Value::ConstMemberIterator itr;

      // TODO(croot): move the "clamp" prop name into a const somewhere.
      std::string clampProp = "clamp";

      bool prevClamp = _useClamp;
      if ((itr = obj.FindMember("clamp")) != obj.MemberEnd()) {
        RUNTIME_EX_ASSERT(
            itr->value.IsBool(),
            RapidJSONUtils::getJsonParseErrorStr(
                this->_ctx->getUserWidgetIds(),
                obj,
                "the \"clamp\" property for linear scales must be a boolean."));

        _useClamp = itr->value.GetBool();
      } else {
        // TODO(croot): set a const default for _useClamp somewhere
        // Clamping by default makes sense for DENSITY accumulation.
        // TODO(croot): should that be a default for other types?
        _useClamp =
            (this->getAccumulatorType() == AccumulatorType::DENSITY ? true : false);
      }

      if (prevClamp != _useClamp) {
        _clampChanged = true;
      } else {
        _clampChanged = false;
      }

      auto interpType = getScaleInterpTypeFromJSONObj(obj);
      if (interpType != ScaleInterpType::UNDEFINED) {
        RUNTIME_EX_ASSERT(
            _validateInterpolator(interpType),
            RapidJSONUtils::getJsonParseErrorStr(
                this->_ctx->getUserWidgetIds(),
                obj,
                "the \"interpolator\" property has an invalid type " +
                    to_string(interpType) + ". " + to_string(this->_type) +
                    " scales with a range of type " +
                    to_string(this->getRangeDataType()) +
                    " only support the following interpolators: [" +
                    boost::algorithm::join(
                        getScaleInterpTypes(_getSupportedInterpolators()), ", ") +
                    "]"));
      }
      _interpType = interpType;
    }

    if (this->hasAccumulator()) {
      // null values will be accumulated separately, where appropriate
      this->_setNumAccumulatorVals(this->_rangePtr.size() + (this->_useNullVal ? 1 : 0),
                                   prevAccumType);
    }

    this->_updateState(objPath, cacheUpdated);

    return drUpdated;
  }

  virtual void _evalToJSONInternal(
      rapidjson::Writer<rapidjson::StringBuffer>& writer) const {
    Scale<DomainType, RangeType>::_evalToJSONInternal(writer);
    // TODO(croot): move the "clamp" prop name into a const somewhere.
    writer.Key("clamp");
    writer.Bool(_useClamp);
  }

 private:
  bool _useClamp;
  ScaleInterpType _interpType;
  bool _clampChanged;

  bool _validateInterpolator(const ScaleInterpType interpType) {
    auto interps = _getSupportedInterpolators();
    for (auto& interp : interps) {
      if (interp == interpType) {
        return true;
      }
    }
    return false;
  }

  template <typename Q = RangeType,
            typename std::enable_if<std::is_arithmetic<Q>::value>::type* = nullptr>
  std::vector<ScaleInterpType> _getSupportedInterpolators() const {
    return {};
  }

  template <typename Q = RangeType,
            typename std::enable_if<::Rendering::Colors::is_specific_color<
                Q,
                ::Rendering::Colors::ColorRGBA>::value>::type* = nullptr>
  std::vector<ScaleInterpType> _getSupportedInterpolators() const {
    return {ScaleInterpType::InterpolateRgb};
  }

  template <typename Q = RangeType,
            typename std::enable_if<::Rendering::Colors::is_specific_color<
                Q,
                ::Rendering::Colors::ColorHSL>::value>::type* = nullptr>
  std::vector<ScaleInterpType> _getSupportedInterpolators() const {
    return {ScaleInterpType::InterpolateHsl, ScaleInterpType::InterpolateHslLong};
  }

  template <typename Q = RangeType,
            typename std::enable_if<::Rendering::Colors::is_specific_color<
                Q,
                ::Rendering::Colors::ColorLAB>::value>::type* = nullptr>
  std::vector<ScaleInterpType> _getSupportedInterpolators() const {
    return {ScaleInterpType::InterpolateLab};
  }

  template <typename Q = RangeType,
            typename std::enable_if<::Rendering::Colors::is_specific_color<
                Q,
                ::Rendering::Colors::ColorHCL>::value>::type* = nullptr>
  std::vector<ScaleInterpType> _getSupportedInterpolators() const {
    return {ScaleInterpType::InterpolateHcl, ScaleInterpType::InterpolateHclLong};
  }

  void bindAccumulatorColors(::Rendering::GL::Resources::GLShaderShPtr& shaderPtr,
                             const std::string& attrName,
                             bool checkFullSize = true) final {
    RUNTIME_EX_ASSERT(
        this->_rangePtr.getType() == QueryDataType::COLOR,
        "Colors are currently the only supported accumulation range types.");

    auto overrideData = std::dynamic_pointer_cast<ScaleDomainRangeData<RangeType>>(
        this->_rangeOverrideData);
    auto data =
        (overrideData ? overrideData->getVectorData() : this->_rangePtr.getVectorData());
    if (this->_useNullVal) {
      data.push_back(this->_nullVal);
    }

    CHECK(static_cast<int>(data.size()) == this->getNumAccumulatorValues());
    shaderPtr->setUniformAttribute(attrName, data, checkFullSize);
  }
};

template <typename DomainType, typename RangeType>
class LinearScale : public QuantitativeScale<DomainType, RangeType> {
 public:
  LinearScale(const rapidjson::Value& obj,
              const rapidjson::Pointer& objPath,
              const QueryRendererContextShPtr& ctx,
              const QueryDataType domainDataType,
              const QueryDataType rangeDataType,
              const std::string& name = "",
              const ScaleInterpType interpType = ScaleInterpType::UNDEFINED)
      : QuantitativeScale<DomainType, RangeType>(obj,
                                                 objPath,
                                                 ctx,
                                                 domainDataType,
                                                 rangeDataType,
                                                 name,
                                                 ScaleType::LINEAR,
                                                 interpType) {
    updateFromJSONObj(obj, objPath);
  }

  ~LinearScale() {}

  bool updateFromJSONObj(const rapidjson::Value& obj,
                         const rapidjson::Pointer& objPath) final {
    return this->_updateQuantitativeFromJSONObj(obj, objPath);
  }

  operator std::string() const final { return "LinearScale" + this->_printInfo(); }
};

template <typename DomainType, typename RangeType>
class LogScale : public QuantitativeScale<DomainType, RangeType> {
 public:
  LogScale(const rapidjson::Value& obj,
           const rapidjson::Pointer& objPath,
           const QueryRendererContextShPtr& ctx,
           const QueryDataType domainDataType,
           const QueryDataType rangeDataType,
           const std::string& name = "",
           const ScaleInterpType interpType = ScaleInterpType::UNDEFINED)
      : QuantitativeScale<DomainType, RangeType>(obj,
                                                 objPath,
                                                 ctx,
                                                 domainDataType,
                                                 rangeDataType,
                                                 name,
                                                 ScaleType::LOG,
                                                 interpType) {
    updateFromJSONObj(obj, objPath);
  }

  ~LogScale() {}

  void bindUniformsToRenderer(::Rendering::GL::Resources::GLShader* activeShader,
                              std::unordered_map<std::string, std::string>& subroutineMap,
                              const std::string& extraSuffix = "",
                              bool ignoreDomain = false,
                              bool ignoreRange = false,
                              bool ignoreAccumAttrs = false,
                              bool ignoreAccum = false) final {
    this->_bindQuantitativeUniformsToRenderer(activeShader,
                                              subroutineMap,
                                              extraSuffix,
                                              ignoreDomain,
                                              ignoreRange,
                                              ignoreAccumAttrs,
                                              ignoreAccum,
                                              logFunc);
  }

  bool updateFromJSONObj(const rapidjson::Value& obj,
                         const rapidjson::Pointer& objPath) final {
    return this->_updateQuantitativeFromJSONObj(obj, objPath, validateLogFunc);
  }

  operator std::string() const final { return "LogScale" + this->_printInfo(); }

 private:
  static void validateLogFunc(const DomainType& val) {
    RUNTIME_EX_ASSERT(
        val > 0,
        std::to_string(val) + " is <= 0. Log scales only work with positive values");
  }

  static DomainType logFunc(const DomainType& val) { return std::log(val); }
};

template <typename DomainType, typename RangeType>
class PowScale : public QuantitativeScale<DomainType, RangeType> {
 public:
  PowScale(const rapidjson::Value& obj,
           const rapidjson::Pointer& objPath,
           const QueryRendererContextShPtr& ctx,
           const QueryDataType domainDataType,
           const QueryDataType rangeDataType,
           const std::string& name = "",
           const ScaleInterpType interpType = ScaleInterpType::UNDEFINED)
      : QuantitativeScale<DomainType, RangeType>(obj,
                                                 objPath,
                                                 ctx,
                                                 domainDataType,
                                                 rangeDataType,
                                                 name,
                                                 ScaleType::POW,
                                                 interpType)
      , _exponent(1.0) {
    updateFromJSONObj(obj, objPath);
  }

  ~PowScale() {}

  void bindUniformsToRenderer(::Rendering::GL::Resources::GLShader* activeShader,
                              std::unordered_map<std::string, std::string>& subroutineMap,
                              const std::string& extraSuffix = "",
                              bool ignoreDomain = false,
                              bool ignoreRange = false,
                              bool ignoreAccumAttrs = false,
                              bool ignoreAccum = false) final {
    this->_bindQuantitativeUniformsToRenderer(
        activeShader,
        subroutineMap,
        extraSuffix,
        ignoreDomain,
        ignoreRange,
        ignoreAccumAttrs,
        ignoreAccum,
        std::bind(powFunc, std::placeholders::_1, _exponent));

    if (this->hasAccumulator() == ignoreAccum) {
      activeShader->setUniformAttribute("uExponent_" + this->_name + extraSuffix,
                                        _exponent);
    }
  }

  bool updateFromJSONObj(const rapidjson::Value& obj,
                         const rapidjson::Pointer& objPath) final {
    if (!this->_ctx->isJSONCacheUpToDate(this->_jsonPath, obj)) {
      rapidjson::Value::ConstMemberIterator itr;

      // TODO(croot): move the "exponent" prop name into a const somewhere.
      std::string expProp = "exponent";

      if ((itr = obj.FindMember(expProp.c_str())) != obj.MemberEnd()) {
        RUNTIME_EX_ASSERT(
            itr->value.IsNumber(),
            RapidJSONUtils::getJsonParseErrorStr(
                this->_ctx->getUserWidgetIds(),
                obj,
                "the \"exponent\" property for pow scales must be a number."));

        _exponent = RapidJSONUtils::getNumValFromJSONObj<float>(itr->value);
      } else {
        // TODO(croot): set a const default for _exponent somewhere
        _exponent = DomainType(1);
      }
    }

    return this->_updateQuantitativeFromJSONObj(
        obj, objPath, std::bind(validatePowFunc, std::placeholders::_1, _exponent));
  }

  operator std::string() const final { return "PowScale" + this->_printInfo(); }

 private:
  // TODO(croot): should this be any type? Right now, it seems we can only do
  // a pow() of a float in glsl. That, and because of polymorphism issues when
  // there's a ScaleRef() object doing type coercion, it's easist to just
  // keep this as a float.
  float _exponent;

  static void validatePowFunc(const DomainType& val, const float exponent) {
    if (math_errhandling & MATH_ERREXCEPT) {
      std::feclearexcept(FE_ALL_EXCEPT);
      std::pow(val, exponent);
      RUNTIME_EX_ASSERT(!std::fetestexcept(FE_DIVBYZERO),
                        "pow(" + std::to_string(val) + ", " + std::to_string(exponent) +
                            ") results in a divide-by-zero.");
      RUNTIME_EX_ASSERT(!std::fetestexcept(FE_INVALID),
                        "pow(" + std::to_string(val) + ", " + std::to_string(exponent) +
                            ") cannot be evaluated.");
      RUNTIME_EX_ASSERT(!std::fetestexcept(FE_OVERFLOW),
                        "pow(" + std::to_string(val) + ", " + std::to_string(exponent) +
                            ") results in an overflow error.");
      RUNTIME_EX_ASSERT(!std::fetestexcept(FE_UNDERFLOW),
                        "pow(" + std::to_string(val) + ", " + std::to_string(exponent) +
                            ") results in an underflow error.");
    } else {
      errno = 0;
      std::pow(val, exponent);
      RUNTIME_EX_ASSERT(
          errno != ERANGE,
          "pow(" + std::to_string(val) + ", " + std::to_string(exponent) +
              ") results in a divide-by-zero or overflow or underflow error.");
      RUNTIME_EX_ASSERT(!std::fetestexcept(EDOM),
                        "pow(" + std::to_string(val) + ", " + std::to_string(exponent) +
                            ") cannot be evaluated.");
    }
  }

  static DomainType powFunc(const DomainType& val, const float exponent) {
    return std::pow(val, exponent);
  }

  void _evalToJSONInternal(
      rapidjson::Writer<rapidjson::StringBuffer>& writer) const final {
    QuantitativeScale<DomainType, RangeType>::_evalToJSONInternal(writer);
    // TODO(croot): move the "exponent" prop name into a const somewhere.
    writer.Key("exponent");
    writer.Double(_exponent);
  }
};

template <typename DomainType, typename RangeType>
class SqrtScale : public QuantitativeScale<DomainType, RangeType> {
 public:
  SqrtScale(const rapidjson::Value& obj,
            const rapidjson::Pointer& objPath,
            const QueryRendererContextShPtr& ctx,
            const QueryDataType domainDataType,
            const QueryDataType rangeDataType,
            const std::string& name = "",
            const ScaleInterpType interpType = ScaleInterpType::UNDEFINED)
      : QuantitativeScale<DomainType, RangeType>(obj,
                                                 objPath,
                                                 ctx,
                                                 domainDataType,
                                                 rangeDataType,
                                                 name,
                                                 ScaleType::SQRT,
                                                 interpType) {
    updateFromJSONObj(obj, objPath);
  }

  ~SqrtScale() {}

  void bindUniformsToRenderer(::Rendering::GL::Resources::GLShader* activeShader,
                              std::unordered_map<std::string, std::string>& subroutineMap,
                              const std::string& extraSuffix = "",
                              bool ignoreDomain = false,
                              bool ignoreRange = false,
                              bool ignoreAccumAttrs = false,
                              bool ignoreAccum = false) final {
    this->_bindQuantitativeUniformsToRenderer(activeShader,
                                              subroutineMap,
                                              extraSuffix,
                                              ignoreDomain,
                                              ignoreRange,
                                              ignoreAccumAttrs,
                                              ignoreAccum,
                                              sqrtFunc);
  }

  bool updateFromJSONObj(const rapidjson::Value& obj,
                         const rapidjson::Pointer& objPath) final {
    return this->_updateQuantitativeFromJSONObj(obj, objPath, sqrtValidateFunc);
  }

  operator std::string() const final { return "SqrtScale" + this->_printInfo(); }

 private:
  static void sqrtValidateFunc(const DomainType& val) {
    RUNTIME_EX_ASSERT(
        val >= 0,
        std::to_string(val) + " is < 0. sqrt scales only work with positive values");
  }

  static DomainType sqrtFunc(const DomainType& val) { return std::sqrt(val); }
};

template <typename DomainType, typename RangeType>
class OrdinalScale : public Scale<DomainType, RangeType> {
 public:
  OrdinalScale(const rapidjson::Value& obj,
               const rapidjson::Pointer& objPath,
               const QueryRendererContextShPtr& ctx,
               const QueryDataType domainDataType,
               const QueryDataType rangeDataType,
               const std::string& name = "")
      : Scale<DomainType, RangeType>(obj,
                                     objPath,
                                     ctx,
                                     domainDataType,
                                     rangeDataType,
                                     name,
                                     ScaleType::ORDINAL,
                                     true,
                                     (static_cast<uint8_t>(AccumulatorType::MIN) |
                                      static_cast<uint8_t>(AccumulatorType::MAX) |
                                      static_cast<uint8_t>(AccumulatorType::BLEND)))
      , _defaultVal() {
    updateFromJSONObj(obj, objPath);
  }

  ~OrdinalScale() {}

  std::string getRangeDefaultGLSLUniformName() const { return "uDefault_" + this->_name; }

  void bindUniformsToRenderer(::Rendering::GL::Resources::GLShader* activeShader,
                              std::unordered_map<std::string, std::string>& subroutineMap,
                              const std::string& extraSuffix = "",
                              bool ignoreDomain = false,
                              bool ignoreRange = false,
                              bool ignoreAccumAttrs = false,
                              bool ignoreAccum = false) final {
    if (!ignoreAccum && this->hasAccumulator()) {
      this->_bindUniformsToRenderer(activeShader,
                                    subroutineMap,
                                    extraSuffix,
                                    ignoreDomain,
                                    true,
                                    ignoreAccumAttrs,
                                    ignoreAccum);
    } else {
      this->_bindUniformsToRenderer(activeShader,
                                    subroutineMap,
                                    extraSuffix,
                                    ignoreDomain,
                                    ignoreRange,
                                    ignoreAccumAttrs,
                                    ignoreAccum);

      if (!ignoreRange) {
        activeShader->setUniformAttribute(
            this->getRangeDefaultGLSLUniformName() + extraSuffix, _defaultVal);
      }
    }
  }

  std::string getGLSLCode(const std::string& extraSuffix = "",
                          const bool ignoreDomain = false,
                          const bool ignoreRange = false,
                          const bool ignoreAccumAttrs = false,
                          const bool ignoreAccum = false) final {
    std::string shaderCode = this->_getGLSLCode(extraSuffix,
                                                ignoreDomain,
                                                ignoreRange,
                                                ignoreAccumAttrs,
                                                ignoreAccum,
                                                BaseScale::ScaleShaderType::ORDINAL);

    return shaderCode;
  }

  bool updateFromJSONObj(const rapidjson::Value& obj,
                         const rapidjson::Pointer& objPath) final {
    bool drUpdated, cacheUpdated;
    const auto prevAccumType = this->getAccumulatorType();
    std::tie(drUpdated, cacheUpdated) = this->_updateFromJSONObj(obj, objPath);

    if (!this->_ctx->isJSONCacheUpToDate(_defaultJsonPath, obj)) {
      // TODO(croot): expose "default" as a constant somewhere;
      std::string defaultStr = "default";
      rapidjson::Value::ConstMemberIterator mitr;

      if ((mitr = obj.FindMember(defaultStr.c_str())) != obj.MemberEnd()) {
        QueryDataType itemType = RapidJSONUtils::getDataTypeFromJSONObj(mitr->value);

        RUNTIME_EX_ASSERT(
            itemType == this->_rangePtr.getType(),
            RapidJSONUtils::getJsonParseErrorStr(
                this->_ctx->getUserWidgetIds(),
                mitr->value,
                "The scale \"" + this->_name + "\" has a type for its \"default\" (" +
                    to_string(itemType) + ") that is not the same type as its range (" +
                    to_string(this->_rangePtr.getType()) +
                    "). These types must be equal"));

        _defaultVal = this->_rangePtr.getDataValueFromJSONObj(mitr->value);
      } else {
        // set an undefined default
        _defaultVal = RangeType();
      }
    }

    this->_updateState(objPath, cacheUpdated);
    _updateDefaultJSONPath(objPath);

    // add an additional accumulator for "defaults"
    if (this->hasAccumulator()) {
      // null values will be accumulated separately, where appropriate
      this->_setNumAccumulatorVals(
          this->_rangePtr.size() + 1 + (this->_useNullVal ? 1 : 0), prevAccumType);
    }

    return drUpdated;
  }

  std::pair<QueryDataType, std::unordered_map<std::string, boost::any>>
  getRangeTypeUniforms(const std::string& extraSuffix) const {
    auto rtn = Scale<DomainType, RangeType>::getRangeTypeUniforms(extraSuffix);

    rtn.second.emplace(this->getRangeDefaultGLSLUniformName() + extraSuffix, _defaultVal);

    return rtn;
  }

  operator std::string() const final { return "OrdinalScale" + this->_printInfo(); }

 private:
  RangeType _defaultVal;
  rapidjson::Pointer _defaultJsonPath;

  void _updateDefaultJSONPath(const rapidjson::Pointer& objPath) {
    // TODO(croot): expose "default" as a constant somewhere;
    std::string defaultStr = "default";
    _defaultJsonPath = objPath.Append(defaultStr.c_str(), defaultStr.length());
  }

  void bindAccumulatorColors(::Rendering::GL::Resources::GLShaderShPtr& shaderPtr,
                             const std::string& attrName,
                             bool checkFullSize = true) final {
    RUNTIME_EX_ASSERT(this->_rangePtr.getType() == QueryDataType::COLOR,
                      "Colors are currently the only supported accumulation types.");

    auto overrideData = std::dynamic_pointer_cast<ScaleDomainRangeData<RangeType>>(
        this->_rangeOverrideData);
    auto data =
        (overrideData ? overrideData->getVectorData() : this->_rangePtr.getVectorData());
    data.push_back(_defaultVal);

    // nulls will be last here. The ordinal scale shader accounds for this by doing a
    // and the default val by doing a numDomains_<name> + 1
    if (this->_useNullVal) {
      data.push_back(this->_nullVal);
    }

    CHECK(static_cast<int>(data.size()) == this->getNumAccumulatorValues());
    shaderPtr->setUniformAttribute(attrName, data, checkFullSize);
  }

  void _evalToJSONInternal(
      rapidjson::Writer<rapidjson::StringBuffer>& writer) const final {
    Scale<DomainType, RangeType>::_evalToJSONInternal(writer);
    // TODO(croot): expose "default" as a constant somewhere;
    writer.Key("default");
    RapidJSONUtils::writeValToJSON(writer, _defaultVal);
  }
};

template <typename DomainType, typename RangeType>
class QuantizeScale : public Scale<DomainType, RangeType> {
 public:
  QuantizeScale(const rapidjson::Value& obj,
                const rapidjson::Pointer& objPath,
                const QueryRendererContextShPtr& ctx,
                const QueryDataType domainDataType,
                const QueryDataType rangeDataType,
                const std::string& name = "")
      : Scale<DomainType, RangeType>(obj,
                                     objPath,
                                     ctx,
                                     domainDataType,
                                     rangeDataType,
                                     name,
                                     ScaleType::QUANTIZE,
                                     true) {
    updateFromJSONObj(obj, objPath);
  }

  ~QuantizeScale() {}

  // bool hasPropertiesChanged() final { return hasClampChanged(); }

  void bindUniformsToRenderer(::Rendering::GL::Resources::GLShader* activeShader,
                              std::unordered_map<std::string, std::string>& subroutineMap,
                              const std::string& extraSuffix = "",
                              bool ignoreDomain = false,
                              bool ignoreRange = false,
                              bool ignoreAccumAttrs = false,
                              bool ignoreAccum = false) final {
    if (!ignoreAccum && this->hasAccumulator()) {
      this->_bindUniformsToRenderer(activeShader,
                                    subroutineMap,
                                    extraSuffix,
                                    ignoreDomain,
                                    true,
                                    ignoreAccumAttrs,
                                    ignoreAccum);
    } else {
      this->_bindUniformsToRenderer(activeShader,
                                    subroutineMap,
                                    extraSuffix,
                                    ignoreDomain,
                                    ignoreRange,
                                    ignoreAccumAttrs,
                                    ignoreAccum);
    }
  }

  std::string getGLSLCode(const std::string& extraSuffix = "",
                          const bool ignoreDomain = false,
                          const bool ignoreRange = false,
                          const bool ignoreAccumAttrs = false,
                          const bool ignoreAccum = false) final {
    std::string shaderCode = this->_getGLSLCode(extraSuffix,
                                                ignoreDomain,
                                                ignoreRange,
                                                ignoreAccumAttrs,
                                                ignoreAccum,
                                                BaseScale::ScaleShaderType::QUANTIZE);
    return shaderCode;
  }

  bool updateFromJSONObj(const rapidjson::Value& obj,
                         const rapidjson::Pointer& objPath) final {
    bool drUpdated, cacheUpdated;
    const auto prevAccumType = this->getAccumulatorType();
    std::tie(drUpdated, cacheUpdated) = this->_updateFromJSONObj(obj, objPath);
    this->_updateState(objPath, cacheUpdated);

    if (this->hasAccumulator()) {
      // null values will be accumulated separately, where appropriate
      this->_setNumAccumulatorVals(this->_rangePtr.size() + (this->_useNullVal ? 1 : 0),
                                   prevAccumType);
    }

    return drUpdated;
  }

  operator std::string() const final { return "QuantizeScale" + this->_printInfo(); }

 private:
  void bindAccumulatorColors(::Rendering::GL::Resources::GLShaderShPtr& shaderPtr,
                             const std::string& attrName,
                             bool checkFullSize = true) final {
    RUNTIME_EX_ASSERT(
        this->_rangePtr.getType() == QueryDataType::COLOR,
        "Colors are currently the only supported accumulation range types.");

    auto overrideData = std::dynamic_pointer_cast<ScaleDomainRangeData<RangeType>>(
        this->_rangeOverrideData);
    auto data =
        (overrideData ? overrideData->getVectorData() : this->_rangePtr.getVectorData());
    if (this->_useNullVal) {
      data.push_back(this->_nullVal);
    }
    CHECK(static_cast<int>(data.size()) == this->getNumAccumulatorValues());
    shaderPtr->setUniformAttribute(attrName, data, checkFullSize);
  }
};

template <typename DomainType, typename RangeType>
class ThresholdScale : public Scale<DomainType, RangeType> {
 public:
  ThresholdScale(const rapidjson::Value& obj,
                 const rapidjson::Pointer& objPath,
                 const QueryRendererContextShPtr& ctx,
                 const QueryDataType domainDataType,
                 const QueryDataType rangeDataType,
                 const std::string& name = "")
      : Scale<DomainType, RangeType>(obj,
                                     objPath,
                                     ctx,
                                     domainDataType,
                                     rangeDataType,
                                     name,
                                     ScaleType::THRESHOLD,
                                     true) {
    updateFromJSONObj(obj, objPath);
  }

  ~ThresholdScale() {}

  void bindUniformsToRenderer(::Rendering::GL::Resources::GLShader* activeShader,
                              std::unordered_map<std::string, std::string>& subroutineMap,
                              const std::string& extraSuffix = "",
                              bool ignoreDomain = false,
                              bool ignoreRange = false,
                              bool ignoreAccumAttrs = false,
                              bool ignoreAccum = false) final {
    if (!ignoreAccum && this->hasAccumulator()) {
      this->_bindUniformsToRenderer(activeShader,
                                    subroutineMap,
                                    extraSuffix,
                                    ignoreDomain,
                                    true,
                                    ignoreAccumAttrs,
                                    ignoreAccum);
    } else {
      this->_bindUniformsToRenderer(activeShader,
                                    subroutineMap,
                                    extraSuffix,
                                    ignoreDomain,
                                    ignoreRange,
                                    ignoreAccumAttrs,
                                    ignoreAccum);
    }
  }

  std::string getGLSLCode(const std::string& extraSuffix = "",
                          const bool ignoreDomain = false,
                          const bool ignoreRange = false,
                          const bool ignoreAccumAttrs = false,
                          const bool ignoreAccum = false) final {
    std::string shaderCode = this->_getGLSLCode(extraSuffix,
                                                ignoreDomain,
                                                ignoreRange,
                                                ignoreAccumAttrs,
                                                ignoreAccum,
                                                BaseScale::ScaleShaderType::THRESHOLD);
    return shaderCode;
  }

  bool updateFromJSONObj(const rapidjson::Value& obj,
                         const rapidjson::Pointer& objPath) final {
    bool drUpdated, cacheUpdated;
    const auto prevAccumType = this->getAccumulatorType();
    std::tie(drUpdated, cacheUpdated) = this->_updateFromJSONObj(obj, objPath);
    this->_updateState(objPath, cacheUpdated);
    validateDomainRangeSizes();

    if (this->hasAccumulator()) {
      // null values will be accumulated separately, where appropriate
      this->_setNumAccumulatorVals(this->_rangePtr.size() + (this->_useNullVal ? 1 : 0),
                                   prevAccumType);
    }
    return drUpdated;
  }

  operator std::string() const final { return "ThresholdScale" + this->_printInfo(); }

 private:
  void bindAccumulatorColors(::Rendering::GL::Resources::GLShaderShPtr& shaderPtr,
                             const std::string& attrName,
                             bool checkFullSize = true) final {
    RUNTIME_EX_ASSERT(
        this->_rangePtr.getType() == QueryDataType::COLOR,
        "Colors are currently the only supported accumulation range types.");

    auto overrideData = std::dynamic_pointer_cast<ScaleDomainRangeData<RangeType>>(
        this->_rangeOverrideData);
    auto data =
        (overrideData ? overrideData->getVectorData() : this->_rangePtr.getVectorData());
    if (this->_useNullVal) {
      data.push_back(this->_nullVal);
    }
    CHECK(static_cast<int>(data.size()) == this->getNumAccumulatorValues());
    shaderPtr->setUniformAttribute(attrName, data, checkFullSize);
  }

  virtual void validateDomainRangeSizes() {
    if (this->_ctx->isReadyForRender()) {
      // Only doing this validation in the case where we're not distributed or we're not
      // in post-vega transform aggregation mode
      // TODO(croot): Find a better way to control when validation and evaulation is
      // performed. This would be better controlled by a proper dataflow DAG
      // representation

      // Threshold scales require N + 1 range elements where domain is of size N
      RUNTIME_EX_ASSERT(this->_rangePtr.size() == this->_domainPtr.size() + 1,
                        "Range length must be exactly 1 greater than domain length for "
                        "threshold scale. Num domains: " +
                            std::to_string(this->_domainPtr.size()) + ", Num Ranges: " +
                            std::to_string(this->_rangePtr.size()) + ".");
    }
  }
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_SCALES_SCALE_H_
