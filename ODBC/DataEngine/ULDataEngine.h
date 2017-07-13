// =================================================================================================
///  @file ULDataEngine.h
///
///  Definition of the Class ULDataEngine
///
///  Copyright (C) 2005-2014 Simba Technologies Incorporated.
// =================================================================================================

#ifndef _SIMBA_ULTRALIGHT_ULDATAENGINE_H_
#define _SIMBA_ULTRALIGHT_ULDATAENGINE_H_

#include "UltraLight.h"
#include "DSIDataEngine.h"

namespace Simba
{
namespace DSI
{
    class IStatement;
}
namespace UltraLight
{
    class ULQueryExecutor;
}
}

namespace Simba
{
namespace UltraLight
{
    /// @brief UltraLight DataEngine implementation class.
    class ULDataEngine : public Simba::DSI::DSIDataEngine
    {
    // Public ======================================================================================
    public:
        /// @brief Constructor.
        /// 
        /// @param in_statement             The parent statement. (NOT OWN)
        ULDataEngine(Simba::DSI::IStatement* in_statement);

        /// @brief Destructor.
        virtual ~ULDataEngine();

        /// @brief Makes a new metadata source that contains raw metadata.  
        /// 
        /// A map of column tags to literal string restrictions will be passed into the metadata 
        /// source, which enables the metadata source cut down on the size or the raw table.
        ///
        /// If SDK metadata filtering is enabled (via the DSI_FILTER_METADATA_SOURCE driver
        /// property), then the passed in restrictions are only a suggestion for the metadata
        /// source, in order to allow it to restrict what it returns before SDK filtering is
        /// performed.
        /// 
        /// Note that wildcard restrictions will _not_ be passed down when SDK metadata filtering is
        /// enabled as they require more involved filtering. If wildcard filters can be handled by 
        /// the data source, they can be passed down by setting the IDriver property 
        /// DSI_FILTER_METADATA_SOURCE to DSI_FMS_FALSE, in which case the SDK will do no filtering 
        /// of the results and pass all the restrictions. When this is done, your DSII will be 
        /// responsible for correctly  filtering and returning the results.
        /// 
        /// @param in_metadataTableID       Identifier to create the appropriate metadata table
        /// @param in_restrictions          Restrictions that may be applied to the metadata table.
        ///                                 Some restrictions may not be passed to the DSII if there
        ///                                 are wildcards. The wildcards are '_' for a single 
        ///                                 character and '%' for multiple characters. These are not
        ///                                 passed down to avoid problems with filtering the 
        ///                                 wildcards literally, and are instead handled by the SDK.
        ///                                 Note that if you wish to have full filtering, please
        ///                                 refer to DSI_FILTER_METADATA_SOURCE.
        /// @param in_escapeChar            Escape character used in filtering.
        /// @param in_identifierQuoteChar   Quote identifier, which is the quotation mark that this 
        ///                                 filter recognizes.
        /// @param in_filterAsIdentifier    Indicates if string filters are treated as identifiers.
        ///                                 If in_filterAsIdentifier is true, string filters are 
        ///                                 treated as identifiers.  Otherwise, filters are not
        ///                                 treated as identifiers.
        ///
        /// @return New metadata source that contains raw metadata, or NULL if not supported. (OWN)
        Simba::DSI::DSIMetadataSource* MakeNewMetadataTable(
            Simba::DSI::DSIMetadataTableID in_metadataTableID, 
            Simba::DSI::DSIMetadataRestrictions& in_restrictions,
            const simba_wstring& in_escapeChar, 
            const simba_wstring& in_identifierQuoteChar, 
            bool in_filterAsIdentifier);

        /// @brief Prepares the given SQL-string for execution and returns on object representing
        /// the prepared query.
        ///
        /// An IQueryExecutor is returned, which will be used to handle query execution. The 
        /// provided SQL-string will already have been converted to the underlying datasource's 
        /// native syntax if the IDriver property DSI_DRIVER_NATIVE_SQL_BEFORE_PREPARE is set to
        /// DSI_PROP_TRUE (DSI_PROP_FALSE is the default), otherwise this function will need to
        /// convert to the native syntax.
        /// 
        /// The new IQueryExecutor will contain an IResults* upon construction, which itself 
        /// contains one or more IResult* objects, describing the results of the query. After 
        /// prepare, but before execution, these IResult objects should be able to describe the 
        /// columns in the result, although the metadata may not be accurate until after execution.
        ///
        /// Otherwise, an appropriate exception may be thrown indicating an error with the query.
        /// 
        /// @param in_sqlQuery              The SQL string to prepare.
        ///
        /// @return A new IQueryExecutor that is used to handle query execution. (OWN)
        Simba::DSI::IQueryExecutor* Prepare(const simba_wstring& in_sqlQuery);
    };
}
}
#endif
