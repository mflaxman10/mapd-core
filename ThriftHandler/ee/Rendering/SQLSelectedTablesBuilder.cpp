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

#include "ThriftHandler/ee/Rendering/SQLSelectedTablesBuilder.h"

#ifdef HAVE_RENDERING
#include "QueryEngine/RelAlgExecutor.h"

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

void SQLSelectedTablesBuilder::push_back(const TableDescriptor& td) {
  if (td.isView) {
    auto [view_tables, view_cols] = resolveView(td);
    referenced_tables.views.emplace_back(
        td, std::move(view_tables), std::move(view_cols));
  } else {
    referenced_tables.phys_tables.emplace_back(td);
  }
}

void SQLSelectedTablesBuilder::push_front(const TableDescriptor& td) {
  if (td.isView) {
    auto [view_tables, view_cols] = resolveView(td);
    handle_multi_index_push_front(
        referenced_tables.views, td, std::move(view_tables), std::move(view_cols));
  } else {
    handle_multi_index_push_front(referenced_tables.phys_tables, td);
  }
}

std::pair<SQLSelectedTablesBuilder::ViewUsedTables,
          SQLSelectedTablesBuilder::ViewColumnTargets>
SQLSelectedTablesBuilder::resolveView(const TableDescriptor& td) {
  RenderInfo my_render_info(
      render_info.render_session,
      render_info.getRenderQueryOpts(),
      true);  // true = forces non insitu - needs to be true to validate sql

  // Resolves the view via a sql_validate
  const auto query_ra = render_handler.parse_to_ra(td.viewSQL, my_render_info);

  const auto& session_info = render_info.getSessionInfo();
  const auto [compilation_opts, execution_opts] =
      default_render_query_exec_opts.convertToRelAlgExecutorOptions(session_info, true);

  const auto& cat = session_info.getCatalog();

  // TODO(croot): the mapd_parameters below is the only reason the
  // RenderQueryExecutionOptions struct has a reference to a MapDParameters object (see:
  // RenderQueryExecutionOptions.h)
  // A new executor may not be needed here. It's certainly possible we could just reuse
  // the executor initialized in the RenderQueryExecutor class. I'm not sure if there is
  // dependent state in the executor that could get wiped out with re-use (row set mem
  // owner?), or if there are other best practices to Executor instance use
  // (concurrency?). For the time being this seemed like the best thing.
  auto my_executor =
      Executor::getExecutor(cat.getCurrentDB().dbId,
                            default_render_query_exec_opts.jit_debug ? "/tmp" : "",
                            default_render_query_exec_opts.jit_debug ? "mapdquery" : "",
                            default_render_query_exec_opts.mapd_parameters,
                            nullptr);

  RelAlgExecutor ra_executor(my_executor.get(),
                             render_info.getSessionInfo().getCatalog());
  auto result = ra_executor.executeRelAlgQuery(
      query_ra, compilation_opts, execution_opts, &my_render_info);

  return {my_render_info.table_names, my_render_info.targets};
}

}  // namespace QueryRenderer

#endif  // HAVE_RENDERING
