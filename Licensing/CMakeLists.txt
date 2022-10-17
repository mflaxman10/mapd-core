if(MSVC)
  set(LICENSING_SOURCES Licensing.cpp)
  add_library(Licensing ${LICENSING_SOURCES})
  add_library(TestLicensing ${LICENSING_SOURCES})
  return()
endif()
# MAPD_AWS_PRODUCT_CODES must be updated any time we add a new offering on the AWS Marketplace.
# Product code is available on the product page in the AWS Marketplace Management Portal
set(MAPD_AWS_PRODUCT_CODES "8lmjpxyavjh0z7r209nthp9ac,81hzh7i9ddafxd2zx4zaqyt4u" CACHE STRING "Comma-separated list of valid AWS Marketplace Product Codes")

if(ENABLE_LICENSING)
  find_package(CURL REQUIRED)
  find_package(OpenSSL REQUIRED)

  configure_file("${CMAKE_CURRENT_SOURCE_DIR}/AWSProductCodes.in.h"
    "${CMAKE_BINARY_DIR}/Licensing/AWSProductCodes.h" @ONLY)
  add_library(AWSMarketplace AWSMarketplace.cpp AWSMarketplace.h ${CMAKE_BINARY_DIR}/Licensing/AWSProductCodes.h)
  target_link_libraries(AWSMarketplace cpr ${OPENSSL_LIBRARIES})
  target_include_directories(AWSMarketplace PRIVATE ${CMAKE_SOURCE_DIR}/ThirdParty/cpr/cpr/include)
endif()

set(CGO_LDFLAGS "${CMAKE_BINARY_DIR}/Licensing/CMakeFiles/EtcdCpp.dir/etcd.cpp.o -lstdc++")
if(ENABLE_ASAN)
  set(CGO_LDFLAGS "${CGO_LDFLAGS} -lasan")
endif()
if(ENABLE_TSAN)
  set(CGO_LDFLAGS "${CGO_LDFLAGS} -ltsan")
endif()

set(LICENSING_SOURCES Licensing.cpp ${CMAKE_BINARY_DIR}/libjwt.hpp)
set(LICENSING_LIBRARIES ${CMAKE_BINARY_DIR}/libjwt.a)

add_library(Licensing ${LICENSING_SOURCES})
target_link_libraries(Licensing ${LICENSING_LIBRARIES})
add_dependencies(Licensing JWTLicensing)

add_library(TestLicensing ${LICENSING_SOURCES})
target_link_libraries(TestLicensing ${LICENSING_LIBRARIES})
target_compile_definitions(TestLicensing PRIVATE OMNISCI_TEST)
add_dependencies(TestLicensing JWTLicensing)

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
  COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_CURRENT_BINARY_DIR}/go/src/
  COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_SOURCE_DIR}/ThirdParty/go/src/mapd/vendor/ ${CMAKE_CURRENT_BINARY_DIR}/go/src/
  COMMAND GO111MODULE=off GOPATH=${CMAKE_CURRENT_BINARY_DIR}/go CGO_LDFLAGS=${CGO_LDFLAGS} ${GO_EXECUTABLE}
  ARGS build -buildmode=c-archive -o ${CMAKE_BINARY_DIR}/libjwt.a ${jwt_sources}
  COMMAND mv ${CMAKE_BINARY_DIR}/libjwt.h ${CMAKE_BINARY_DIR}/libjwt.hpp
  DEPENDS ${jwt_depends}
  )

add_custom_target(JWTLicensing
  DEPENDS
    ${CMAKE_BINARY_DIR}/libjwt.a
    ${CMAKE_BINARY_DIR}/libjwt.hpp
  )

