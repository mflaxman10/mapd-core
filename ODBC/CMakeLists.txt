cmake_minimum_required(VERSION 3.6)

IF (WIN32)
find_path(SIMBA_LINK_DIR
  NAMES SimbaDSI.lib
  HINTS "$ENV{SIMBAENGINE_DIR}"
  PATH_SUFFIXES lib/Windows_vs2015/debug64mt
  NO_DEFAULT_PATH)

find_path(BOOST_LINK_DIR
  NAMES boost_regex-vc140-mt-gd-1_63.lib
  HINTS "$ENV{BOOST_ROOT}"
  PATH_SUFFIXES stage/lib
  NO_DEFAULT_PATH)

set (CMAKE_SOURCE_DIR C:/Users/Ralphl~1/Documents/Github/odbc_development/mapd-core-internal/ODBC)

set(odbc_source_files
    ${CMAKE_SOURCE_DIR}/../gen-cpp/MapD.cpp 
    ${CMAKE_SOURCE_DIR}/../gen-cpp/mapd_constants.cpp 
    ${CMAKE_SOURCE_DIR}/../gen-cpp/mapd_types.cpp 
    ${CMAKE_SOURCE_DIR}/../gen-cpp/completion_hints_types.cpp
    ${CMAKE_SOURCE_DIR}/Core/ULConnection.cpp 
    ${CMAKE_SOURCE_DIR}/Core/ULConnectionDialog.cpp 
    ${CMAKE_SOURCE_DIR}/Core/ULDriver.cpp 
    ${CMAKE_SOURCE_DIR}/Core/ULEnvironment.cpp 
    ${CMAKE_SOURCE_DIR}/Core/ULStatement.cpp 
    ${CMAKE_SOURCE_DIR}/Core/MapDPersistentClient.cpp
    ${CMAKE_SOURCE_DIR}/DataEngine/metadata/ULCatalogOnlyMetadataSource.cpp 
    ${CMAKE_SOURCE_DIR}/DataEngine/metadata/ULColumnsMetadataSource.cpp 
    ${CMAKE_SOURCE_DIR}/DataEngine/metadata/ULSchemaOnlyMetadataSource.cpp 
    ${CMAKE_SOURCE_DIR}/DataEngine/metadata/ULTablesMetadataSource.cpp 
    ${CMAKE_SOURCE_DIR}/DataEngine/metadata/ULTablePrivMetadataSource.cpp 
    ${CMAKE_SOURCE_DIR}/DataEngine/metadata/ULTypeInfoMetadataSource.cpp 
    ${CMAKE_SOURCE_DIR}/DataEngine/ULDataEngine.cpp 
    ${CMAKE_SOURCE_DIR}/DataEngine/ULQueryExecutor.cpp 
    ${CMAKE_SOURCE_DIR}/DataEngine/ULResultSet.cpp 
    ${CMAKE_SOURCE_DIR}/Main_Windows.cpp 
    ${CMAKE_SOURCE_DIR}/Setup/ConfigDSN.cpp 
    ${CMAKE_SOURCE_DIR}/Setup/ULBaseDialog.cpp 
    ${CMAKE_SOURCE_DIR}/Setup/ULDSNConfiguration.cpp 
    ${CMAKE_SOURCE_DIR}/Setup/ULLoggingDialog.cpp 
    ${CMAKE_SOURCE_DIR}/Setup/ULMainDialog.cpp 
    ${CMAKE_SOURCE_DIR}/Setup/ULResourceHelper.cpp 
    ${CMAKE_SOURCE_DIR}/Setup/ULSetupException.cpp 
    ${CMAKE_SOURCE_DIR}/Setup/ULTestResultDialog.cpp 
    )

INCLUDE_DIRECTORIES(  
    $ENV{SIMBAENGINE_DIR}/Include
    $ENV{SIMBAENGINE_DIR}/Include/DSI
    $ENV{SIMBAENGINE_DIR}/Include/DSI/Client
    $ENV{SIMBAENGINE_DIR}/Include/Support
    $ENV{SIMBAENGINE_DIR}/include/Support/Exceptions
    $ENV{SIMBAENGINE_DIR}/include/Support/TypedDataWrapper
    ${SIMBA_INCLUDE_DIR}
    $ENV{BOOST_ROOT} 
    C:/thrift-0.10.0/lib/cpp/src/
    ${CMAKE_SOURCE_DIR}/.. 
    ${CMAKE_SOURCE_DIR} 
    ${CMAKE_SOURCE_DIR}/Common 
    ${CMAKE_SOURCE_DIR}/Core 
    ${CMAKE_SOURCE_DIR}/DataEngine 
    ${CMAKE_SOURCE_DIR}/DataEngine/metadata
    ${CMAKE_SOURCE_DIR}/Resources
    ${CMAKE_SOURCE_DIR}/Setup
)

