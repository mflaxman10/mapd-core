#pragma once

#include <set>

#include <rapidjson/pointer.h>

#include "GfxDriver/Pipeline/Types.h"
#include "GfxDriver/TypeGLSL.h"
#include "QueryRenderer/Data/Types.h"
#include "QueryRenderer/Interop/Types.h"
#include "QueryRenderer/JSONRefObject.h"  // for RefCallbackId
#include "QueryRenderer/Marks/Types.h"
#include "QueryRenderer/PerGpuData.h"
#include "QueryRenderer/Scales/BaseScaleRef.h"
#include "QueryRenderer/Scales/Types.h"
#include "QueryRenderer/Types.h"

namespace QueryRenderer {

class BaseRenderProperty {
 public:
  enum class ChangeType {
    kStructure,  // Scale changed or anything requiring a new shader build
    kData,       // Query or some other significant change that *may* require a shader or
                 // primitive assembly rebuild
    kValues      // Internal changes that may result in uniform updates
  };

  // API facade to parent BaseMark
  class BaseMarkFacade {
   public:
    virtual ~BaseMarkFacade() = default;

    // Used for error message construction
    virtual GeomType getType() = 0;

    // DataTable pointer required for JSON parsing
    virtual QueryDataTableShPtr getDataPtr() = 0;

    // General change notification for resource dirtying (shaders, uniforms, etc)
    virtual void notifyChanged(ChangeType type) = 0;

    // Notify Mark of accumulator changes
    // Marks are restricted to one accumulator so must be notified on changes
    virtual void setAccumulatorFromScale(const ScaleShPtr scale,
                                         const ScaleRefShPtr scale_ref) = 0;
    virtual void clearAccumulatorFromScale(const ScaleShPtr scale) = 0;
  };

  BaseRenderProperty(const std::string& name,
                     QueryRendererContext& ctx,
                     BaseMarkFacade& mark_facade,
                     const bool use_scale = true,
                     const bool flexible_type = true,
                     const bool allows_accumulator_scale = false,
                     const bool allows_non_color_strings = false,
                     const bool reset_on_empty_data_update = false)
      : name_{name}
      , get_glsl_func_name_{"get" + name_}
      , mark_facade_{mark_facade}
      , use_scale_{use_scale}
      , allows_accumulator_scale_{allows_accumulator_scale}
      , allows_non_color_strings_{allows_non_color_strings}
      , decimal_exp_scale_{0}
      , vbo_attr_name_{""}
      , real_col_id_{-1}
      , real_table_id_{-1}
      , per_gpu_data_{}
      , vbo_init_type_{VboInitType::kUndefined}
      , data_{nullptr}
      , ctx_{ctx}
      , in_type_{nullptr}
      , out_type_{nullptr}
      , scale_config_{nullptr}
      , flexible_type_{flexible_type}
      , scale_ref_subscription_id_{0}
      , data_ref_subscription_id_{0}
      , reset_on_empty_data_update_(reset_on_empty_data_update) {}

  virtual ~BaseRenderProperty();

  void initializeFromJSONObj(const JSONLocation& obj_loc,
                             const QueryDataTableShPtr& data);

  bool initializeFromData(const std::string& attr_name, const QueryDataTableShPtr& data);

  inline rapidjson::Pointer getJsonPath() const { return json_path_; }
  inline void updateJsonPath(const rapidjson::Pointer& path) { json_path_ = path; }

  int size(const GpuId& gpu_id) const;

  const std::string& getName() const { return name_; }

  const std::string& getGLSLFunc() const { return get_glsl_func_name_; }

  const gfx::TypeGLSLShPtr& getInTypeGLSL() const;
  const gfx::TypeGLSLShPtr& getOutTypeGLSL() const;

  bool hasVboPtr() const;
  bool hasVboPtr(const GpuId& gpu_id) const;

  bool hasSsboPtr() const;
  bool hasSsboPtr(const GpuId& gpu_id) const;

  bool isDecimal() const { return decimal_exp_scale_ != 0; }

  gfx::TypeGLSLShPtr getDecimalTypeGLSL() const {
    return std::make_shared<gfx::TypeGLSL<double, 1>>();
  }

  bool isUndefined() const { return !in_type_ && !out_type_; }

  bool isDataDriven() const { return hasVboPtr() || hasSsboPtr() || usesScaleConfig(); }

  void clear() {
    clearReferences();
    json_path_ = rapidjson::Pointer();
  }

  QueryVertexBufferShPtr getVboPtr(const GpuId& gpu_id) const;
  QueryVertexBufferShPtr getVboPtr() const;

  QueryShaderStorageBufferShPtr getSsboPtr(const GpuId& gpu_id) const;
  QueryShaderStorageBufferShPtr getSsboPtr() const;

  bool usesScaleConfig() const { return (scale_config_ != nullptr || scale_ != nullptr); }
  ScaleShPtr getScale() const {
    return (scale_ ? scale_ : (scale_config_ ? scale_config_->getScalePtr() : nullptr));
  }

