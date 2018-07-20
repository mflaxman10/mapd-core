#ifndef QUERYRENDERER_QUERYDATALAYOUT_H_
#define QUERYRENDERER_QUERYDATALAYOUT_H_

#include <Rendering/Renderer/GL/Resources/GLBufferLayout.h>
#include <Shared/sqltypes.h>
#include <string>

#include "Projections/Types.h"

class TargetMetaInfo;

namespace Analyzer {
class TargetEntry;
class Expr;
}  // namespace Analyzer

namespace Catalog_Namespace {
class Catalog;
}

namespace QueryRenderer {

struct QueryDataLayout {
  struct AliasInfo {
    const std::string attrAlias;
    const SQLTypeInfo typeInfo;
    const int tableid;
    const int colid;

    AliasInfo(const std::string& attrAlias,
              const SQLTypeInfo& typeInfo,
              const int tableid = -1,
              const int colid = -1)
        : attrAlias(attrAlias), typeInfo(typeInfo), tableid(tableid), colid(colid) {}

    ~AliasInfo() {}

    bool operator==(const AliasInfo& other) const {
      // TODO(croot): should there be more checks to verify that types are the same?
      // ultimately there should be an == operator on SQLTypeInfo, but I'm not familiar
      // with that struct to add it there
      return typeInfo.get_type() == other.typeInfo.get_type() &&
             typeInfo.get_compression() == other.typeInfo.get_compression();
    }

    struct AliasInfoByAliasTag {};
  };
  typedef std::function<::Rendering::GL::Resources::GLBufferAttrType(const std::string&,
                                                                     const SQLTypeInfo&)>
      TypeConversionFunc;

  enum class LayoutType { INTERLEAVED = 0, SEQUENTIAL };

  QueryDataLayout(
      const std::vector<AliasInfo>& attrInfo,
      const LayoutType layoutType = LayoutType::INTERLEAVED,
      TypeConversionFunc conversionFunc =
          query_sql_type_to_render_type,  // NOTE: conversionFunc is lazily called
      const int64_t invalidKey = std::numeric_limits<int64_t>::max(),
      const size_t numKeys = 0);  // TODO(croot) - fill out the number of keys still, all
                                  // would be irrelevant except the first key, which would
                                  // be the one to check the invalid key against.

  QueryDataLayout(
      const std::vector<AliasInfo>&& attrInfo,
      const LayoutType layoutType = LayoutType::INTERLEAVED,
      TypeConversionFunc conversionFunc =
          query_sql_type_to_render_type,  // NOTE: conversionFunc is lazily called
      const int64_t invalidKey = std::numeric_limits<int64_t>::max(),
      const size_t numKeys = 0);  // TODO(croot) - fill out the number of keys still, all
                                  // would be irrelevant except the first key, which would
                                  // be the one to check the invalid key against.

  QueryDataLayout(
      const std::vector<TargetMetaInfo>& targetsmeta,
      const LayoutType layoutType = LayoutType::INTERLEAVED,
      TypeConversionFunc conversionFunc =
          query_sql_type_to_render_type,  // NOTE: conversionFunc is lazily called
      const int64_t invalidKey = std::numeric_limits<int64_t>::max(),
      const size_t numKeys = 0);  // TODO(croot) - fill out the number of keys still, all
                                  // would be irrelevant except the first key, which would
                                  // be the one to check the invalid key against.

  QueryDataLayout(
      const Catalog_Namespace::Catalog* catalog,
      const std::vector<std::shared_ptr<Analyzer::TargetEntry>>& targets,
      const LayoutType layoutType = LayoutType::INTERLEAVED,
      TypeConversionFunc conversionFunc =
          query_sql_type_to_render_type,  // NOTE: conversionFunc is lazily called
      const int64_t invalidKey = std::numeric_limits<int64_t>::max(),
      const size_t numKeys = 0);  // TODO(croot) - fill out the number of keys still, all
                                  // would be irrelevant except the first key, which would
                                  // be the one to check the invalid key against.

  ~QueryDataLayout() {}

