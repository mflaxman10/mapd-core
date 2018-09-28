/*
 * Copyright 2018 OmniSci, Inc.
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

#ifndef _QUERYRENDERER_RENDERCMDQUEUE_H_
#define _QUERYRENDERER_RENDERCMDQUEUE_H_

#include <condition_variable>
#include <functional>
#include <list>
#include <memory>
#include <mutex>
#include <thread>

namespace QueryRenderer {

class RenderCmdQueue {
 public:
  using RenderFunc = std::function<void()>;
  using CleanupFunc = std::function<void()>;

  RenderCmdQueue();
  ~RenderCmdQueue();

  void submit(RenderFunc renderFunc, CleanupFunc cleanFunc = nullptr);
  void stop();

 private:
  struct RenderCommand {
    RenderFunc renderFunc;
    CleanupFunc cleanFunc;
    ssize_t id;
    std::shared_ptr<std::runtime_error> err;

    RenderCommand() : id(-1) {}
    RenderCommand(RenderFunc rf, CleanupFunc cf, const ssize_t i)
        : renderFunc(rf), cleanFunc(cf), id(i) {}
  };

  std::list<RenderCommand> _cmd_queue;
  std::mutex _start_cmd_mtx;
  std::condition_variable _start_cmd_condv;

  ssize_t _curr_cmd_id;
  RenderCommand _finished_cmd;
  std::mutex _end_cmd_mtx;
  std::condition_variable _end_cmd_condv;

  std::mutex _stopping_mtx;
  std::condition_variable _stopping_condv;

  bool _alive;
  bool _stopped;

  std::thread::id _executor_thread_id;

  void _submitToQueue(RenderFunc renderFunc, CleanupFunc cleanFunc);
  RenderCommand _getNextRenderCommand();
  void _addFinishedCommand(const RenderCommand& cmd);
  void _start();
  void _setStopped();
};

}  // namespace QueryRenderer

#endif  // _QUERYRENDERER_RENDERCMDQUEUE_H_
