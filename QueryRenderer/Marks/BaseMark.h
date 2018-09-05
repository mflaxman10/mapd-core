#ifndef QUERYRENDERER_MARKS_MARK_H_
#define QUERYRENDERER_MARKS_MARK_H_

#include "../PerGpuData.h"
#include "../Types.h"
#include "Enums.h"
#include "RenderProperty.h"

#include <Rendering/Renderer/GL/GLRenderer.h>

#include <boost/multi_index_container.hpp>

#include "rapidjson/document.h"
#include "rapidjson/pointer.h"

namespace QueryRenderer {

using ::Rendering::GL::Resources::GLShader;

class MarkProjectionShaderPolicy;

class BaseMark {
 public:
  // for multi-index hash-by-property-name tag
  struct PropertyName {};
  typedef boost::multi_index_container<
      const BaseRenderProperty*,
      boost::multi_index::indexed_by<
          boost::multi_index::ordered_unique<
              boost::multi_index::identity<const BaseRenderProperty*>>,

          boost::multi_index::hashed_unique<
              boost::multi_index::tag<PropertyName>,
              boost::multi_index::const_mem_fun<BaseRenderProperty,
                                                std::string,
                                                &BaseRenderProperty::getName>>>>
      PropMap;
  using PropMap_by_Name = PropMap::index<PropertyName>::type;

  BaseMark(GeomType geomType,
           const QueryRendererContextShPtr& ctx,
           const rapidjson::Value& obj,
           const rapidjson::Pointer& objPath,
           QueryDataTableBaseType baseType,
           bool mustUseDataRef);
  virtual ~BaseMark();

  GeomType getType() { return _type; }
  size_t numGpus() const { return _perGpuData.size(); }
  std::set<GpuId> getUsedGpus() const { return _initUnusedGpus(); }

  void setShaderDirty() { _shaderDirty = true; }
  void setPropsDirty() { _propsDirty = true; }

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

  virtual bool draw(::Rendering::GL::GLRenderer* renderer, const GpuId& gpuId) = 0;

  void setInvalidKey(const int64_t invalidKey) { _invalidKey = invalidKey; }

  bool updateFromJSONObj(const rapidjson::Value& obj, const rapidjson::Pointer& objPath);
  void update();

  virtual operator std::string() const = 0;

 protected:
  static rapidjson::Value::ConstMemberIterator initPropFromJSONObj(
      const QueryRendererContextShPtr& ctx,
      const QueryDataTableShPtr& dataPtr,
      const bool dataChanged,
      const rapidjson::Value& propObj,
      BaseRenderProperty* prop,
      rapidjson::Pointer& propJsonPath,
      const rapidjson::Pointer& propertiesJsonPath,
      std::function<void(const std::string& propName, const rapidjson::Value&)>
          validateTypeFunc = nullptr,
      std::function<void(const rapidjson::Value&)> postUpdateFunc = nullptr,
      std::function<void(const rapidjson::Value&)> postDataUpdateFunc = nullptr,
      std::function<void(const rapidjson::Value&)> postUpToDateFunc = nullptr,
      std::function<void(const rapidjson::Value&)> postEmptyFunc = nullptr);

  static void initIdPropertyFromJSONObj(BaseMark& mark,
                                        RenderProperty<uint64_t>& id,
                                        rapidjson::Pointer& idJsonPath,
                                        const bool dataChanged,
                                        const rapidjson::Value& propObj);

  static std::function<void(const std::string& propName, const rapidjson::Value& jsonval)>
  validateNumPropFunc(BaseMark& mark);
  static std::function<void(const std::string& propName, const rapidjson::Value& jsonval)>
  validateColorPropFunc(BaseMark& mark);
  static std::function<void(const std::string& propName, const rapidjson::Value& jsonval)>
  validateEnumPropFunc(BaseMark& mark);

  static std::string addProjectionFuncRegexToProp(const std::string& propName,
                                                  const std::string& propFuncName);

  GeomType _type;

  // all query-based shaders should have a "key"

  KeyRenderProperty _key;
  int64_t _invalidKey;

  QueryDataTableShPtr _dataPtr;

  struct PerGpuData : BasePerGpuData {
    ::Rendering::GL::Resources::GLShaderShPtr shaderPtr;
    ::Rendering::GL::Resources::GLVertexArrayShPtr vaoPtr;
    ::Rendering::GL::Resources::GLShaderShPtr strokeShaderPtr;
    ::Rendering::GL::Resources::GLVertexArrayShPtr strokeVaoPtr;
    ::Rendering::GL::Resources::GLVertexBufferShPtr instancedGeomVboPtr;
    ::Rendering::GL::Resources::GLIndexBufferShPtr instancedGeomIboPtr;
    std::vector<::Rendering::GL::Resources::GLShaderShPtr> extraFillShaders;
    std::vector<::Rendering::GL::Resources::GLVertexArrayShPtr> extraFillVaos;
    std::vector<::Rendering::GL::Resources::GLShaderShPtr> extraStrokeShaders;
    std::vector<::Rendering::GL::Resources::GLVertexArrayShPtr> extraStrokeVaos;

