#pragma once

#include "QueryRenderer/Data/Transforms/XformOp.h"

#include "CudaMgr/CudaMgr.h"
#include "DataMgr/DataMgr.h"
#ifdef HAVE_CUDA
#include "GfxInterop/Utils/CudaErrorCheck.h"
#endif  // HAVE_CUDA
#include "QueryRenderer/Data/Transforms/Aggregate/AggError.h"
#include "QueryRenderer/Data/Transforms/Aggregate/thrust/ThrustOpEvaluator.h"
#include "QueryRenderer/Data/Transforms/BaseXform.h"
#include "QueryRenderer/QueryRendererContext.h"

namespace QueryRenderer {

struct EvaluateUtils {
  template <typename AggOpClass, typename... Targs>
  static const XformOp::EvalResult evaluateThrustOperatorFromDepResults(
      AggOpClass* agg_op,
      const XformShPtr& parent_xform,
      const LayoutAttrInfoSet& inputs,
      Data_Namespace::DataMgr& data_mgr,
      QueryRendererContext& ctx,
      const std::string& evaluator_name,
      const bool must_have_data,
      const OpEvaluatorShPtr& dep_op,
      Targs&&... Fargs) {
    CHECK(parent_xform);
    CHECK_EQ(inputs.size(), 1u);
    auto const input_itr = inputs.begin();
    OpEvaluatorShPtr op_eval;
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
        auto const& data =
            ctx.getAggData(evaluator_name,
                           parent_xform->getSourceDataTableName(),
                           input_itr->attr_name,
                           serialized_op_str,
                           QueryRendererContext::DistribDataAggMode::kPostAggregation);
        op_eval = ThrustOpEvaluator::createEvaluatorFromData(agg_op, data);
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

          op_eval = ThrustDepResultOpEvaluator::createEvaluator(
              agg_op,
              dep_op,
              std::make_unique<DataMgrThrustContext>(ThrustAllocator(&data_mgr, 0)),
              Fargs...);

          if (is_distrib_render) {
            ctx.setAggData(
                evaluator_name,
                parent_xform->getSourceDataTableName(),
                input_itr->attr_name,
                serialized_op_str,
                op_eval->getResults(),
                ctx.isAggregatorRender()
                    ? QueryRendererContext::DistribDataAggMode::kPostAggregation
                    : QueryRendererContext::DistribDataAggMode::kPreAggregation);
            eval_finished = ctx.isAggregatorRender();
          }
        } else if (!must_have_data) {
          op_eval = ThrustOpEvaluator::createEmptyEvaluator(agg_op, *input_itr);
        } else {
          throw OpEmptyDataError("There is no data for operator " +
                                 to_string(agg_op->getOpType()) + ".");
        }
      }
    } catch (...) {
      LOG_AGG_INFO_AND_THROW(*agg_op);
    }
    return {eval_finished, op_eval};
  }

  template <typename AggOpClass, typename... Targs>
  static const XformOp::EvalResult evaluateThrustOperator(
      AggOpClass* agg_op,
      const XformShPtr& parent_xform,
      const LayoutAttrInfoSet& inputs,
      Data_Namespace::DataMgr& data_mgr,
      QueryRendererContext& ctx,
      const std::string& evaluator_name,
      InteropBufferMgr* mapped_buffers,
      const bool must_have_data,
      Targs&&... Fargs) {
    CHECK(parent_xform);
    CHECK_EQ(inputs.size(), 1u);
    auto const input_itr = inputs.begin();
    OpEvaluatorShPtr op_eval;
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
        auto const& data =
            ctx.getAggData(evaluator_name,
                           parent_xform->getSourceDataTableName(),
                           input_itr->attr_name,
                           serialized_op_str,
                           QueryRendererContext::DistribDataAggMode::kPostAggregation);
        op_eval = ThrustOpEvaluator::createEvaluatorFromData(agg_op, data);
      } else {
        auto buffer_info = mapped_buffers->getThrustBuffersForAttrs(
            parent_xform->getInputDataTable(), inputs);
        if (buffer_info.size()) {
          CHECK_EQ(buffer_info.size(), 1u);
          auto itr = buffer_info.begin();
          if (itr->buffer_data_map.size()) {
            auto create_func =
                std::bind(ThrustOpEvaluator::createEvaluator<AggOpClass, Targs...>,
                          agg_op,
                          std::placeholders::_1,
                          std::placeholders::_2,
                          *itr,
                          std::forward<Targs>(Fargs)...);
            auto do_work = [&data_mgr, &create_func](auto const& gpu_item) {
#ifdef HAVE_CUDA
              auto& cuda_ctx_vector = data_mgr.getCudaMgr()->getDeviceContexts();
              CHECK_RENDER_CUDA_ERRORS(cuCtxSetCurrent(cuda_ctx_vector[gpu_item.first]),
                                       gpu_item.first);
#endif  // HAVE_CUDA
              return create_func(std::make_unique<DataMgrThrustContext>(
                                     ThrustAllocator(&data_mgr, gpu_item.first)),
                                 gpu_item.second);
            };
            if (itr->buffer_data_map.size() > 1) {
              std::vector<std::future<OpEvaluatorShPtr>> per_gpu_threads;
              for (auto& item : itr->buffer_data_map) {
                per_gpu_threads.push_back(std::async(std::launch::async, do_work, item));
              }

              std::vector<OpEvaluatorShPtr> thread_evaluators;
              for (auto& per_gpu_thread : per_gpu_threads) {
                thread_evaluators.push_back(per_gpu_thread.get());
              }
              op_eval = AggOpClass::Evaluator::mergeEvaluators(thread_evaluators);
            } else {
              op_eval = do_work(*(itr->buffer_data_map.begin()));
            }
          } else if (!must_have_data) {
            op_eval = ThrustOpEvaluator::createEmptyEvaluator(agg_op, *itr);
          } else {
            throw OpEmptyDataError("There is no data for operator " +
                                   to_string(agg_op->getOpType()) + ".");
          }

          if (is_distrib_render) {
            ctx.setAggData(
                evaluator_name,
                parent_xform->getSourceDataTableName(),
                itr->attr_name,
                serialized_op_str,
                op_eval->getResults(),
                ctx.isAggregatorRender()
                    ? QueryRendererContext::DistribDataAggMode::kPostAggregation
                    : QueryRendererContext::DistribDataAggMode::kPreAggregation);
            eval_finished = ctx.isAggregatorRender();
          }
        } else {
          if (is_distrib_render) {
            eval_finished = false;
            ctx.setAggData(
                evaluator_name,
                parent_xform->getSourceDataTableName(),
                input_itr->attr_name,
                serialized_op_str,
                ThrustOpEvaluator::createNullEvaluator(agg_op, *input_itr)->getResults(),
                QueryRendererContext::DistribDataAggMode::kPreAggregation);
          } else if (!must_have_data) {
            op_eval = ThrustOpEvaluator::createEmptyEvaluator(agg_op, *input_itr);
          } else {
            throw OpEmptyDataError("There is no data for operator " +
                                   to_string(agg_op->getOpType()) + ".");
          }
        }
      }
    } catch (...) {
      LOG_AGG_INFO_AND_THROW(*agg_op);
    }
    return {eval_finished, op_eval};
  }
};

}  // namespace QueryRenderer
