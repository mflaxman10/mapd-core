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
 * File:   RenderQueryExecutor.h
 * Author: Chris Root
 *
 * Created on Feb 6, 2019, 10:30 AM
 */

#include "Shared/Rendering/RenderQueryOptions.h"
#ifdef HAVE_RENDERING

#include <QueryEngine/RelAlgExecutor.h>
#include <QueryRenderer/RenderQueryExecuteTypes.h>
#include "SQLSelectedTablesBuilder.h"

namespace QueryRenderer {

namespace {
template <typename T, typename... Targs>
static void handle_multi_index_push_front(T& container,
                                          const TableDescriptor& td,
                                          Targs&&... Fargs) {
  auto insert_pair = container.emplace_front(td, std::forward<Targs>(Fargs)...);
  if (!insert_pair.second) {
    // if insertion failed, that should mean the table already exists in the list
    CHECK(insert_pair.first != container.end());
    CHECK(insert_pair.first->table_id == td.tableId);
    CHECK(*insert_pair.first == td)
        << insert_pair.first->table_id << ":" << insert_pair.first->table_name
        << " != " << td.tableId << ":" << td.tableName;

    // Just move the existing table to the front of the list
    container.relocate(container.begin(), insert_pair.first);
  }
}
}  // namespace

void SQLSelectedTablesBuilder::push_back(const TableDescriptor& td,
                                         const RenderQueryOptions& query_opts) {
  if (td.isView) {
    ViewUsedTables view_tables;
    ViewColumnTargets view_cols;
    std::tie(view_tables, view_cols) = resolveView(td, query_opts);
    referenced_tables.views.emplace_back(
        td, std::move(view_tables), std::move(view_cols));
  } else {
    referenced_tables.phys_tables.emplace_back(td);
  }
}

void SQLSelectedTablesBuilder::push_front(const TableDescriptor& td,
                                          const RenderQueryOptions& query_opts) {
  if (td.isView) {
    ViewUsedTables view_tables;
    ViewColumnTargets view_cols;
    std::tie(view_tables, view_cols) = resolveView(td, query_opts);
    handle_multi_index_push_front(
        referenced_tables.views, td, std::move(view_tables), std::move(view_cols));
  } else {
    handle_multi_index_push_front(referenced_tables.phys_tables, td);
  }
}

std::pair<SQLSelectedTablesBuilder::ViewUsedTables,
          SQLSelectedTablesBuilder::ViewColumnTargets>
SQLSelectedTablesBuilder::resolveView(const TableDescriptor& td,
                                      const RenderQueryOptions& query_opts) {
  RenderInfo my_render_info(
      render_info.render_session,
      query_opts,
      true);  // true = forces non insitu - needs to be true to validate sql

  // Resolves the view via a sql_validate
  const auto query_ra = render_handler.parse_to_ra(td.viewSQL, my_render_info);

  CompilationOptions co = {ExecutorDeviceType::CPU,
                           true,
                           ExecutorOptLevel::Default,
                           g_enable_dynamic_watchdog};

  ExecutionOptions eo = {false,
                         handler.allow_multifrag_,
                         false,
                         true,
                         g_enable_watchdog,
                         handler.jit_debug_,
                         true,  // validate only
                         g_enable_dynamic_watchdog,
                         g_dynamic_watchdog_time_limit,
                         false,
                         false,
                         handler.mapd_parameters_.gpu_input_mem_limit};

  auto& cat = render_info.getSessionInfo().getCatalog();
  auto my_executor = Executor::getExecutor(cat.getCurrentDB().dbId,
                                           handler.jit_debug_ ? "/tmp" : "",
                                           handler.jit_debug_ ? "mapdquery" : "",
                                           handler.mapd_parameters_,
                                           nullptr);

  RelAlgExecutor ra_executor(my_executor.get(),
                             render_info.getSessionInfo().getCatalog());
  auto result = ra_executor.executeRelAlgQuery(query_ra, co, eo, &my_render_info);

  return {my_render_info.table_names, my_render_info.targets};
}

}  // namespace QueryRenderer

#endif  // HAVE_RENDERING
