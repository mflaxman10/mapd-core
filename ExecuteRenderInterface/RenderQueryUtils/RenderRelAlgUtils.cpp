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

#include "ExecuteRenderInterface/RenderQueryUtils/RenderRelAlgUtils.h"

#include <variant>

#include "Shared/Rendering/HitTestTypes.h"

#ifdef HAVE_RENDERING
namespace {

/**
 * This takes std::decay a step further. std::decay surprisingly doesn't decay pointer
 * types.
 * For example, with an type such as "const RelProject *&"
 * std::decay_t results in "const RelProject*"
 * This decay_pointer results in "RelProject"
 */
template <typename T>
struct decay_pointer {
 private:
  using U = typename std::decay_t<T>;

 public:
  using type = typename std::conditional_t<
      std::is_pointer_v<U>,
      typename std::remove_cv_t<typename std::remove_pointer_t<U>>,
      U>;
};

template <typename T>
using decay_pointer_t = typename decay_pointer<T>::type;

/**
 * Class that builds a simple, bi-directional tree that represents the RelAlgNode DAG
 * paths that are valid for auto column injection. It uses a std::variant as a primary
 * member of the tree node that designates the node's internal RelAlgNode type. The
 * variant is used for two primary purposes: 1) using std::visit allows for compile time
 * validation that all possible variants are accounted for. 2) It allows for skipping
 * repeated dynamic_casts (which for a cast can be expensive thanks to RTTI and other
 * possible run-time checks)
 */
class RelScanTree {
 public:
  RelScanTree(std::vector<std::shared_ptr<RelAlgNode>>& nodes,
              const RelProject& root_project_node)
      : ra_tree_nodes_{nodes} {
    // build the tree starting from the top-level project
    auto& root_node =
        *(nodes_.emplace_back(std::make_unique<TreeNode>(root_project_node)));
    CHECK_EQ(root_project_node.inputCount(), 1u);
    auto* lhs = buildRelScanTree(root_project_node.getInput(0));
    if (lhs) {
      root_node.lhs = lhs;
      lhs->parent = &root_node;
    }
  }

  /**
   * returns the number of valid RelScan nodes in the tree
   */
  size_t size() const { return scan_node_leaves_.size(); }

  /**
   * Get a RelScan node at a specific index
   */
  const RelScan& operator[](const size_t index) {
    CHECK(std::holds_alternative<const RelScan*>(
        scan_node_leaves_[index]->rel_alg_node_ptr_variant))
        << index;
    return static_cast<const RelScan&>(scan_node_leaves_[index]->rel_alg_node);
  }

  /**
   * Finds a RelScan node in an RA tree for a specific output index.
   * @param output_index The index of an output field to traverse. The index is relative
   * to the root/top-level project node of the tree.
   */
  std::pair<const RelScan*, uint32_t> getScanNodeForOutputIndex(
      const uint32_t output_index) const {
    auto const* current_tree_node = getRootNode();
    auto current_index = output_index;
    const RelScan* rel_scan{nullptr};

    while (current_tree_node) {
      current_tree_node = std::visit(
          [&](auto&& current_node) -> const TreeNode* {
            using T = decay_pointer_t<decltype(current_node)>;
            if constexpr (std::is_same_v<RelProject, T>) {
              // check the input type. We currently continue to traverse RexInput only
              auto const* scalar_input = current_node->getProjectAt(current_index);
              if (auto const* input_node = dynamic_cast<const RexInput*>(scalar_input);
                  input_node != nullptr) {
                CHECK(current_tree_node->lhs);
                CHECK(input_node->getSourceNode() ==
                      &current_tree_node->lhs->rel_alg_node);
                current_index = input_node->getIndex();
              } else {
                // Found an output that is created via an operator or expression. This is
                // not currently supported.
                throw std::runtime_error(
                    "Projected output \"" + current_node->getFieldName(current_index) +
                    "\" with index " + std::to_string(current_index) +
                    " in query RA is not a direct reference to a physical table column. "
                    "This is not supported");
              }
              return current_tree_node->lhs;
            } else if constexpr (std::is_same_v<RelJoin, T>) {
              auto const* lhs = current_node->getInput(0);
              if (current_index < lhs->size()) {
                // going down the left branch of the join.
                // current_index can stay the same
                return current_tree_node->lhs;
              }
              // going down the right branch of the join, so negate the size the left
              // branch to make the index right-branch local
              current_index -= lhs->size();
              return current_tree_node->rhs;
            } else if constexpr (std::is_same_v<RelScan, T>) {
              // found the RelScan, return nullptr to stop the loop
              rel_scan = current_node;
              return nullptr;
            } else {
              // RelFilter/RelSort preserves index, so pass thru on the lhs
              static_assert(std::is_same_v<RelFilter, T> || std::is_same_v<RelSort, T>);
              return current_tree_node->lhs;
            }
          },
          current_tree_node->rel_alg_node_ptr_variant);
    }
    return {rel_scan, current_index};
  }

