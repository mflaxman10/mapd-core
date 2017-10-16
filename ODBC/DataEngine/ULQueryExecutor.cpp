// =================================================================================================
///  @file ULQueryExecutor.cpp
///
///  Implementation of the Class ULQueryExecutor
///
///  Copyright (C) 2005-2013 Simba Technologies Incorporated.
// =================================================================================================

#include <boost/regex.hpp>
#include "gen-cpp/MapD.h"

#include "ULConnection.h"
#include "ULQueryExecutor.h"
#include "BadDefaultParamException.h"
#include "DSIResults.h"
#include "DSISimpleRowCountResult.h"
#include "IColumn.h"
#include "ILogger.h"
#include "IParameterManager.h"
#include "IParameterSet.h"
#include "IParameterSetIter.h"
#include "IParameterSetStatusSet.h"
#include "IParameterSource.h"
#include "SqlData.h"
#include "ULResultSet.h"

using namespace Simba::UltraLight;
using namespace Simba::DSI;
using namespace ::apache::thrift;
using namespace ::apache::thrift::protocol;
using namespace ::apache::thrift::transport;

std::string trim(const std::string& str)
{
	size_t first = str.find_first_not_of(' ');
	if (std::string::npos == first)
	{
		return str;
	}
	size_t last = str.find_last_not_of(' ');
	return str.substr(first, (last - first + 1));
}

