if(ENABLE_LICENSING_AWS)
  find_package(CURL REQUIRED)
  find_package(OpenSSL REQUIRED)

  configure_file("${CMAKE_CURRENT_SOURCE_DIR}/AWSBillingProducts.in.h"
    "${CMAKE_BINARY_DIR}/Licensing/AWSBillingProducts.h" @ONLY)
  add_library(AWSMarketplace AWSMarketplace.cpp AWSMarketplace.h ${CMAKE_BINARY_DIR}/Licensing/AWSBillingProducts.h)
  target_link_libraries(AWSMarketplace cpr ${OPENSSL_LIBRARIES})
endif()


add_library(Licensing Licensing.cpp ${CMAKE_BINARY_DIR}/libjwt.h)
target_link_libraries(Licensing ${CMAKE_BINARY_DIR}/libjwt.a)

list(APPEND jwt_depends "JWT.go")
list(APPEND jwt_sources ${CMAKE_SOURCE_DIR}/Licensing/JWT.go)


if (ENABLE_DISTRIBUTED_5_0)
  add_library(EtcdCpp etcd.cpp etcd.h)
  target_link_libraries(EtcdCpp)
  list(APPEND jwt_depends "omnisci_etcd.go" "EtcdCpp")
  list(APPEND jwt_sources  ${CMAKE_SOURCE_DIR}/Licensing/omnisci_etcd.go)
endif()

add_custom_command(
  OUTPUT
    ${CMAKE_BINARY_DIR}/libjwt.a
    ${CMAKE_BINARY_DIR}/libjwt.h
  COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_SOURCE_DIR}/ThirdParty/go/src/mapd/vendor/ ${CMAKE_CURRENT_BINARY_DIR}/go/src/
  COMMAND GOPATH=${CMAKE_CURRENT_BINARY_DIR}/go ${GO_EXECUTABLE}
  ARGS build -buildmode=c-archive -o ${CMAKE_BINARY_DIR}/libjwt.a ${jwt_sources}
  DEPENDS ${jwt_depends}
  )
