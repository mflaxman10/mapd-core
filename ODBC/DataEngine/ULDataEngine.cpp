// =================================================================================================
///  @file ULDataEngine.cpp
///
///  Implementation of the Class ULDataEngine
///
///  Copyright (C) 2005-2014 Simba Technologies Incorporated.
// =================================================================================================

#include "ULDataEngine.h"
#include "ILogger.h"
#include "ULConnection.h"
#include "ULDriver.h"
#include "ULEnvironment.h"
#include "ULStatement.h"
#include "gen-cpp/OmniSci.h"

#include "DSIEmptyMetadataSource.h"
#include "DSITableTypeOnlyMetadataSource.h"
#include "IStatement.h"
#include "ULCatalogOnlyMetadataSource.h"
#include "ULColumnsMetadataSource.h"
#include "ULQueryExecutor.h"
#include "ULSchemaOnlyMetadataSource.h"
#include "ULTablePrivMetadataSource.h"
#include "ULTablesMetadataSource.h"
#include "ULTypeInfoMetadataSource.h"

#undef BOOST_HAS_PRAGMA_DETECT_MISMATCH
#include <boost/algorithm/string.hpp>
#include <boost/core/ignore_unused.hpp>
#include <regex>

using namespace Simba::UltraLight;
using namespace Simba::DSI;

// Public
// ==========================================================================================
////////////////////////////////////////////////////////////////////////////////////////////////////
ULDataEngine::ULDataEngine(IStatement* in_statement) : DSIDataEngine(in_statement) {
  ENTRANCE_LOG(GetLog(), "OmniSci::ODBCDriver", "ULDataEngine", "ULDataEngine");
}

////////////////////////////////////////////////////////////////////////////////////////////////////
ULDataEngine::~ULDataEngine() {
  ;  // Do nothing.
}

