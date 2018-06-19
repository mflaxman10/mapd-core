add_library(LdapServer LdapServer.cpp LdapServer.h)
find_library(LDAP_LIBRARIES NAMES ldap)
find_library(LDAP_LIBRARIES2 NAMES lber)
target_link_libraries(LdapServer ${LDAP_LIBRARIES} ${LDAP_LIBRARIES2})

add_library(RestServer RestServer.cpp RestServer.h)
target_link_libraries(RestServer cpr ${LibAwsS3_SUPPORT_LIBRARIES})

set(AUTH_LIBRARIES LdapServer RestServer PARENT_SCOPE)
