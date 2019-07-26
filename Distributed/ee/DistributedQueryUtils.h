#pragma once

#include <QueryEngine/RelAlgAbstractInterpreter.h>
#include <QueryEngine/RelAlgVisitor.h>
#include <QueryEngine/RexVisitor.h>

/**
 * @brief Determines if any of the nested RexInputs for a given Rex take input from a Scan
 * node. Returns true if a RexInput is taking input from a physical table. Returns false
 * otherwise.
 */
class InputScanVisitor : public RexVisitor<bool> {
 public:
  bool visitInput(const RexInput* input) const final {
    if (dynamic_cast<const RelScan*>(input->getSourceNode())) {
      return true;
    } else {
      return false;
    }
  }

 protected:
  bool aggregateResult(const bool& aggregate, const bool& next_result) const final {
    return aggregate || next_result;
  }

  bool defaultResult() const final { return false; }
};

/**
 * @brief Determines if a RelAlgNode can run on the aggregator.
 * Nodes which take inputs only from prior nodes can run on the aggregator. Nodes which
 * have physical tables as input need to be run on the leaves, since physical tables
 * currently only exist on the leaves. Nodes which manipulate data must also run on the
 * leaves. Finally, we currently run all joins on the leaves.
 */
class NodeCanRunOnAggregatorVisitor : public RelAlgVisitor<bool> {
 public:
  bool visit(const RelAlgNode* rel_alg) const {
    const auto aggregate = dynamic_cast<const RelAggregate*>(rel_alg);
    if (aggregate) {
      return true;
    }
    const auto compound = dynamic_cast<const RelCompound*>(rel_alg);
    if (compound) {
      return visitCompound(compound);
    }
    const auto filter = dynamic_cast<const RelFilter*>(rel_alg);
    if (filter) {
      return true;
    }
    const auto join = dynamic_cast<const RelJoin*>(rel_alg);
    if (join) {
      // Assume joins must run on the leaves, for now
      return false;
    }
    const auto left_deep_inner_join = dynamic_cast<const RelLeftDeepInnerJoin*>(rel_alg);
    if (left_deep_inner_join) {
      return false;
    }
    const auto project = dynamic_cast<const RelProject*>(rel_alg);
    if (project) {
      return visitProject(project);
    }
    const auto scan = dynamic_cast<const RelScan*>(rel_alg);
    if (scan) {
      return false;
    }
    const auto sort = dynamic_cast<const RelSort*>(rel_alg);
    if (sort) {
      return visitSort(sort);
    }
    const auto modify = dynamic_cast<const RelModify*>(rel_alg);
    if (modify) {
      // Modify runs on the leaf automatically, run the same node as a noop on the
      // aggregator
      return true;
    }
    return defaultResult();
  }

  bool visitProject(const RelProject* ra_project) const override {
    InputScanVisitor visitor;
    for (size_t i = 0; i < ra_project->size(); i++) {
      if (visitor.visit(ra_project->getProjectAt(i))) {
        // Projected target takes input from a physical table, so we need to run this
        // query on the leaf nodes.
        return false;
      }
    }
    return true;
  }

  bool visitCompound(const RelCompound* ra_compound) const override {
    InputScanVisitor visitor;

    for (size_t i = 0; i < ra_compound->getScalarSourcesSize(); i++) {
      if (visitor.visit(ra_compound->getScalarSource(i))) {
        // Compound node target takes input from a physical table, so we need to run this
        // query on the leaf nodes.
        return false;
      }
    }
    return true;
  }

  bool visitSort(const RelSort* ra_sort) const override {
    const auto source = ra_sort->getInput(0);
    return visit(source);
  }

 protected:
  bool aggregateResult(const bool& aggregate, const bool& next_result) const final {
    return aggregate && next_result;
  }

  bool defaultResult() const override { return false; }
};