////////////////////////////////////////////////////////////////////////////////////////////////////
DSIMetadataSource* ULDataEngine::MakeNewMetadataTable(
    Simba::DSI::DSIMetadataTableID in_metadataTableID,
    Simba::DSI::DSIMetadataRestrictions& in_restrictions,
    const simba_wstring& in_escapeChar,
    const simba_wstring& in_identifierQuoteChar,
    bool in_filterAsIdentifier) {
  ENTRANCE_LOG(GetLog(), "OmniSci::ODBCDriver", "ULDataEngine", "MakeNewMetadataTable");
  boost::ignore_unused(in_filterAsIdentifier);
  boost::ignore_unused(in_identifierQuoteChar);
  boost::ignore_unused(in_escapeChar);
  // The metadata sources return the catalog metadata about your data-source. They
  // correspond to the catalog functions for the various APIs, for instance SQLColumns in
  // ODBC would result in an DSI_COLUMNS_METADATA source being created to return the data.
  // At the very least, ODBC conforming applications will require the following metadata
  // sources:
  //
  //  DSI_TABLES_METADATA
  //      List of all tables defined in the data source.
  //
  //  DSI_CATALOGONLY_METADATA
  //      List of all catalogs defined in the data source (If catalogs are supported).
  //
  //  DSI_SCHEMAONLY_METADATA
  //      List of all schemas defined in the data source (If schemas are supported).
  //
  //  DSI_TABLETYPEONLY_METADATA
  //      List of all table types (TABLE,VIEW,SYSTEM) defined within the data source.
  //
  //  DSI_COLUMNS_METADATA
  //      List of all columns defined across all tables in the data source.
  //
  //  DSI_TYPE_INFO_METADATA
  //      List of the types supported by the data source. This means the actual types that
  //      can be stored in the data source, not necessarily the types that can be returned
  //      by the driver. For instance, a conversion may result in a type being returned
  //      that is not stored in the data source.
  //
  //  In some cases applications may provide values to restrict the metadata sources.
  //  These restrictions are stored within in_restrictions and can be used to restrict
  //  the number of rows that are returned from the metadata source.

  // Columns, Tables, CatalogOnly, SchemaOnly, TableTypeOnly, TypeInfo.
  ULConnection* conn = static_cast<ULConnection*>(m_statement->GetParentConnection());
  switch (in_metadataTableID) {
    case DSI_TABLES_METADATA: {
      return new ULTablesMetadataSource(
          in_restrictions, conn->m_client, conn->m_database, conn->m_uid);
    }
    case DSI_CATALOGONLY_METADATA: {
      return new ULCatalogOnlyMetadataSource(in_restrictions, conn->m_database);
    }
    /*
            **  MapD does not support schemas, so return an empty data set if only schemas
    are requested.
        **
    case DSI_SCHEMAONLY_METADATA:
    {
                    return new ULSchemaOnlyMetadataSource(in_restrictions, conn->m_uid);
    }
            */
    case DSI_TABLETYPEONLY_METADATA: {
      return new DSITableTypeOnlyMetadataSource(in_restrictions);
    }
    case DSI_COLUMNS_METADATA: {
      std::string tableName;

      DSIMetadataRestrictions::iterator it =
          in_restrictions.find(DSI_TABLE_NAME_COLUMN_TAG);
      if (it != in_restrictions.end())
        tableName = it->second.GetAsPlatformString();
      else
        tableName = "";

      return new ULColumnsMetadataSource(
          in_restrictions, tableName, conn->m_client, conn->m_database, conn->m_uid);
    }

    case DSI_TYPE_INFO_METADATA: {
      return new ULTypeInfoMetadataSource(in_restrictions, IsODBCVersion3());
    }

    /// DSI_TABLE_PRIVILEGES_METADATA: Table containing metadata for the privileges tables
    ///     defined in the data source.
    ///
    /// The metadata source representing this table will have the following output columns
    ///   defined by SimbaEngine:
    ///
    ///		For ODBC:
    ///			DSI_CATALOG_NAME_COLUMN_TAG
    ///			DSI_SCHEMA_NAME_COLUMN_TAG
    ///			DSI_TABLE_NAME_COLUMN_TAG
    ///			DSI_GRANTOR_COLUMN_TAG
    ///			DSI_GRANTEE_COLUMN_TAG
    ///			DSI_PRIVILEGE_COLUMN_TAG
    ///			DSI_ISGRANTABLE_COLUMN_TAG
    ///
    /// SimbaEngine will call GetMetadata() on the metadata source for each of the above
    ///   column tags, before moving on to retrieving the custom columns defined by the
    ///   DSII.
    ///
    /// SimbaEngine will pass in values for the following as part of the restrictions for
    ///   the metadata source:
    ///
    ///     DSI_CATALOG_NAME_COLUMN_TAG, if it is not a search pattern.
    ///     DSI_SCHEMA_NAME_COLUMN_TAG, if it is not a search pattern.
    ///     DSI_TABLE_NAME_COLUMN_TAG, if it is not a search pattern.
    ///
    ///    The ODBC result set returned by this table must be ordered by:
    ///
    ///     DSI_CATALOG_NAME_COLUMN_TAG
    ///     DSI_SCHEMA_NAME_COLUMN_TAG
    ///     DSI_TABLE_NAME_COLUMN_TAG
    ///     DSI_PRIVILEGE_COLUMN_TAG
    ///     DSI_GRANTEE_COLUMN_TAG
    ///
    case DSI_TABLE_PRIVILEGES_METADATA: {
      std::string catalogName;
      std::string schemaName;
      std::string tableName;

      DSIMetadataRestrictions::iterator it =
          in_restrictions.find(DSI_CATALOG_NAME_COLUMN_TAG);
      if (it != in_restrictions.end())
        catalogName = it->second.GetAsPlatformString();
      else
        catalogName = "";

      it = in_restrictions.find(DSI_SCHEMA_NAME_COLUMN_TAG);
      if (it != in_restrictions.end())
        schemaName = it->second.GetAsPlatformString();
      else
        schemaName = "";

      it = in_restrictions.find(DSI_TABLE_NAME_COLUMN_TAG);
      if (it != in_restrictions.end())
        tableName = it->second.GetAsPlatformString();
      else
        tableName = "";

      return new ULTablePrivMetadataSource(
          in_restrictions, tableName, conn->m_client, catalogName, schemaName);
    }
    default: {
      return new DSIEmptyMetadataSource(in_restrictions);
    }
  }
}