// Public ==========================================================================================
////////////////////////////////////////////////////////////////////////////////////////////////////
ULQueryExecutor::ULQueryExecutor(
    ILogger* in_log, 
    bool in_isSelect,
    bool in_isParameterized, boost::shared_ptr<MapDClient>client, const TSessionId sessionId, std::string query,
	    simba_int32 maxRows ) :
        m_log(in_log),
        m_isParameterized(in_isParameterized),
        m_results(new DSIResults())
{
	using namespace std;
	using namespace boost;

	typedef struct
	{
		string odbcEx;
		string sql;
	} TC;
	TC tc[] =
	{
		", *SQL_BIT", " AS INTEGER",
		", *SQL_SMALLINT", " AS SMALLINT",
		", *SQL_INTEGER", " AS INTEGER",
		", *SQL_BIGINT", " AS BIGINT",
		", *SQL_NUMERIC", " AS DECIMAL",
		", *SQL_DECIMAL", " AS DECIMAL",
		", *SQL_FLOAT", " AS FLOAT",
		", *SQL_REAL", " AS REAL",
		", *SQL_DOUBLE", " AS DOUBLE",
		", *SQL_CHAR", " AS VARCHAR(32767)",
		", *SQL_VARCHAR", " AS VARCHAR(32767)",
		", *SQL_TIMESTAMP", " AS TIMESTAMP",
		", *SQL_DATE", " AS DATE",
		", *SQL_TIME", " AS TIME"
	};
	size_t tc_size = sizeof(tc) / sizeof(tc[0]);
	TC ec[] =
	{
		"fn +YEAR *\\(", "extract (year from ",
		"fn +MONTH *\\(", "extract (month from ",
		"fn +DAY *\\(", "extract (day from ",
		"fn +DAYOFMONTH *\\(", "extract (day from ",
		"fn +HOUR *\\(", "extract (hour from ",
		"fn +MINUTE *\\(", "extract (minute from ",
		"fn +SECOND *\\(", "extract (second from ",
		"fn +QUARTER *\\(", "extract (quarter from ",
		"fn +DOW *\\(*", "extract (dow+1 from ",
		"fn +DAYOFWEEK *\\(*", "extract (dow+1 from ",
		"fn +ISODOW *\\(*", "extract (isdow from ", 
		"fn +DOY *\\(*", "extract (doy from ",
		"fn +DAYOFYEAR *\\(*", "extract (doy from ",
		"fn +QUARTERDAY *\\(*", "extract (quarterday from ",
		"fn +EPOCH *\\(*", "extract (epoch from ",
		"fn +WEEK *\\(*", "extract (week from "
	};
	size_t ec_size = sizeof(ec) / sizeof(ec[0]);
	 
	boost::regex semiColonEx("(;$)");
	boost::regex dateEx("(\\{ *d *'\\d{4}-\\d{2}-\\d{2}' *\\})");
	boost::regex timeEx("(\\{ *t *'\\d{2}:\\d{2}:\\d{2}' *\\})");
	boost::regex timestampEx("(\\{ *ts *'\\d{4}-\\d{2}-\\d{2} +\\d{2}:\\d{2}:\\d{2}.?\\d{0,}' *\\})");
	boost::regex convertEx("(\\{ *fn +CONVERT *\\( *(\\d{1,}|'\\w{1,}'|\\w{1,}|\\w{1,}\\.\\w{1,}) *\\, *\\w{1,} *\\) *\\})");
	boost::regex extractEx("(\\{ *fn +(YEAR|MONTH|DAY|DAYOFMONTH|HOUR|MINUTE|SECOND|QUARTER|DOW|DAYOFWEEK|ISDOW|DOY|DAYOFYEAR|QUARTERDAY|EPOCH|WEEK) *\\()");

	boost::regex datePrefixEx("(\\{ *d *')");
	boost::regex timePrefixEx("(\\{ *t *')");
	boost::regex timestampPrefixEx("(\\{ *ts *')");
	boost::regex nowEx("(\\{ *fn +(CURDATE|CURRENT_DATE|CURRENT_TIMESTAMP|CURRENT_TIME))");
	boost::regex convertPrefixEx("(\\{ *fn +CONVERT *\\( *)");
	boost::regex bracketEx("((\\{|\\}))");
	boost::regex doubleQuoteEx("(\")");
	boost::regex endLineEx("($)");
	boost::regex defaultEx("(\\{ *fn +)");
	boost::regex partEx("([a-zA-Z0-9+-_]{1,} *\\.)");
	boost::regex mapdEx("(mapd\\.mapd)");

	ENTRANCE_LOG(m_log, "MapD::MapDDriver", "ULQueryExecutor", "ULQueryExecutor");

	query = trim(query);

	//  Add missing semicolons at the end of the query.
	//if (!regex_search(query, semiColonEx))
	//	query = query + ";";

	// Remove any double quotes from the query.
	query = regex_replace(query, doubleQuoteEx, "");

	if (regex_search(query, dateEx))
		query = regex_replace(query, datePrefixEx, "'");
	if (regex_search(query, timeEx))
		query = regex_replace(query, timePrefixEx, "'");
	if (regex_search(query, timestampEx))
	    query = regex_replace(query, timestampPrefixEx, "'");

	if (regex_search(query, convertEx))
	{
		query = regex_replace(query, convertPrefixEx, "cast ( ");
		for (int i = 0; i < tc_size; i++)
			query = regex_replace(query, regex(tc[i].odbcEx), tc[i].sql);
	}
	if (regex_search(query, extractEx))
	{
		for (int i = 0; i < ec_size; i++)
			query = regex_replace(query, regex(ec[i].odbcEx), ec[i].sql);
	}

	query = boost::regex_replace(query, nowEx, "now\\(\\)");

	// If no matches so far, and there is a "{ fn " in the query, punt.
	// Take out the "{ fn " and hope for the best.  This all you need to
	// do for many function scalars.
	query = boost::regex_replace(query, defaultEx, "");
	
	//  Finally, remove all curly brackets from the query.
	query = regex_replace(query, bracketEx, "");

	DEBUG_ENTRANCE_LOG(m_log, "MapD::MapDDriver", "ULQueryExecutor", ("converted query: " + query).c_str());

	TQueryResult result;
	std::string nonce;

	try
	{
		client->sql_execute(result, sessionId, query, false, nonce, maxRows, -1);
	}
	catch (TMapDException& e)
	{
		ULTHROW1(DIAG_GENERAL_ERROR, L"MDMapDException", e.error_msg);
	}
	catch (TException& te)
	{
		ULTHROW1(DIAG_GENERAL_ERROR, L"MDThriftException", te.what());
	}

    // Create the results. This is necessary even though no execution has happened as ODBC allows
    // metadata to be returned at prepare time. If your data source cannot return metadata before
    // execution, simply create an empty result set with no columns at prepare time, and then create
    // the proper columns at execution time. Note that some applications may have problems with the
    // lack of metadata, however ODBC states that applications should not rely on metadata at 
    // prepare. You should test to determine if any key applications have problems if you cannot
    // return metadata until execution.

    if (in_isSelect)
    {
		m_results->AddResult(new ULResultSet(in_log, TRowSet(result.row_set)));
    }
    else
    {
        // DDL statements typically return -1 (ROW_COUNT_UNKNOWN), while DML statements return the
        // number of rows affected by the DML statement.
        m_results->AddResult(new DSISimpleRowCountResult(12));
    }
}

////////////////////////////////////////////////////////////////////////////////////////////////////
ULQueryExecutor::~ULQueryExecutor()
{
    ; // Do nothing.
}

////////////////////////////////////////////////////////////////////////////////////////////////////
void ULQueryExecutor::CancelExecute()
{
    ENTRANCE_LOG(m_log, "MapD::MapDDriver", "ULQueryExecutor", "CancelExecute");

    // It's not possible to cancel execution in the UltraLight driver, as there is no actual
    // 'execution', everything is already hardcoded within the driver. Note that if you do implement
    // cancellation, the canceled thread (the one doing the work, not the one that enters this 
    // function) should throw an OperationCanceledException to properly indicate that the operation
    // was canceled.
}

