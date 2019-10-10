cmake_minimum_required(VERSION 3.7)
# Policy CMP0074 is not set: find_package uses <PackageName>_ROOT variables.
# we use _ROOT variables regularly
#cmake_policy(SET CMP0074 OLD)
list(APPEND CMAKE_MODULE_PATH "${CMAKE_SOURCE_DIR}/../../cmake/Modules")
set(example_source_files connection_test.cpp connection_utilities.cpp connection_utilities.h)
add_definitions( -DUNICODE )
set(CMAKE_RC_FLAGS "/D _UNICODE /D UNICODE /l 0x0409")
find_package(Boost REQUIRED)
add_executable(connection_test ${example_source_files})

link_directories(${Boost_LIBRARY_DIRS})
include_directories(.  ${Boost_INCLUDE_DIRS})
set(CMAKE_BUILD_TYPE "Release")
if(MSVC)
  set(CMAKE_CXX_FLAGS_RELEASE "${CMAKE_CXX_FLAGS_RELEASE} /MT")
  find_package(Boost REQUIRED)
  link_directories(${Boost_LIBRARY_DIRS})
  target_link_libraries(connection_test odbc32)
else()
  find_package(iODBC)
  MESSAGE(STATUS "iODBC: " ${iODBC_LIBRARIES})
  target_link_libraries(connection_test ${iODBC_LIBRARIES} dl)
  target_link_libraries(connection_test boost_program_options)
  #target_link_libraries(connection_test pthread boost_program_options)
endif()


