// =================================================================================================
///  @file ULColumnsMetadataSource.h
///
///  Definition of the class ULColumnsMetadataSource
///
///  Copyright (C) 2005-2014 Simba Technologies Incorporated.
// =================================================================================================

#ifndef _SIMBA_ULTRALIGHT_ULCOLUMNSMETADATASOURCE_H_
#define _SIMBA_ULTRALIGHT_ULCOLUMNSMETADATASOURCE_H_

#include "UltraLight.h"
#include "DSIMetadataSource.h"
#include "DSIMetadataFilter.h"

namespace Simba
{
namespace UltraLight
{
    /// @brief UltraLight sample metadata table for table column metadata.
    ///
    /// This source contains the following output columns as defined by SimbaEngine:
    ///     DSI_CATALOG_NAME_COLUMN_TAG 
    ///     DSI_SCHEMA_NAME_COLUMN_TAG
    ///     DSI_TABLE_NAME_COLUMN_TAG
    ///     DSI_COLUMN_NAME_COLUMN_TAG
    ///     DSI_DATA_TYPE_COLUMN_TAG
    ///     DSI_DATA_TYPE_NAME_COLUMN_TAG
    ///     DSI_COLUMN_SIZE_COLUMN_TAG
    ///     DSI_BUFFER_LENGTH_COLUMN_TAG
    ///     DSI_DECIMAL_DIGITS_COLUMN_TAG
    ///     DSI_NUM_PREC_RADIX_COLUMN_TAG
    ///     DSI_NULLABLE_COLUMN_TAG
    ///     DSI_REMARKS_COLUMN_TAG
    ///     DSI_COLUMN_DEF_COLUMN_TAG
    ///     DSI_SQL_DATA_TYPE_COLUMN_TAG
    ///     DSI_SQL_DATETIME_SUB_COLUMN_TAG
    ///     DSI_CHAR_OCTET_LENGTH_COLUMN_TAG
    ///     DSI_ORDINAL_POSITION_TAG
    ///     DSI_IS_NULLABLE_COLUMN_TAG
    ///     DSI_USER_DATA_TYPE_COLUMN_TAG
    ///
    /// The implementation of Move() must respond to the above mentioned columns.
    class ULColumnsMetadataSource : public Simba::DSI::DSIMetadataSource
    {
    // Public ======================================================================================
    public:
        /// @brief Constructor.
        /// 
        /// @param in_restrictions      Restrictions that may be applied to the metadata table
		ULColumnsMetadataSource(Simba::DSI::DSIMetadataRestrictions& in_restrictions, std::string table,
			boost::shared_ptr<MapDPersistentClient>client, TSessionId sessionId, simba_wstring catalog,
			simba_wstring schema);

        /// @brief Destructor.
        virtual ~ULColumnsMetadataSource();

        /// @brief Repositions the cursor to before the start of the table.
        void CloseCursor();

        /// @brief Fills in in_data with data for the given column in the current row. 
        /// 
        /// The target column is identified by in_columnTag which can be found in 
        /// DSIMetadataColumnIdentifierDefns.h
        ///
        /// @param in_columnTag         Identifier that identifies a column.
        /// @param in_data              Holds a buffer to store the requested data. (NOT OWN)
        /// @param in_offset            Number of bytes in the data to skip before copying into in_data.
        /// @param in_maxSize           Maximum number of bytes of data to return in in_data.
        ///
        /// @return True if there is more data; false otherwise.
        bool GetMetadata(
            Simba::DSI::DSIOutputMetadataColumnTag in_columnTag,
            Simba::Support::SqlData* in_data, 
            simba_signed_native in_offset,
            simba_signed_native in_maxSize);

        /// @brief Traverses the result set, moving on to the next row.
        ///
        /// @param in_direction         Direction to traverse through a result set
        /// @param in_offset            Number of bytes in the data to skip
        /// 
        /// @return True if there are more rows to traverse; false if there are no more rows left.
        bool Move(Simba::DSI::DSIDirection in_direction, simba_signed_native in_offset);

		/// @brief Pass down the metadata filters to give the metadata source implementation a
		/// chance to handle some or all of the filters.
		/// 
		/// NOTE: If a filter can be handled by the metadata source then it should take ownership of
		/// the filter object and remove that filter from the list of filters passed in. If a filter
		/// can not be handled by the metadata source then it must be left in the list so it can be
		/// handled elsewhere. This default implementation does nothing.
		/// 
		/// NOTE: An ODBC Catalog function argument is treated as a filter when the argument is a 
		/// pattern argument (e.g. SchemaName argument of SQLColumns) and the argument string 
		/// contains one or more wildcard characters (e.g. "%" and "_"). Filters will only be passed 
		/// down if DSI_FILTER_METADATA_SOURCE property has been set to DSI_FMS_TRUE. Otherwise the 
		/// argument will be treated as a restriction.
		/// 
		/// @param in_filters               The list of filters passed down.
		virtual void PassdownFilters(std::vector<Simba::DSI::DSIMetadataFilter*>& in_filters);

    // Private =====================================================================================
    private:
		/// @brief struct describing a single table column.
		typedef struct _ColumnInfo
		{
			simba_wstring m_tableCatalog;
			simba_wstring m_tableSchema;
			simba_wstring m_tableName;
			simba_wstring m_columnName;
			simba_int16 m_dataType;
			simba_wstring m_typeName;
			simba_int32 m_columnSize;
			simba_int32 m_bufferLength;
			simba_int16 m_decimalDigits;
			simba_int16 m_nullable;
			simba_wstring m_remarks;
			simba_wstring m_columnDef;
			simba_int32 m_ordinalPosition;
			simba_wstring m_isNullable;
			void Reset()
			{
				m_tableCatalog.Clear();
				m_tableSchema.Clear();
				m_tableName.Clear();
				m_columnName.Clear();
				m_dataType = 0;
				m_typeName.Clear();
				m_columnSize = 0;
				m_bufferLength = 0;
				m_decimalDigits = 0;
				m_nullable = false;
				m_remarks.Clear();
				m_columnDef.Clear();
				m_ordinalPosition = 0;
				m_isNullable.Clear();
			}
		} ColumnInfo;

        /// @brief Initializes the data storage for the table.
        ///
        /// This function is required because UltraLight does not retrieve data from an actual data
        /// source. This function hard-codes data that is to be returned when requested.
        void InitializeData(std::string table, boost::shared_ptr<MapDPersistentClient>client, TSessionId sessionId,
			simba_wstring catalog, simba_wstring schema);

        // Indicates whether Move() has been called yet.
        bool m_hasStartedFetch;

        // The collection of data type information.
        std::vector<ColumnInfo> m_columns;

        // The current row information.
        std::vector<ColumnInfo>::iterator m_rowItr;
    };
}
}

#endif