  const ScaleRefShPtr& getScaleReference() const { return scale_config_; }
  bool hasAccumulatorScale() const {
    return (scale_config_ ? scale_config_->hasAccumulator() : false);
  }

  void addToPrimitiveAssemblyAttrInfo(const GpuId& gpu_id,
                                      gfx::PrimitiveAssemblyAttrInfo& attr_info) const;

  virtual void setUniformAttribute(gfx::Material& active_material,
                                   const std::string& uniform_attr_name) const = 0;

  void setDecimalScaleUniformAttribute(gfx::Material& active_material) const;

  std::string getDataColumnName() const { return vbo_attr_name_; }
  const std::string& getDataColumnNameRef() const { return vbo_attr_name_; }
  const QueryDataTableShPtr& getDataTablePtr() const { return data_; }

  bool initGpuResources(const std::vector<GpuId>& add_gpus,
                        const std::vector<GpuId>& remove_gpus);

  virtual QueryDataType getDataType() const = 0;
  virtual operator std::string() const = 0;

 protected:
  enum class VboInitType { kFromValue = 0, kFromDataRef, kFromScaleRef, kUndefined };

  std::string name_;
  std::string get_glsl_func_name_;
  BaseMarkFacade& mark_facade_;
  rapidjson::Pointer json_path_;
  const bool use_scale_;
  const bool allows_accumulator_scale_;
  const bool allows_non_color_strings_;
  uint64_t decimal_exp_scale_;

  std::string vbo_attr_name_;
  int real_col_id_;
  int real_table_id_;

  class PerGpuData : public BasePerGpuData {
   public:
    QueryVertexBufferWkPtr vbo;
    QueryShaderStorageBufferWkPtr ssbo;

    explicit PerGpuData(RootPerGpuData& root_data,
                        const QueryVertexBufferShPtr& vbo = nullptr,
                        const QueryShaderStorageBufferShPtr& ssbo = nullptr)
        : BasePerGpuData{root_data}, vbo{vbo}, ssbo{ssbo} {}

    ~PerGpuData() override = default;
  };
  using PerGpuDataMap = std::map<GpuId, PerGpuData>;

  PerGpuDataMap per_gpu_data_;

  VboInitType vbo_init_type_;
  QueryDataTableShPtr data_;

  QueryRendererContext& ctx_;

  gfx::TypeGLSLShPtr in_type_;
  gfx::TypeGLSLShPtr out_type_;

  ScaleRefShPtr scale_config_;
  ScaleShPtr scale_;

  const bool flexible_type_;

  rapidjson::Pointer field_json_path_;
  rapidjson::Pointer value_json_path_;
  rapidjson::Pointer scale_json_path_;

  RefCallbackId scale_ref_subscription_id_;
  RefCallbackId data_ref_subscription_id_;

  virtual void initScaleFromJSONObj(const JSONLocation& obj_loc) = 0;
  virtual void initFromJSONObj(const JSONLocation& obj) {}
  virtual void initValueFromJSONObj(const JSONLocation& obj_loc,
                                    const bool has_scale,
                                    const bool reset_types = false) = 0;
  virtual void validateValue(const bool has_scale,
                             const rapidjson::Pointer& value_path) = 0;
  virtual void resetValue() = 0;
  virtual bool resetTypes(const bool reset_in_type = true,
                          const bool reset_out_type = true) = 0;
  virtual std::pair<bool, bool> initTypeFromBuffer(const bool has_scale = false) = 0;
  virtual void validateScale() = 0;
  virtual void scaleRefUpdateCB(RefEventType ref_event_type,
                                const RefObjShPtr& ref_obj) = 0;
  virtual void updateScalePtr(const ScaleShPtr& scale);

  virtual gfx::TypeGLSLShPtr createDefaultType() const = 0;
  virtual bool validateInType(const gfx::TypeGLSLShPtr& type) = 0;
  virtual bool validateOutType(const gfx::TypeGLSLShPtr& type) = 0;

  virtual void dataRefUpdateCB(RefEventType ref_event_type, const RefObjShPtr& ref_obj);
  void clearFieldPath();
  void clearDataPtr();
  void clearScalePtr();
  void clearScalePtrForReplacement(const ScaleShPtr& scale);

  bool checkAccumulator(const ScaleShPtr& scale);
  void setAccumulatorFromScale(const ScaleShPtr& scale);
  void clearAccumulatorFromScale(const ScaleShPtr& scale);
  void unsubscribeFromScaleEvent(const ScaleShPtr& scale);
  void unsubscribeFromDataEvent();
  void notifyChanged(ChangeType type);

  std::string printInfo() const;

 private:
  const bool reset_on_empty_data_update_;

  bool initBuffers(const std::map<GpuId, QueryLayoutBufferWkPtr>& buffer_map);
  bool internalInitFromData(const std::string& attr_name,
                            const QueryDataTableShPtr& data,
                            const bool has_scale,
                            const bool updating_scale);

  virtual void clearReferences() = 0;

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

}  // namespace QueryRenderer
