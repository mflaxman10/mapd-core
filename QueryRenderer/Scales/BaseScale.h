#ifndef QUERYRENDERER_SCALES_BASESCALE_H_
#define QUERYRENDERER_SCALES_BASESCALE_H_

#include "../JSONRefObject.h"
#include "Types.h"

#include <GfxDriver/ShaderCompiler/ShaderManager.h>

#include <unordered_set>

namespace QueryRenderer {

class ScaleImplBase;
using ScaleImplUqPtr = std::unique_ptr<ScaleImplBase>;

class BaseScale : public JSONRefObject {
 public:
  enum class ScaleShaderType : uint8_t { kQuantitative, kOrdinal, kQuantize, kThreshold };

  struct BindOptions {
    bool useDomain;
    bool useRange;
    bool useAccum;
    bool useNull;
  };

  BaseScale(const JSONLocation& json_loc,
            QueryRendererContext& ctx,
            const std::string& name,
            const ScaleType type);

  ~BaseScale() override;

  //
  // Factory settings
  //
  void setScaleImpl(ScaleImplUqPtr impl);
  void setDomainData(ScaleDomainRangeDataUqPtr domainDataPtr);
  void setRangeData(ScaleDomainRangeDataUqPtr rangeDataPtr);

  ScaleType getType() { return _type; }

  // returns true if domain or range data, null value, accumulator, or any
  // other special properties changed (eg clamp, which impacts the shader).
  bool updateFromJSONObj(const JSONLocation& json_loc);
  // cleanup changed flags
  void postJSONUpdate();
  void markForDeletion();

  //
  // Accumulation rendering
  //
  // Support flags. Kept direct for now. Will move to bitflags if
  // necessary in the future.
  AccumulatorType getValidAccumTypeMask() const;
  bool supportsAccumNulls() const;

  AccumulatorType getAccumulatorType() const;
  bool hasAccumulator() const;

  uint32_t getNumValuesForAccumulation() const;
  void bindAccumulatorColors(::GfxDriver::GL::GLShader& shader,
                             const std::string& attrName);

  ScaleAccumRender* getAccumRender() const;  // may be null

  //
  // Domain / Range data input
  //
  QueryDataType getDomainDataType() const;
  QueryDataType getRangeDataType() const;

  ::GfxDriver::ColorType getRangeColorType() const;

  // This is ultimately checking for STRING data types and is only
  // called by RenderProperty.
  QueryDataType getPrimaryDomainDataType() const;

  // When getOrig == false, returns the TypeGL to use. In cases with an override type
  // (e.g. uint for string data), it returns the override type.
  // This flag exists due to external callers that expected the non-override return,
  // particularly in RenderProperty.
  // FIXME(scb): continue cleaning up external callers so getOrig is not required.
  const ::GfxDriver::GL::TypeGLShPtr& getDomainTypeGL(bool getOrig = true) const;
  const ::GfxDriver::GL::TypeGLShPtr& getRangeTypeGL(bool getOrig = true) const;

  // DomainRangeData accessors
  const BaseScaleDomainRangeData* getDomainData(const bool getOrig = false) const;
  const BaseScaleDomainRangeData* getRangeData(const bool getOrig = false) const;

  BaseScaleDomainRangeData* getDomainData(const bool getOrig = false) {
    return const_cast<BaseScaleDomainRangeData*>(
        static_cast<const BaseScale&>(*this).getDomainData(getOrig));
  }
  BaseScaleDomainRangeData* getRangeData(const bool getOrig = false) {
    return const_cast<BaseScaleDomainRangeData*>(
        static_cast<const BaseScale&>(*this).getRangeData(getOrig));
  }

  // DataRef accessor
  bool hasDataRef() const;
  const std::unordered_set<QueryDataTableShPtr> getDataRefs() const;

  //
  // Shader code
  //
  std::string getScaleGLSLFuncName(const std::string& extraSuffix, bool useAccumulator);

  // Called by ScaleRef (from Marks) and ScaleAccumRender
  std::string getGLSLCode(const BaseScaleRef* refPtr,
                          const std::string& extraSuffix,
                          bool useAccum) const;

  std::string getDomainGLSLTypeName(const std::string& extraSuffix = "") {
    return "domainType_" + _name + extraSuffix;
  }
  std::string getRangeGLSLTypeName(const std::string& extraSuffix = "") {
    return "rangeType_" + _name + extraSuffix;
  }

  std::string getDomainGLSLUniformName() { return "uDomains_" + _name; }
  std::string getRangeGLSLUniformName() { return "uRanges_" + _name; }

  void bindUniforms(::GfxDriver::GL::GLShader& shader,
                    const std::string& extraSuffix,
                    bool useDomain,
                    bool useRange,
                    bool useAccum,
                    const SQLTypeInfo* sql_type_info_ptr);

  void buildSubroutineBindings(::GfxDriver::ShaderManager::Builder& builder,
                               const std::string& extraSuffix,
                               bool isAccumFinalPass);
  //
  // Change notification
  //
  bool hasDomainDataChanged() const {
    return (_drChangedFlags & ScaleDRChangedFlags::kDomain) != ScaleDRChangedFlags::kNone;
  }
  bool hasRangeDataChanged() const {
    return (_drChangedFlags & ScaleDRChangedFlags::kRange) != ScaleDRChangedFlags::kNone;
  }

  bool isMarkedForDeletion() const { return _markedForDeletion; }
  bool isShaderDirty() const;

  //
  // Domain / Range uniform access
  //
  using DomainTypeUniforms =
      std::pair<QueryDataType, std::unordered_map<std::string, boost::any>>;
  DomainTypeUniforms getDomainTypeUniforms(const std::string& extra_suffix,
                                           const SQLTypeInfo* sql_type_info_ptr) const;

