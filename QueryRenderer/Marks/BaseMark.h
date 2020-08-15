#ifndef QUERYRENDERER_MARKS_MARK_H_
#define QUERYRENDERER_MARKS_MARK_H_

#include "../PerGpuData.h"
#include "../Types.h"
#include "Enums.h"
#include "RenderProperty.h"

#include <GfxDriver/DeviceContext.h>
#include <GfxDriver/Pipeline/PipelineDescriptor.h>
#include <GfxDriver/RenderLogger.h>
#include <GfxDriver/ShaderCompiler/ShaderManager.h>
#include <GfxDriver/Types.h>

#include <boost/multi_index_container.hpp>

#include "rapidjson/document.h"
#include "rapidjson/pointer.h"

namespace QueryRenderer {

class MarkProjectionShaderPolicy;

class BaseMark {
 protected:
  class PerGpuData;

 public:
  // for multi-index hash-by-property-name tag
  struct PropertyName {};
  using PropMap = boost::multi_index_container<
      const BaseRenderProperty*,
      boost::multi_index::indexed_by<
          boost::multi_index::ordered_unique<
              boost::multi_index::identity<const BaseRenderProperty*>>,

          boost::multi_index::hashed_unique<
              boost::multi_index::tag<PropertyName>,
              boost::multi_index::const_mem_fun<BaseRenderProperty,
                                                std::string,
                                                &BaseRenderProperty::getName>>>>;
  using PropMap_by_Name = PropMap::index<PropertyName>::type;

  BaseMark(GeomType geomType,
           QueryRendererContext& ctx,
           const JSONLocation& obj_loc,
           QueryDataTableBaseType baseType,
           bool mustUseDataRef);
  virtual ~BaseMark();

  GeomType getType() { return _type; }
  size_t numGpus() const { return _perGpuData.size(); }
  std::set<GpuId> getUsedGpus() const { return _initUnusedGpus(); }

  void setShaderDirty() { _shaderDirty = true; }
  void setPropsDirty() { _propsDirty = true; }
  void setPipelinesDirty() { _pipelinesDirty = true; }
  void setUniformsDirty() { _uniformsDirty = true; }

  const QueryDataTableShPtr getDataPtr() const { return _dataPtr; }
  const std::unordered_set<QueryDataTableShPtr> getDataRefs() const;
  const std::unordered_set<ScaleShPtr> getScaleRefs() const;

  bool hasProjection() const;
  ProjectionShPtr getProjection() const;
  void setProjection(const std::string& projectionName, ProjectionShPtr projectionPtr);

  bool hasAccumulator() const;
  std::string getAccumulatorScaleName() const;
  ScaleShPtr getAccumulatorScale() const;

  // set/clear accumulator should only be called by render property
  // TODO(croot): make these functions private and make render properties friends?
  void setAccumulatorScale(const ScaleShPtr& scalePtr, const ScaleRefShPtr& scaleRefPtr);
  void clearAccumulatorScale();

  virtual bool draw(const GfxDriver::DeviceContext& deviceContext,
                    const PerGpuData& markGpuData,
                    gfx::Framebuffer& framebuffer) = 0;

  void setInvalidKey(const int64_t invalidKey) { _invalidKey = invalidKey; }

  bool updateFromJSONObj(const JSONLocation& obj_loc);
  void update();

  struct CoordAttrInfo2d {
    const RenderProperty<float>* const x_prop;
    const RenderProperty<float>* const y_prop;

    CoordAttrInfo2d(const RenderProperty<float>* in_x_prop,
                    const RenderProperty<float>* in_y_prop)
        : x_prop(in_x_prop), y_prop(in_y_prop) {}

    static OptionalStr constructOptFromPropCoord(const RenderProperty<float>& coord_prop);

    OptionalStr getXAttr() const;
    OptionalStr getYAttr() const;
  };
  virtual std::vector<CoordAttrInfo2d> getCoordProps() const;

  virtual operator std::string() const = 0;

