#pragma once

#include <cstdint>
#include <string>
#include <unordered_set>

#include <boost/multi_index/hashed_index.hpp>
#include <boost/multi_index/member.hpp>
#include <boost/multi_index/random_access_index.hpp>
#include <boost/multi_index_container.hpp>
#include <boost/optional.hpp>

#include "QueryRenderer/Interface/RenderQueryInterfaceDeclarations.h"
#include "QueryRenderer/Interface/TableTypes.h"

namespace QueryRenderer {

/**
 * SelectedTableInfo: interface class for table info maintained by the renderer
 */
struct SelectedTableInfo {
  TableId table_id;
  std::string table_name;

  explicit SelectedTableInfo(TableId table_id, const std::string& table_name)
      : table_id(table_id), table_name(table_name) {}
  virtual ~SelectedTableInfo() {}

  bool operator==(const SelectedTableInfo& other) const;
  bool operator==(const TableDescriptor& other_td) const;

  /**
   * Returns true if the selected from table has a column
   */
  virtual bool hasColumn(const Catalog_Namespace::Catalog& cat,
                         const std::string& col) const = 0;

  /**
   * Given the result_target (which should be a TargetEntry for a resulting column from
   a
   * query), if that result_target originates only from one column, and that column
   exists
   * in this table, then the original column name from the table is returned. Otherwise
   it
   * returns an undefined string.
   *
   * For example, using the query "SELECT orig_col as my_col FROM table", if the
   * TargetEntry for the "my_col" column of the result set is used as the result_target
   * argument, then returns "orig_col".
   *
   * If the query is "SELECT orig_col / 2 as my_col ..." or "SELECT CAST(orig_col AS
   * FLOAT) as my_col ...", then "orig_col" should be returned.
   *
   * If the query is "SELECT CASE WHEN other_col == 1 THEN orig_col ELSE orig_col / 2
   END
   * as my_col FROM table", this would return an undefined string as the expression for
   * the "my_col" column references multiple columns.
   */
  virtual boost::optional<std::string> getOwningColName(
      const Catalog_Namespace::Catalog& cat,
      const Analyzer::TargetEntry& result_target) const = 0;

  struct IdTag;
  struct NameTag;
};

template <typename T>
using SelectedTableContainer = ::boost::multi_index_container<
    T,
    ::boost::multi_index::indexed_by<
        ::boost::multi_index::random_access<>,

        ::boost::multi_index::hashed_unique<
            ::boost::multi_index::tag<typename T::IdTag>,
            ::boost::multi_index::
                member<SelectedTableInfo, TableId, &SelectedTableInfo::table_id>>>>;

struct PhysicalTableInfo : public SelectedTableInfo {
  PhysicalTableInfo(const TableDescriptor& td);
  explicit PhysicalTableInfo(TableId table_id,
                             const std::string& table_name,
                             const int64_t num_rows);

  bool hasColumn(const Catalog_Namespace::Catalog& cat,
                 const std::string& col) const override;

  boost::optional<std::string> getOwningColName(
      const Catalog_Namespace::Catalog& cat,
      const Analyzer::TargetEntry& result_target) const override;

  int64_t num_rows;
};

using PhysicalTableInfoContainer = SelectedTableContainer<PhysicalTableInfo>;

struct ViewTableInfo : public SelectedTableInfo {
  using TargetEntries = std::vector<std::shared_ptr<Analyzer::TargetEntry>>;

  ViewTableInfo(const TableDescriptor& td,
                std::unordered_set<std::string>&& target_tables,
                TargetEntries&& target_columns);

  bool hasColumn(const Catalog_Namespace::Catalog& cat,
                 const std::string& col) const override;

  boost::optional<std::string> getOwningColName(
      const Catalog_Namespace::Catalog& cat,
      const Analyzer::TargetEntry& result_target) const override;

  /**
   * Returns the column name in a view if it aliases a specific physical column.
   * Otherwise it returns an undefined string.
   */
  boost::optional<std::string> getAliasedColumn(const TableId table_id,
                                                const ColumnId col_id) const;

  std::unordered_set<std::string> target_table_names;
  TargetEntries target_entries;
};

using ViewTableInfoContainer = SelectedTableContainer<ViewTableInfo>;

struct SQLSelectedTableContainer {
 public:
  PhysicalTableInfoContainer phys_tables;
  ViewTableInfoContainer views;

  void clear();
};

}  // namespace QueryRenderer
