cmake_minimum_required(VERSION 3.7)
PROJECT(OmniSciODBC)

if(MSVC)
  # cmake on windows sets CMAKE_BUILD_TYPE to Debug by default
  # To force a dev build set MSVC_CMAKE_BUILD_TYPE
  # If MSVC_CNAKE_BUILD_TPPE isn't set on windows then
  # unset CMAKE_BUILD_TYPE to keep the processing common
  # to linux and windows
  if("${MSVC_CMAKE_BUILD_TYPE}" STREQUAL "Debug")
    set(CMAKE_BUILD_TYPE ${MSVC_CMAKE_BUILD_TYPE})
  else()
    unset(CMAKE_BUILD_TYPE CACHE)
  endif()
endif()

# force `Release` build type if left unspecified
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE "Release" CACHE STRING "Choose the type of build." FORCE)
  set_property(CACHE CMAKE_BUILD_TYPE PROPERTY STRINGS "Debug" "Release" "MinSizeRel" "RelWithDebInfo")
endif()
string(TOLOWER "${CMAKE_BUILD_TYPE}" CMAKE_BUILD_TYPE_LOWER)

# Policy CMP0074 is not set: find_package uses <PackageName>_ROOT variables.
# we use _ROOT variables regularly
#cmake_policy(SET CMP0074 OLD)
# Copied from main product CMakeLists.txt
set(OMNISCI_VERSION_MAJOR "5")
set(OMNISCI_VERSION_MINOR "5")
set(OMNISCI_VERSION_PATCH "0")
if("${CMAKE_BUILD_TYPE_LOWER}" STREQUAL "release")
  set(OMNISCI_VERSION_EXTRA "prod")
else()
  set(OMNISCI_VERSION_EXTRA "debug")
endif()
set(OMNISCI_VERSION_RAW "${OMNISCI_VERSION_MAJOR}.${OMNISCI_VERSION_MINOR}.${OMNISCI_VERSION_PATCH}.${OMNISCI_VERSION_EXTRA}")
set(OMNISCI_VERSION_ODBC_MAJOR "5")
set(OMNISCI_VERSION_ODBC_MINOR "5")
set(OMNISCI_VERSION_ODBC_PATCH "0")
set(OMNISCI_VERSION_ODBC_EXTRA "dev")
set(OMNISCI_VERSION_ODBC_RAW "${OMNISCI_VERSION_ODBC_MAJOR}.${OMNISCI_VERSION_ODBC_MINOR}.${OMNISCI_VERSION_ODBC_PATCH}${OMNISCI_VERSION_ODBC_EXTRA}")
message(STATUS "Building  ${OMNISCI_VERSION_RAW} ${OMNISCI_VERSION_ODBC_RAW}")

set(CMAKE_CXX_STANDARD 14)
if(MSVC)
  add_definitions( -DUNICODE -D_UNICODE -DSIMBA -DNDEBUG -D_LIB -DSIMBA)
  add_compile_options(/W4)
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


list(APPEND CMAKE_MODULE_PATH "${CMAKE_SOURCE_DIR}/../cmake/Modules")
configure_file ("${PROJECT_SOURCE_DIR}/odbcversion.h.in" "${PROJECT_BINARY_DIR}/odbcversion.h")
configure_file ("${PROJECT_SOURCE_DIR}/odbcversion.bat.in" "${PROJECT_BINARY_DIR}/odbcversion.bat")
if(MSVC)
  set(OMNISCI_RC_VERSION_RAW "${OMNISCI_VERSION_MAJOR},${OMNISCI_VERSION_MINOR},${OMNISCI_VERSION_PATCH}")
  configure_file ("${PROJECT_SOURCE_DIR}/OmniSciVersion.rc.in" "${PROJECT_BINARY_DIR}/OmniSciVersion.rc")

  # RELEASE_TYPE used in FindSimba
  # to find the correct libraries to link with
  set(RELEASE_TYPE "${CMAKE_BUILD_TYPE_LOWER}")
  # BITNESS is used in windows Simba find package
  set(BITNESS $ENV{BITNESS})
  set(ODBC_TARGET "OmniSciODBC${BITNESS}")
else()
  set(ODBC_TARGET "OmniSciODBC")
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

if("${Thrift_VERSION}" VERSION_LESS "0.11.0")
  add_definitions("-DHAVE_THRIFT_BOOST_SHAREDPTR")
else()
  add_definitions("-DHAVE_THRIFT_STD_SHAREDPTR")
endif()

add_custom_command(
    DEPENDS ${CMAKE_SOURCE_DIR}/../omnisci.thrift
    DEPENDS ${CMAKE_SOURCE_DIR}/../QueryEngine/serialized_result_set.thrift
    DEPENDS ${CMAKE_SOURCE_DIR}/../QueryEngine/extension_functions.thrift
    OUTPUT
        ${CMAKE_BINARY_DIR}/gen-cpp/OmniSci.cpp
        ${CMAKE_BINARY_DIR}/gen-cpp/OmniSci.h
        ${CMAKE_BINARY_DIR}/gen-cpp/omnisci_constants.cpp
        ${CMAKE_BINARY_DIR}/gen-cpp/omnisci_types.cpp
        ${CMAKE_BINARY_DIR}/gen-cpp/completion_hints_constants.cpp
        ${CMAKE_BINARY_DIR}/gen-cpp/completion_hints_types.cpp
        ${CMAKE_BINARY_DIR}/gen-cpp/serialized_result_set_constants.cpp
        ${CMAKE_BINARY_DIR}/gen-cpp/serialized_result_set_types.cpp
        ${CMAKE_BINARY_DIR}/gen-cpp/common_constants.cpp
        ${CMAKE_BINARY_DIR}/gen-cpp/common_types.cpp
        ${CMAKE_BINARY_DIR}/gen-cpp/extension_functions_types.cpp
    COMMAND ${Thrift_EXECUTABLE}
    ARGS -gen cpp -r -o ${CMAKE_BINARY_DIR} ${CMAKE_SOURCE_DIR}/../omnisci.thrift)
