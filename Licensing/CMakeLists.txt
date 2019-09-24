if(ENABLE_LICENSING_AWS)
  find_package(CURL REQUIRED)
  find_package(OpenSSL REQUIRED)

  configure_file("${CMAKE_CURRENT_SOURCE_DIR}/AWSBillingProducts.in.h"
    "${CMAKE_BINARY_DIR}/Licensing/AWSBillingProducts.h" @ONLY)
  add_library(AWSMarketplace AWSMarketplace.cpp AWSMarketplace.h ${CMAKE_BINARY_DIR}/Licensing/AWSBillingProducts.h)
  target_link_libraries(AWSMarketplace cpr ${OPENSSL_LIBRARIES})
endif()

set(CGO_LDFLAGS "${CMAKE_BINARY_DIR}/Licensing/CMakeFiles/EtcdCpp.dir/etcd.cpp.o -lstdc++")
if(ENABLE_ASAN)
  set(CGO_LDFLAGS "${CGO_LDFLAGS} -lasan")
endif()
if(ENABLE_TSAN)
  set(CGO_LDFLAGS "${CGO_LDFLAGS} -ltsan")
endif()

add_library(Licensing Licensing.cpp ${CMAKE_BINARY_DIR}/libjwt.hpp)
target_link_libraries(Licensing ${CMAKE_BINARY_DIR}/libjwt.a)

list(APPEND jwt_depends "JWT.go")
list(APPEND jwt_sources ${CMAKE_SOURCE_DIR}/Licensing/JWT.go)

if (ENABLE_DISTRIBUTED_5_0)
  add_library(EtcdCpp etcd.cpp)
  target_link_libraries(EtcdCpp)
  list(APPEND jwt_depends "omnisci_etcd.go" "EtcdCpp")
  list(APPEND jwt_sources  ${CMAKE_SOURCE_DIR}/Licensing/omnisci_etcd.go)
endif()

add_custom_command(
  OUTPUT
    ${CMAKE_BINARY_DIR}/libjwt.a
    ${CMAKE_BINARY_DIR}/libjwt.hpp
  COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_SOURCE_DIR}/ThirdParty/go/src/mapd/vendor/ ${CMAKE_CURRENT_BINARY_DIR}/go/src/
  COMMAND GOPATH=${CMAKE_CURRENT_BINARY_DIR}/go CGO_LDFLAGS=${CGO_LDFLAGS} ${GO_EXECUTABLE}
  ARGS build -buildmode=c-archive -o ${CMAKE_BINARY_DIR}/libjwt.a ${jwt_sources}
  COMMAND mv ${CMAKE_BINARY_DIR}/libjwt.h ${CMAKE_BINARY_DIR}/libjwt.hpp
  DEPENDS ${jwt_depends}
  )