  /**
   * Injects a simple column project into the tree. The column to project is defined by
   * the RelScan (table), the column index, and the desired output column name
   * @param table_scan_node The RelScan node to project. This should already be a known
   * RelScan in the tree
   * @param column_index The index of the RelScan column to project
   * @param output_column_name The desired output column name
   */
  void injectInputColumn(const RelScan& table_scan_node,
                         const int column_index,
                         const std::string& output_column_name) {
    const RelAlgNode* input_node = &table_scan_node;
    auto input_index = column_index;

    auto start_node_itr = std::find_if(
        scan_node_leaves_.begin(), scan_node_leaves_.end(), [&](auto const* tree_node) {
          return &tree_node->rel_alg_node == input_node;
        });

    CHECK(start_node_itr != scan_node_leaves_.end())
        << output_column_name << ", " << column_index;

    // unwind the tree, eventually adding a RexInput node to each RelProject node along
    // the way.  We need to keep track of the actual input RelAlgNode and the column index
    // as that's required when creating a new RexInput node. The index needs to be
    // reflective of the actual input column used, so we "unwind" to properly build up the
    // index/input accordingly
    auto* tree_node = *start_node_itr;
    while (tree_node->parent != nullptr) {
      tree_node = tree_node->parent;

      // visit the current RelAlgNode variant. If it's a project node, add a new RexInput.
      // Also properly update the index depending on the RelAlgNode visited.
      std::visit(
          [&](auto&& current_node) {
            using T = decay_pointer_t<decltype(current_node)>;
            if constexpr (std::is_same_v<RelProject, T>) {
              // We need a non-const version of the project node in order to
              // append columns to it. However, during tree traversal, we can only
              // traverse const nodes because some nodes' inputs are stored as const
              // (i.e.  RelFilter). We could just cast constness away, but the 'safer'
              // way would just be to find the equivalent non-const ptr from the
              // original nodes.  So that's what we'll do with a simple find_if.
              auto& non_const_project = getNonConstProject(*current_node);
              non_const_project.appendInput(
                  output_column_name,
                  std::make_unique<RexInput>(input_node, input_index));
              input_index = current_node->size() - 1;
            } else if constexpr (std::is_same_v<RelJoin, T>) {
              // unwind the join. Was the original RelScan in the left or right hand side
              // of the join?
              auto const* rhs = current_node->getInput(1);
              if (input_node == rhs) {
                input_index += current_node->getInput(0)->size();
              }
            } else {
              // do nothing to the index. RelFilter/RelSort preserve column index. RelScan
              // should never be hit,
              static_assert(std::is_same_v<RelFilter, T> || std::is_same_v<RelSort, T> ||
                            std::is_same_v<RelScan, T>);
            }
          },
          tree_node->rel_alg_node_ptr_variant);

      input_node = &tree_node->rel_alg_node;
    }
  }

 private:
  struct TreeNode {
    template <typename T>
    TreeNode(const T& in_rel_alg_node)
        : rel_alg_node{in_rel_alg_node}
        , rel_alg_node_ptr_variant{&in_rel_alg_node}
        , parent{nullptr}
        , lhs{nullptr}
        , rhs{nullptr} {}

    const RelAlgNode& rel_alg_node;
    std::variant<const RelProject*,
                 const RelFilter*,
                 const RelSort*,
                 const RelJoin*,
                 const RelScan*>
        rel_alg_node_ptr_variant;

    TreeNode* parent{nullptr};
    TreeNode* lhs{nullptr};
    TreeNode* rhs{nullptr};
  };

  // original RelAlgNode DAG nodes, used to find non-const versions of const nodes without
  // doing const_cast
  std::vector<std::shared_ptr<RelAlgNode>>& ra_tree_nodes_;

  // container which actually owns the nodes for this internal RelScanTree. The use of
  // unique_ptr is intentional so that pointers to the TreeNode objects will always stay
  // in tact, even if the size of the vector is modified in some way.
  std::vector<std::unique_ptr<TreeNode>> nodes_;

  // pointers to the leaves of the trees that are RelScan nodes.
  std::vector<TreeNode*> scan_node_leaves_;

  const TreeNode* getRootNode() const {
    if (nodes_.size()) {
      return nodes_[0].get();
    }
    return nullptr;
  }

  /**
   * Gets the non-const version of a RelProject node. This is used to get a non-const
   * version to modify without needing to const_cast
   */
  RelProject& getNonConstProject(const RelProject& const_proj_to_find) {
    auto itr =
        std::find_if(ra_tree_nodes_.begin(), ra_tree_nodes_.end(), [&](auto& node_ptr) {
          return node_ptr.get() == &const_proj_to_find;
        });
    CHECK(itr != ra_tree_nodes_.end());
    return *static_cast<RelProject*>(itr->get());
  };

