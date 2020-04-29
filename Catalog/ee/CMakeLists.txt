add_library(PkiServer PkiServer.cpp PkiServer.h)
target_link_libraries(PkiServer ${OPENSSL_LIBRARIES})

add_library(LdapServer LdapServer.cpp LdapServer.h)
find_library(LDAP_LIBRARIES NAMES ldap)
find_library(LDAP_LIBRARIES2 NAMES lber)
target_link_libraries(LdapServer ${LDAP_LIBRARIES} ${LDAP_LIBRARIES2})

add_library(RestServer RestServer.cpp RestServer.h)
target_link_libraries(RestServer cpr ${LibAwsS3_SUPPORT_LIBRARIES})

if(ENABLE_SAML)
  add_library(SamlServer SamlServer.cpp SamlServer.h)
  target_link_libraries(SamlServer ${OpenSaml_LIBRARIES})
  set(AUTH_LIBRARIES PkiServer LdapServer RestServer SamlServer PARENT_SCOPE)
  include_directories(${OpenSaml_INCLUDE_DIRS})
else()
  set(AUTH_LIBRARIES PkiServer LdapServer RestServer PARENT_SCOPE)
endif()

if(ENABLE_KRB5)
  add_library(krb5_gss gssapi_authentication.cpp)
  target_link_libraries(krb5_gss ${Boost_LIBRARIES} gssapi_krb5)
endif()
