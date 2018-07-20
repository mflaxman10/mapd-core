#ifndef QUERYRENDERER_BASEXFORM_H_
#define QUERYRENDERER_BASEXFORM_H_

#include "../BaseQueryDataTable.h"
#include "Enums.h"
#include "Types.h"

namespace QueryRenderer {

class BaseXform : public BaseQueryDataTable {
 public:
  virtual ~BaseXform() {}

  bool hasAttribute(const std::string& attrName) const final;
  std::set<std::string> getAllAttrNames() const final;
  QueryBufferWkPtr getAttributeDataBuffer(const GpuId& gpuId,
                                          const std::string& attrName) final;
  std::map<GpuId, QueryBufferWkPtr> getAttributeDataBuffers(
      const std::string& attrName) final;

  SQLTypeInfo getAttributeTypeInfo(const std::string& attrName) const final;
  QueryDataType getAttributeType(const std::string& attrName) const final;
  ::Rendering::GL::Resources::GLBufferAttrType getAttributeGLType(
      const std::string& attrName) const final;
  ::Rendering::GL::Resources::GLBufferLayoutShPtr getAttributeGLDataLayout(
      const std::string& attrName) final;
  std::set<GpuId> getUsedGpuIds() const final;

  virtual XformType getXformType() const = 0;
  virtual bool hasOutput(const std::string& output) const = 0;
  virtual const XformOpShPtr getOutputOp(const std::string& output) const = 0;
  virtual std::set<std::string> getAllOutputNames() const = 0;
  virtual operator std::string() const = 0;

  std::string getSourceDataTableName() const;
  const QueryDataTableShPtr getInputDataTable() const { return _dataPtr; }

  const QueryDataLayoutShPtr getOutputsDataLayout() const {
    CHECK(_dataLayoutPtr);
    return _dataLayoutPtr;
  }

 protected:
  BaseXform(const QueryRendererContextShPtr& ctx, const QueryDataTableShPtr& dataPtr)
      : BaseQueryDataTable(QueryDataTableType::TRANSFORMED,
                           QueryDataTableBaseType::BASIC_VBO)
      , _ctx(ctx)
      , _dataPtr(dataPtr)
      , _initialized(false) {}
  QueryRendererContextShPtr _ctx;
  QueryDataTableShPtr _dataPtr;
  QueryDataLayoutShPtr _dataLayoutPtr;
  bool _initialized;

 private:
  void initialize(const XformShPtr& ptr,
                  const rapidjson::Value& obj,
                  const rapidjson::Pointer& objPath);
  virtual void _initialize(const XformShPtr& ptr,
                           const rapidjson::Value& obj,
                           const rapidjson::Pointer& objPath) = 0;
  bool _initGpuResources(const RootCacheShPtr& qrmPerGpuDataPtr) final;
  void _markAggOpsDirtyAfterRenderStep(const std::string& evaluatorName);
  virtual void _markAggOpsDirtyAfterRenderStepInternal(
      const std::string& evaluatorName) = 0;

  void _clearNonPublicFacingOpDataAfterVegaUpdate();
  virtual void _clearNonPublicFacingOpDataAfterVegaUpdateInternal() {}

  static void _iterateThruXformHierarchy(
      const QueryDataTableShPtr& dataPtr,
      std::function<void(const BaseQueryDataTableJSON*)> reachedHeadNodeCB,
      std::function<void(BaseXform*)> reachedXformNodeCB);
  friend class QuerySourceDataTable;
  friend class XformOp;
  friend XformShPtr createTransform(const QueryRendererContextShPtr&,
                                    const QueryDataTableShPtr&,
                                    const rapidjson::Value&,
                                    const rapidjson::Pointer&);
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_BASEXFORM_H_