  using RangeTypeUniforms =
      std::pair<QueryDataType, std::unordered_map<std::string, boost::any>>;
  RangeTypeUniforms getRangeTypeUniforms(const std::string& extraSuffix) const;

 private:
  ScaleType _type;
  ScaleImplUqPtr _implPtr;
  ScaleAccumRenderUqPtr _accumRender;

  ScaleDomainRangeDataUqPtr _domainDataPtr;
  ScaleDomainRangeDataUqPtr _rangeDataPtr;

  // TODO(croot): somehow consolidate all the types and use typeid() or the like
  // to handle type-ness.
  ::GfxDriver::GL::TypeGLShPtr _domainTypeGL;
  ::GfxDriver::GL::TypeGLShPtr _rangeTypeGL;

  ScaleDRChangedFlags _drChangedFlags;
  bool _accumulatorChanged;
  bool _markedForDeletion;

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

  bool _updateAccumulatorFromJSONObj(const JSONLocation& json_loc);

  void _setJSONPathRef(const rapidjson::Pointer& objPath) { _jsonPath = objPath; }

  void _toJSONInternal(rapidjson::Value& obj,
                       rapidjson::Document::AllocatorType& allocator) const override;

  inline std::string _getNullGLSLAttrName(const std::string& extraSuffix) const {
    return "nullDomainVal_" + this->_name + extraSuffix;
  }

  // Domain / Range overrides
  // These are set by ScaleRef when coercing types
  void _setDomainOverride(const ScaleDomainRangeDataShPtr& domainOverridePtr,
                          const QueryDataTableSqlShPtr& domainOverrideTablePtr);
  void _setRangeOverride(const ScaleDomainRangeDataShPtr& rangeOverridePtr);
  bool _hasDomainOverride() const;
  bool _hasRangeOverride() const;
  std::string _getDomainOverrideTableName() const;

  void _setDRChangedFlags(ScaleDRChangedFlags flags);

  std::string _printInfo() const;
  // FIXME(scb) - verify this still outputs adequate info.
  // Make operator explicit or convert to a toString(). The latter
  // is more typical for classes that don't need to convert to string.
  operator std::string() const { return _printInfo(); }

  // calls numerous ScaleDomainRangeData override related functions
  friend class BaseScaleRef;

  // call methods to invalidate size or values of data:
  //   _setDRChangedFlags()
  //   _validateDomainRangeSizes()
  friend class BaseScaleDomainRangeData;

  template <typename DomainType, typename RangeType>
  friend class Scale;
};

// Interface class for scale implementations that will be called by BaseScale.
// This class is exposed for now but do not call into directly (call through BaseScale).
// Do not add common code here. Optional stubs are OK for private methods, but
// anything with a non-trivial default implementation should be protected here
// and the default implementation goes in Scale
class ScaleImplBase {
 public:
  virtual ~ScaleImplBase() {}

 protected:
  // Accumulation
  virtual AccumulatorType _getValidAccumTypeMask() const = 0;
  virtual bool _supportsAccumNulls() const = 0;

  virtual uint32_t _getNumValuesForAccumulation() const = 0;
  virtual void _bindAccumulatorColors(::GfxDriver::GL::GLShader& shader,
                                      const std::string& attrName) = 0;
  // Properties and nulls
  virtual void _initNullValueFromJSONObj(const JSONLocation& json_loc) = 0;
  virtual bool _hasNullValue() const = 0;
  virtual bool _havePropertiesChanged() const = 0;

  // Range binding
  virtual ::GfxDriver::ColorType _getRangeColorType() const = 0;
  virtual BaseScale::RangeTypeUniforms _getRangeTypeUniforms(
      const std::string& extraSuffix) const = 0;

  // Only used by Threshold
  virtual void _validateDomainRangeSizes(const JSONLocation& json_loc) = 0;

  // Serialization
  virtual void _toJSONInternal(rapidjson::Value& obj,
                               rapidjson::Document::AllocatorType& allocator) const = 0;

 private:
  //
  // JSON parsing
  //
  // Primary parsing. Called prior to domain range updating
  virtual void _updateFromJSONObj(const JSONLocation& json_loc) = 0;
  // Let the connected DomainRangeData objects update
  virtual ScaleDRChangedFlags _updateDRDataFromJSONObj(const JSONLocation& json_loc) = 0;
  // Final (optional) update opportunity after the JSON cache has been checked and the
  // DomainRangeData inputs have been updated.
  // Only called if the json cache was updated or a DomainRangeData updated
  virtual void _postDRDataJSONUpdate(const JSONLocation& json_loc) {}

  //
  // Uniform and Subroutine handling
  //
  virtual void _modifyBindOptions(BaseScale::BindOptions& opt) = 0;
  virtual BaseScale::ScaleShaderType _getShaderType() = 0;
  virtual void _modifyShaderTemplate(GfxDriver::ShaderManager::Builder& builder) const {}

  virtual void _bindUniforms(::GfxDriver::GL::GLShader& shader,
                             const std::string& extraSuffix,
                             const BaseScale::BindOptions& bindOpt,
                             const SQLTypeInfo* sqlTypeInfoPtr) = 0;

  virtual void _getDomainTypeUniformsInternal(
      BaseScale::DomainTypeUniforms& uniform_data,
      const std::string& extra_suffix,
      const SQLTypeInfo* sqlTypeInfoPtr) const = 0;

  // Set subroutines specifc to the implementation (optional)
  virtual void _bindImplementationSubroutines(
      ::GfxDriver::ShaderManager::Builder& builder,
      const std::string& extraSuffix,
      bool isAccumFinalPass) {}

  friend class BaseScale;
};

}  // namespace QueryRenderer

#endif  //  QUERYRENDERER_SCALES_BASESCALE_H_
