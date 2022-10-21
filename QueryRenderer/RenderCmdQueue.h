/*
 * Copyright 2022 HEAVY.AI, Inc.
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

#pragma once

#include <condition_variable>
#include <functional>
#include <list>
#include <memory>
#include <mutex>
#include <thread>

#include "Logger/Logger.h"

namespace QueryRenderer {

class RenderCmdQueue {
 public:
  using RenderFunc = std::function<void()>;
  using CleanupFunc = std::function<void()>;

  RenderCmdQueue();
  ~RenderCmdQueue();

  void submit(RenderFunc render_func, CleanupFunc clean_func = nullptr);
  void stop();

 private:
  using CommandId = int64_t;
  struct RenderCommand {
    RenderFunc render_func;
    CleanupFunc clean_func;
    CommandId id;
    std::exception_ptr err;
    logger::ThreadLocalIds parent_thread_local_ids;

    RenderCommand() : id{-1}, parent_thread_local_ids{logger::thread_local_ids()} {}
    RenderCommand(RenderFunc rf, CleanupFunc cf, const CommandId i)
        : render_func{rf}
        , clean_func{cf}
        , id{i}
        , parent_thread_local_ids{logger::thread_local_ids()} {}
  };

  std::list<RenderCommand> command_queue_;
  std::mutex start_command_mutex_;
  std::condition_variable start_command_condv_;

  CommandId current_command_id_;
  RenderCommand finished_command_;
  std::mutex end_command_mutex_;
  std::condition_variable end_command_condv_;

  std::mutex stopping_mutex_;
  std::condition_variable stopping_condv_;

  bool alive_;
  bool stopped_;

  std::thread::id executor_thread_id_;

  void submitToQueue(RenderFunc render_func, CleanupFunc clean_func);
  void runNextRenderCommand();
  void addFinishedCommand(const RenderCommand& command);
  void start();
  void setStopped();
};

}  // namespace QueryRenderer
