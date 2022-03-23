#include "ExecuteRenderInterface/RenderQueryUtils/NonInsituQueryClassifier.h"

#include <optional>
#include <variant>

#include "QueryEngine/Visitors/RelRexDagVisitor.h"

namespace QueryRenderer {

namespace {

using ProjectNodePtr = const RelProject*;
using CompoundNodePtr = const RelCompound*;
using FilterNodePtr = const RelFilter*;
using SortNodePtr = const RelSort*;

using TopLevelNodeVariant = std::variant<ProjectNodePtr, CompoundNodePtr>;

/**
 * Recursively gets the top-level/outermost RelProject or RelCompound node of a RelAlg
 * DAG. Should be initially called with the root node of a rel-alg dag (i.e.
 * RelAlgDagBuilder::getRootNode())
 *
 * @param curr_node Current node to be checked.
 */
std::optional<TopLevelNodeVariant> get_top_level_project_or_compound_node(
    const RelAlgNode* curr_node) {
  auto const* project = dynamic_cast<ProjectNodePtr>(curr_node);
  if (project) {
    return project;
  }

  auto const* compound = dynamic_cast<CompoundNodePtr>(curr_node);
  if (compound) {
    return compound;
  }

  if (dynamic_cast<FilterNodePtr>(curr_node) || dynamic_cast<SortNodePtr>(curr_node)) {
    // Filter/sort preserves input fields, so visit input
    CHECK_EQ(curr_node->inputCount(), 1ul)
        << curr_node->toString(RelRexToStringConfig::defaults());
    return get_top_level_project_or_compound_node(curr_node->getInput(0));
  }

  // Stop node traversal on everything else (RelJoin, RelAggregate, RelDeepLeftInnerJoin,
  // RelLogicalValues, RelModify)
  return std::nullopt;
}

/**
 * Utility class that wraps a size/get of RexScalar nodes around a RelProject or
 * RelCompound node.
 */
struct RexScalarAccessor {
  static inline size_t size(const RelProject& project) { return project.size(); }
  static inline const RexScalar* get(const RelProject& project, const size_t idx) {
    return project.getProjectAt(idx);
  }

  static inline size_t size(const RelCompound& compound) {
    return compound.getScalarSourcesSize();
  }
  static inline const RexScalar* get(const RelCompound& compound, const size_t idx) {
    return compound.getScalarSource(idx);
  }
};

/**
 * Class that traverses the outputs of the top-level (outermost) RelProject or RelCompound
 * node of a RelAlg DAG to determine if it's associated RenderInfo instance should be
 * set or forced to run non-insitu.
 *
 * NOTE: this class is a derivation of the RelRexDagVisitor class but it's traversal logic
 * is different. We're only concerned with traversing the top-level node that manages the
 * outputs. Not it's inputs. This class only traverses the dependencies of the top-level
 * node's output fields.
 *
 * NOTE: this DAG traversal is not as efficient as it could be. Since the RelRexDagVisitor
 * class does not have a way to stop the DAG traversal, node visitation can carry on even
 * after the RenderInfo instance is forced non-insitu (at which point the traversal could
 * stop). This performance hit should not be at all significant in general usage.
 * Code simplification was prioritized over efficiency here initially.
 */
template <bool is_hittesting_enabled>
class NonInsituClassifier : public RelRexDagVisitor {
 public:
  NonInsituClassifier(RenderInfo& render_info)
      : RelRexDagVisitor(), render_info_{render_info}, active_output_idx_{-1} {}

  /**
   * Primary entry point for classifying a query (via a RelAlg DAG) as non-insitu, either
   * forced, or direct
   */
  void classify(const TopLevelNodeVariant& top_level_project_or_compound) {
    if (std::holds_alternative<ProjectNodePtr>(top_level_project_or_compound)) {
      auto const* project = std::get<ProjectNodePtr>(top_level_project_or_compound);
      visitTopLevelNode(*project);
    } else {
      auto const* compound = std::get<CompoundNodePtr>(top_level_project_or_compound);
      if (compound->isAggregate() || compound->getAggExprSize()) {
        render_info_.setInSituDataIfUnset(false);
        return;
      }
      visitTopLevelNode(*compound);
    }

    auto const total_non_null = static_cast<size_t>(
        std::count_if(output_column_aggregate_deps_.begin(),
                      output_column_aggregate_deps_.end(),
                      [](auto const* node_ptr) { return node_ptr != nullptr; }));

    if (total_non_null == output_column_aggregate_deps_.size()) {
      // in this case, all the output columns from the top-level project/compound node
      // depend on an aggregate. In which case we know that the query will run non-insitu
      // regardless. We do not need to force non-insitu here.
      render_info_.setInSituDataIfUnset(false);
    } else if constexpr (is_hittesting_enabled) {
      if (total_non_null > 0) {
        // in this case at least one output column, but not all output columns, depend on
        // an aggregate. In this case we force non-insitu to be able to hit-test the
        // aggregate-dependent queries, but we allow to hit-test extra columns from the
        // primary projected tables.
        render_info_.setForceNonInSituData();
      }
    }
  }

