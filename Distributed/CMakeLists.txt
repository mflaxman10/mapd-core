find_package(BLOSC REQUIRED)

if("${MAPD_EDITION_LOWER}" STREQUAL "ee" AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/ee")
  add_library(Distributed ee/LeafHostInfo.cpp ee/DistributedLoader.cpp ee/DistributedForeignDataImporter.cpp ee/LeafAggregator.cpp ee/PersistentLeafClient.cpp ee/Cluster.cpp ee/ClusterOptions.cpp ee/DistributedInsertConnector.cpp)
  target_link_libraries(Distributed QueryEngine mapd_thrift ThriftClient ${BLOSC_LIBRARIES})
  if (ENABLE_RENDERING)
      target_link_libraries(Distributed QueryEngine mapd_thrift QueryRenderer ThriftClient)
  endif()

  # Distributed needs header files from custom command in Licensing
  add_dependencies(Distributed Licensing)
endif()
