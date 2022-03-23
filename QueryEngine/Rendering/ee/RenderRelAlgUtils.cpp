/*
 * Copyright 2019 OmniSci, Inc.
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

#include "../RenderRelAlgUtils.h"
#include <Shared/Rendering/HitTestTypes.h>
#include "../../RelAlgDagBuilder.h"

#ifdef HAVE_RENDERING
namespace {

using TableIdx = std::pair<const RelScan*, size_t>;
using TableVector = std::vector<const RelScan*>;

inline void aggregate_tables(TableVector& aggregate, const TableVector& next_result) {
  aggregate.insert(aggregate.end(), next_result.begin(), next_result.end());
}

/**
 * Recursively finds all RelScan nodes in an RA tree starting at a specific node.
 * Traversal stops on non-projection-query nodes (i.e. RelAggregate/RelCompound)
 * @param rel_alg The current node in the tree to inspect
 */
TableVector get_all_scan_nodes(const RelAlgNode* rel_alg) {
  if (dynamic_cast<const RelProject*>(rel_alg) ||
      dynamic_cast<const RelFilter*>(rel_alg) || dynamic_cast<const RelSort*>(rel_alg)) {
    // Project/Filter/Sort preserves input fields, so visit input
    CHECK_EQ(rel_alg->inputCount(), size_t(1))
        << rel_alg->toString(RelRexToStringConfig::defaults());
    return get_all_scan_nodes(rel_alg->getInput(0));
  }

  if (dynamic_cast<const RelJoin*>(rel_alg)) {
    TableVector result;
    // Join scan nodes from the two join branches
    CHECK_EQ(rel_alg->inputCount(), size_t(2))
        << rel_alg->toString(RelRexToStringConfig::defaults());
    aggregate_tables(result, get_all_scan_nodes(rel_alg->getInput(0)));
    aggregate_tables(result, get_all_scan_nodes(rel_alg->getInput(1)));
    return result;
  }

  auto scan_node = dynamic_cast<const RelScan*>(rel_alg);
  if (scan_node) {
    return {scan_node};
  }

  // Stop node traversal on everything else (RelAggregate, RelCompound,
  // RelDeepLeftInnerJoin, RelLogicalValues, RelModify)
  return {};
}

/**
 * Recursively finds a RelScan node in an RA tree for a specific input. Traversal stops on
 * non-projection-query nodes (i.e. RelAggregate/RelCompound)
 * @param rel_alg The current node to inspect
 * @param input_idx The current input index of the rel_alg node to inspect
 */
TableIdx get_scan_node_for_input(const RelAlgNode* rel_alg, const size_t input_idx) {
  TableVector result;

  if (dynamic_cast<const RelProject*>(rel_alg) ||
      dynamic_cast<const RelFilter*>(rel_alg) || dynamic_cast<const RelSort*>(rel_alg)) {
    // Project/Filter/Sort preserves input fields, so visit input
    CHECK_EQ(rel_alg->inputCount(), size_t(1))
        << rel_alg->toString(RelRexToStringConfig::defaults());
    return get_scan_node_for_input(rel_alg->getInput(0), input_idx);
  }

  if (dynamic_cast<const RelJoin*>(rel_alg)) {
    // Join concatenates the outputs from the inputs
    CHECK_EQ(rel_alg->inputCount(), size_t(2))
        << rel_alg->toString(RelRexToStringConfig::defaults());
    auto lhs = rel_alg->getInput(0);
    if (input_idx < lhs->size()) {
      return get_scan_node_for_input(lhs, input_idx);
    }
    return get_scan_node_for_input(rel_alg->getInput(1), input_idx - lhs->size());
  }

  auto scan_node = dynamic_cast<const RelScan*>(rel_alg);
  if (scan_node) {
    return {scan_node, input_idx};
  }

  // Stop node traversal on everything else (RelAggregate, RelCompound,
  // RelDeepLeftInnerJoin, RelLogicalValues, RelModify)
  return {nullptr, 0};
}