std::string standardize_query(const simba_wstring& in_query) {
  std::string query = simba_wstring(in_query).ToLower().GetAsPlatformString();
  // replace all white space with a single space
  std::regex whiteNoise("\\s+");
  query = std::regex_replace(query, whiteNoise, " ");

  // Remove spaces before brackets so tha query like
  // query 'insert into tb1 (f1, f2, f3) values (v1, v2, v3)
  // becomes 'insert into tb1(f1, f2, f3) values(v1, v2, v3)
  std::regex spaceBeforeBracket(" \\(");
  query = std::regex_replace(query, spaceBeforeBracket, "(");

  // remove the space around commas to make spliting
  // field list or value lists (see above example) easier.
  std::regex spaceAroundComa("( , )|( ,)|(, )");
  query = std::regex_replace(query, spaceAroundComa, ",");
  return query;
}

std::string process_insert_tablename(const std::string& table_name,
                                     std::vector<std::string>& insert_field_lst) {
  // regex to capture the table name if it is followed immediately
  // by '(' as in table_name(field1, field2)
  // std::regex bracketEx("^([^\\(]*)\\(");
  std::regex has_bracketed_field_lst("^([^\\(]*)\\(([^\\)]*)");
  std::smatch matches;
  if (std::regex_search(table_name, matches, has_bracketed_field_lst) &&
      matches.size() == 3) {
    std::string fields = matches[2];
    boost::algorithm::split(insert_field_lst, fields, boost::algorithm::is_any_of(","));
    // once insertTable overwitten matches can't be used.
    return matches[1];
  }
  return table_name;
}
////////////////////////////////////////////////////////////////////////////////////////////////////
IQueryExecutor* ULDataEngine::Prepare(const simba_wstring& in_sqlQuery) {
  ENTRANCE_LOG(GetLog(), "OmniSci::ODBCDriver", "ULDataEngine", "Prepare");

  // This is the point where you will send the request to your SQL-enabled data source for
  // query preparation.  You will need to provide your own implementation of
  // IQueryExecutor which should wrap your statement context to the prepared query.
  //
  // Query preparation is really a 3 part process and is described as follows:
  //      1. Generate and send the request to your data source for query preparation.
  //      2. Handle the response and for each statement in the query retrieve its column
  //         metadata information prior to query execution.  You will need to derive from
  //         DSISimpleResultSet to create your representation of a result set.
  //         See ULResultSet.
  //      3. Create an instance of IQueryExector seeding it with the results of the query.
  //         See ULQueryExecutor.

  // Determine if doing a SELECT or DML/DDL via very, very simple parsing.
  std::string query = standardize_query(in_sqlQuery);

  std::vector<std::string> queryTok;
  boost::algorithm::split(queryTok, query, boost::algorithm::is_any_of(" "));

  ULQueryExecutor::CMD_TYPE command_type = ULQueryExecutor::CMD_TYPE::undefined_type;
  if (queryTok.size() > 1) {
    if (queryTok[0] == "select") {
      command_type = ULQueryExecutor::CMD_TYPE::select_type;
    } else if (queryTok[0] == "insert") {
      command_type = ULQueryExecutor::CMD_TYPE::insert_type;
    }
  }

  std::regex qEx("([^'.*]\\?[^.*'])");
  bool isParameterized = std::regex_search(query, qEx);
  ULConnection* conn = static_cast<ULConnection*>(m_statement->GetParentConnection());

  std::string insert_table =
      (ULQueryExecutor::is_insert(command_type) && queryTok.size() > 2) ? queryTok[2]
                                                                        : "";

  if (ULQueryExecutor::is_insert(command_type)) {
    std::vector<std::string> insert_field_lst;
    insert_table = process_insert_tablename(insert_table, insert_field_lst);
    auto qE = new ULQueryExecutor(GetLog(),
                                  command_type,
                                  isParameterized,
                                  conn->m_client,
                                  in_sqlQuery.GetAsPlatformString(),
                                  conn->m_maxRows);
    qE->add_insert_table_name(insert_table);
    qE->add_insert_fields(insert_field_lst);
    return qE;
  }

  return new ULQueryExecutor(GetLog(),
                             command_type,
                             isParameterized,
                             conn->m_client,
                             in_sqlQuery.GetAsPlatformString(),
                             conn->m_maxRows);
}
