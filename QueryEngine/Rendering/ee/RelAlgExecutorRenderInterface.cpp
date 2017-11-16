/*
 * Copyright 2017 MapD Technologies, Inc.
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#include "../../RelAlgExecutor.h"

ExecutionResult RelAlgExecutor::renderWorkUnit(const RelAlgExecutor::WorkUnit& work_unit,
                                               const std::vector<TargetMetaInfo>& targets_meta,
                                               RenderInfo* render_info,
                                               const int32_t error_code,
                                               const int64_t queue_time_ms) {
#ifdef HAVE_RENDERING
  if (error_code == Executor::ERR_OUT_OF_RENDER_MEM) {
    throw std::runtime_error("Not enough OpenGL memory to render the query results");
  }
  if (error_code == Executor::ERR_OUT_OF_TIME) {
    throw std::runtime_error("Query execution has exceeded the time limit");
  }
  if (error_code == Executor::ERR_INTERRUPTED) {
    throw std::runtime_error("Query execution has been interrupted");
  }
  if (error_code == Executor::ERR_OUT_OF_GPU_MEM) {
    throw std::runtime_error("Not enough GPU memory to execute the query");
  }
  if (error_code && !work_unit.exe_unit.scan_limit) {
    CHECK_LT(error_code, 0);
    throw std::runtime_error("Ran out of slots in the output buffer");
  }
  auto clock_begin = timer_start();
  auto image_bytes = executor_->renderRows(render_info);
  int64_t render_time_ms = timer_stop(clock_begin);
  return {std::make_shared<ResultSet>(image_bytes, queue_time_ms, render_time_ms, executor_->row_set_mem_owner_), {}};
#else
  CHECK(false);
  return ExecutionResult(std::shared_ptr<ResultSet>(nullptr), {});
#endif  // HAVE_RENDERING
}