  struct PropBufferState {
    BaseRenderPropertyConstSet vboProps;
    BaseRenderPropertyConstSet ssboProps;
    BaseRenderPropertyConstSet uniformProps;
    BaseRenderPropertyConstSet decimalProps;

    BaseRenderPropertyConstSet getAllUsedProps() const;
    void clear() {
      vboProps.clear();
      ssboProps.clear();
      uniformProps.clear();
      decimalProps.clear();
    }
  };

 protected:
  using ValidateFunc = std::function<void(const std::string&, const JSONLocation&)>;
  using JSONParseCBFunc = std::function<void(const JSONLocation&)>;
  static JSONLocation initPropFromJSONObj(const QueryRendererContext* ctx,
                                          const QueryDataTableShPtr& dataPtr,
                                          const bool dataChanged,
                                          const JSONLocation& prop_loc,
                                          BaseRenderProperty* prop,
                                          const rapidjson::Pointer& propertiesJsonPath,
                                          ValidateFunc validateTypeFunc = nullptr,
                                          JSONParseCBFunc postUpdateFunc = nullptr,
                                          JSONParseCBFunc postDataUpdateFunc = nullptr,
                                          JSONParseCBFunc postUpToDateFunc = nullptr,
                                          JSONParseCBFunc postEmptyFunc = nullptr);

  static ValidateFunc validateNumPropFunc(BaseMark& mark);
  static ValidateFunc validateColorPropFunc(BaseMark& mark);
  static ValidateFunc validateEnumPropFunc(BaseMark& mark);

  GeomType _type;

  // all query-based shaders should have a "key"

  KeyRenderProperty _key;
  int64_t _invalidKey;

  QueryDataTableShPtr _dataPtr;

  class PerGpuData : public BasePerGpuData {
   public:
    // Standard Mark components
    std::vector<GfxDriver::MaterialUqPtr> fillMaterials;
    std::vector<GfxDriver::MaterialUqPtr> strokeMaterials;
    std::vector<GfxDriver::PrimitiveAssemblyUqPtr> fillPrimitiveAssemblies;
    std::vector<GfxDriver::PrimitiveAssemblyUqPtr> strokePrimitiveAssemblies;

    std::vector<GfxDriver::resource_ptr<GfxDriver::Pipeline>> pipelines;

    // Legacy Symbols (geometry) only
    GfxDriver::resource_ptr<GfxDriver::BufferWrapper> instancedGeomVboPtr;
    GfxDriver::resource_ptr<GfxDriver::BufferWrapper> instancedGeomIboPtr;

    explicit PerGpuData(RootPerGpuData& rootData) : BasePerGpuData(rootData) {}

    ~PerGpuData() override {
      // need to make active to properly delete all GL resources
      // TODO(croot): reset to previously active device?
      ::GfxDriver::DeviceContext::ContextGuard ctx_guard(&getDeviceContext(), false);
      if (instancedGeomVboPtr) {
        getDeviceContext().getResourceManager().destroyBuffer(
            std::move(instancedGeomVboPtr));
      }
      if (instancedGeomIboPtr) {
        getDeviceContext().getResourceManager().destroyBuffer(
            std::move(instancedGeomIboPtr));
      }
      destroyPipelines();
    }

    void destroyPipelines() {
      for (auto& pipeline : pipelines) {
        if (pipeline) {
          getDeviceContext().getResourceManager().destroyPipeline(std::move(pipeline));
        }
      }
      pipelines.clear();
    }
    void cloneShaders(PerGpuData& dest);
  };

  using PerGpuDataMap = std::map<GpuId, PerGpuData>;
  using ShaderBuilder = ::GfxDriver::ShaderManager::Builder;
  using shaderBuilderUqPtr = ::GfxDriver::ShaderManager::BuilderUqPtr;
  using ShaderBuilderVector = ::GfxDriver::ShaderManager::BuilderUqPtrVector;

  PerGpuDataMap _perGpuData;
  QueryRendererContext& _ctx;
  QueryDataTableBaseType _baseType;

