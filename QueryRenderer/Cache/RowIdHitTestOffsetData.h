#pragma once

#include <string>
#include <vector>

#include "QueryRenderer/Cache/HitTestCacheResults.h"
#include "QueryRenderer/Interface/RenderQueryInterfaceDeclarations.h"

namespace QueryRenderer {

struct RowIdHitTestOffsetData {
  RowIdHitTestOffsetData(const std::string& inSqlStr,
                         const PhysicalTableInfoContainer& usedTables,
                         const TargetEntries& resultTargets);

  RowIdHitTestOffsetData() = delete;
  RowIdHitTestOffsetData(const RowIdHitTestOffsetData&) = delete;

  const std::vector<const Analyzer::TargetEntry*> rowid_cols;
  const std::vector<const SelectedTableInfo*> rowid_tables;
  const std::vector<uint32_t> rowid_offsets;
  const std::string& sql_str;

  HitTestTableContainer unpackRowId(const int64_t rowidToUnpack,
                                    const PhysicalTableInfoContainer& usedTables) const;
};

}  // namespace QueryRenderer