 private:
  /**
   * Templated function to handle some of the logic around visiting a top-level RelProject
   * or RelCompound node
   */
  template <typename T>
  void visitTopLevelNode(const T& project_or_compound) {
    CHECK_EQ(output_column_aggregate_deps_.size(), 0u);

    // get the size of the RexScalar outputs of the projec/compound
    auto const scalar_size = RexScalarAccessor::size(project_or_compound);
    CHECK_EQ(project_or_compound.getFields().size(), scalar_size);

    // init the vector of dependent aggregate nodes to nullptrs
    output_column_aggregate_deps_.insert(
        output_column_aggregate_deps_.begin(), scalar_size, nullptr);

    // visit the RexScalar outputs
    for (auto i = 0u; i < scalar_size; ++i) {
      active_output_idx_ = i;
      RelRexDagVisitor::visit(RexScalarAccessor::get(project_or_compound, i));
    }
  }

  /**
   * Recursively visits a generic RelAlgNode pointer. This method determines the
   * derivation type of the node and calls the appropriate handler.
   */
  void visit(const RelAlgNode* rel_alg_node) final {
    // NOTE: this is an exact copy of RelRexDagVisitor::visit(RelAlgNode const*)
    // except that we do not need to traverse inputs in this case.
    // So only do the cast and visit.
    castAndVisit(rel_alg_node);
  }

  /**
   * Adds a RelAggregate or RelCompound node to the list of aggregate dependencies for an
   * output column.
   */
  void addAggregateNodeAsOutputDependency(const RelAlgNode* node) {
    CHECK(active_output_idx_ >= 0 &&
          active_output_idx_ < static_cast<int32_t>(output_column_aggregate_deps_.size()))
        << active_output_idx_ << ":" << output_column_aggregate_deps_.size();
    if (output_column_aggregate_deps_[active_output_idx_] == nullptr) {
      output_column_aggregate_deps_[active_output_idx_] = node;
    }
  }

  void visit(const RelAggregate* node) final {
    // NOTE: it is very unlikely, perhaps impossible, to ever reach this code as
    // RelAggregate nodes are usually folded up into RelCompound nodes, but adding this as
    // a safety net just in case.
    addAggregateNodeAsOutputDependency(node);
  }

  void visit(const RelCompound* node) final {
    if (node->isAggregate() || node->getAggExprSize()) {
      addAggregateNodeAsOutputDependency(node);
      return;
    }
    // NOTE: we do not have to worry about the RelCompound::filter_expr_ here since we're
    // only concerned about traversing the tree for the final output columns. NOTE; the
    // default RelRexDagVisitor::visit(RelCompound*) visits the fiter node.
    for (auto i = 0ul; i < node->getScalarSourcesSize(); ++i) {
      RelRexDagVisitor::visit(node->getScalarSource(i));
    }
  }

  void visit(const RelModify*) final {
    // should never get here, but throw an error if these somehow slip in.
    throw std::runtime_error("It is illegal to use modify expressions in render queries");
  }

  void visit(const RelTableFunction* node) final {
    // cursor-less table functions are also going to set non-insitu for now
    // NOTE: we may want to force this non-insitu instead, or perhaps let it run insitu
    // (if the table function portion isn't expensive to repeat - could it be cached?)
    // once we get proper rowid injection working
    if (!node->getColInputsSize()) {
      render_info_.setInSituDataIfUnset(false);
    }
  }

  void visit(const RexRef*) final {
    // I beleve a RexRef is only possible when referencing an aggregate expression of some
    // kind, so force non-insitu if we ever hit a RexRef
    // TODO(croot): verify that RexRefs are aggregate-only. It looks that way according to
    // RelAlgDagBuilder.cpp:creat_compound(), but I can't be sure.
    if constexpr (is_hittesting_enabled) {
      render_info_.setForceNonInSituData();
    }
  }

  void visit(const RexWindowFunctionOperator*) final {
    // window functions are always going to be non-insitu, for now
    // NOTE: we may want to force this non-insitu instead, or perhaps let it run insitu
    // (if the window function portion isn't expensive to repeat - could it be cached?)
    // once we get proper rowid injection working
    render_info_.setInSituDataIfUnset(false);
  }

  RenderInfo& render_info_;

  // stores a pointer to either a RelAggregate or an aggregate RelCompound node that is a
  // dependency of an output column RexScalar.
  std::vector<const RelAlgNode*> output_column_aggregate_deps_;

  // stores the output column index that is currently being traversed
  int32_t active_output_idx_;
};

}  // namespace

void NonInsituQueryClassifier::classify(RenderInfo& render_info,
                                        const RelAlgDagBuilder& rel_alg_dag) {
  // find the top-level project or compound node:
  auto const top_level_node =
      get_top_level_project_or_compound_node(&rel_alg_dag.getRootNode());
  if (top_level_node) {
    if (render_info.getRenderQueryOptions().isHitTestingEnabled()) {
      NonInsituClassifier<true>{render_info}.classify(*top_level_node);
    } else {
      NonInsituClassifier<false>{render_info}.classify(*top_level_node);
    }
  }
}

}  // namespace QueryRenderer
