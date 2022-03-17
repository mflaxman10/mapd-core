cmake_minimum_required(VERSION 3.16)

# force `Release` build type if left unspecified
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE "Release" CACHE STRING "Choose the type of build." FORCE)
  set_property(CACHE CMAKE_BUILD_TYPE PROPERTY STRINGS "Debug" "Release" "MinSizeRel" "RelWithDebInfo")
endif()
string(TOLOWER "${CMAKE_BUILD_TYPE}" CMAKE_BUILD_TYPE_LOWER)

# Note the PROJECT cmd sets build type to Debug
# if it hasn't already been set
PROJECT(HEAVYAIODBC)
# Copied from main product CMakeLists.txt
set(VERSION_MAJOR "6")
set(VERSION_MINOR "1")
set(VERSION_PATCH "0")
if("${CMAKE_BUILD_TYPE_LOWER}" STREQUAL "release")
  set(VERSION_EXTRA "prod")
else()
  set(VERSION_EXTRA "debug")
endif()
set(VERSION_RAW "${VERSION_MAJOR}.${VERSION_MINOR}.${VERSION_PATCH}.${VERSION_EXTRA}")
set(VERSION_ODBC_MAJOR "6")
set(VERSION_ODBC_MINOR "1")
set(VERSION_ODBC_PATCH "0")
set(VERSION_ODBC_RAW "${VERSION_ODBC_MAJOR}.${VERSION_ODBC_MINOR}.${VERSION_ODBC_PATCH}${VERSION_EXTRA}")
message(STATUS "Building [${CMAKE_BUILD_TYPE}] ${VERSION_RAW} ${VERSION_ODBC_RAW}")

set(CMAKE_CXX_STANDARD 17)
set(ODBC_TARGET ${CMAKE_PROJECT_NAME})

list(APPEND CMAKE_MODULE_PATH "${CMAKE_SOURCE_DIR}/../cmake/Modules")
configure_file ("${PROJECT_SOURCE_DIR}/odbcversion.h.in" "${PROJECT_BINARY_DIR}/odbcversion.h")
if(CMAKE_SIZEOF_VOID_P EQUAL 8)
  # BITNESS is used in windows Simba find package
  # and doesn't hurt on Linux
  set(BITNESS "64")
else()
  set(BITNESS "32")
endif()

if(MSVC)
  add_compile_definitions("WIN32_LEAN_AND_MEAN")
  set(RC_VERSION_RAW "${VERSION_MAJOR},${VERSION_MINOR},${VERSION_PATCH}")
  configure_file ("${PROJECT_SOURCE_DIR}/ODBCVersion.rc.in" "${PROJECT_BINARY_DIR}//ODBCVersion.rc")

  # RELEASE_TYPE used in FindSimba
  # to find the correct libraries to link with
  set(RELEASE_TYPE "${CMAKE_BUILD_TYPE_LOWER}")
  set(ODBC_TARGET "${ODBC_TARGET}${BITNESS}")
endif()
# RapidJSON
include_directories(../ThirdParty/rapidjson)
add_definitions(-DRAPIDJSON_HAS_STDSTRING)


find_package(Simba REQUIRED)
find_package(OpenSSL REQUIRED)
include_directories(${OPENSSL_INCLUDE_DIR})
if(MSVC)
  add_definitions(-DNOMINMAX)
  file(TO_CMAKE_PATH $ENV{THRIFT_LIB_ROOT} THRIFT_ROOT)
  # A bit cheeky on windows, but FindTHRIFT will use LD_LIBRARY_PATH
  set(ENV{LD_LIBRARY_PATH} ${THRIFT_ROOT}/${RELEASE_TYPE})
  SET(CMAKE_FIND_LIBRARY_PREFIXES "lib")
  find_package(Thrift REQUIRED)
  find_package(Boost REQUIRED)
  SET(CMAKE_FIND_LIBRARY_PREFIXES "")
  find_package(OpenSSL REQUIRED)
else()
  find_package(Boost  COMPONENTS filesystem program_options regex thread system timer REQUIRED)
  find_package(Thrift REQUIRED)
endif()

