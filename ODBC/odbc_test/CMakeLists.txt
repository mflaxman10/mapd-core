set(EXECUTABLE_OUTPUT_PATH ${CMAKE_CURRENT_BINARY_DIR})

add_definitions( -DUNICODE )
include_directories(${CMAKE_CURRENT_BINARY_DIR})
set(TEST_BASE_PATH "./tmp")
add_definitions("-DBASE_PATH=\"${TEST_BASE_PATH}\"")

add_executable(odbc_test test.cpp base_tble.cpp utils.cpp)

if(MSVC)
  find_package(Boost REQUIRED)
  link_directories(${Boost_LIBRARY_DIRS})
  target_link_libraries(odbc_test odbc32)
else()
  find_package(iODBC)
  MESSAGE(STATUS "iODBC: " ${iODBC_LIBRARIES})
  target_link_libraries(odbc_test ${iODBC_LIBRARIES} dl)
  target_link_libraries(odbc_test pthread boost_program_options)
endif()
target_link_libraries(odbc_test gtest)
add_test(NAME odbc_test COMMAND example)

