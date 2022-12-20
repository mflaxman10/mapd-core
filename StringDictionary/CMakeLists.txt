set(string_dictionary_service_thrift_files
    ${CMAKE_CURRENT_BINARY_DIR}/gen-cpp/RemoteStringDictionary.cpp
    ${CMAKE_CURRENT_BINARY_DIR}/gen-cpp/string_dictionary_types.cpp
    ${CMAKE_CURRENT_BINARY_DIR}/gen-cpp/RemoteStringDictionary.h
    )

add_custom_command(
    DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/string_dictionary.thrift
    OUTPUT ${string_dictionary_service_thrift_files}
    COMMAND ${Thrift_EXECUTABLE}
    ARGS -gen cpp -o ${CMAKE_CURRENT_BINARY_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/string_dictionary.thrift)
list(APPEND ADDITIONAL_MAKE_CLEAN_FILES ${CMAKE_CURRENT_BINARY_DIR}/gen-cpp/)
include_directories(${CMAKE_CURRENT_BINARY_DIR})

add_library(StringDictionary
  StringDictionary.cpp
  StringDictionaryClient.cpp
  StringDictionaryProxy.cpp
  ${CMAKE_SOURCE_DIR}/Distributed/ee/LeafHostInfo.cpp
  ${string_dictionary_service_thrift_files}
)
target_link_libraries(StringDictionary
  OSDependent
  UtilsStandalone
  StringOps
  ${Boost_LIBRARIES}
  ${Thrift_LIBRARIES}
  ${PROFILER_LIBS}
  ThriftClient
  ${TBB_LIBS}
)
if(ENABLE_FOLLY)
  target_link_libraries(StringDictionary ${Folly_LIBRARIES})
endif()

if("${MAPD_EDITION_LOWER}" STREQUAL "ee")
  if (ENABLE_DISTRIBUTED_5_0)
    add_library(StringDictionaryThread StringDictionaryServer.cpp)
    target_link_libraries(StringDictionaryThread StringDictionary)
    # Ensure bin directory exists
    execute_process(
      COMMAND mkdir -p ${CMAKE_BINARY_DIR}/bin
    )
    # Symlink to heavydb
    execute_process(
      COMMAND ln -sf heavydb heavydb_sd_server
      WORKING_DIRECTORY ${CMAKE_BINARY_DIR}/bin
    )
  else()
    add_executable(heavydb_sd_server StringDictionaryServer.cpp)
    target_link_libraries(heavydb_sd_server StringDictionary Shared ${CMAKE_DL_LIBS})
    install(TARGETS heavydb_sd_server DESTINATION bin)
  endif()
endif()
