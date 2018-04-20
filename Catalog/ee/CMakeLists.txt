add_library(LdapServer LdapServer.cpp LdapServer.h)
find_library(LDAP_LIBRARIES NAMES ldap)
target_link_libraries(LdapServer ${LDAP_LIBRARIES})

add_library(RestServer RestServer.cpp RestServer.h)
target_link_libraries(RestServer cpr ${LibAwsS3_SUPPORT_LIBRARIES})

set(AUTH_LIBRARIES LdapServer RestServer PARENT_SCOPE)
