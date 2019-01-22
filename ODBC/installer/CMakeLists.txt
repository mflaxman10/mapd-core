cmake_minimum_required(VERSION 3.7)
list(APPEND CMAKE_MODULE_PATH "${CMAKE_SOURCE_DIR}/../../cmake/Modules")

set(installer_source_files
    MapdInstaller.cpp
	MapdInstaller.rc)

set(CMAKE_RC_FLAGS "/D _UNICODE /D UNICODE /l 0x0409")
find_package(Boost REQUIRED)
include_directories(.  ${Boost_INCLUDE_DIRS})
set(CMAKE_CXX_FLAGS_RELEASE "${CMAKE_CXX_FLAGS_RELEASE} /MT")
set(CMAKE_BUILD_TYPE "Release")
link_directories(${Boost_LIBRARY_DIRS})
add_executable(installer ${installer_source_files})
target_link_libraries(installer odbc32.lib odbccp32.lib legacy_stdio_definitions.lib)

