#ifndef QUERYRENDERER_BASEXFORM_H_
#define QUERYRENDERER_BASEXFORM_H_

#include "../BaseQueryDataTable.h"
#include "Enums.h"
#include "Types.h"

namespace QueryRenderer {

class BaseXform : public BaseQueryDataTable {
 public:
  ~BaseXform() override {}

  bool hasAttribute(const std::string& attrName) const final;
  std::set<std::string> getAllAttrNames() const final;
  QueryLayoutBufferWkPtr getAttributeDataBuffer(const GpuId& gpuId,
                                                const std::string& attrName) final;
  std::map<GpuId, QueryLayoutBufferWkPtr> getAttributeDataBuffers(
      const std::string& attrName) final;

  SQLTypeInfo getAttributeTypeInfo(const std::string& attrName) const final;
  QueryDataType getAttributeType(const std::string& attrName) const final;
  ::GfxDriver::BufferAttrType getAttributeGLType(const std::string& attrName) const final;
  ::GfxDriver::BufferLayoutShPtr getAttributeGLDataLayout(
      const std::string& attrName) final;
  std::set<GpuId> getUsedGpuIds() const final;

  virtual XformType getXformType() const = 0;
  virtual bool hasOutput(const std::string& output) const = 0;
  virtual const XformOpShPtr getOutputOp(const std::string& output) const = 0;
  virtual std::set<std::string> getAllOutputNames() const = 0;

  std::string getSourceDataTableName() const;
  const QueryDataTableShPtr getInputDataTable() const { return _dataPtr; }

  const QueryDataLayoutShPtr getOutputsDataLayout() const {
    CHECK(_dataLayoutPtr);
    return _dataLayoutPtr;
  }

 protected:
  BaseXform(const QueryRendererContext& ctx, const QueryDataTableShPtr& dataPtr)
      : BaseQueryDataTable(QueryDataTableType::TRANSFORMED,
                           QueryDataTableBaseType::BASIC_VBO)
      , _ctx(ctx)
      , _dataPtr(dataPtr)
      , _initialized(false) {}
  const QueryRendererContext& _ctx;
  QueryDataTableShPtr _dataPtr;
  QueryDataLayoutShPtr _dataLayoutPtr;
  bool _initialized;

 private:
  void initialize(const XformShPtr& ptr, const JSONLocation& obj_loc);
  virtual void _initialize(const XformShPtr& ptr, const JSONLocation& obj_loc) = 0;
  bool _initGpuResources(const GlobalRenderContext& globalContext) final;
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
  friend XformShPtr createTransform(const QueryRendererContext&,
                                    const QueryDataTableShPtr&,
                                    const JSONLocation&);
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_BASEXFORM_H_