    PerGpuData() : BasePerGpuData() {}
    explicit PerGpuData(
        const RootPerGpuDataShPtr& rootData,
        const ::Rendering::GL::Resources::GLShaderShPtr& shaderPtr = nullptr,
        const ::Rendering::GL::Resources::GLShaderShPtr& strokeShaderPtr = nullptr)
        : BasePerGpuData(rootData)
        , shaderPtr(shaderPtr)
        , strokeShaderPtr(strokeShaderPtr) {}
    explicit PerGpuData(
        const BasePerGpuData& data,
        const ::Rendering::GL::Resources::GLShaderShPtr& shaderPtr = nullptr,
        const ::Rendering::GL::Resources::GLShaderShPtr& strokeShaderPtr = nullptr)
        : BasePerGpuData(data), shaderPtr(shaderPtr), strokeShaderPtr(strokeShaderPtr) {}
    PerGpuData(const PerGpuData& data)
        : BasePerGpuData(data)
        , shaderPtr(data.shaderPtr)
        , vaoPtr(data.vaoPtr)
        , strokeShaderPtr(data.strokeShaderPtr)
        , strokeVaoPtr(data.strokeVaoPtr) {}
    PerGpuData(PerGpuData&& data)
        : BasePerGpuData(std::move(data))
        , shaderPtr(std::move(data.shaderPtr))
        , vaoPtr(std::move(data.vaoPtr))
        , strokeShaderPtr(std::move(data.strokeShaderPtr))
        , strokeVaoPtr(std::move(data.strokeVaoPtr)) {}

    ~PerGpuData() {
      // need to make active to properly delete all GL resources
      // TODO(croot): reset to previously active renderer?
      ::Rendering::Renderer::ContextGuard ctx_guard(getRendererShPtr().get(), false);
    }
  };
  typedef std::map<GpuId, PerGpuData> PerGpuDataMap;

  PerGpuDataMap _perGpuData;
  QueryRendererContextShPtr _ctx;
  QueryDataTableBaseType _baseType;

  rapidjson::Pointer _dataPtrJsonPath;
  rapidjson::Pointer _propertiesJsonPath;
  rapidjson::Pointer _transformPtrJsonPath;
  rapidjson::Pointer _jsonPath;

  bool _isEmpty;
  bool _shaderDirty;
  bool _propsDirty;

  PropMap _vboProps;
  PropMap _ssboProps;
  PropMap _uniformProps;
  PropMap _decimalProps;

  // common mark properties
  RenderProperty<uint64_t> _id;
  rapidjson::Pointer _idJsonPath;

  RenderProperty<float> _x;
  rapidjson::Pointer _xJsonPath;

  RenderProperty<float> _y;
  rapidjson::Pointer _yJsonPath;

  RenderProperty<float> _opacity;
  rapidjson::Pointer _opacityJsonPath;

  bool _initFromJSONObj(const rapidjson::Value& obj,
                        const rapidjson::Pointer& objPath,
                        bool mustUseDataRef);

  void _initGpuResources(const QueryRendererContext* ctx, bool initializing = true);
  void _postJSONUpdate() {}

  virtual BaseRenderPropertyConstSet _getUsedProps() const = 0;

  void _updateProps(const BaseRenderPropertyConstSet& usedProps, bool force = false);
  void _insertAccumulationShaderCode(std::string& vertSrc, std::string& fragSrc);
  void _setKeyInShaderSrc(std::string& shaderSrc);

  void _bindUniformProperties(GLShader* activeShader);
  void _bindIDPropUniformAttributes(GLShader* activeShader);
  void _bindKeyPropUniformAttributes(GLShader* activeShader);
  void _setColorConvertSubroutines(GLShader* activeShader,
                                   const ColorRenderProperty& colorProp,
                                   GLShader::SubroutineMap& subroutineMap);

  void _insertPropertyCodeInShaderSrcs(
      std::vector<std::string>& shaderSrcs,
      const BaseRenderPropertyConstSet props,
      const MarkProjectionShaderPolicy& projection_policy,
      const std::string* ssboName = nullptr,
      const std::string* ssboInstanceName = nullptr);
  virtual void _dataRefUpdateCB(RefEventType refEventType, const RefObjShPtr& refObjPtr);

 private:
  void _buildVertexArrayObjectFromProperties(
      const std::shared_ptr<SqlQueryDataTableJSON>& dataPtr,
      const bool forceFill,
      const bool forceStroke);

  virtual void _initPropertiesFromJSONObj(const rapidjson::Value& obj,
                                          const rapidjson::Pointer& objPath,
                                          const bool dataChanged,
                                          const bool init) = 0;
  virtual void _updateShader() = 0;

  virtual void _buildFillVAO(const GpuId& gpuId,
                             ::Rendering::GL::GLRenderer* renderer,
                             ::Rendering::GL::GLResourceManagerShPtr& rsrcMgr,
                             PerGpuData& gpuData);
  virtual void _buildStrokeVAO(const GpuId& gpuId,
                               ::Rendering::GL::GLRenderer* renderer,
                               ::Rendering::GL::GLResourceManagerShPtr& rsrcMgr,
                               PerGpuData& gpuData);

  std::set<GpuId> _initUnusedGpus() const;

  virtual void _updateRenderPropertyGpuResources(const QueryRendererContext* ctx,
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

  ScaleWkPtr _activeAccumulator;
  ProjectionWkPtr _activeProjection;
  RefCallbackId _projectionRefSubscriptionId = 0;
  RefCallbackId _dataRefSubscriptionId = 0;

  friend class QueryRendererContext;
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_MARKS_MARK_H_
