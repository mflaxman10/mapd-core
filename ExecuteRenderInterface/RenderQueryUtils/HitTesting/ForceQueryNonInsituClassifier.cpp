#include "ExecuteRenderInterface/RenderQueryUtils/HitTesting/ForceQueryNonInsituClassifier.h"

#include "QueryEngine/Visitors/RelRexDagVisitor.h"

namespace QueryRenderer {

namespace {

/**
 * Recursively gets the top-level/outermost RelProject or RelCompound node of a RelAlg
 * DAG. Should be initially called with the root node of a rel-alg dag (i.e.
 * RelAlgDagBuilder::getRootNode())
 *
 * @param curr_node Current node to be checked.
 */
const RelAlgNode* get_top_level_project_or_compound_node(const RelAlgNode* curr_node) {
  auto const* project = dynamic_cast<const RelProject*>(curr_node);
  if (project) {
    return project;
  }

  auto const* compound = dynamic_cast<const RelCompound*>(curr_node);
  if (compound) {
    return compound;
  }

  if (dynamic_cast<const RelFilter*>(curr_node) ||
      dynamic_cast<const RelSort*>(curr_node)) {
    // Filter/sort preserves input fields, so visit input
    CHECK_EQ(curr_node->inputCount(), 1ul) << curr_node->toString();
    return get_top_level_project_or_compound_node(curr_node->getInput(0));
  }

  // Stop node traversal on everything else (RelJoin, RelAggregate, RelDeepLeftInnerJoin,
  // RelLogicalValues, RelModify)
  return nullptr;
}

/**
 * Class that traverses the outputs of the top-level (outermost) RelProject or RelCompound
 * node of a RelAlg DAG to determine if it's associated RenderInfo instance should be
 * forced to run non-insitu for the purpose of hit-testing. A render query is forced to
 * run non-insitu if the top-level/outermost node that manages the final output columns of
 * the query is an aggregate node, or if any of the final output columns is dependent on
 * an aggregate query.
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
class ForceNonInsituClassifier : public RelRexDagVisitor {
 public:
  ForceNonInsituClassifier(RenderInfo& render_info)
      : RelRexDagVisitor(), render_info_(render_info) {}

  /**
   * Recursively visits a generic RelAlgNode pointer. This method determines the
   * derivation type of the node and calls the appropriate handler. This should be
   * initially called with the top-level (outermost) RelProject or RelCompound node as
   * found by the above get_top_level_project_or_compound_node() function
   */
  void visit(RelAlgNode const* rel_alg_node) final {
    // NOTE: this is an exact copy of RelRexDagVisitor::visit(RelAlgNode const*)
    // except that we do not need to traverse inputs in this case.
    // So only do the cast and visit.
    castAndVisit(rel_alg_node);
  }

 private:
  void visit(RelAggregate const*) final {
    // If we ever encounter a RelAggregate node when traversing the top-level node of the
    // tree, then force non-insitu.

    // NOTE: it is very unlikely, perhaps impossible, to ever reach this code as
    // RelAggregate nodes are usually folded up into RelCompound nodes, but adding this as
    // a safety net just in case.
    render_info_.setForceNonInSituData();
  }

  void visit(RelCompound const* node) final {
    if (node->isAggregate() || node->getAggExprSize()) {
      // this is the case where the compound node we're visiting is an aggregate, so force
      // non-insitu and end early
      render_info_.setForceNonInSituData();
      return;
    }
    // NOTE: we do not have to worry about the RelCompound::filter_expr_ here since we're
    // only concerned about traversing the tree for the final output columns. NOTE; the
    // default RelRexDagVisitor::visit(RelCompound*) visits the fiter node.
    for (auto i = 0ul; i < node->getScalarSourcesSize(); ++i) {
      RelRexDagVisitor::visit(node->getScalarSource(i));
    }
  }

  void visit(RelModify const* node) final {
    // should never get here, but throw an error if these somehow slip in.
    throw std::runtime_error("It is illegal to use modify expressions in render queries");
  }

  void visit(RexRef const* node) final {
    // I beleve a RexRef is only possible when referencing an aggregate expression of some
    // kind, so force non-insitu if we ever hit a RexRef
    // TODO(croot): verify that RexRefs are aggregate-only. It looks that way according to
    // RelAlgDagBuilder.cpp:creat_compound(), but I can't be sure.
    render_info_.setForceNonInSituData();
  }

  RenderInfo& render_info_;
};

}  // namespace

void ForceQueryNonInsituClassifier::classify(RenderInfo& render_info,
                                             const RelAlgDagBuilder& rel_alg_dag) {
  // find the top-level project or compound node:
  auto const top_level_node =
      get_top_level_project_or_compound_node(&rel_alg_dag.getRootNode());
  if (top_level_node) {
    ForceNonInsituClassifier{render_info}.visit(top_level_node);
  }
}

}  // namespace QueryRenderer