////////////////////////////////////////////////////////////////////////////////////////////////////
void ULQueryExecutor::ClearCancel()
{
    ENTRANCE_LOG(m_log, "MapD::MapDDriver", "ULQueryExecutor", "ClearCancel");
}

////////////////////////////////////////////////////////////////////////////////////////////////////
void ULQueryExecutor::PopulateParameters(IParameterManager* in_parameterManager)
{
    ENTRANCE_LOG(m_log, "MapD::MapDDriver", "ULQueryExecutor", "PopulateParameters");

#pragma message (__FILE__ "(" MACRO_TO_STRING(__LINE__) ") : TODO #11: Provide parameter information.")
    // If your statement contains parameters, this is where you will register them with SimbaODBC.
    // The code below provides examples for registering input-only, input-output and output-only
    // parameters. Parameter metadata information will have to be defined in terms of SQL data types.

    if (m_isParameterized)
    {
        // Register an input-only parameter.
        IParameterSource* paramSource = in_parameterManager->RegisterParameter(1);
        paramSource->SetSQLType(SQL_VARCHAR);
        paramSource->SetParameterType(DSI_PARAM_INPUT);
        paramSource->SetLength(100);

        // Register an input-output parameter.
        paramSource = in_parameterManager->RegisterParameter(2);
        paramSource->SetSQLType(SQL_VARCHAR);
        paramSource->SetParameterType(DSI_PARAM_INPUT_OUTPUT);
        paramSource->SetLength(100);

        // Register an output-only parameter.
        paramSource = in_parameterManager->RegisterParameter(3);
        paramSource->SetSQLType(SQL_VARCHAR);
        paramSource->SetParameterType(DSI_PARAM_OUTPUT);
        paramSource->SetLength(100);
    }
}

////////////////////////////////////////////////////////////////////////////////////////////////////
void ULQueryExecutor::PushParamData(
    simba_unsigned_native in_paramSet,
    IParameterSource* in_paramSrc)
{
    ENTRANCE_LOG(m_log, "MapD::MapDDriver", "ULQueryExecutor", "PushParamData");

    if (in_paramSrc->IsInputDefaultValue())
    {
        // Don't allow default values for parameters in this example. Your data source may allow
        // default values for things like stored procedures.
        throw BadDefaultParamException(
            L"DefaultParamNotAllowed", 
            in_paramSet, 
            in_paramSrc->GetParameterNumber());
    }

    // This is where pushed parameter data would be cached, to be used during execution.
}

////////////////////////////////////////////////////////////////////////////////////////////////////
void ULQueryExecutor::FinalizePushedParamData()
{
    ENTRANCE_LOG(m_log, "MapD::MapDDriver", "ULQueryExecutor", "FinalizePushedParamData");
}

////////////////////////////////////////////////////////////////////////////////////////////////////
bool ULQueryExecutor::IsBulkExecuteSupported(
    simba_unsigned_native /*in_numberParameterSets*/,
    const std::vector<IBulkParameterProcessor*>& /*in_processors*/)
{
    return false;
}