list(APPEND ADDITIONAL_MAKE_CLEAN_FILES ${CMAKE_BINARY_DIR}/gen-cpp/)

add_library(omnisci_thrift
    ${CMAKE_BINARY_DIR}/gen-cpp/OmniSci.cpp
    ${CMAKE_BINARY_DIR}/gen-cpp/OmniSci.h
    ${CMAKE_BINARY_DIR}/gen-cpp/omnisci_constants.cpp
    ${CMAKE_BINARY_DIR}/gen-cpp/omnisci_types.cpp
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
  set(odbc_source_files
      ${odbc_source_files}
      utilities/mgr_x509_store.cpp
      exports.def
      Resources/UltraLight.rc
      ${PROJECT_BINARY_DIR}/OmniSciVersion.rc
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
  # Note the two of the skeletons are the ones that will be packaged.  odbc.ini.test is a test only version
  set(CONFIG_SKELETONS
    ${CMAKE_SOURCE_DIR}/Configuration/odbc.ini.test
    ${CMAKE_SOURCE_DIR}/Configuration/odbcinst.ini.skeleton
    ${CMAKE_SOURCE_DIR}/Configuration/simba.ultralight.ini.skeleton)
  set(CONFIG_FILES
    ${CMAKE_BINARY_DIR}/Config/.odbc.ini
    ${CMAKE_BINARY_DIR}/Config/.odbcinst.ini
    ${CMAKE_BINARY_DIR}/Config/.simba.ultraligh.ini)

  add_custom_command(
    DEPENDS ${CONFIG_SKELETONS}
    OUTPUT ${CONFIG_FILES}
    COMMAND /usr/bin/python
    ARGS ${CMAKE_SOURCE_DIR}/installer/linux_config.py -o ${CMAKE_BINARY_DIR} -i ${CONFIG_SKELETONS})

  add_custom_target(config_target ALL DEPENDS ${CONFIG_FILES})
endif()

link_directories(${Boost_LIBRARY_DIRS})
add_library(${ODBC_TARGET} SHARED ${odbc_source_files})

set_property(TARGET ${ODBC_TARGET} PROPERTY POSITION_INDEPENDENT_CODE ON)
target_link_libraries(${ODBC_TARGET} omnisci_thrift ${SIMBA_WHOLE} ${Boost_LIBRARIES} ${WINDOW_CRYPTO_LIB})
if (MSVC)
  target_link_libraries(${ODBC_TARGET} ${OPENSSL_CRYPTO_LIBRARY} ${OPENSSL_SSL_LIBRARY} ${Thrift_LIBRARIES})
else()
  target_compile_options(${ODBC_TARGET} PRIVATE -fPIC)
  target_link_libraries(${ODBC_TARGET} pthread dl crypto)
endif()

enable_testing()
include_directories(ThirdParty/googletest)
add_definitions("-D_SILENCE_TR1_NAMESPACE_DEPRECATION_WARNING")
add_subdirectory(ThirdParty/googletest)
add_subdirectory(odbc_test)
add_subdirectory(examples)


# Linux packaging
if(UNIX)
  string(TOLOWER "${CMAKE_BUILD_TYPE}" CMAKE_BUILD_TYPE_LOWER)
  if(NOT "${CMAKE_BUILD_TYPE_LOWER}" STREQUAL "debug" AND NOT "${CMAKE_BUILD_TYPE_LOWER}" STREQUAL "relwithdebinfo")
    set(CPACK_STRIP_FILES ON)
  endif()
  find_package(Git)
  execute_process(
    COMMAND ${GIT_EXECUTABLE} rev-parse --short=10 HEAD
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    OUTPUT_VARIABLE MAPD_GIT_HASH
    OUTPUT_STRIP_TRAILING_WHITESPACE
    )

  string(TIMESTAMP MAPD_BUILD_DATE "%Y%m%d")
  set(CPACK_PACKAGE_VERSION "${OMNISCI_VERSION_ODBC_RAW}-${MAPD_BUILD_DATE}-${MAPD_GIT_HASH}")
  set(CPACK_PACKAGE_VENDOR "OmniSci, Inc.")
  set(CPACK_PACKAGE_CONTACT "support@omnisci.com")
  set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "OmniSci ODBC Driver")
  set(EULA_FILE "${CMAKE_SOURCE_DIR}/../EULA-EE.txt")
  set(CPACK_RESOURCE_FILE_LICENSE "${EULA_FILE}")
  install(DIRECTORY DataAccessComponents/ErrorMessages DESTINATION omnisci/odbc)
  install(TARGETS OmniSciODBC DESTINATION omnisci/odbc/lib)
  install(DIRECTORY Configuration DESTINATION omnisci/odbc FILES_MATCHING PATTERN "*.ini.skeleton")
  set(CPACK_PACKAGE_FILE_NAME "${CMAKE_PROJECT_NAME}-${CPACK_PACKAGE_VERSION}-${CMAKE_SYSTEM_NAME}")
  set(CPACK_GENERATOR "TGZ")
  include(CPack)
endif()