add_custom_command(
    DEPENDS ${CMAKE_SOURCE_DIR}/../heavy.thrift
    DEPENDS ${CMAKE_SOURCE_DIR}/../QueryEngine/serialized_result_set.thrift
    DEPENDS ${CMAKE_SOURCE_DIR}/../QueryEngine/extension_functions.thrift
    OUTPUT
        ${CMAKE_BINARY_DIR}/gen-cpp/Heavy.cpp
        ${CMAKE_BINARY_DIR}/gen-cpp/Heavy.h
        ${CMAKE_BINARY_DIR}/gen-cpp/heavy_constants.cpp
        ${CMAKE_BINARY_DIR}/gen-cpp/heavy_types.cpp
        ${CMAKE_BINARY_DIR}/gen-cpp/completion_hints_constants.cpp
        ${CMAKE_BINARY_DIR}/gen-cpp/completion_hints_types.cpp
        ${CMAKE_BINARY_DIR}/gen-cpp/serialized_result_set_constants.cpp
        ${CMAKE_BINARY_DIR}/gen-cpp/serialized_result_set_types.cpp
        ${CMAKE_BINARY_DIR}/gen-cpp/common_constants.cpp
        ${CMAKE_BINARY_DIR}/gen-cpp/common_types.cpp
        ${CMAKE_BINARY_DIR}/gen-cpp/extension_functions_types.cpp
    COMMAND ${Thrift_EXECUTABLE}
    ARGS -gen cpp -r -o ${CMAKE_BINARY_DIR} ${CMAKE_SOURCE_DIR}/../heavy.thrift)
list(APPEND ADDITIONAL_MAKE_CLEAN_FILES ${CMAKE_BINARY_DIR}/gen-cpp/)

add_library(omnisci_thrift
    ${CMAKE_BINARY_DIR}/gen-cpp/Heavy.cpp
    ${CMAKE_BINARY_DIR}/gen-cpp/Heavy.h
    ${CMAKE_BINARY_DIR}/gen-cpp/heavy_constants.cpp
    ${CMAKE_BINARY_DIR}/gen-cpp/heavy_types.cpp
    ${CMAKE_BINARY_DIR}/gen-cpp/completion_hints_constants.cpp
    ${CMAKE_BINARY_DIR}/gen-cpp/completion_hints_types.cpp
    ${CMAKE_BINARY_DIR}/gen-cpp/completion_hints_types.cpp
    ${CMAKE_BINARY_DIR}/gen-cpp/serialized_result_set_constants.cpp
    ${CMAKE_BINARY_DIR}/gen-cpp/serialized_result_set_types.cpp
    ${CMAKE_BINARY_DIR}/gen-cpp/common_constants.cpp
    ${CMAKE_BINARY_DIR}/gen-cpp/common_types.cpp
    ${CMAKE_BINARY_DIR}/gen-cpp/extension_functions_types.cpp)
if(UNIX)
  target_compile_options(omnisci_thrift PRIVATE -fPIC)
endif()
target_link_libraries(omnisci_thrift ${Thrift_LIBRARIES})

set(odbc_source_files
    UltraLight.h
    utilities/utilities.cpp
    utilities/utilities.h
    utilities/odbc_to_datum.cpp
    utilities/odbc_to_datum.h
    utilities/sql_pattern_changes.cpp
    utilities/ODBCThriftClient.cpp
    Core/ULConnection.cpp
    Core/ULDriver.cpp
    Core/ULEnvironment.cpp
    Core/ULStatement.cpp
    Core/PersistentClient.cpp
    DataEngine/metadata/ULCatalogOnlyMetadataSource.cpp
    DataEngine/metadata/ULColumnsMetadataSource.cpp
    DataEngine/metadata/ULSchemaOnlyMetadataSource.cpp
    DataEngine/metadata/ULTablesMetadataSource.cpp
    DataEngine/metadata/ULTablePrivMetadataSource.cpp
    DataEngine/metadata/ULTypeInfoMetadataSource.cpp
    DataEngine/ULDataEngine.cpp
    DataEngine/ULQueryExecutor.cpp
    ${CMAKE_SOURCE_DIR}/../Utils/Regexp.cpp
    ${CMAKE_SOURCE_DIR}/../Shared/base64.cpp
    ${CMAKE_SOURCE_DIR}/../ThirdParty/cpp_jwt/ec_processor.cpp
    DataEngine/ULResultSet.cpp)

include_directories(
    ${CMAKE_SOURCE_DIR}
    ${CMAKE_SOURCE_DIR}/..
    ${CMAKE_SOURCE_DIR}/../ThirdParty
    ${CMAKE_BINARY_DIR}
    Resources
    Core
    DataEngine
    DataEngine/metadata
    ${Simba_INCLUDE_DIRS}
    ${PROJECT_BINARY_DIR}
    ${Boost_INCLUDE_DIRS}
    ${Thrift_INCLUDE_DIRS}
)

