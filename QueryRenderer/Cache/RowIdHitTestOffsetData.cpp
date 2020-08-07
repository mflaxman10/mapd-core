#include "RowIdHitTestOffsetData.h"

#include "QueryRenderer/Data/QueryDataTable.h"

#include <QueryEngine/ResultSet.h>
#include <Shared/Rendering/HitTestTypes.h>

namespace QueryRenderer {

namespace {
inline uint32_t numBits(const uint64_t number) {
  return static_cast<uint64_t>(std::log2(number)) + 1;
}

constexpr bool g_traverse_agg_functions = false;
}  // namespace

RowIdHitTestOffsetData::RowIdHitTestOffsetData(
    const std::string& in_sql_str,
    const PhysicalTableInfoContainer& used_tables,
    const TargetEntries& result_targets)
    : sql_str{in_sql_str} {
  // Builds up the rowid bit-shift offsets from all the rowid columns in the sql.
  const auto& id_lookup = used_tables.get<SelectedTableInfo::IdTag>();

  // rowid_regex captures "rowid", "rowid0", "rowid1" right now, as our shaders only
  // handle 3 separate rowids.
  auto rowid_regex = HitTestTypes::get_rowid_regex();
  std::smatch rowid_match;
  uint32_t total_bits = 0;

  // rowid_cols, rowid_tables, & rowid_offsets are const, so grab an un-const version of
  // those members and clear them out. These will be initialized/modified only in the
  // constructor
  auto& columns = const_cast<std::vector<const Analyzer::TargetEntry*>&>(rowid_cols);
  auto& tables = const_cast<std::vector<const SelectedTableInfo*>&>(rowid_tables);
  auto& offsets = const_cast<std::vector<uint32_t>&>(rowid_offsets);
  columns.clear();
  tables.clear();
  offsets.clear();

  for (auto& target : result_targets) {
    if (std::regex_match(target->get_resname(), rowid_match, rowid_regex)) {
      // found a column from the sql that matches our rowid regex, so grab the expr and
      // collect the ColumnVar to build out the table and bit-shift data
      auto expr = target->get_expr();
      CHECK(expr) << "No expr for target: " << target->toString();

      // Collect all the ColumnVar nodes from this expr, but don't collect from agg
      // functions
      std::set<const Analyzer::ColumnVar*,
               bool (*)(const Analyzer::ColumnVar*, const Analyzer::ColumnVar*)>
          colvar_set(Analyzer::ColumnVar::colvar_comp);
      expr->collect_column_var(colvar_set, g_traverse_agg_functions);

      if (colvar_set.size()) {
        // rowid columns should only back-reference a single table
        RUNTIME_EX_ASSERT(colvar_set.size() == 1,
                          "Invalid rowid column \"" + target->get_resname() +
                              "\" in query \"" + sql_str +
                              "\". It should reference exactly 1 rowid column from a "
                              "table, but it references " +
                              std::to_string(colvar_set.size()) + " columns.");

        auto col_target = *colvar_set.begin();
        if (col_target->get_table_id() < 0) {
          // apparently ColumnVar Expr objects can have negative table ids. I'm not sure
          // exactly the use case, but it can happen in at least 1 place -
          // i.e. RelAlgTranslator::translateInput(). The only noticeable time I've hit
          // this case is with an aggregate query such as this: "SELECT
          // zipcodes_2017.rowid, CASE WHEN rowid IN (25101) THEN LAST_SAMPLE(ZCTA5CE10)
          // END as color FROM zipcodes_2017 GROUP BY zipcodes_2017.rowid" which is a
          // legacy poly render query. If this is the only time we will see negative table
          // ids, then this should be safe as the aggregate is ultimately a non-in-situ
          // query which means we'll extract the rowid directly from the results anyway,
          // but just noting here.
          // TODO(croot): if we ever get around to gpu-reductions, meaning aggregate
          // queries in theory could be run in-situ, then what?
          continue;
        }

        // Double check that we have the table info for this rowid in the query.
        auto itr = id_lookup.find(col_target->get_table_id());
        if (itr == id_lookup.end()) {
          CHECK(false) << "Cannot find table id " << col_target->get_table_id()
                       << " in used tables of size " << id_lookup.size()
                       << ". Query: " << sql_str;
        }

        columns.push_back(target.get());
        tables.push_back(&(*itr));

        // caculate the number of bits required to handle rowid for this table.
        const auto num_bits_for_rows = numBits(itr->num_rows);
        offsets.push_back(num_bits_for_rows);  // build out the bit-shift offsets
        total_bits += num_bits_for_rows;
      }
    }
  }

  // Validate that the number of bits required for all rowids fit within 64 bits.

  // TODO(croot): should this just be a warning instead and carry on with hit-testing
  // ignored?
  RUNTIME_EX_ASSERT(
      total_bits <= 64,
      "Cannot build a hit-testing packing policy in less than 64 bits for query \"" +
          sql_str + "\". Total number of bits required: " + std::to_string(total_bits) +
          ".");
}

/**
 * Unpacks a rowid from the id buffers from the render and returns the rowids and their
 * respective table data.
 */
HitTestTableContainer RowIdHitTestOffsetData::unpackRowId(
    const int64_t row_id_to_unpack,
    const PhysicalTableInfoContainer& used_tables) const {
  auto rowid = row_id_to_unpack;
  HitTestTableContainer hittest_table_info;

  if (rowid_offsets.size()) {
    // unpack rowids from their bit-shift offsets.
    for (size_t i = 0; i < rowid_offsets.size(); ++i) {
      auto curr_rowid = rowid & (static_cast<int64_t>(std::exp2(rowid_offsets[i])) - 1);
      if (curr_rowid > 0) {
        hittest_table_info.push_back(
            {*rowid_tables[i], {{DataTable::kDefaultIdColumnName, curr_rowid}}});
      }
      rowid = rowid >> rowid_offsets[i];
    }
  } else {
    // this means we could not properly backtrace the TargetValue expr to a valid table
    // (see comments in RowIdHitTestOffsetData::initialize() for more info). In this case
    // we assume the primary table from the query is the table the rowid is being from.
    auto& first_table = *used_tables.begin();
    hittest_table_info.push_back(
        {first_table, {{DataTable::kDefaultIdColumnName, row_id_to_unpack}}});
  }
  return hittest_table_info;
}

}  // namespace QueryRenderer
