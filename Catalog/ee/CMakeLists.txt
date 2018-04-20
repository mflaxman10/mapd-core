add_library(LdapServer LdapServer.cpp LdapServer.h)
find_library(LDAP_LIBRARIES NAMES ldap)
target_link_libraries(LdapServer ${LDAP_LIBRARIES})

set(AUTH_LIBRARIES LdapServer PARENT_SCOPE)
