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

#include "../RenderInfo.h"
#include "Shared/Rendering/RenderQueryOptions.h"
#ifdef HAVE_RENDERING
#include <QueryRenderer/Interface/RenderSession.h>
#endif  // HAVE_RENDERING

RenderInfo::RenderInfo(
    const std::shared_ptr<const QueryRenderer::RenderSession> in_render_session,
    std::optional<RenderQueryOptions> in_render_query_opts,
    const bool force_non_in_situ_data)
    : render_session(in_render_session)
    , disallow_in_situ_only_if_final_ED_is_aggregate(false)
    , in_situ_data(InSituState::UNSET)
    , force_non_in_situ_data(force_non_in_situ_data)
    , buffer_mode_(RendererBufferMode::CUDA)
    , render_query_opts_(std::move(in_render_query_opts)) {}

const Catalog_Namespace::SessionInfo& RenderInfo::getSessionInfo() const {
#ifdef HAVE_RENDERING
  CHECK(render_session);
  return render_session->getSessionInfo();
#else
  CHECK(false);
  static const Catalog_Namespace::SessionInfo tmp(
      nullptr,
      Catalog_Namespace::UserMetadata(-1, "", "", false, -1, false, false),
      ExecutorDeviceType::CPU,
      "");
  return tmp;
#endif  // HAVE_RENDERING
}

std::shared_ptr<Catalog_Namespace::SessionInfo const> RenderInfo::getSessionInfoPtr()
    const {
#ifdef HAVE_RENDERING
  CHECK(render_session);
  return render_session->getSessionInfoPtr();
#else
  UNREACHABLE();
  return {};
#endif  // HAVE_RENDERING
}

void RenderInfo::setForceNonInSituData() {
  force_non_in_situ_data = true;
}

bool RenderInfo::queryRanWithInSituData() const {
  return in_situ_data == InSituState::IS_IN_SITU;
}

bool RenderInfo::hasInSituData() const {
  return in_situ_data == InSituState::IS_IN_SITU && !force_non_in_situ_data;
}

bool RenderInfo::isInSituDataFlagUnset() const {
  return in_situ_data == InSituState::UNSET;
}

bool RenderInfo::couldRunInSitu() const {
  return in_situ_data == InSituState::UNSET || in_situ_data == InSituState::IS_IN_SITU;
}

bool RenderInfo::isPotentialInSituRender() const {
  return in_situ_data != InSituState::IS_NOT_IN_SITU && !force_non_in_situ_data;
}

bool RenderInfo::useCudaBuffers() const {
  return buffer_mode_ == RendererBufferMode::CUDA;
}

void RenderInfo::disableCudaBuffers() {
  buffer_mode_ = RendererBufferMode::GL;
}

std::shared_ptr<QueryRenderer::QueryDataLayout> RenderInfo::getQueryVboLayout() const {
  return query_vbo_layout;
}

void RenderInfo::setQueryVboLayout(
    const std::shared_ptr<QueryRenderer::QueryDataLayout>& vbo_layout) {
  CHECK(!query_vbo_layout);
  query_vbo_layout = vbo_layout;
}

std::shared_ptr<QueryRenderer::QueryDataLayout> RenderInfo::getQuerySsboLayout() const {
  return query_ssbo_layout;
}

void RenderInfo::setQuerySsboLayout(
    const std::shared_ptr<QueryRenderer::QueryDataLayout>& ssbo_layout) {
  CHECK(!query_ssbo_layout);
  query_ssbo_layout = ssbo_layout;
}

const RenderQueryOptions* RenderInfo::getRenderQueryOptions() const {
  if (render_query_opts_.has_value()) {
    return &(render_query_opts_.value());
  }
  return nullptr;
}

const std::optional<RenderQueryOptions>& RenderInfo::getOptionalRenderQueryOptions()
    const {
  return render_query_opts_;
}

bool RenderInfo::setInSituDataIfUnset(const bool is_in_situ_data) {
  if (in_situ_data == InSituState::UNSET || !is_in_situ_data) {
    if (is_in_situ_data) {
      in_situ_data = InSituState::IS_IN_SITU;
    } else {
      in_situ_data = InSituState::IS_NOT_IN_SITU;
    }
    return true;
  }
  return false;
}

void RenderInfo::reset(std::optional<RenderQueryOptions> in_query_opts,
                       const bool in_force_non_in_situ_data,
                       const bool in_disallow_in_situ_only_if_final_ED_is_aggregate) {
  render_query_opts_ = std::move(in_query_opts);
  force_non_in_situ_data = in_force_non_in_situ_data;
  in_situ_data = InSituState::UNSET;
  buffer_mode_ = RendererBufferMode::CUDA;
  query_vbo_layout = nullptr;
  query_ssbo_layout = nullptr;
  targets.clear();
  table_names.clear();
  disallow_in_situ_only_if_final_ED_is_aggregate =
      in_disallow_in_situ_only_if_final_ED_is_aggregate;
}