////////////////////////////////////////////////////////////////////////////////////////////////////
void ULQueryExecutor::Execute(
    IWarningListener* in_warningListener, 
    IParameterSetIter* in_inputParamSetIter,
    IParameterSetIter* in_outputParamSetIter,
    IParameterSetStatusSet* in_paramSetStatusSet)
{
    ENTRANCE_LOG(m_log, "MapD::MapDDriver", "ULQueryExecutor", "Execute");

    // The in_inputParamSetIter and in_outputParamSetIter arguments provides access to the 
    // parameters that were bound using non-DATA_AT_EXEC version of SQLBindParameter.
    // Statement execution is usually a 3 step process:
    //      1. Serialize all input parameters into a form that can be consumed by the data source.
    //         If your data source does not support parameter streaming for DATA_AT_EXEC parameters,
    //         then you will need to re-assemble them from your parameter cache.
    //         See PushParamData.
    //      2. Send the Execute() message.
    //      3. Retrieve all output parameters from the server and update the in_outputParamSetIter
    //         with their contents.
    //
    // Note that this is simply a suggestion on how execution happens, actual execution steps will
    // depend on your data source.

    // Reset the result to point to before the first entry.
    m_results->Reset();

    if (m_isParameterized)
    {
        // The below showcases how to use parameters that have been set for the query. The value of
        // the input parameter is placed into the output parameter, unless it's default in which
        // case the value of "hello world" is used. The input/output parameter output value is set
        // to be twice what the input value is.
        IParameterSet* inputParamSet = in_inputParamSetIter->GetParameterSet();
        IParamSourceVector inputParamSources; 
        inputParamSet->GetParamSources(inputParamSources);

        IParameterSet* outputParamSet = in_outputParamSetIter->GetParameterSet();
        IParamSourceVector outputParamSources;
        outputParamSet->GetParamSources(outputParamSources);

        // We assume there's the same number of input and output parameter sets.
        while (in_inputParamSetIter->Next())
        {
            // Iterate output.
            in_outputParamSetIter->Next();

            // Place the input of the input parameter into the output of the output parameter.
            IParameterSource* inputSrc = inputParamSources.at(0);
            IParameterSource* outputSrc = outputParamSources.at(1);

            SqlData* outData = outputSrc->GetSqlDataForOutput();

            if (inputSrc->IsNull())
            {
                // Null input -> Null output
                outData->SetNull(true);
            }
            else if (inputSrc->IsInputDefaultValue())
            {
                // Default input -> "hello world"
                const simba_string defaultValue("Hello World");

                outData->SetNull(false);
                outData->SetLength(static_cast<simba_uint32> (defaultValue.length()));
                memcpy(outData->GetBuffer(), defaultValue.c_str(), defaultValue.length());
            }
            else
            {
                // Otherwise, just put the value of the input into the output.
                simba_uint32 dataLength = 0;
                const simba_char* data = 
                    reinterpret_cast<const simba_char*>(inputSrc->GetInputData(dataLength));

                outData->SetNull(false);
                outData->SetLength(dataLength);
                memcpy(outData->GetBuffer(), data, dataLength);
            }

            // For the input/output parameter, append twice its current value. Note that the 
            // input/output parameter actually appears in both the inputParamSources and the
            // outputParamSources, so inputSrc and outputSrc actually refer to the same thing here.
            inputSrc = inputParamSources.at(1);
            outputSrc = outputParamSources.at(0);

            outData = outputSrc->GetSqlDataForOutput();
            outData->SetNull(inputSrc->IsNull());

            if (!inputSrc->IsNull())
            {
                // If the input/output parameter is not NULL, then take the value and concatenate
                // it to itself, so 'hello' would become 'hellohello'.
                simba_uint32 dataLength = 0;
                const simba_char* data = 
                    reinterpret_cast<const simba_char*>(inputSrc->GetInputData(dataLength));

                outData->SetLength(dataLength * 2);
                memcpy(outData->GetBuffer(), data, dataLength);
                memcpy(
                    reinterpret_cast<simba_char*> (outData->GetBuffer()) + dataLength, 
                    data, 
                    dataLength);
            }

            // Indicate that this parameter set was successful. Depending on the driver and 
            // datasource, if there are multiple parameter sets and there is an error in one set,
            // the driver may continue to process other sets or stop, and each set should be marked
            // as successful or not. Throwing an exception automatically marks subsequent sets as
            // not successful.
            in_paramSetStatusSet->SetStatus(
                in_inputParamSetIter->GetParameterSetIndex(),
                DSI_PARAMSET_SUCCESS);
        }

        // Push final output data.
        in_outputParamSetIter->Next();
    }

    // No action needs to be taken here since the results are static and encapsulated in
    // ULResultSet and DSISimpleRowCountResult.
}

////////////////////////////////////////////////////////////////////////////////////////////////////
void ULQueryExecutor::ExecuteBulk(
    IWarningListener& /*in_warningListener*/,
    const std::vector<IBulkParameterProcessor*>& /*in_inputProcessors*/,
    Simba::DSI::IParameterSetIter& /*in_outputParamSetIter*/,
    Simba::DSI::IParameterSetStatusSet& /*in_paramSetStatusSet*/)
{
    DSITHROW_INVALID_OPR("ExecuteBulk");
}

////////////////////////////////////////////////////////////////////////////////////////////////////
Simba::DSI::IResults* ULQueryExecutor::GetResults()
{
    ENTRANCE_LOG(m_log, "MapD::MapDDriver", "ULQueryExecutor", "GetResults");

    // Note that GetResults() will be called BEFORE execution to retrieve metadata. If your data 
    // source cannot return metadata before execution, simply create an empty result set with no 
    // columns at prepare time, and then create the proper columns at execution time. Note that some
    // applications may have problems with the lack of metadata, however ODBC states that 
    // applications should not rely on metadata at prepare. You should test to determine if any key 
    // applications have problems if you cannot return metadata until execution.
    return m_results.Get();
}

////////////////////////////////////////////////////////////////////////////////////////////////////
simba_uint16 ULQueryExecutor::GetNumParams()
{
    ENTRANCE_LOG(m_log, "MapD::MapDDriver", "ULQueryExecutor", "GetNumParams");
    if (m_isParameterized)
    {
        // Note that there are 3 hardcoded parameters, your back-end should be able to determine the
        // number of parameters dynamically.
        return 3;
    }

    return 0;
}
