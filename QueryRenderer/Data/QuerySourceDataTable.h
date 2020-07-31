#pragma once

#include "QueryRenderer/Data/BaseQueryDataTable.h"
#include "QueryRenderer/Data/Transforms/AggXform.h"
#include "QueryRenderer/Data/Transforms/FormulaXform.h"
#include "QueryRenderer/Data/Transforms/Types.h"
#include "QueryRenderer/Data/Types.h"

namespace QueryRenderer {

class QuerySourceDataTable : public BaseQueryDataTable, public BaseQueryDataTableJSON {
 public:
  QuerySourceDataTable(QueryRendererContext& ctx,
                       const std::string& name,
                       const JSONLocation& json_loc);
  ~QuerySourceDataTable() override = default;

  bool hasData() const final;
  int numRows(const GpuId gpu_id) final;
  bool hasAttribute(const std::string& attr_name) const final;
  std::set<std::string> getAllAttrNames() const final;
  QueryLayoutBufferWkPtr getAttributeDataBuffer(const GpuId gpu_id,
                                                const std::string& attr_name) final;
  std::map<GpuId, QueryLayoutBufferWkPtr> getAttributeDataBuffers(
      const std::string& attr_name) final;
  SQLTypeInfo getAttributeTypeInfo(const std::string& attr_name) const final;
  QueryDataType getAttributeType(const std::string& attr_name) const final;
  gfx::BufferAttrType getAttributeGLType(const std::string& attr_name) const final;
  gfx::BufferLayoutShPtr getAttributeGLDataLayout(const std::string& attr_name) final;
  std::set<GpuId> getUsedGpuIds() const final;

  QueryDataTableShPtr getSourceDataRef() const { return data_; }
  std::string getSourceTableName() const;

  OpType getAttributeOpType(const std::string& attr_name) const;
  bool isVectorAttribute(const std::string& attr_name) const;

  template <typename T,
            typename std::enable_if<std::integral_constant<
                bool,
                std::is_arithmetic<T>::value ||
                    std::is_same<std::string, typename std::remove_cv<T>::type>::value>::
                                        value>::type* = nullptr>
  std::vector<T> getTypedVectorData(const std::string& attr) const {
    CHECK(xform_);
    InteropBufferMgr mapped_buffers(_ctx.getCudaMgr(), _ctx.getGlobalContext());

    RUNTIME_EX_ASSERT(xform_->hasOutput(attr),
                      createJSONRefError("Cannot evaluate operator for \"" + attr +
                                         "\". The output does not exist."));

    auto op = xform_->getOutputOp(attr);
    CHECK(op);
    if (op->isVectorOp()) {
      auto eval_result = op->evaluateVector<T>(_name, &mapped_buffers);
      LOG_IF(INFO, !eval_result.eval_finished)
          << "Distributed transform evaluation for output \"" << attr
          << "\" will be continued on the "
          << (_ctx.isAggregatorRender() ? "leaves" : "aggregator") << ".";
      return eval_result.vector;
    }
    auto eval_result = op->evaluateValue<T>(_name, &mapped_buffers);
    LOG_IF(INFO, !eval_result.eval_finished)
        << "Distributed transform evaluation for output \"" << attr
        << "\" will be continued on the "
        << (_ctx.isAggregatorRender() ? "leaves" : "aggregator") << ".";
    return {eval_result.value};
  }

  template <typename T,
            typename std::enable_if<std::is_arithmetic<T>::value>::type* = nullptr>
  std::vector<T> getTypedVectorData(const std::vector<std::string>& attrs) const {
    CHECK(xform_);
    std::vector<T> rtn_vals;

    InteropBufferMgr mapped_buffers(_ctx.getCudaMgr(), _ctx.getGlobalContext());
    for (const auto& attr : attrs) {
      RUNTIME_EX_ASSERT(xform_->hasOutput(attr),
                        createJSONRefError("Cannot evaluate operator for \"" + attr +
                                           "\". The output does not exist."));

      auto op = xform_->getOutputOp(attr);
      CHECK(op);
      RUNTIME_EX_ASSERT(
          !op->isVectorOp(),
          createJSONRefError(
              "Cannot evaluate operator for \"" + attr +
              "\". It is an operator resulting in a array, which is not supported."));

      auto eval_result = op->evaluateValue<T>(_name, &mapped_buffers);
      LOG_IF(INFO, !eval_result.eval_finished)
          << "Distributed transform evaluation for output \"" << attr
          << "\" will be continued on the "
          << (_ctx.isAggregatorRender() ? "leaves" : "aggregator") << ".";

      rtn_vals.push_back(eval_result.value);
    }

    return rtn_vals;
  }

 private:
  QueryDataTableShPtr data_;
  XformShPtr xform_;
  rapidjson::Pointer json_source_path_;

  bool isInternalCacheUpToDate() final;
  void updateFromJSONObjInternal(const JSONLocation& json_loc,
                                 const bool force_update = false) final;
  bool initGpuResources(const GlobalRenderContext& globalContext) final;

  void markAggXformsDirtyAfterRenderStep() {
    CHECK(xform_);
    xform_->_markAggOpsDirtyAfterRenderStep(_name);
  }

  void postJSONUpdate() final {
    CHECK(xform_);
    xform_->_clearNonPublicFacingOpDataAfterVegaUpdate();
  }

  friend class QueryRendererContext;
};

// specializations
template <>
std::vector<std::string> QuerySourceDataTable::getTypedVectorData<std::string>(
    const std::string& attr) const;

}  // namespace QueryRenderer