  const int64_t invalidKey;

  inline size_t numAttributes() const { return _aliasInfoMap.size(); }

  Rendering::GL::Resources::GLBufferLayoutShPtr convertToBufferLayout(
      const std::set<std::string>& supportedExtensions);
  Rendering::GL::Resources::GLShaderBlockLayoutShPtr convertToSSBOLayout(
      const std::set<std::string>& supportedExtensions);

  bool hasBeenConverted() const { return _convertedLayout != nullptr; }
  Rendering::GL::Resources::GLBufferLayoutShPtr getBufferLayout() const {
    return _convertedLayout;
  }

  bool hasAttribute(const std::string& attr) const;

  const SQLTypeInfo& getAttrSQLTypeInfo(const std::string& attr) const;
  bool isDecimalAttr(const std::string& attr) const;
  uint64_t getDecimalExp(const std::string& attr) const;

  bool isKnownAlias(const std::string& alias) const;
  const AliasInfo& getAliasInfo(const std::string& alias) const;

  std::vector<std::string> getAllAttrNames() const;
  std::vector<AliasInfo> getAllAttrInfo() const;

  bool operator==(const QueryDataLayout& layout) const;
  bool operator!=(const QueryDataLayout& layout) const { return !operator==(layout); }

  ProjectionType getSpatialProjectionState() const { return _projectedState; }
  bool hasSpatialProjection() const {
    return _projectedState != ProjectionType::UNDEFINED;
  }
  void setSpatialProjection(ProjectionType projectionType) {
    _projectedState = projectionType;
  }

  // query_sql_type_to_render_type is a utility function for
  // converting SQLTypeInfo objects to GLBufferAttrTypes for rendering.
  // This function should be specifically used by all data coming from via
  // a query result set. Data in a result set (or data from in-situ data)
  // is currently always placed into 64-bit chunks, so this function handles
  // that conversion.
  // So, bool -> int64, int -> int64, dict-encoded str -> int64, float->double, etc.
  static ::Rendering::GL::Resources::GLBufferAttrType query_sql_type_to_render_type(
      const std::string& attr,
      const SQLTypeInfo& ti);

  // this utility conversion function does a default 1-to-1 conversion from SQLTypeInfo
  // to GLBufferAttrType
  // So, bool->bool, int->int, bigint->int64, float->float, etc.
  static ::Rendering::GL::Resources::GLBufferAttrType sql_type_to_render_type(
      const std::string& attr,
      const SQLTypeInfo& ti);
  static SQLTypeInfo render_type_to_sql_type(
      const ::Rendering::GL::Resources::GLBufferAttrType gltype);

  // utility function to get the table and column id from an analyzer expr. One way these
  // ids are potentially used is for string id lookups if the column is a dict-encoded str
  // column
  static std::pair<int, int> get_tableid_colid_from_target_expr(
      const Analyzer::Expr* expr);

 private:
  typedef boost::multi_index_container<
      AliasInfo,
      boost::multi_index::indexed_by<
          boost::multi_index::random_access<>,

          // hashed on alias
          boost::multi_index::hashed_unique<
              boost::multi_index::tag<AliasInfo::AliasInfoByAliasTag>,
              boost::multi_index::
                  member<AliasInfo, const std::string, &AliasInfo::attrAlias>>>>
      AliasInfoMap;

  typedef AliasInfoMap::index<AliasInfo::AliasInfoByAliasTag>::type AliasInfoMap_by_alias;

  static const std::string dummyPrefix;
  ::Rendering::GL::Resources::GLBufferLayoutShPtr _convertedLayout;
  ProjectionType _projectedState = ProjectionType::UNDEFINED;

  // TODO(croot): add size_t numKeys --- each row can have
  // multiple keys. This value would indicate how many.
  // We can default it to use one, and the invalid key
  // would only match against the very first key. None of the
  // others would concern me.
  size_t numKeys;

  AliasInfoMap _aliasInfoMap;

  LayoutType layoutType;
  TypeConversionFunc convfunc;
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_QUERYDATALAYOUT_H_