add_definitions(/D "UNICODE" /D "_UNICODE" /D "_WIN64" /D "_DEBUG" /D "_LIB" /D "SIMBA" /D "NOMINMAX")
add_compile_options(/MP /GS /W4 /wd"4100" /Zc:wchar_t /Zi /Gm- /Od /Zc:inline /fp:strict /errorReport:prompt /WX- /Zc:forScope /RTC1 /GR- /Gd /MTd )

LINK_DIRECTORIES(
${BOOST_LINK_DIR}
${CMAKE_SOURCE_DIR}/debug64mt
c:/thrift-0.10.0/lib/cpp/x64/Debug-mt/
${SIMBA_LINK_DIR}/
) 

add_custom_command( OUTPUT MapDODBC64.res PRE_LINK COMMAND rc /I$ENV{SIMBAENGINE_DIR}/Include /I${CMAKE_SOURCE_DIR}/Resources /D "_UNICODE" /D "UNICODE" /l 0x0409 /nologo /fo"MapDODBC64.res" ${CMAKE_SOURCE_DIR}/Resources/Ultralight.rc)

set_source_files_properties(
    MapDODBC64.res PROPERTIES
    EXTERNAL_OBJECT TRUE  # Identifies this as an object file
    GENERATED TRUE  # Avoids need for file to exist at configure-time
)

add_library(ODBC SHARED ${odbc_source_files} MapDODBC64.res) 

set (CMAKE_SHARED_LINKER_FLAGS "${CMAKE_SHARED_LINKER_FLAGS} /DEF:${CMAKE_SOURCE_DIR}/exports.def /DLL /MANIFEST /DYNAMICBASE:NO /DEBUG /MACHINE:X64 /ERRORREPORT:PROMPT /NOLOGO /TLBID:1")

target_link_libraries(ODBC shell32 odbccp32 SimbaDSI SimbaODBC SimbaSupport User32 libthrift libthriftnb )
ELSE()
find_package(Simba REQUIRED)

set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -fPIC -DSQL_ASYNC_DBC_NOT_CAPABLE=0 -D SQL_ASYNC_DBC_CAPABLE=1 -Dlinux -DSIZEOF_LONG_INT=8")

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
    DataEngine/ULResultSet.cpp
    Main_Unix.cpp)

include_directories(
    ${CMAKE_SOURCE_DIR}/ODBC
    ${CMAKE_SOURCE_DIR}/ODBC/Common
    ${CMAKE_SOURCE_DIR}/ODBC/Core
    ${CMAKE_SOURCE_DIR}/ODBC/DataEngine
    ${CMAKE_SOURCE_DIR}/ODBC/DataEngine/metadata
    ${Simba_INCLUDE_DIRS}
    ${Simba_INCLUDE_DIR}
    ${Simba_THIRDPARTY_INCLUDE_DIR}
    ${Simba_THIRDPARTY_INCLUDE_DIR}/iODBC
    ${Simba_INCLUDE_DIR}/DSI
    ${Simba_INCLUDE_DIR}/DSI/Client
    ${Simba_INCLUDE_DIR}/Support
    ${Simba_INCLUDE_DIR}/Support/Exceptions
    ${Simba_INCLUDE_DIR}/Support/TypedDataWrapper
    ${Simba_INCLUDE_DIR}/SQLEngine
    ${Simba_INCLUDE_DIR}/SQLEngine/AETree
    ${Simba_INCLUDE_DIR}/SQLEngine/DSIExt
    ${Simba_INCLUDE_DIR}/Server
)

add_library(ODBC SHARED ${odbc_source_files})

target_link_libraries(ODBC mapd_thrift "-shared  -Wl,--no-undefined -Wl,--whole-archive $ENV{SIMBAENGINE_DIR}/Lib/Linux_x86_gcc/release64/libSimbaDSI.a  $ENV{SIMBAENGINE_DIR}/Lib/Linux_x86_gcc/release64/libSimbaSupport.a  $ENV{SIMBAENGINE_DIR}/Lib/Linux_x86_gcc/release64/libAEProcessor.a  $ENV{SIMBAENGINE_DIR}/Lib/Linux_x86_gcc/release64/libCore.a  $ENV{SIMBAENGINE_DIR}/Lib/Linux_x86_gcc/release64/libDSIExt.a $ENV{SIMBAENGINE_DIR}/Lib/Linux_x86_gcc/release64/libExecutor.a $ENV{SIMBAENGINE_DIR}/Lib/Linux_x86_gcc/release64/libParser.a  $ENV{SIMBAENGINE_DIR}/Lib/Linux_x86_gcc/release64/libSimbaODBC.a $ENV{SIMBAENGINE_THIRDPARTY_DIR}/icu/53.1.x/Linux_x86_gcc/release64/lib/libsicudata_sb64.a $ENV{SIMBAENGINE_THIRDPARTY_DIR}/icu/53.1.x/Linux_x86_gcc/release64/lib/libsicui18n_sb64.a $ENV{SIMBAENGINE_THIRDPARTY_DIR}/icu/53.1.x/Linux_x86_gcc/release64/lib/libsicuuc_sb64.a -Wl,--no-whole-archive -ldl -lcrypto")
ENDIF(WIN32)
