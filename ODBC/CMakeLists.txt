cmake_minimum_required(VERSION 3.7)
# Policy CMP0074 is not set: find_package uses <PackageName>_ROOT variables.
# we use _ROOT variables regularly
#cmake_policy(SET CMP0074 OLD)
# Copied from main product CMakeLists.txt
set(MAPD_VERSION_MAJOR "5")
set(MAPD_VERSION_MINOR "0")
set(MAPD_VERSION_PATCH "0")
set(MAPD_VERSION_EXTRA "prod")

set(MAPD_VERSION_ODBC_MAJOR "3")
set(MAPD_VERSION_ODBC_MINOR "16")
set(MAPD_VERSION_ODBC_PATCH "000")
set(MAPD_VERSION_ODBC_EXTRA "0000")
set(MAPD_VERSION_ODBC_RAW "${MAPD_VERSION_ODBC_MAJOR}.${MAPD_VERSION_ODBC_MINOR}.${MAPD_VERSION_ODBC_PATCH}.${MAPD_VERSION_ODBC_EXTRA}")
set(CMAKE_CXX_STANDARD 14)
if(MSVC)
  add_definitions( -DUNICODE -D_UNICODE -DSIMBA -DNDEBUG -D_LIB -DSIMBA)
  add_compile_options(/W4)
  if("${MAPD_VERSION_EXTRA}" STREQUAL "dev")
    set(CMAKE_BUILD_TYPE "Debug")
    set(RELEASE_TYPE "debug")
  else()
    set(CMAKE_BUILD_TYPE "Release")
    set(RELEASE_TYPE "release")
  endif()
  # BITNESS is used in windows Simba find package 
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
  # RELEASE_TYPE used in FindSimba
  # to find the correct libraries to link with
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
    DEPENDS ${CMAKE_SOURCE_DIR}/../mapd.thrift
    DEPENDS ${CMAKE_SOURCE_DIR}/../QueryEngine/serialized_result_set.thrift
    DEPENDS ${CMAKE_SOURCE_DIR}/../QueryEngine/extension_functions.thrift
    OUTPUT
        ${CMAKE_BINARY_DIR}/gen-cpp/MapD.cpp
        ${CMAKE_BINARY_DIR}/gen-cpp/MapD.h
        ${CMAKE_BINARY_DIR}/gen-cpp/mapd_constants.cpp
        ${CMAKE_BINARY_DIR}/gen-cpp/mapd_types.cpp
        ${CMAKE_BINARY_DIR}/gen-cpp/completion_hints_constants.cpp
        ${CMAKE_BINARY_DIR}/gen-cpp/completion_hints_types.cpp
        ${CMAKE_BINARY_DIR}/gen-cpp/serialized_result_set_constants.cpp
        ${CMAKE_BINARY_DIR}/gen-cpp/serialized_result_set_types.cpp
        ${CMAKE_BINARY_DIR}/gen-cpp/common_constants.cpp
        ${CMAKE_BINARY_DIR}/gen-cpp/common_types.cpp
        ${CMAKE_BINARY_DIR}/gen-cpp/extension_functions_types.cpp
    COMMAND ${Thrift_EXECUTABLE}
    ARGS -gen cpp -r -o ${CMAKE_BINARY_DIR} ${CMAKE_SOURCE_DIR}/../mapd.thrift)
list(APPEND ADDITIONAL_MAKE_CLEAN_FILES ${CMAKE_BINARY_DIR}/gen-cpp/)

add_library(mapd_thrift
    ${CMAKE_BINARY_DIR}/gen-cpp/MapD.cpp
    ${CMAKE_BINARY_DIR}/gen-cpp/MapD.h
    ${CMAKE_BINARY_DIR}/gen-cpp/mapd_constants.cpp
    ${CMAKE_BINARY_DIR}/gen-cpp/mapd_types.cpp
    ${CMAKE_BINARY_DIR}/gen-cpp/completion_hints_constants.cpp
    ${CMAKE_BINARY_DIR}/gen-cpp/completion_hints_types.cpp
    ${CMAKE_BINARY_DIR}/gen-cpp/completion_hints_types.cpp
    ${CMAKE_BINARY_DIR}/gen-cpp/serialized_result_set_constants.cpp
    ${CMAKE_BINARY_DIR}/gen-cpp/serialized_result_set_types.cpp
    ${CMAKE_BINARY_DIR}/gen-cpp/common_constants.cpp
    ${CMAKE_BINARY_DIR}/gen-cpp/common_types.cpp
    ${CMAKE_BINARY_DIR}/gen-cpp/extension_functions_types.cpp)
if(UNIX)
  target_compile_options(mapd_thrift PRIVATE -fPIC)
endif()
target_link_libraries(mapd_thrift ${Thrift_LIBRARIES})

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
    ${CMAKE_SOURCE_DIR}/../Shared/ThriftClient.cpp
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
      encryption_mgr/mgr_x509_store.cpp
      exports.def
      Resources/UltraLight.rc
      Resources/UltraLightVersion.rc
      Main_Windows.cpp
      Core/ULConnectionDialog.cpp
      Setup/ConfigDSN.cpp
      Setup/ULBaseDialog.cpp
      Setup/ULDSNConfiguration.cpp
      Setup/ULLoggingDialog.cpp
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
target_link_libraries(${ODBC_TARGET} mapd_thrift ${SIMBA_WHOLE} ${Boost_LIBRARIES} ${WINDOW_CRYPTO_LIB})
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
