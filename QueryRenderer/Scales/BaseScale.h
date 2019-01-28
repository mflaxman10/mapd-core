#ifndef QUERYRENDERER_SCALES_BASESCALE_H_
#define QUERYRENDERER_SCALES_BASESCALE_H_

#include "../JSONRefObject.h"
#include "ScaleDomainRangeData.h"
#include "Types.h"

namespace QueryRenderer {
struct RenderAccumStats;

class BaseScale : public JSONRefObject {
 public:
  static const size_t maxAccumTextures;
  static size_t convertNumAccumValsToNumAccumTextures(const size_t numAccumVals,
                                                      const AccumulatorType accumType);
  static size_t convertNumAccumTexturesToNumAccumVals(const size_t numAccumTxts,
                                                      const AccumulatorType accumType);
  static ::GfxDriver::GL::TypeGLShPtr getPctAccumulatorTypeGL(
      BaseScale* scalePtr,
      const std::unique_ptr<AnyDataType>& pctCatValPtr);
  static void updatePctAccumulatorShaderSrc(
      std::string& shaderCode,
      BaseScale* scalePtr,
      const std::unique_ptr<AnyDataType>& pctCatValPtr,
      const std::unique_ptr<AnyDataType>& pctMarginValPtr);
  static void bindPctAccumulatorUniforms(
      ::GfxDriver::GL::GLShader* activeShader,
      BaseScale* scalePtr,
      const std::string& extraSuffix,
      const std::unique_ptr<AnyDataType>& pctCatValPtr,
      const std::unique_ptr<AnyDataType>& pctMarginValPtr);

  enum class ScaleShaderType { QUANTITATIVE = 0, ORDINAL, QUANTIZE, THRESHOLD };

  BaseScale(const JSONLocation& json_loc,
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
  virtual ::GfxDriver::Colors::ColorType getRangeColorType() const = 0;
  QueryDataType getPrimaryDomainDataType() const {
    if (_accumType == AccumulatorType::PCT && _pctCatValPtr) {
      return _pctCatValPtr->getType();
    }
    return getDomainDataType();
  }

  const ::GfxDriver::GL::TypeGLShPtr& getDomainTypeGL();
  const ::GfxDriver::GL::TypeGLShPtr& getRangeTypeGL();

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
      ::GfxDriver::GL::GLShader* activeShader,
      std::unordered_map<std::string, std::string>& subroutineMap,
      const std::string& extraSuffix = "",
      bool ignoreDomain = false,
      bool ignoreRange = false,
      bool ignoreAccumAttrs = false,
      bool ignoreAccum = false,
      const SQLTypeInfo* sql_type_info_ptr = nullptr) = 0;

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
  ::GfxDriver::GL::TypeGLShPtr getPctAccumTypeGL() {
    return getPctAccumulatorTypeGL(this, _pctCatValPtr);
  }
  const std::unique_ptr<AnyDataType>& getPctAccumCategoryVal() const {
    return _pctCatValPtr;
  }
  const std::unique_ptr<AnyDataType>& getPctAccumMargin() const {
    return _pctMarginValPtr;
  }

  virtual bool updateFromJSONObj(const JSONLocation& json_loc) = 0;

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

  std::pair<QueryDataType, std::unordered_map<std::string, boost::any>>
  getDomainTypeUniforms(const std::string& extra_suffix,
                        const SQLTypeInfo* sql_type_info_ptr) const;

  virtual std::pair<QueryDataType, std::unordered_map<std::string, boost::any>>
  getRangeTypeUniforms(const std::string& extraSuffix) const = 0;

  virtual operator std::string() const = 0;

  void accumulationPreRender(const GpuId& gpuId);
  void accumulationPostRender(const GpuId& gpuId);
  void renderAccumulation(
      ::GfxDriver::GL::OpenGLContext* glContext,
      const GpuId& gpuId,
      const ::GfxDriver::GL::GLTexture2dArrayShPtr& compTxArrayPtr = nullptr);

  const std::vector<::GfxDriver::GL::GLTexture2dShPtr>& getAccumulatorTextureArrayRef(
      const GpuId& gpuId);

  virtual void bindAccumulatorColors(::GfxDriver::GL::GLShaderShPtr& shaderPtr,
                                     const std::string& attrName,
                                     bool checkFullSize = true);

 protected:
  ScaleType _type;

  // TODO(croot): somehow consolidate all the types and use typeid() or the like
  // to handle type-ness.
  ::GfxDriver::GL::TypeGLShPtr _domainTypeGL;
  bool _domainSizeChanged;
  bool _domainValsChanged;

  ::GfxDriver::GL::TypeGLShPtr _rangeTypeGL;
  bool _rangeSizeChanged;
  bool _rangeValsChanged;

  bool _allowsAccumulator;

  std::string _printInfo() const;

