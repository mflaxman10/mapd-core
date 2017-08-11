// =================================================================================================
///  @file ULDataEngine.cpp
///
///  Implementation of the Class ULDataEngine
///
///  Copyright (C) 2005-2014 Simba Technologies Incorporated.
// =================================================================================================

#include "gen-cpp/MapD.h"
#include "ULDataEngine.h"
#include "ULStatement.h"
#include "ULConnection.h"
#include "ULEnvironment.h"
#include "ULDriver.h"

#include "DSIEmptyMetadataSource.h"
#include "DSITableTypeOnlyMetadataSource.h"
#include "IStatement.h"
#include "ULCatalogOnlyMetadataSource.h"
#include "ULColumnsMetadataSource.h"
#include "ULQueryExecutor.h"
#include "ULSchemaOnlyMetadataSource.h"
#include "ULTablesMetadataSource.h"
#include "ULTypeInfoMetadataSource.h"

using namespace Simba::UltraLight;
using namespace Simba::DSI;

// Public ==========================================================================================
////////////////////////////////////////////////////////////////////////////////////////////////////
ULDataEngine::ULDataEngine(IStatement* in_statement) : DSIDataEngine(in_statement)
{
    ENTRANCE_LOG(GetLog(), "MapD::MapDDriver", "ULDataEngine", "ULDataEngine");
}

////////////////////////////////////////////////////////////////////////////////////////////////////
ULDataEngine::~ULDataEngine()
{
    ; // Do nothing.
}

////////////////////////////////////////////////////////////////////////////////////////////////////
DSIMetadataSource* ULDataEngine::MakeNewMetadataTable(
    Simba::DSI::DSIMetadataTableID in_metadataTableID, 
    Simba::DSI::DSIMetadataRestrictions& in_restrictions,
    const simba_wstring& in_escapeChar, 
    const simba_wstring& in_identifierQuoteChar, 
    bool in_filterAsIdentifier)
{
    ENTRANCE_LOG(GetLog(), "MapD::MapDDriver", "ULDataEngine", "MakeNewMetadataTable");

    // The metadata sources return the catalog metadata about your data-source. They correspond to
    // the catalog functions for the various APIs, for instance SQLColumns in ODBC would result in
    // an DSI_COLUMNS_METADATA source being created to return the data. At the very least, ODBC 
    // conforming applications will require the following metadata sources:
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
    //      List of the types supported by the data source. This means the actual types that can be
    //      stored in the data source, not necessarily the types that can be returned by the driver.
    //      For instance, a conversion may result in a type being returned that is not stored in the
    //      data source.
    //
    //  In some cases applications may provide values to restrict the metadata sources.
    //  These restrictions are stored within in_restrictions and can be used to restrict
    //  the number of rows that are returned from the metadata source.

    // Columns, Tables, CatalogOnly, SchemaOnly, TableTypeOnly, TypeInfo.
	ULConnection *conn = static_cast<ULConnection *>(m_statement->GetParentConnection());
    switch (in_metadataTableID)
    {
        case DSI_TABLES_METADATA:
        {
            return new ULTablesMetadataSource(in_restrictions, conn->m_client, conn->m_SessionId, conn->m_database,
				conn->m_uid);
        }
		case DSI_CATALOGONLY_METADATA:
        {
            return new ULCatalogOnlyMetadataSource(in_restrictions, conn->m_database);
        }
        /*
		**  MapD does not support schemas, so return an empty data set if only schemas are requested.
	    **
        case DSI_SCHEMAONLY_METADATA:
        {
			return new ULSchemaOnlyMetadataSource(in_restrictions, conn->m_uid);
        }
		*/
        case DSI_TABLETYPEONLY_METADATA:
		{
			return new DSITableTypeOnlyMetadataSource(in_restrictions);
		}
        case DSI_COLUMNS_METADATA:
        {
			std::string tableName;

			DSIMetadataRestrictions::iterator it = in_restrictions.find(DSI_TABLE_NAME_COLUMN_TAG);
			if (it != in_restrictions.end())
				    tableName = it->second.GetAsPlatformString();
				else
					tableName = "";
			
			return new ULColumnsMetadataSource(in_restrictions, tableName, conn->m_client, 
				conn->m_SessionId, conn->m_database, conn->m_uid);
        }

        case DSI_TYPE_INFO_METADATA:
        {
            return new ULTypeInfoMetadataSource(in_restrictions, IsODBCVersion3());
        }

        default:
        {
            return new DSIEmptyMetadataSource(in_restrictions);
        }
    }
}

////////////////////////////////////////////////////////////////////////////////////////////////////
IQueryExecutor* ULDataEngine::Prepare(const simba_wstring& in_sqlQuery)
{
    ENTRANCE_LOG(GetLog(), "MapD::MapDDriver", "ULDataEngine", "Prepare");

	
    // This is the point where you will send the request to your SQL-enabled data source for query
    // preparation.  You will need to provide your own implementation of IQueryExecutor which 
    // should wrap your statement context to the prepared query.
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
    simba_wstring sqlQuery(in_sqlQuery);
    sqlQuery.ToLower();

    // Note that this detection is only for the purposes of stubbing in data, it should not be used
    // in a production driver. Detecting an insert via simply looking for the string "select" or
    // checking for parameters by the presence of a "?" will fail if either of those strings appear
    // in string literals in something like an INSERT or an UPDATE. Your SQL-enabled should parse
    // the query to determine the correct behaviour for your driver.
    bool isSelect = (SIMBA_NPOS != sqlQuery.Find("select"));
    bool isParameterized = (SIMBA_NPOS != sqlQuery.Find("?"));

	ULConnection *conn = static_cast<ULConnection *>(m_statement->GetParentConnection());

	return new ULQueryExecutor(GetLog(), isSelect, isParameterized, conn->m_client, conn->m_SessionId,
		in_sqlQuery.GetAsPlatformString(), conn->m_maxRows);
}
