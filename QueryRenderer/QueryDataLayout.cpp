#include "QueryDataLayout.h"
#include <Analyzer/Analyzer.h>
#include <Catalog/Catalog.h>
#include <QueryEngine/TargetMetaInfo.h>
#include <Shared/SqlTypesLayout.h>
#include <Shared/sqltypes.h>
#include "GfxDriver/Resources/ShaderBlockLayout.h"

namespace QueryRenderer {

using gfx::BufferAttrType;
using gfx::BufferLayoutShPtr;
using gfx::InterleavedBufferLayout;
using gfx::SequentialBufferLayout;
using gfx::ShaderBlockLayout;
using gfx::ShaderBlockLayoutShPtr;
using gfx::ShaderBlockType;

const std::string QueryDataLayout::dummyPrefix = "_dummy";

BufferAttrType QueryDataLayout::query_sql_type_to_render_type(const std::string& attr,
                                                              const SQLTypeInfo& ti) {
  if (ti.is_array()) {
    // @TODO simon.eves
    // only those array sub-types necessary for geo tables
    if (ti.get_subtype() == SQLTypes::kINT) {
      // ring sizes array is INT
      return BufferAttrType::kInt64;
    } else if (ti.get_subtype() == SQLTypes::kTINYINT ||
               ti.get_subtype() == SQLTypes::kDOUBLE) {
      // coords arrays are TINYINT
      // bounds arrays are DOUBLE
      return BufferAttrType::kDouble;
    }
  }
  if (ti.is_fp()) {
    return BufferAttrType::kDouble;
  } else if (ti.is_integer() || ti.is_boolean() || ti.is_decimal()) {
    return BufferAttrType::kInt64;
  } else if (ti.is_string()) {
    if (ti.get_compression() != kENCODING_DICT) {
      throw std::runtime_error("The attr \"" + attr + "\" has a sql type of " +
                               ti.get_type_name() +
                               " which is not supported in render queries. String "
                               "columns must be dictionary encoded.");
    }
    return BufferAttrType::kInt64;
  }
  if (!IS_GEO(ti.get_type())) {
    throw std::runtime_error("The attr \"" + attr + "\" has a sql type of " +
                             ti.get_type_name() +
                             " which is not supported in render queries.");
  }
  return BufferAttrType::kInt64;
}

BufferAttrType QueryDataLayout::sql_type_to_render_type(const std::string& attr,
                                                        const SQLTypeInfo& ti) {
  if (ti.is_string()) {
    CHECK_EQ(kENCODING_DICT, ti.get_compression());
    return BufferAttrType::kInt64;
  }
  CHECK(!ti.is_array());
  switch (ti.get_type()) {
    case kBOOLEAN:
    case kSMALLINT:
    case kINT:
    case kTINYINT:
      return BufferAttrType::kInt;
    case kDECIMAL:
    case kBIGINT:
      return BufferAttrType::kInt64;
    case kFLOAT:
      return BufferAttrType::kFloat;
    case kDOUBLE:
      return BufferAttrType::kDouble;
    default:
      throw std::runtime_error("The attr \"" + attr + "\" has a sql type of " +
                               ti.get_type_name() +
                               " which is not currently supported by render queries.");
  }
}

SQLTypeInfo QueryDataLayout::render_type_to_sql_type(
    const BufferAttrType buffer_attr_type) {
  switch (buffer_attr_type) {
    case BufferAttrType::kBool:
    case BufferAttrType::kUint:
    case BufferAttrType::kInt:
      return SQLTypeInfo(kINT, true);
    case BufferAttrType::kVec2ui:
    case BufferAttrType::kVec3ui:
    case BufferAttrType::kVec4ui:
    case BufferAttrType::kVec2i:
    case BufferAttrType::kVec3i:
    case BufferAttrType::kVec4i:
      return SQLTypeInfo(kARRAY, 0, 0, true, kENCODING_NONE, 0, kINT);
    case BufferAttrType::kFloat:
      return SQLTypeInfo(kFLOAT, true);
    case BufferAttrType::kVec2f:
    case BufferAttrType::kVec3f:
    case BufferAttrType::kVec4f:
      return SQLTypeInfo(kARRAY, 0, 0, true, kENCODING_NONE, 0, kFLOAT);
    case BufferAttrType::kDouble:
      return SQLTypeInfo(kDOUBLE, true);
    case BufferAttrType::kVec2d:
    case BufferAttrType::kVec3d:
    case BufferAttrType::kVec4d:
      return SQLTypeInfo(kARRAY, 0, 0, true, kENCODING_NONE, 0, kDOUBLE);
    case BufferAttrType::kUint64:
    case BufferAttrType::kInt64:
      return SQLTypeInfo(kBIGINT, true);
    case BufferAttrType::kVec2ui64:
    case BufferAttrType::kVec3ui64:
    case BufferAttrType::kVec4ui64:
    case BufferAttrType::kVec2i64:
    case BufferAttrType::kVec3i64:
    case BufferAttrType::kVec4i64:
      return SQLTypeInfo(kARRAY, 0, 0, true, kENCODING_NONE, 0, kBIGINT);
    case BufferAttrType::kMat3x2f:
    case BufferAttrType::kMat3x2d:
      CHECK(false) << "MAT3x2F/D not supported as an SQLType";
    case BufferAttrType::kCOUNT:
      CHECK(false);
  }
  CHECK(false) << buffer_attr_type;
  return SQLTypeInfo();
}

namespace {
void collect_column_var(const Analyzer::Expr* expr,
                        std::set<const Analyzer::ColumnVar*,
                                 bool (*)(const Analyzer::ColumnVar*,
                                          const Analyzer::ColumnVar*)>& colvar_set,
                        bool include_agg) {
  auto case_var = dynamic_cast<const Analyzer::CaseExpr*>(expr);
  if (case_var) {
    const auto expr_pair_list = case_var->get_expr_pair_list();
    const auto else_expr = case_var->get_else_expr();
    // only checking the THEN expr of case statements as that's
    // the only contributor to the output of the CASE. We're going
    // to ignore the expr in the WHEN
    // Needed to add our own specialization for CASE expr to
    // handle this appropriately.
    for (auto p : expr_pair_list) {
      // collecting column vars from the THEN expr only,
      // ignoring the WHEN expr
      p.second->collect_column_var(colvar_set, include_agg);
    }
    if (else_expr != nullptr) {
      else_expr->collect_column_var(colvar_set, include_agg);
    }
  } else {
    expr->collect_column_var(colvar_set, include_agg);
  }
}
}  // namespace

std::pair<int, int> QueryDataLayout::get_tableid_colid_from_target_expr(
    const Analyzer::Expr* expr) {
  int tableid = -1, colid = -1;
  auto fn_pt = Analyzer::ColumnVar::colvar_comp;
  std::set<const Analyzer::ColumnVar*,
           bool (*)(const Analyzer::ColumnVar*, const Analyzer::ColumnVar*)>
      colvar_set(fn_pt);
  collect_column_var(expr, colvar_set, true);
  if (colvar_set.size() == 1) {
    auto itr = colvar_set.begin();
    const auto& column_key = (*itr)->getColumnKey();
    tableid = column_key.table_id;
    colid = column_key.column_id;
  }
  return std::make_pair(tableid, colid);
}

QueryDataLayout::QueryDataLayout(const std::vector<AliasInfo>& attrInfo,
                                 const LayoutType layoutType,
                                 TypeConversionFunc conversionFunc,
                                 const int64_t invalidKey)
    : invalidKey(invalidKey), layoutType(layoutType), convfunc(conversionFunc) {
  for (const auto& attr : attrInfo) {
    // call the conversion func for validation
    convfunc(attr.attrAlias, attr.typeInfo);
    auto insertitr = _aliasInfoMap.emplace_back(attr);
    RUNTIME_EX_ASSERT(insertitr.second,
                      "Cannot create QueryDataLayout. There are duplicate entries of "
                      "attribute alias \"" +
                          attr.attrAlias + "\".");
  }
}

QueryDataLayout::QueryDataLayout(const std::vector<AliasInfo>&& attrInfo,
                                 const LayoutType layoutType,
                                 TypeConversionFunc conversionFunc,
                                 const int64_t invalidKey)
    : invalidKey(invalidKey), layoutType(layoutType), convfunc(conversionFunc) {
  decltype(attrInfo) tmpvec(std::move(attrInfo));
  for (size_t i = 0; i < tmpvec.size(); ++i) {
    // call the conversion func for validation
    convfunc(tmpvec[i].attrAlias, tmpvec[i].typeInfo);
    auto insertitr = _aliasInfoMap.emplace_back(std::move(tmpvec[i]));
    RUNTIME_EX_ASSERT(insertitr.second,
                      "Cannot create QueryDataLayout. There are duplicate entries of "
                      "attribute alias \"" +
                          tmpvec[i].attrAlias + "\".");
  }
}

QueryDataLayout::QueryDataLayout(const std::vector<TargetMetaInfo>& targetsmeta,
                                 const LayoutType layoutType,
                                 TypeConversionFunc conversionFunc,
                                 const int64_t invalidKey)
    : invalidKey(invalidKey), layoutType(layoutType), convfunc(conversionFunc) {
  for (const auto& metainfo : targetsmeta) {
    const auto& attr = metainfo.get_resname();
    const auto& typeinfo = metainfo.get_type_info();

    // call the conversion func for validation
    convfunc(attr, typeinfo);
    auto insertitr = _aliasInfoMap.emplace_back(attr, typeinfo);
    CHECK(insertitr.second) << "There are possible duplicate entries of attribute \""
                            << attr << "\"";
  }
}

QueryDataLayout::QueryDataLayout(
    const Catalog_Namespace::Catalog* catalog,
    const std::vector<std::shared_ptr<Analyzer::TargetEntry>>& targets,
    const LayoutType layoutType,
    TypeConversionFunc conversionFunc,
    const int64_t invalidKey)
    : invalidKey(invalidKey), layoutType(layoutType), convfunc(conversionFunc) {
  for (const auto& te : targets) {
    int table_id = -1, col_id = -1;
    const auto target_expr = te->get_expr();
    const auto& attr = te->get_resname();
    const auto& typeinfo = target_expr->get_type_info();

    // call the conversion func for validation
    convfunc(attr, typeinfo);

    std::tie(table_id, col_id) = get_tableid_colid_from_target_expr(target_expr);
    auto insertitr = _aliasInfoMap.emplace_back(attr, typeinfo, table_id, col_id);
    CHECK(insertitr.second) << "There are possible duplicate entries of attribute \""
                            << attr << "\"";
  }
}

BufferLayoutShPtr QueryDataLayout::convertToBufferLayout() {
  if (!_convertedLayout) {
    switch (layoutType) {
      case LayoutType::INTERLEAVED: {
        // TODO(croot): make a base interleaved/sequential buffer class
        // perhaps called BaseIntSeqBufferLayout
        // so we don't have to duplicate code here.
        // And support adding the attrnames and types in a constructor of
        // that base class?
        _convertedLayout = std::make_shared<InterleavedBufferLayout>();
        InterleavedBufferLayout* layout =
            dynamic_cast<InterleavedBufferLayout*>(_convertedLayout.get());
        for (const auto& attrinfo : _aliasInfoMap) {
          auto buffer_attr_type = convfunc(attrinfo.attrAlias, attrinfo.typeInfo);
          if (attrinfo.typeInfo.is_array()) {
            CHECK(buffer_attr_type == BufferAttrType::kInt64 ||
                  buffer_attr_type == BufferAttrType::kDouble);
            layout->addAttribute(attrinfo.attrAlias + "_ptr", BufferAttrType::kUint64);
            layout->addAttribute(attrinfo.attrAlias + "_idx", BufferAttrType::kUint64);
          } else if (buffer_attr_type == BufferAttrType::kInt64 &&
                     IS_GEO(attrinfo.typeInfo.get_type())) {
            // geo pointer and count
            layout->addAttribute(attrinfo.attrAlias, BufferAttrType::kUint64);
            layout->addAttribute(attrinfo.attrAlias + "_num", BufferAttrType::kUint64);
          } else {
            layout->addAttribute(attrinfo.attrAlias, buffer_attr_type);
          }
        }
        break;
      }
      case LayoutType::SEQUENTIAL: {
        _convertedLayout = std::make_shared<SequentialBufferLayout>();
        SequentialBufferLayout* layout =
            dynamic_cast<SequentialBufferLayout*>(_convertedLayout.get());
        for (const auto& attrinfo : _aliasInfoMap) {
          auto buffer_attr_type = convfunc(attrinfo.attrAlias, attrinfo.typeInfo);
          if (attrinfo.typeInfo.is_array()) {
            CHECK(buffer_attr_type == BufferAttrType::kInt64 ||
                  buffer_attr_type == BufferAttrType::kDouble);
            layout->addAttribute(attrinfo.attrAlias + "_ptr", BufferAttrType::kUint64);
            layout->addAttribute(attrinfo.attrAlias + "_idx", BufferAttrType::kUint64);
          } else if (buffer_attr_type == BufferAttrType::kInt64 &&
                     IS_GEO(attrinfo.typeInfo.get_type())) {
            // geo pointer and count
            layout->addAttribute(attrinfo.attrAlias, BufferAttrType::kUint64);
            layout->addAttribute(attrinfo.attrAlias + "_num", BufferAttrType::kUint64);
          } else {
            layout->addAttribute(attrinfo.attrAlias, buffer_attr_type);
          }
        }
        break;
      }
      default:
        CHECK(false);
        break;
    }
  }

  return _convertedLayout;
}

ShaderBlockLayoutShPtr QueryDataLayout::convertToSSBOLayout() {
  if (!_convertedLayout) {
    _convertedLayout =
        std::make_shared<ShaderBlockLayout>(ShaderBlockType::kStorageBuffer);
    ShaderBlockLayout* layout = dynamic_cast<ShaderBlockLayout*>(_convertedLayout.get());

    layout->beginAddingAttrs();
    for (const auto& attrinfo : _aliasInfoMap) {
      auto buffer_attr_type = convfunc(attrinfo.attrAlias, attrinfo.typeInfo);
      CHECK(!attrinfo.typeInfo.is_array());
      if (buffer_attr_type == BufferAttrType::kInt64) {
        layout->addAttribute(attrinfo.attrAlias, BufferAttrType::kInt64);
      } else if (buffer_attr_type == BufferAttrType::kUint64) {
        layout->addAttribute(attrinfo.attrAlias, BufferAttrType::kUint64);
      } else {
        layout->addAttribute(attrinfo.attrAlias, buffer_attr_type);
      }
    }
    layout->endAddingAttrs();
  } else {
    RUNTIME_EX_ASSERT(dynamic_cast<ShaderBlockLayout*>(_convertedLayout.get()),
                      "Cannot convert query data layout to a uniform buffer layout. It "
                      "has already been converted to a "
                      "vertex buffer layout");
  }

  return std::dynamic_pointer_cast<ShaderBlockLayout>(_convertedLayout);
}

bool QueryDataLayout::hasAttribute(const std::string& attr) const {
  if (_convertedLayout) {
    return _convertedLayout->hasAttribute(attr);
  }

  const auto& aliasLookup = _aliasInfoMap.get<AliasInfo::AliasInfoByAliasTag>();
  return aliasLookup.find(attr) != aliasLookup.end();
}

const SQLTypeInfo* QueryDataLayout::getAttrSQLTypeInfoPtr(const std::string& attr) const {
  const auto& aliasLookup = _aliasInfoMap.get<AliasInfo::AliasInfoByAliasTag>();
  const auto itr = aliasLookup.find(attr);
  RUNTIME_EX_ASSERT(itr != aliasLookup.end(),
                    "The attr \"" + attr + "\" is not in the QueryDataLayout.");
  return &itr->typeInfo;
}

const SQLTypeInfo& QueryDataLayout::getAttrSQLTypeInfoRef(const std::string& attr) const {
  return *getAttrSQLTypeInfoPtr(attr);
}

bool QueryDataLayout::isDecimalAttr(const std::string& attr) const {
  const auto& aliasLookup = _aliasInfoMap.get<AliasInfo::AliasInfoByAliasTag>();
  const auto itr = aliasLookup.find(attr);
  return itr != aliasLookup.end() && itr->typeInfo.is_decimal();
}

uint64_t QueryDataLayout::getDecimalExp(const std::string& attr) const {
  const auto& aliasLookup = _aliasInfoMap.get<AliasInfo::AliasInfoByAliasTag>();
  const auto itr = aliasLookup.find(attr);
  RUNTIME_EX_ASSERT(itr != aliasLookup.end(),
                    "The attr \"" + attr + "\" is not in the QueryDataLayout.");
  RUNTIME_EX_ASSERT(itr->typeInfo.is_decimal(),
                    "The attr \"" + attr + "\" is not a decimal attr.");
  return exp_to_scale(itr->typeInfo.get_scale());
}

bool QueryDataLayout::isKnownAlias(const std::string& alias) const {
  const auto& aliasLookup = _aliasInfoMap.get<AliasInfo::AliasInfoByAliasTag>();
  const auto itr = aliasLookup.find(alias);
  return itr != aliasLookup.end() && itr->colid >= 0;
}

const QueryDataLayout::AliasInfo& QueryDataLayout::getAliasInfo(
    const std::string& alias) const {
  const auto& aliasLookup = _aliasInfoMap.get<AliasInfo::AliasInfoByAliasTag>();
  const auto itr = aliasLookup.find(alias);
  if (itr == aliasLookup.end()) {
    std::string aliases = "[";
    for (const auto& item : aliasLookup) {
      if (aliases.size() > 1) {
        aliases += ", ";
      }
      aliases += item.attrAlias;
    }
    aliases += "]";

    THROW_RUNTIME_EX(
        "Cannot find the column alias \"" + alias +
        "\" in the render data layout map. The map knows of these aliases: " + aliases +
        ".");
  }

  return *itr;
}

std::vector<std::string> QueryDataLayout::getAllAttrNames() const {
  std::vector<std::string> rtn;
  std::transform(_aliasInfoMap.begin(),
                 _aliasInfoMap.end(),
                 std::back_inserter(rtn),
                 [](const auto& item) { return item.attrAlias; });
  return rtn;
}

std::vector<QueryDataLayout::AliasInfo> QueryDataLayout::getAllAttrInfo() const {
  std::vector<AliasInfo> rtn;
  std::transform(_aliasInfoMap.begin(),
                 _aliasInfoMap.end(),
                 std::back_inserter(rtn),
                 [](const auto& item) { return item; });
  return rtn;
}

bool QueryDataLayout::operator==(const QueryDataLayout& layout) const {
  if (hasBeenConverted() && layout.hasBeenConverted()) {
    return *_convertedLayout == *(layout._convertedLayout);
  } else {
    return _aliasInfoMap == layout._aliasInfoMap;
  }
}

void QueryDataLayout::setSpatialProjection(ProjectionType projectionType) {
  if (projectionType == _projectedState) {
    return;
  }
  auto change_projection = ChangeProjectedState(false);
  for (auto itr = _aliasInfoMap.begin(); itr != _aliasInfoMap.end(); ++itr) {
    _aliasInfoMap.modify(itr, change_projection);
  }
  _projectedState = projectionType;
}

ProjectionType QueryDataLayout::getSpatialProjection() const {
  return _projectedState;
}

bool QueryDataLayout::hasSpatialProjectionForAttr(const std::string& attr) const {
  if (_projectedState == ProjectionType::kUndefined) {
    return false;
  }

  const auto& alias_lookup = _aliasInfoMap.get<AliasInfo::AliasInfoByAliasTag>();
  auto itr = alias_lookup.find(attr);
  RUNTIME_EX_ASSERT(itr != alias_lookup.end(),
                    "Cannot get spatial projection for \"" + attr +
                        "\". The attribute is not in the QueryDataLayout.");

  return itr->is_projected;
}

void QueryDataLayout::setSpatialProjectionForAttr(const std::string& attr,
                                                  const bool is_projected) {
  auto& alias_lookup = _aliasInfoMap.get<AliasInfo::AliasInfoByAliasTag>();
  auto itr = alias_lookup.find(attr);
  RUNTIME_EX_ASSERT(itr != alias_lookup.end(),
                    "Cannot set spatial projection for \"" + attr +
                        "\". The attribute is not in the QueryDataLayout.");

  RUNTIME_EX_ASSERT(_projectedState != ProjectionType::kUndefined,
                    "Cannot set spatial projection for \"" + attr +
                        "\". The layout has an undefined projection.");

  alias_lookup.modify(itr, ChangeProjectedState(is_projected));
}

}  // namespace QueryRenderer
