set(AUTH_LIBRARIES)

if(ENABLE_REST_AUTH)
  add_library(RestServer RestServer.cpp RestServer.h)
  list(APPEND AUTH_LIBRARIES RestServer)
  target_link_libraries(RestServer cpr ${LibAwsS3_SUPPORT_LIBRARIES})
endif()

add_library(PkiServer PkiServer.cpp PkiServer.h)
target_link_libraries(PkiServer ${OPENSSL_LIBRARIES})

list(APPEND AUTH_LIBRARIES PkiServer)

if(ENABLE_LDAP)
  add_library(LdapServer LdapServer.cpp LdapServer.h)
  find_library(LDAP_LIBRARIES NAMES ldap)
  find_library(LDAP_LIBRARIES2 NAMES lber)
  target_link_libraries(LdapServer ${LDAP_LIBRARIES} ${LDAP_LIBRARIES2})
  list(APPEND AUTH_LIBRARIES LdapServer)
endif()

if(ENABLE_SAML)
  add_library(SamlServer SamlServer.cpp SamlServer.h)
  target_link_libraries(SamlServer ${OpenSaml_LIBRARIES})
  list(APPEND AUTH_LIBRARIES SamlServer)
  include_directories(SYSTEM ${OpenSaml_INCLUDE_DIRS})
endif()

set(AUTH_LIBRARIES ${AUTH_LIBRARIES} PARENT_SCOPE)

if(ENABLE_KRB5)
  add_library(krb5_gss gssapi_authentication.cpp)
  target_link_libraries(krb5_gss ${Boost_LIBRARIES} gssapi_krb5)
endif()

install(DIRECTORY ${CMAKE_SOURCE_DIR}/Catalog/ee/SystemDashboards/DashboardContent
        DESTINATION "Catalog/ee/SystemDashboards" COMPONENT "data")
add_custom_target(system_dashboard_data ALL
    COMMAND ${CMAKE_COMMAND} -E copy_directory
    "${CMAKE_SOURCE_DIR}/Catalog/ee/SystemDashboards/DashboardContent"
    "${CMAKE_BINARY_DIR}/Catalog/ee/SystemDashboards/DashboardContent")