/**
 * Recursively finds the top level projection node in an RA tree of a projection query.
 * Traversal is stopped on non-projection-query nodes (i.e. RelAggregate/RelCompound)
 * @param curr_node The current node to inspect in the tree.
 */
const RelProject* find_top_level_project_node(const RelAlgNode* curr_node) {
  const auto project = dynamic_cast<const RelProject*>(curr_node);
  if (project) {
    return project;
  }

  if (dynamic_cast<const RelFilter*>(curr_node) ||
      dynamic_cast<const RelSort*>(curr_node)) {
    // Filter/sort preserves input fields, so visit input
    CHECK_EQ(curr_node->inputCount(), size_t(1))
        << curr_node->toString(RelRexToStringConfig::defaults());
    return find_top_level_project_node(curr_node->getInput(0));
  }

  // Stop node traversal on everything else (RelJoin, RelAggregate, RelCompound,
  // RelDeepLeftInnerJoin, RelLogicalValues, RelModify)
  return nullptr;
}

/**
 * Injects rowid columns into the top level projection node of an RA tree representation
 * of a render projection query.
 * @param nodes The RA tree in vector form. The last node is the root of the tree.
 */
void inject_rowid_into_RA(std::vector<std::shared_ptr<RelAlgNode>>& nodes) {
  auto const_proj_node = find_top_level_project_node(nodes.back().get());
  if (!const_proj_node) {
    // early out
    return;
  }

  CHECK_EQ(const_proj_node->inputCount(), size_t(1))
      << const_proj_node->toString(RelRexToStringConfig::defaults());

  // stores all projected tables without a projected rowid
  std::unordered_set<const RelScan*> no_rowid_tables;
  constexpr int max_rowids = HitTestTypes::max_num_rowids();

  // gather up all the projected tables by visiting the input
  // NOTE: can only support a max number of rowids, determined by the renderer, so
  // multi-level joins may have some of their projected tables truncated
  auto tables = get_all_scan_nodes(const_proj_node->getInput(0));
  if (tables.size() == 0) {
    return;
  } else if (tables.size() > max_rowids) {
    LOG(WARNING) << "Hit-testing supports a max " << max_rowids
                 << " tables per-query. This render query references " << tables.size()
                 << " tables. Not all tables will be hittest-able.";
  }

  // truncate any deep multi-level joins
  for (size_t i = 0; i < std::min(size_t(max_rowids), tables.size()); i++) {
    no_rowid_tables.insert(tables[i]);
  }

  // Now gather all the projected rowid columns in the query. We obviously don't need
  // to re-project rowid if it's already projected.
  // NOTE: rowid_regex captures "rowid", "rowid0", "rowid1" right now, as renderer
  // handles up-to 3 separate rowids currently.
  auto rowid_regex = HitTestTypes::get_rowid_regex();
  std::smatch rowid_match;

  // array for storing used rowid output slots - "rowid"/"rowid0"/"rowid1"
  // when true, the slot is used.
  std::array<bool, HitTestTypes::max_num_rowids()> used_rowids;
  std::fill(used_rowids.begin(), used_rowids.end(), false);

  // look for rowids in the projected columns
  for (size_t i = 0; i < const_proj_node->size(); ++i) {
    auto col_name = const_proj_node->getFieldName(i);
    if ((std::regex_match(col_name, rowid_match, rowid_regex))) {
      auto input_node = dynamic_cast<const RexInput*>(const_proj_node->getProjectAt(i));
      if (!input_node) {
        // Found a rowid output that is created via an operator or expression.
        // This is not supported.
        throw std::runtime_error(
            "Projected rowid output \"" + col_name +
            "\" in query RA is not a direct input reference to a table. rowid "
            "outputs must directly reference rowid table columns.");
      }

      // gather the prospective table and column index for this rowid column and validate
      const RelScan* rowid_col_table;
      size_t rowid_idx;
      std::tie(rowid_col_table, rowid_idx) =
          get_scan_node_for_input(input_node->getSourceNode(), input_node->getIndex());
      if (!rowid_col_table) {
        // Found a rowid output that is built via an aggregate/compound
        // This is not supported.
        // TODO(croot): should we properly support this case? If so, how should this rowid
        // be handled?
        throw std::runtime_error("Projected rowid output \"" + col_name +
                                 "\" in query RA does not directly reference a rowid "
                                 "column in a table. Projected rowid output must have a "
                                 "1-to-1 relationship to a single table.");
      }

      auto referenced_col = rowid_col_table->getFieldName(rowid_idx);
      if (referenced_col != "rowid") {
        // Found a rowid output that doesn't reference the real rowid column in a
        // table
        throw std::runtime_error("Projected rowid output \"" + col_name +
                                 "\" in query RA references the \"" + referenced_col +
                                 "\" column in table \"" +
                                 rowid_col_table->getTableDescriptor()->tableName +
                                 "\". It must reference the rowid column.");
      }

      // found a valid rowid, mark the rowid output slot as used
      no_rowid_tables.erase(rowid_col_table);
      // make sure to use the right output slot - again, rowid names will be rowid,
      // rowid0, rowid1, so increment the slot index if output column is suffixed with
      // a numeric value
      int rowid_slot_idx =
          (rowid_match[1].length() > 0 ? std::stoi(rowid_match[1]) + 1 : 0);
      used_rowids[rowid_slot_idx] = true;
    }
  }

  if (no_rowid_tables.size() > 0) {
    // We need a non-const version of the input project node in order to
    // append columns to it. However, during tree traversal, we can only traverse const
    // nodes because some nodes' inputs are stored as const (i.e. RelFilter). We could
    // just cast constness away, but the 'safer' way would just be to find the equivalent
    // non-const ptr from the original nodes. So that's what we'll do.
    auto itr = std::find_if(nodes.begin(), nodes.end(), [&](auto& node_ptr) {
      return node_ptr.get() == const_proj_node;
    });
    CHECK(itr != nodes.end());
    auto proj_node = static_cast<RelProject*>(itr->get());

    // now inject rowid columns into the RA for all unreferenced tables, using rowid
    // names from unused output slots
    int rowid_slot_idx = 0;
    for (auto table_scan : no_rowid_tables) {
      // search this table's columns for 'rowid'
      // search from the end, because 99% of the time it will be the
      // last column, and if it's not, it's only because other columns
      // have been appended
      int rowid_column = -1;
      for (int i = table_scan->size() - 1; i >= 0; i--) {
        if (table_scan->getFieldName(i) == "rowid") {
          rowid_column = i;
          break;
        }
      }

      // if there isn't one, just throw
      if (rowid_column < 0) {
        throw std::runtime_error("Failed to find a 'rowid' column in table '" +
                                 table_scan->getTableDescriptor()->tableName + "'");
      }

      // report what we find, to assist repro
      VLOG(1) << "inject_rowid_into_RA: Found 'rowid' at column " << rowid_column
              << " of table '" << table_scan->getTableDescriptor()->tableName << "' with "
              << table_scan->size() << " columns";

      // find an unused output slot
      CHECK_LE(rowid_slot_idx, max_rowids - 1);
      while (used_rowids[rowid_slot_idx]) {
        rowid_slot_idx++;
      }

      // re-adjust the index for the output name
      std::string injected_rowid =
          "rowid" + (rowid_slot_idx == 0 ? "" : std::to_string(rowid_slot_idx - 1));
      proj_node->appendInput(injected_rowid,
                             std::make_unique<RexInput>(table_scan, rowid_column));
      VLOG(1) << "inject_rowid_into_RA: Injected rowid column \"" << injected_rowid
              << "\" into render query for table "
              << table_scan->getTableDescriptor()->tableName;
      rowid_slot_idx++;
    }
  }
}

