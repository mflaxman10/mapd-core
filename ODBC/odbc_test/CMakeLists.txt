set(EXECUTABLE_OUTPUT_PATH ${CMAKE_CURRENT_BINARY_DIR})

add_definitions( -DUNICODE )
find_package(iODBC)
MESSAGE(STATUS "iODBC: " ${iODBC_LIBRARIES})
include_directories(${CMAKE_CURRENT_BINARY_DIR})
set(TEST_BASE_PATH "./tmp")
add_definitions("-DBASE_PATH=\"${TEST_BASE_PATH}\"")

add_executable(odbc_test test.cpp base_tble.cpp utils.cpp)

target_link_libraries(odbc_test ${iODBC_LIBRARIES} ${PROFILER_LIBS} dl)
target_link_libraries(odbc_test gtest)
target_link_libraries(odbc_test boost_program_options)
add_test(NAME odbc_test COMMAND example)