add_definitions("-DTHRIFT_PACKAGE_VERSION=\"${Thrift_VERSION}\"")
if(MSVC)
  list(APPEND odbc_source_files
      utilities/mgr_x509_store.cpp
      exports.def
      Resources/UltraLight.rc
      ${PROJECT_BINARY_DIR}/ODBCVersion.rc
      Main_Windows.cpp
      Core/ULConnectionDialog.cpp
      Setup/ConfigDSN.cpp
      Setup/ULBaseDialog.cpp
      Setup/ULDSNConfiguration.cpp
      Setup/ULLoggingDialog.cpp
      Setup/ULLoggingDialog.h
      Setup/AdvancedSettingsDialog.cpp
      Setup/AdvancedSettingsDialog.h
      Setup/ULMainDialog.cpp
      Setup/ULResourceHelper.cpp
      Setup/ULSetupException.cpp
      Setup/ULTestResultDialog.cpp)
  include_directories(Setup Resources)
  set(SIMBA_WHOLE ${Simba_LIBRARIES})
  set(CMAKE_RC_FLAGS "/D _UNICODE /D UNICODE /l 0x0409")
  set(WINDOW_CRYPTO_LIB crypt32.lib cryptui.lib)
else()
  list(APPEND odbc_source_files "Main_Unix.cpp")
  set(SIMBA_WHOLE -Wl,--no-undefined -Wl,--whole-archive ${Simba_LIBRARIES} -Wl,--no-whole-archive)
endif()

add_library(${ODBC_TARGET} SHARED ${odbc_source_files})

if(MSVC)
  target_compile_definitions(${ODBC_TARGET} PRIVATE -DUNICODE -D_UNICODE -DSIMBA -DNDEBUG -D_LIB -DSIMBA)
  target_compile_options(${ODBC_TARGET} PRIVATE /W3)
else()
  add_definitions( -DICU_STATIC=1 -DSQL_ASYNC_DBC_NOT_CAPABLE=0 -DSQL_ASYNC_DBC_CAPABLE=1 -DSIZEOF_LONG_INT=8)
  add_compile_options(-Wall -Wextra -Wpedantic)
  set(CMAKE_FIND_LIBRARY_SUFFIXES .lib .a ${CMAKE_FIND_LIBRARY_SUFFIXES})
  set(Boost_USE_STATIC_LIBS ON)
  set(OPENSSL_USE_STATIC_LIBS ON)
  set(Thrift_USE_STATIC_LIBS ON)
  if(${CMAKE_CXX_COMPILER_ID} STREQUAL "GNU")
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -static-libgcc -static-libstdc++")
  endif()
  set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Wall -Wno-unused-local-typedefs -D__GCC_HAVE_SYNC_COMPARE_AND_SWAP_1=1 -D__GCC_HAVE_SYNC_COMPARE_AND_SWAP_2=1 -D__GCC_HAVE_SYNC_COMPARE_AND_SWAP_4=1 -D__GCC_HAVE_SYNC_COMPARE_AND_SWAP_8=1 -D__STDC_LIMIT_MACROS -D__STDC_CONSTANT_MACROS")
endif()

target_link_directories(${ODBC_TARGET} PRIVATE ${Boost_LIBRARY_DIRS})
set_property(TARGET ${ODBC_TARGET} PROPERTY POSITION_INDEPENDENT_CODE ON)
target_link_libraries(${ODBC_TARGET} omnisci_thrift ${SIMBA_WHOLE} ${Boost_LIBRARIES} ${WINDOW_CRYPTO_LIB})
if (MSVC)
  target_link_libraries(${ODBC_TARGET} ${OPENSSL_CRYPTO_LIBRARY} ${OPENSSL_SSL_LIBRARY} ${Thrift_LIBRARIES})
else()
  target_compile_options(${ODBC_TARGET} PRIVATE -fPIC)
  target_link_libraries(${ODBC_TARGET} pthread dl crypto)
endif()

enable_testing()
add_subdirectory(odbc_test)
add_subdirectory(examples)

option(ENABLE_INI_FILES "Create links to generated odbc ini files" ON)
add_subdirectory(Configuration)
add_subdirectory(installer)