/**
 * Handles logic to determine whether the current render query RelAlgNode DAG is able to
 * have rowid auto injected.
 * @param nodes A full list of RelAlgNode objects defining a DAG
 */
bool is_rowid_injectable_dag(const std::vector<std::shared_ptr<RelAlgNode>>& nodes) {
  for (auto const& ra_node : nodes) {
    auto const* ra_node_ptr = ra_node.get();
    if (auto const* project_node = dynamic_cast<const RelProject*>(ra_node_ptr);
        project_node != nullptr) {
      // NOTE: this mirrors the logic in
      // NonInsituClassifier::visit(const RexWindowFunctionOperator*) in
      // ExecuteRenderInterface/RenderQueryUtils/NonInsituQueryClassifier.cpp
      if (project_node->hasWindowFunctionExpr()) {
        return false;
      }
    } else if (auto const* table_func_node =
                   dynamic_cast<const RelTableFunction*>(ra_node_ptr);
               table_func_node != nullptr) {
      // NOTE: this mirrors the logic in
      // NonInsituClassifier::visit(const RelTableFunction*) in
      // ExecuteRenderInterface/RenderQueryUtils/NonInsituQueryClassifier.cpp
      if (!table_func_node->getColInputsSize()) {
        return false;
      }
    }
  }

  return true;
}

}  // namespace
#endif  // HAVE_RENDERING

