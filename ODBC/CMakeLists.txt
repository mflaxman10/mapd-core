cmake_minimum_required(VERSION 3.7)

find_package(Simba REQUIRED)

add_definitions( -DICU_STATIC=1 -DSQL_ASYNC_DBC_NOT_CAPABLE=0 -DSQL_ASYNC_DBC_CAPABLE=1 -DSIZEOF_LONG_INT=8)

set(odbc_source_files
    Core/ULConnection.cpp
    Core/ULDriver.cpp
    Core/ULEnvironment.cpp
    Core/ULStatement.cpp
    Core/MapDPersistentClient.cpp
    DataEngine/metadata/ULCatalogOnlyMetadataSource.cpp
    DataEngine/metadata/ULColumnsMetadataSource.cpp
    DataEngine/metadata/ULSchemaOnlyMetadataSource.cpp
    DataEngine/metadata/ULTablesMetadataSource.cpp
    DataEngine/metadata/ULTablePrivMetadataSource.cpp 
    DataEngine/metadata/ULTypeInfoMetadataSource.cpp
    DataEngine/ULDataEngine.cpp
    DataEngine/ULQueryExecutor.cpp
    DataEngine/ULResultSet.cpp)

if (MSVC)
	set(SIMBA_WHOLE ${Simba_LIBRARIES})
	list(APPEND odbc_source_files "Main_Windows.cpp")
else()
	set(SIMBA_WHOLE -Wl,--no-undefined -Wl,--whole-archive ${Simba_LIBRARIES} -Wl,--no-whole-archive)
	list(APPEND odbc_source_files "Main_Unix.cpp")
endif()

include_directories(
    . 
    Core
    DataEngine
    DataEngine/metadata
    ${Simba_INCLUDE_DIRS}
)

add_library(ODBC SHARED ${odbc_source_files})
set_property(TARGET ODBC PROPERTY POSITION_INDEPENDENT_CODE ON)
target_link_libraries(ODBC mapd_thrift dl crypto ${SIMBA_WHOLE})

enable_testing()
add_subdirectory(odbc_test)

