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

#include "ExecuteRenderInterface/RenderQueryUtils/SQLSelectedTablesBuilder.h"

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

void SQLSelectedTablesBuilder::push_back(const Catalog_Namespace::Catalog& cat,
                                         const TableDescriptor& td) {
  if (td.isView) {
    auto [view_tables, view_cols] = resolveView(td);
    referenced_tables.views.emplace_back(
        td, std::move(view_tables), std::move(view_cols));
  } else {
    referenced_tables.phys_tables.emplace_back(td, cat);
  }
}

void SQLSelectedTablesBuilder::push_front(const Catalog_Namespace::Catalog& cat,
                                          const TableDescriptor& td) {
  if (td.isView) {
    auto [view_tables, view_cols] = resolveView(td);
    handle_multi_index_push_front(
        referenced_tables.views, td, std::move(view_tables), std::move(view_cols));
  } else {
    handle_multi_index_push_front(referenced_tables.phys_tables, td, cat);
  }
}

std::pair<SQLSelectedTablesBuilder::ViewUsedTables,
          SQLSelectedTablesBuilder::ViewColumnTargets>
SQLSelectedTablesBuilder::resolveView(const TableDescriptor& td) {
  auto& render_info = parent_render_query_runner.getRenderInfo();
  RenderInfo my_render_info(
      render_info.render_session,
      render_info.getOptionalRenderQueryOptions(),
      true);  // true = forces non insitu - needs to be true to validate sql

  // Resolves the view via a sql_validate
  // NOTE: due to https://jira.omnisci.com/browse/BE-4338, we can't just use td.viewSql
  // because view permissions are lost the moment we use the view's sql since the view is
  // then bypassed in calcite. We need to maintain the view table so permissions are
  // properly checked during the calcite parse. The workaround is to do a SELECT * LIMIT 0
  // on the view so all columns are retrieved yet permissions retained.
  RenderHandler::Impl::QueryLockState query_lock_state;
  auto query_ra = RenderQueryRunner::parseToRAAndAcquireTableLocks(
      parent_render_query_runner.getRenderHandler(),
      "SELECT * FROM " + td.tableName + " LIMIT 0",
      my_render_info,
      query_lock_state);

  // TODO(croot): should we use a new Executor here?
  // NOTE: do not need to use the return ExecutionOptions from the validate.
  // All we care about here is the tables/targets populated in the RenderInfo object
  // afterwards
  RenderQueryRunner::validateQuery(
      parent_render_query_runner.getExecutor(),
      my_render_info,
      query_ra,
      std::move(query_lock_state),
      parent_render_query_runner.getRenderQueryExecutionOptions());

  return {my_render_info.table_names, my_render_info.targets};
}

}  // namespace QueryRenderer