/**
 * Alters an RA tree for a render query (i.e. auto-inject rowid columns to hit-test
 * projections)
 * @param nodes RA tree nodes in vector form. The last node of the vector is the root of
 *              the tree.
 * @param render_info The render query info and options.
 */
void alterRAForRender(std::vector<std::shared_ptr<RelAlgNode>>& nodes,
                      const RenderInfo& render_info) {
#ifdef HAVE_RENDERING
  auto& render_opts = render_info.getRenderQueryOptions();
  if (!render_opts.shouldAlterRA()) {
    return;
  }

  if ((render_opts.injectRowIdForHitTesting() && !render_opts.useLegacyHitTestLogic()) ||
      render_opts.injectRowIdForPPLL()) {
    // Checking if this DAG is able to have rowid auto-injected. This logic is currently
    // required as there is some discrepencies with when rowid is currently injected and
    // other special case handling (i.e. window/table functions). The logic in
    // "is_rowid_injectable_dag" is similar to that in the NonInsituClassifier class
    // defined in:
    // ExecuteRenderInterface/RenderQueryUtils/NonInsituQueryClassifier.cpp
    // The main difference is that the logic in NonInsituClassifier sets a non-insitu
    // flag on the RenderInfo instance instead. So the logic here and the logic in
    // NonInsituClassifier go hand-in-hand. They both need to run for hit-testing to
    // work appropriately for window functions because this code is run first before the
    // NonInsituClassifier code is executed.
    // NOTE: it is obviously not ideal for interconnected logic like this to live in two
    // different places, but this is considered a stop-gap for now until a better way to
    // inject rowid is found an implemented. Right now the two ideas being considered are
    // injecting rowid after the entire dag has been built (including after optimization,
    // folding, coerscing steps). If that can be done this logic can move after the
    // NonInsituClassifier code, in which case we don't have to repeat the logic
    // here. The other option is to inject rowid at the calcite RA level. That way there's
    // no need to monkey with the delicate nature of the RelAlgNode graph.
    if (!is_rowid_injectable_dag(nodes)) {
      if (render_opts.injectRowIdForPPLL()) {
        // PPLL poly rendering requires rowid, so if we're unable to inject rowid, then
        // we have to error. The fallback 'renderer-use-ppll-polys=false' is a workaround
        // for a limited time.
        throw std::runtime_error(
            "Cannot inject rowid into a query that uses window functions or table "
            "functions without CURSOR inputs. PPLL poly rendering is enabled, which "
            "requires rowid. You'll need to turn off PPLL rendering to be able to render "
            "a poly query with a window function or cursorless table fucntion. You can "
            "try disabling PPLL poly rendering by setting the config flag: "
            "renderer-use-ppll-polys=false");
      }
      // NOTE: just returning here. All cases where rowid is not injectible should be set
      // non-insitu later on. So hit-testing should work going down the non-insitu route.
      return;
    }
    inject_rowid_into_RA(nodes);
  }
#else
  CHECK(false);
#endif  // HAVE_RENDERING
}