  rapidjson::Pointer _dataPtrJsonPath;
  rapidjson::Pointer _propertiesJsonPath;
  rapidjson::Pointer _transformPtrJsonPath;
  rapidjson::Pointer _jsonPath;

  bool _isEmpty;
  bool _shaderDirty;
  bool _propsDirty;
  bool _pipelinesDirty;
  bool _uniformsDirty;

  PropBufferState _propBufLocState;

  // common mark properties
  void _initIds(const bool dataChanged);
  std::vector<RenderProperty<uint64_t>> _ids;
  RenderProperty<float> _x;
  RenderProperty<float> _y;
  RenderProperty<float> _opacity;

  bool _initFromJSONObj(const JSONLocation& obj_loc, bool mustUseDataRef);

  void _initTransformsFromJSONObj(const JSONLocation& obj_loc,
                                  const std::vector<CoordAttrInfo2d>& coord_props);

  void _initGpuResources(const QueryRendererContext& ctx, bool initializing = true);

  virtual BaseRenderPropertyConstSet _getUsedProps() const = 0;

  void _updateProps(const BaseRenderPropertyConstSet& usedProps);
  void _insertAccumulationShaderCode(ShaderBuilder& fragBuilder);
  void _setKeyInShaderBuilder(ShaderBuilder& builder);
  void _setColorConvertSubroutines(ShaderBuilder& builder,
                                   const ColorRenderProperty& colorProp);

  void _setProjectionUniformAttributes(GfxDriver::Material& activeMaterial);
  void _bindIDPropUniformAttributes(GfxDriver::Material& activeMaterial);
  void _bindKeyPropUniformAttributes(GfxDriver::Material& activeMaterial);

  void _insertPropertyCodeInShaderBuilders(
      ShaderBuilderVector& builders,
      const BaseRenderPropertyConstSet& props,
      const MarkProjectionShaderPolicy& projection_policy,
      const std::string* ssboName = nullptr,
      const std::string* ssboInstanceName = nullptr);

  virtual void _dataRefUpdateCB(RefEventType refEventType, const RefObjShPtr& refObjPtr);

 private:
  void _updatePrimitiveAssemblies(const std::shared_ptr<SqlQueryDataTableJSON>& dataPtr,
                                  const bool forceFill,
                                  const bool forceStroke);
  void _updateUniformProperties();

  virtual void _initPropertiesFromJSONObj(const JSONLocation& obj_loc,
                                          const bool dataChanged,
                                          const bool init) = 0;
  virtual void _updateShader() = 0;
  virtual void _setUniformAttributes(PerGpuData& gpuData) = 0;

  virtual void _updatePipelines();

  virtual void _buildPipelineDescriptors() = 0;
  virtual void _buildPipelines(PerGpuData& gpuData) = 0;
  virtual void _buildFillPrimitiveAssemblies(PerGpuData& gpuData);
  virtual void _buildStrokePrimitiveAssemblies(PerGpuData& gpuData);

  std::set<GpuId> _initUnusedGpus() const;

  virtual void _updateRenderPropertyGpuResources(const QueryRendererContext& ctx,
                                                 const std::set<GpuId>& usedGpus,
                                                 const std::set<GpuId>& unusedGpus) = 0;

  void _unsubscribeFromProjectionEvent();
  void _subscribeToProjectionEvent(const ProjectionShPtr& projectionPtr);
  void _projectionRefUpdateCB(RefEventType refEventType, const RefObjShPtr& refObjPtr);
  void _updateProjectionPtr(ProjectionShPtr projectionPtr);

  void _clearProjection();
  void _clearTransforms();

  void _updateDataPtr(QueryDataTableShPtr& dataPtr);
  void _unsubscribeFromDataEvent();
  void _subscribeToDataEvent();

  bool _hasPackedPixelCoordDataColumn(std::string& name) const;

  ScaleWkPtr _activeAccumulator;
  ProjectionWkPtr _activeProjection;
  RefCallbackId _projectionRefSubscriptionId = 0;
  RefCallbackId _dataRefSubscriptionId = 0;

  friend class QueryRendererContext;
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_MARKS_MARK_H_