  /**
   * Utility that builds a tree node with the right variant
   */
  template <typename T>
  bool emplaceTreeNode(const RelAlgNode* rel_alg_node) {
    if (auto const* traversable_node = dynamic_cast<const T*>(rel_alg_node);
        traversable_node != nullptr) {
      nodes_.emplace_back(std::make_unique<TreeNode>(*traversable_node));
      return true;
    }
    return false;
  }

  /**
   * Recusive function that builds the RelScan tree. The root node should have already
   * been created
   */
  TreeNode* buildRelScanTree(const RelAlgNode* rel_alg_node) {
    // Project/Filter/Sort preserves input fields with a single input, so visit input, but
    // also preserve the order of the node hierarchy to reach the scan node
    if (emplaceTreeNode<RelProject>(rel_alg_node) ||
        emplaceTreeNode<RelSort>(rel_alg_node) ||
        emplaceTreeNode<RelFilter>(rel_alg_node)) {
      auto& new_node = *nodes_.back();
      auto* input_node = buildRelScanTree(rel_alg_node->getInput(0));
      if (input_node) {
        new_node.lhs = input_node;
        input_node->parent = &new_node;
      }
      return &new_node;
    }

    if (emplaceTreeNode<RelJoin>(rel_alg_node)) {
      // Join scan nodes from the two join branches
      CHECK_EQ(rel_alg_node->inputCount(), 2u)
          << rel_alg_node->toString(RelRexToStringConfig::defaults());

      auto& new_node = *nodes_.back();
      auto* lhs_node = buildRelScanTree(rel_alg_node->getInput(0));
      auto* rhs_node = buildRelScanTree(rel_alg_node->getInput(1));
      if (lhs_node) {
        new_node.lhs = lhs_node;
        lhs_node->parent = &new_node;
      }
      if (rhs_node) {
        new_node.rhs = rhs_node;
        rhs_node->parent = &new_node;
      }
      return &new_node;
    }

    if (emplaceTreeNode<RelScan>(rel_alg_node)) {
      auto& new_node = *nodes_.back();
      scan_node_leaves_.emplace_back(&new_node);
      return &new_node;
    }

    // Stop node traversal on everything else (RelAggregate, RelCompound,
    // RelDeepLeftInnerJoin, RelLogicalValues, RelModify)
    return nullptr;
  }
};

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

  // gather up all the scanned tables (RelScan) in the query by visiting the inputs of the
  // top-level RelProject node
  RelScanTree rel_scan_tree{nodes, *const_proj_node};

  if (rel_scan_tree.size() == 0) {
    // early out, no valid scanned tables
    return;
  } else if (rel_scan_tree.size() > max_rowids) {
    // can only support a max number of rowids, determined by the renderer, so
    // deep, multi-level joins may not be fully hittest-able
    LOG(WARNING) << "Hit-testing supports a max " << max_rowids
                 << " tables per-query. This render query references "
                 << rel_scan_tree.size()
                 << " tables. Not all tables will be hittest-able.";
  }

  // create a container that maintains the state of the scanned tables with projected
  // rowid. The container will b truncated for any deep, multi-level join
  for (size_t i = 0; i < std::min(size_t(max_rowids), rel_scan_tree.size()); i++) {
    no_rowid_tables.insert(&rel_scan_tree[i]);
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
      // gather the prospective RelScan and column index for the rowid column and validate

      // NOTE: need to use std::tie here since rowid_col_table is captured in a lambda
      // below. This can be moved to a structured binding in c++20
      const RelScan* rowid_col_table{nullptr};
      uint32_t rowid_idx{0};
      std::tie(rowid_col_table, rowid_idx) = rel_scan_tree.getScanNodeForOutputIndex(i);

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
      // NOTE: can use std::erase_if in C++20
      auto itr = std::find_if(no_rowid_tables.begin(),
                              no_rowid_tables.end(),
                              [&](auto const* table_scan_node) {
                                return table_scan_node == rowid_col_table;
                              });
      CHECK(itr != no_rowid_tables.end());
      no_rowid_tables.erase(itr);

      // make sure to use the right output slot - again, rowid names will be rowid,
      // rowid0, rowid1, so increment the slot index if output column is suffixed with
      // a numeric value
      int rowid_slot_idx =
          (rowid_match[1].length() > 0 ? std::stoi(rowid_match[1]) + 1 : 0);
      used_rowids[rowid_slot_idx] = true;
    }
  }

  if (no_rowid_tables.size() > 0) {
    // now inject rowid columns into the RA for all unreferenced tables, using rowid
    // names from unused output slots
    int rowid_slot_idx = 0;
    for (auto const* table_scan : no_rowid_tables) {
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

      rel_scan_tree.injectInputColumn(*table_scan, rowid_column, injected_rowid);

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
void RenderRelAlgUtils::alterRAForRender(RelAlgDag& rel_alg_dag,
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
    auto& nodes = getNodes(rel_alg_dag);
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
