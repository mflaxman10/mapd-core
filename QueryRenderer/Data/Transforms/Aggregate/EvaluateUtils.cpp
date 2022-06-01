#include "QueryRenderer/Data/Transforms/Aggregate/EvaluateUtils.h"

#include "CudaMgr/CudaMgr.h"
#include "DataMgr/DataMgr.h"
#ifdef HAVE_CUDA
#include "GfxInterop/Utils/CudaErrorCheck.h"
#endif  // HAVE_CUDA
#include "QueryRenderer/Data/Transforms/Aggregate/AggError.h"
#include "QueryRenderer/Data/Transforms/Aggregate/thrust/ThrustOpExecutor.h"
#include "QueryRenderer/Data/Transforms/BaseXform.h"

namespace QueryRenderer {

namespace {

inline void initEvaluatorWithEmptyData(BaseThrustOpEvaluator& thrust_op,
                                       const LayoutAttrInfo& input) {
  thrust_op.initWithEmptyData(LayoutAttrInfo::getTypeFromLayoutAttr(input));
}

inline void initEvaluatorWithNullData(BaseThrustOpEvaluator& thrust_op,
                                      const LayoutAttrInfo& input) {
  auto data_type = LayoutAttrInfo::getTypeFromLayoutAttr(input);
  if (data_type == QueryDataType::INT64 && input.type_info.is_decimal()) {
    data_type = QueryDataType::DOUBLE;
  }
  thrust_op.initWithNullData(data_type);
}

}  // namespace

bool EvaluateUtils::evaluateThrustOperatorFromDepResults(
    const AggOp& agg_op,
    ThrustDepOpEvaluatorInterface& op_eval,
    const XformShPtr& parent_xform,
    const LayoutAttrInfoSet& inputs,
    Data_Namespace::DataMgr& data_mgr,
    QueryRendererContext& ctx,
    const std::string& evaluator_name,
    const bool must_have_data,
    const OpEvaluatorShPtr& dep_op) {
  CHECK(parent_xform);
  CHECK_EQ(inputs.size(), 1u);
  auto const input_itr = inputs.begin();
  bool eval_finished = true;

  try {
    std::string serialized_op_str;
    auto const is_distrib_render = ctx.isLeafRender() || ctx.isAggregatorRender();
    if (is_distrib_render &&
        ctx.hasAggData(evaluator_name,
                       parent_xform->getSourceDataTableName(),
                       input_itr->attr_name,
                       (serialized_op_str = XformOp::serializeOperatorProps(agg_op)),
                       QueryRendererContext::DistribDataAggMode::kPostAggregation)) {
      op_eval.initWithCopyOfResults(
          ctx.getAggData(evaluator_name,
                         parent_xform->getSourceDataTableName(),
                         input_itr->attr_name,
                         serialized_op_str,
                         QueryRendererContext::DistribDataAggMode::kPostAggregation));
    } else {
      CHECK(dep_op);
      auto const& results = dep_op->getResults();
      if (results.size()) {
#ifdef HAVE_CUDA
        auto& cuda_ctx_vector = data_mgr.getCudaMgr()->getDeviceContexts();
        // TODO(croot): have a better metric for which gpu to use here
        // Use the one with less gpu memory?
        // Defaulting to the first for now.
        CHECK_RENDER_CUDA_ERRORS(cuCtxSetCurrent(cuda_ctx_vector[0]), 0);
#endif  // HAVE_CUDA

        auto thrust_context = DataMgrThrustContext(ThrustAllocator(&data_mgr, 0));
        auto thrust_op_executor = ThrustOpExecutor(thrust_context);

        try {
          op_eval.takeOwnershipOfResults(
              op_eval.executeDepOp(thrust_op_executor, dep_op));
        } catch (std::bad_alloc& err) {
          throw gfx::OutOfGpuMemoryError(err.what());
        } catch (::thrust::system_error& err) {
          throw std::runtime_error(err.what());
        }

        if (is_distrib_render) {
          ctx.setAggData(evaluator_name,
                         parent_xform->getSourceDataTableName(),
                         input_itr->attr_name,
                         serialized_op_str,
                         op_eval.getResults(),
                         ctx.isAggregatorRender()
                             ? QueryRendererContext::DistribDataAggMode::kPostAggregation
                             : QueryRendererContext::DistribDataAggMode::kPreAggregation);
          eval_finished = ctx.isAggregatorRender();
        }
      } else if (!must_have_data) {
        initEvaluatorWithEmptyData(op_eval, *input_itr);
      } else {
        throw OpEmptyDataError("There is no data for operator " +
                               to_string(agg_op.getOpType()) + ".");
      }
    }
  } catch (...) {
    LOG_AGG_INFO_AND_THROW(agg_op);
  }
  return eval_finished;
}

bool EvaluateUtils::evaluateThrustOperator(const AggOp& agg_op,
                                           ThrustOpEvaluatorInterface& op_eval,
                                           const XformShPtr& parent_xform,
                                           const LayoutAttrInfoSet& inputs,
                                           Data_Namespace::DataMgr& data_mgr,
                                           QueryRendererContext& ctx,
                                           const std::string& evaluator_name,
                                           InteropBufferMgr* mapped_buffers,
                                           const bool must_have_data) {
  CHECK(parent_xform);
  CHECK_EQ(inputs.size(), 1u);
  auto const input_itr = inputs.begin();
  bool eval_finished = true;
  auto const is_distrib_render = ctx.isLeafRender() || ctx.isAggregatorRender();

  try {
    std::string serialized_op_str;
    if (is_distrib_render &&
        ctx.hasAggData(evaluator_name,
                       parent_xform->getSourceDataTableName(),
                       input_itr->attr_name,
                       (serialized_op_str = XformOp::serializeOperatorProps(agg_op)),
                       QueryRendererContext::DistribDataAggMode::kPostAggregation)) {
      op_eval.initWithCopyOfResults(
          ctx.getAggData(evaluator_name,
                         parent_xform->getSourceDataTableName(),
                         input_itr->attr_name,
                         serialized_op_str,
                         QueryRendererContext::DistribDataAggMode::kPostAggregation));
    } else {
      auto buffer_info = mapped_buffers->getThrustBuffersForAttrs(
          parent_xform->getInputDataTable(), inputs);
      if (buffer_info.size()) {
        CHECK_EQ(buffer_info.size(), 1u);
        auto itr = buffer_info.begin();
        if (itr->buffer_data_map.size()) {
          auto do_work = [&](auto const& gpu_item) {
#ifdef HAVE_CUDA
            auto& cuda_ctx_vector = data_mgr.getCudaMgr()->getDeviceContexts();
            CHECK_RENDER_CUDA_ERRORS(cuCtxSetCurrent(cuda_ctx_vector[gpu_item.first]),
                                     gpu_item.first);
#endif  // HAVE_CUDA
            auto thrust_context =
                DataMgrThrustContext(ThrustAllocator(&data_mgr, gpu_item.first));
            auto thrust_op_executor = ThrustOpExecutor(thrust_context);
            return op_eval.executeOp(thrust_op_executor, gpu_item.second, *itr);
          };
          if (itr->buffer_data_map.size() > 1) {
            std::vector<std::future<AggDataList>> per_gpu_threads;
            for (auto& item : itr->buffer_data_map) {
              per_gpu_threads.push_back(std::async(std::launch::async, do_work, item));
            }

            std::vector<AggDataList> thread_results;
            for (auto& thread : per_gpu_threads) {
              thread_results.emplace_back(thread.get());
            }

            op_eval.mergeAndApplyResults(std::move(thread_results));
          } else {
            op_eval.takeOwnershipOfResults(do_work(*(itr->buffer_data_map.begin())));
          }
        } else if (!must_have_data) {
          initEvaluatorWithEmptyData(op_eval, *itr);
        } else {
          throw OpEmptyDataError("There is no data for operator " +
                                 to_string(agg_op.getOpType()) + ".");
        }

        if (is_distrib_render) {
          ctx.setAggData(evaluator_name,
                         parent_xform->getSourceDataTableName(),
                         itr->attr_name,
                         serialized_op_str,
                         op_eval.getResults(),
                         ctx.isAggregatorRender()
                             ? QueryRendererContext::DistribDataAggMode::kPostAggregation
                             : QueryRendererContext::DistribDataAggMode::kPreAggregation);
          eval_finished = ctx.isAggregatorRender();
        }
      } else {
        if (is_distrib_render) {
          eval_finished = false;
          initEvaluatorWithNullData(op_eval, *input_itr);
          ctx.setAggData(evaluator_name,
                         parent_xform->getSourceDataTableName(),
                         input_itr->attr_name,
                         serialized_op_str,
                         op_eval.getResults(),
                         QueryRendererContext::DistribDataAggMode::kPreAggregation);
        } else if (!must_have_data) {
          initEvaluatorWithEmptyData(op_eval, *input_itr);
        } else {
          throw OpEmptyDataError("There is no data for operator " +
                                 to_string(agg_op.getOpType()) + ".");
        }
      }
    }
  } catch (...) {
    LOG_AGG_INFO_AND_THROW(agg_op);
  }
  return eval_finished;
}

}  // namespace QueryRenderer
