cmake_minimum_required(VERSION 3.16)
set(EXECUTABLE_OUTPUT_PATH ${CMAKE_CURRENT_BINARY_DIR})

set(THIS odbc_test)
add_definitions( -DUNICODE )
include_directories(${CMAKE_CURRENT_BINARY_DIR})

set(googletest_src "../../ThirdParty/googletest")
add_subdirectory(${googletest_src} ThirdParty/googletest)
add_executable(${THIS} test.cpp base_tble.cpp utils.cpp)

target_include_directories(${THIS} PRIVATE ${googletest_src})

set(TEST_BASE_PATH "./tmp")
target_compile_definitions(${THIS} PRIVATE -DBASE_PATH="${TEST_BASE_PATH}")

if(MSVC)
  target_compile_definitions(${THIS} PRIVATE _SILENCE_CXX17_CODECVT_HEADER_DEPRECATION_WARNING)
  target_link_directories(${THIS} PRIVATE ${Boost_LIBRARY_DIRS})
  target_link_libraries(${THIS} odbc32 odbccp32.lib legacy_stdio_definitions.lib)
else()
  find_package(iODBC)
  MESSAGE(STATUS "iODBC: " ${iODBC_LIBRARIES})
  target_link_libraries(${THIS} ${iODBC_LIBRARIES} dl)
  target_link_libraries(${THIS} pthread boost_program_options)
endif()
target_link_libraries(${THIS} gtest)
#set(TEST_ARGS --host "forge.mapd.com" --port 9091  --gtest_filter="-*08*:*05*:*10*")
add_test(${THIS} ${THIS} ${TEST_ARGS})
