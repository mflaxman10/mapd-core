/*
 * Copyright 2019 OmniSci.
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

/*
 * File:   SQLSelectedTablesBuilder.h
 * Author: Chris Root
 *
 * Created on Feb 6, 2019, 10:30 AM
 */

#pragma once

#include "Shared/Rendering/RenderQueryOptions.h"
#ifdef HAVE_RENDERING
#include "QueryRenderer/Interface/SqlSelectedTableInfo.h"
#include "ThriftHandler/ee/MapDRenderHandler.h"
#include "ThriftHandler/ee/Rendering/RenderQueryExecutionOptions.h"

namespace QueryRenderer {

/**
 * This is a utility builder struct that is used to populate a list of the
 * selected-from tables from a query, differentiated between physical tables and
 * views. This builder handles the differentiation logic and resolves views. Resolving
 * views involves evaluating the view table's sql to obtain it's selected-from tables and
 * a list of the TargetEntries of its columns for later lookups by the renderer.
 *
 * This struct lives in the thrift-handler level of the code to avoid putting query
 * execution logic inside the QueryRenderer lib.
 */
struct SQLSelectedTablesBuilder {
  using ViewUsedTables = decltype(::QueryRenderer::ViewTableInfo::target_table_names);
  using ViewColumnTargets = decltype(::QueryRenderer::ViewTableInfo::target_entries);

  // render_handler required to execute any view sql
  MapDRenderHandler& render_handler;

  // render_info used to extract render session info
  const RenderInfo& render_info;

  // referenced_tables is the resulting list of selected-from tables
  ::QueryRenderer::SQLSelectedTableContainer& referenced_tables;

  // default render query execution options, usually built from a MapDHandler instance
  // which manages query execution configuration parameters
  const RenderQueryExecutionOptions default_render_query_exec_opts;

  SQLSelectedTablesBuilder() = delete;
  SQLSelectedTablesBuilder(const SQLSelectedTablesBuilder&) = delete;
  SQLSelectedTablesBuilder& operator=(const SQLSelectedTablesBuilder&) = delete;

  // pushes a new selected-from table onto the back of the list
  void push_back(const TableDescriptor& td);

  // pushes a new selected-from table onto the front of the list
  void push_front(const TableDescriptor& td);

 private:
  /**
   * Evaluates the view sql via a validate sql execution and returns the selected-from
   * table names and result-set targets from the query.
   */
  std::pair<ViewUsedTables, ViewColumnTargets> resolveView(const TableDescriptor& td);
};

}  // namespace QueryRenderer

#endif  // HAVE_RENDERING
