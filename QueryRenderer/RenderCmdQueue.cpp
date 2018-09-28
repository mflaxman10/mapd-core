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

#include "RenderCmdQueue.h"

#include <GfxDriver/DeviceContext.h>
#include <Shared/scope.h>

namespace QueryRenderer {

//
// RenderCmdQueue
//

RenderCmdQueue::RenderCmdQueue() : _curr_cmd_id(-1), _alive(true), _stopped(false) {
  std::thread t1(&RenderCmdQueue::_start, this);
  _executor_thread_id = t1.get_id();
  t1.detach();
}

RenderCmdQueue::~RenderCmdQueue() {
  if (_alive) {
    stop();
  }
}

void RenderCmdQueue::submit(RenderFunc renderFunc, CleanupFunc cleanFunc) {
  if (std::this_thread::get_id() == _executor_thread_id) {
    ScopeGuard reset_renderer = [cleanFunc] {
      // TODO(scb): ContextGuard
      // PRIORITIZE FIGURING OUT THE ScopeGuard/ContextGuard OVERLAP
      ::GfxDriver::DeviceContext* currDevice =
          ::GfxDriver::DeviceContext::getCurrentThreadDevice();
      if (currDevice) {
        currDevice->makeInactive();
      }
      if (cleanFunc) {
        cleanFunc();
      }
    };
    renderFunc();
  } else {
    _submitToQueue(renderFunc, cleanFunc);
  }
}

void RenderCmdQueue::stop() {
  if (_alive || !_stopped) {
    _alive = false;
    _end_cmd_condv.notify_all();
    _start_cmd_condv.notify_all();

    std::unique_lock<std::mutex> lock(_stopping_mtx);
    _stopping_condv.wait(lock, [this] { return _stopped; });
  }
}

void RenderCmdQueue::_submitToQueue(RenderFunc renderFunc, CleanupFunc cleanFunc) {
  CHECK(!_stopped);
  ssize_t cmd_id(-1);
  {
    std::lock_guard<std::mutex> lock(_start_cmd_mtx);
    cmd_id = ++_curr_cmd_id;
    _cmd_queue.emplace_back(renderFunc, cleanFunc, cmd_id);
  }
  _start_cmd_condv.notify_one();

  std::unique_lock<std::mutex> lock(_end_cmd_mtx);
  _end_cmd_condv.wait(lock,
                      [this, &cmd_id] { return _finished_cmd.id == cmd_id || !_alive; });
  if (_alive && _finished_cmd.err) {
    throw *_finished_cmd.err;
  }
}

RenderCmdQueue::RenderCommand RenderCmdQueue::_getNextRenderCommand() {
  std::unique_lock<std::mutex> lock(_start_cmd_mtx);
  _start_cmd_condv.wait(lock, [this] { return _cmd_queue.size() || !_alive; });
  if (!_alive) {
    return RenderCommand();
  }
  auto rtn = _cmd_queue.front();
  _cmd_queue.pop_front();
  return rtn;
}

void RenderCmdQueue::_addFinishedCommand(const RenderCmdQueue::RenderCommand& cmd) {
  {
    std::lock_guard<std::mutex> lock(_end_cmd_mtx);
    _finished_cmd = cmd;
  }
  _end_cmd_condv.notify_one();
}

void RenderCmdQueue::_setStopped() {
  {
    std::lock_guard<std::mutex> lock(_stopping_mtx);
    _stopped = true;
  }
  _stopping_condv.notify_one();
}

void RenderCmdQueue::_start() {
  ScopeGuard thread_exit = [this] {
    if (_alive) {
      CHECK(false) << "Render thread exited abnormally";
      _alive = false;
    }
    _setStopped();
  };

  while (true) {
    auto cmd = _getNextRenderCommand();
    if (!cmd.renderFunc) {
      break;
    }
    try {
      ScopeGuard unset_renderer = [&cmd] {
        ::GfxDriver::DeviceContext* currDevice =
            ::GfxDriver::DeviceContext::getCurrentThreadDevice();
        if (currDevice) {
          currDevice->makeInactive();
        }
        if (cmd.cleanFunc) {
          cmd.cleanFunc();
        }
      };
      cmd.renderFunc();
    } catch (const std::exception& e) {
      cmd.err.reset(new std::runtime_error(e.what()));
    }
    _addFinishedCommand(cmd);
  }
  LOG(INFO) << "Render thread exited normally";
  _alive = false;
}

}  // namespace QueryRenderer