  bool _updateAccumulatorFromJSONObj(const JSONLocation& json_loc);
  void _setNumAccumulatorVals(const int numAccumulatorVals,
                              const AccumulatorType prevAccumType);
  void _bindUniformsToRenderer(
      ::GfxDriver::GL::GLShader* activeShader,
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

  virtual void _toJSONInternal(rapidjson::Value& obj,
                               rapidjson::Document::AllocatorType& allocator) const;

  inline std::string _getNullGLSLAttrName(const std::string& extraSuffix) const {
    return "nullDomainVal_" + this->_name + extraSuffix;
  }
  bool _useNullVal;

  // Specialization for non-color types
  template <typename T,
            typename std::enable_if_t<std::is_arithmetic<T>::value ||
                                      std::is_same<T, std::string>::value>* = nullptr>
  void _bindDomainUniformsToRenderer(::GfxDriver::GL::GLShader* activeShader,
                                     const std::string& extraSuffix,
                                     ScaleDomainRangeData<T>& domain,
                                     const SQLTypeInfo* sql_type_info_ptr) {
    activeShader->setUniformAttribute(getDomainGLSLUniformName() + extraSuffix,
                                      domain.getVectorDataRef());
    if (_useNullVal) {
      using OutputBufferType = typename TypeToQueryDataTypeSelector<T>::BufferType;
      activeShader->setUniformAttribute(
          _getNullGLSLAttrName(extraSuffix),
          sql_type_info_ptr
              ? getNullValueFromTypeInfo<OutputBufferType>(*sql_type_info_ptr)
              : getNullValue<OutputBufferType>());
    }
  }

  template <typename T, ::GfxDriver::EnableIfColorType<T>* = nullptr>
  void _bindDomainUniformsToRenderer(::GfxDriver::GL::GLShader* activeShader,
                                     const std::string& extraSuffix,
                                     ScaleDomainRangeData<T>& domain,
                                     const SQLTypeInfo* sql_type_info_ptr) {
    RUNTIME_EX_ASSERT(!_useNullVal, "NULL values not yet supported for colors.");
    activeShader->setUniformAttribute(getDomainGLSLUniformName() + extraSuffix,
                                      domain.getVectorDataRef());
  }

 private:
  virtual void _getDomainTypeUniformsInternal(
      std::pair<QueryDataType, std::unordered_map<std::string, boost::any>>& uniform_data,
      const std::string& extra_suffix,
      const SQLTypeInfo* sql_type_info_ptr) const = 0;

  class PerGpuData : public BasePerGpuData {
   public:
    std::vector<::GfxDriver::GL::GLTexture2dShPtr> accumulatorTexPtrArray;

    ::GfxDriver::GL::GLShaderShPtr accumulator2ndPassShaderPtr;
    ::GfxDriver::GL::GLVertexBufferShPtr rectvbo;
    ::GfxDriver::GL::GLVertexArrayShPtr vao;

    explicit PerGpuData(
        RootPerGpuData& rootData,
        const ::GfxDriver::GL::GLShaderShPtr& accumulator2ndPassShaderPtr = nullptr,
        const ::GfxDriver::GL::GLVertexBufferShPtr& rectvbo = nullptr,
        const ::GfxDriver::GL::GLVertexArrayShPtr& vao = nullptr)
        : BasePerGpuData(rootData)
        , accumulator2ndPassShaderPtr(accumulator2ndPassShaderPtr)
        , rectvbo(rectvbo)
        , vao(vao) {}

    ~PerGpuData() {
      // need to make active to properly delete gpu resources
      ::GfxDriver::DeviceContext::ContextGuard ctx_guard(&getDeviceContext(), false);
    }
  };
  using PerGpuDataMap = std::map<GpuId, PerGpuData>;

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

  ::GfxDriver::GL::GLShaderShPtr _buildAccumulatorShader(
      ::GfxDriver::GL::GLResourceManager& rsrcMgr,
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

  // DomainRangeData calls into these and nothing else.
  // TODO(scb): Roll these up into a single method with flags. Also, observers?
  virtual void _validateDomainRangeSizes(const JSONLocation&) {
    // Only implemented by ThresholdScale
    // no-op everywhere else
  }

  void _setDomainSizeChanged() { _domainSizeChanged = true; }
  void _setDomainValsChanged() { _domainValsChanged = true; }
  void _setRangeSizeChanged() { _rangeSizeChanged = true; }
  void _setRangeValsChanged() { _rangeValsChanged = true; }

  // calls _markForDeletion (move to ScaleMgr api)
  friend class QueryRenderer;

  // calls _initGpuResources(), _postJSONUpdate()
  friend class QueryRendererContext;

  // calls numerous ScaleDomainRangeData override related functions
  // ALSO calls _initGpuResources(). This all needs to be unified
  friend class BaseScaleRef;

  // calls _initGpuResources(). (I'm sensing a trend here - scb)
  friend class DistributedRenderBufferCompositor;

  // call methods to invalidate size or values of data:
  //   _setDomainSizeChanged(), _setRangeSizeChanged(),
  //   _setDomainValsChanged(), _setRangeValsChanged(),
  //   _validateDomainRangeSizes()
  friend class BaseScaleDomainRangeData;
};

}  // namespace QueryRenderer

#endif  //  QUERYRENDERER_SCALES_BASESCALE_H_
