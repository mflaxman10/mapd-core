#pragma once

#include <rapidjson/document.h>

#include "GfxDriver/ShaderCompiler/ShaderManager.h"
#include "QueryRenderer/PerGpuData.h"
#include "QueryRenderer/Scales/Types.h"
#include "QueryRenderer/Types.h"
#include "QueryRenderer/Utils/AnyDataType.h"

namespace QueryRenderer {

struct RenderAccumStats;
class QueryFramebuffer;

class ScaleAccumRender {
 public:
  static const uint32_t maxTextures;

  explicit ScaleAccumRender(BaseScale& prnt, QueryRendererContext& ctx);
  ~ScaleAccumRender();

  AccumulatorType getType() const { return _type; }
  bool supportsDomainCoercion() const;
  bool supportsCustomNullValue() const;

  static uint32_t convertNumTexturesToNumVals(const uint32_t numAccumTxts,
                                              const AccumulatorType accumType);

  // Percent accumulation
  void bindPercentUniforms(GfxDriver::Material& material,
                           const std::string& extraSuffix,
                           const AnyDataType* pctCatValPtr,
                           const AnyDataType* pctMarginValPtr);
  //
  // parsing
  //
  // return true to indicate the accumulator changed (will trigger shader rebuild)
  bool updateFromJSONObj(const JSONLocation& json_loc);

  void postScaleUpdateFromJSONObj(const bool scale_props_changed);

  // validity
  bool hasTypeChanged() const { return _typeChanged; }
  bool hasNumTexturesChanged() const { return _numTexturesChanged; }
  bool hasPctAccumChanged() const { return _pctAccumChanged; }
  void resetChangedFlags();

  // Serialization
  void toJSON(rapidjson::Value& obj, rapidjson::Document::AllocatorType& allocator) const;

  // uniforms
  void bindUniforms(GfxDriver::Material& material,
                    const std::string& extraSuffix,
                    const AnyDataType* pctCatValPtr,
                    const AnyDataType* pctMarginValPtr);

  //
  // Shaders
  //
  // Override the scale's shader template (needed for pct accumulation)
  // returns either an empty string or the name of an alternate template to use
  std::string getScaleShaderTemplateOverride() const;
  ScaleShaderUpdateFlags updateScaleShaderBuilder(
      const BaseScaleRef* scaleRef,
      ::GfxDriver::ShaderManager::Builder& builder) const;
  std::string get1stPassFragSrc(::GfxDriver::ShaderManager::Builder& builder);

  void bindScaleSubroutines(::GfxDriver::ShaderManager::Builder& builder);

  // rendering
  void preRender(const GpuId& gpuId);
  void postRender(const GpuId& gpuId);
  void render(const GfxDriver::DeviceContext& deviceContext,
              QueryFramebuffer& boundQueryFramebuffer,
              const GfxDriver::Texture2dArray* compTxArrayPtr = nullptr);

  // textures
  void initGpuResources(QueryRendererContext& ctx, bool initializing);
  const std::vector<::GfxDriver::Texture2d*>& getTextureArrayRef(const GpuId& gpuId);

  //
  // Percent Accumulation
  //
  ::GfxDriver::TypeGLSLShPtr getPercentTypeGLSL() const;
  const AnyDataType* getPercentCategoryVal() const;
  const AnyDataType* getPercentMargin() const;

  // Logging
  // FIXME(scb) - verify output is useful
  std::string toString() const;

  // no default ctor, no copy
  ScaleAccumRender() = delete;
  ScaleAccumRender(const ScaleAccumRender&) = delete;
  ScaleAccumRender& operator=(const ScaleAccumRender&) = delete;

 private:
  BaseScale& _prntScale;
  AccumulatorType _type;
  QueryRendererContext& _ctx;

  bool _typeChanged;
  bool _scalePropsChanged;

  class PerGpuData;
  using PerGpuDataMap = std::map<GpuId, PerGpuData>;

  PerGpuDataMap _perGpuData;

  uint32_t _numVals;
  uint32_t _numTextures;
  bool _numValsChanged;
  bool _numTexturesChanged;

  // dirty flag for the accum 2nd pass shader
  bool _shaderDirty;

  // changed flags that affect the accum 2nd pass shader
  void _setTypeChanged() {
    _shaderDirty = true;
    _typeChanged = true;
  }
  void _setScalePropsChanged() {
    _shaderDirty = true;
    _scalePropsChanged = true;
  }
  void _setNumValsChanged() {
    _shaderDirty = true;
    _numValsChanged = true;
  }
  void _setFindDensityExtentsChanged() { _shaderDirty = true; }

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

  // Subroutine maps for non-spirv mode
  GfxDriver::SubroutineMap _subroutineMap_Single;
  GfxDriver::SubroutineMap _subroutineMap_Multi;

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

  // TODO(scb) - a better approach might be to have a list/set of things in QRC that
  // needs to init/destroy gpu resources. This would simplify the call once problem
  // while also creating a centralized point (the list iterator) to track down
  // leakages and such. We can use std::function objects for the actual init/clear
  // functions, but I would wrap these in a light interface class and store that
  // instead of a tuple of function pointers (easier to add debugging, reflection,
  // etc. stuff to an interface struct/class)
  bool _justBuilt;

  void _clearResources();

  RenderAccumStats _runExtentsPass(const GfxDriver::DeviceContext& device_context,
                                   const AccumExtentsMaterials& materials,
                                   GfxDriver::Texture2d* extentTx,
                                   const GfxDriver::Texture2d* tx,
                                   const GfxDriver::Texture2dArray* txArray,
                                   bool calcStdDev);

  std::string _getSubroutineName() const;

  // Build the full-screen shader that will gather the results from the
  // first accumulation pass and generate a final color mapped image
  // numTextures is per-gpu, tex-arrays are for multi-gpu or distributed compositors
  using ShaderBuilderPair = std::pair<GfxDriver::ShaderManager::BuilderShPtrVector,
                                      GfxDriver::ShaderManager::BuilderShPtrVector>;
  ShaderBuilderPair _get2ndPassShaderBuilders(uint32_t numTextures);

  void _buildSubroutineBindings(GfxDriver::ShaderManager::Builder& builder);

  std::string _getPercentCategoryUniformName() const;
  std::string _getPercentMarginUniformName() const;

  void _setNumVals(const uint32_t numVals);
  uint32_t _getNumTextures();
};

}  // namespace QueryRenderer
