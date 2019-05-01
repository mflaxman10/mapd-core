set(string_dictionary_service_thrift_files
    ${CMAKE_CURRENT_BINARY_DIR}/gen-cpp/RemoteStringDictionary.cpp
    ${CMAKE_CURRENT_BINARY_DIR}/gen-cpp/string_dictionary_constants.cpp
    ${CMAKE_CURRENT_BINARY_DIR}/gen-cpp/string_dictionary_types.cpp)

add_custom_command(
    DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/string_dictionary.thrift
    OUTPUT ${string_dictionary_service_thrift_files}
    COMMAND ${Thrift_EXECUTABLE}
    ARGS -gen cpp -o ${CMAKE_CURRENT_BINARY_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/string_dictionary.thrift)
list(APPEND ADDITIONAL_MAKE_CLEAN_FILES ${CMAKE_CURRENT_BINARY_DIR}/gen-cpp/)
include_directories(${CMAKE_CURRENT_BINARY_DIR})

add_library(StringDictionary StringDictionary.cpp StringDictionaryClient.cpp StringDictionaryProxy.cpp ${CMAKE_SOURCE_DIR}/Distributed/ee/LeafHostInfo.cpp ${string_dictionary_service_thrift_files})
if(ENABLE_FOLLY)
  target_link_libraries(StringDictionary Utils ${Boost_LIBRARIES} ${Glog_LIBRARIES} ${Thrift_LIBRARIES} ${PROFILER_LIBS} ${Folly_LIBRARIES})
else()
  target_link_libraries(StringDictionary Utils ${Boost_LIBRARIES} ${Glog_LIBRARIES} ${Thrift_LIBRARIES} ${PROFILER_LIBS})
endif()

if("${MAPD_EDITION_LOWER}" STREQUAL "ee")
  add_executable(omnisci_sd_server StringDictionaryServer.cpp)
  target_link_libraries(omnisci_sd_server StringDictionary Shared ${CMAKE_DL_LIBS})
  install(TARGETS omnisci_sd_server DESTINATION bin)
endif()
