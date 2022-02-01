#pragma once

#include "QueryEngine/RelAlgDagBuilder.h"

namespace QueryRenderer {

struct ForceQueryNonInsituClassifier {
  /**
   * Scans the RelAlg DAG of a render query to determine if it's associated render info
   * object should be forced to run non-insitu for the purposes of hit-testing. This needs
   * to be called after parsing the query and generating the RelAlg DAG, but before
   * executing the query. The caller should have already determined that the query is
   * hit-testable before calling this method
   *
   *  The logic for forcing a render query non-insitu for the
   * purposes of hit-testing is the following:
   *
   *   If the outermost node of the RelAlg DAG that handles the final column
   *     outputs/projections is an aggregate query
   *   OR
   *   If one of the final column outputs/projections has a dependency on an
   *     aggregate subquery
   *   THEN Mark the RenderInfo object forced-non-insitu.
   *
   * @param render_info The RenderInfo instance associated with the RelAlg DAG. This will
   * possibly be modified if the RelAlg DAG is force to run non-insitu.
   * @param rel_alg_dag The DAG of the internal representation of the relational algebra
   * tree generated after parsing the query to classify.
   */
  static void classify(RenderInfo& render_info, const RelAlgDagBuilder& rel_alg_dag);
};

}  // namespace QueryRenderer
