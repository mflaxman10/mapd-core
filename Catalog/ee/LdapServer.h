/*
 * File:   LdapServer.h
 * Author: michael
 *
 * Created on January 26, 2016, 11:50 PM
 */

#ifndef LDAPSERVER_H
#define LDAPSERVER_H

#include "Catalog/AuthMetadata.h"

#include <glog/logging.h>
#include <ldap.h>
#include <string>

class LdapServer {
 public:
  LdapServer();
  LdapServer(const AuthMetadata& authMetadata);
  bool authenticate_user(const std::string& userName,
                         const std::string& passwd,
                         std::vector<std::string>& ldap_user_roles);
  void perform_ldap_login(const std::string& dbname,
                          const std::string& username,
                          const std::string& password);
  bool inUse();
  bool isRoleSyncInUse();
  std::string& get_superuser_rolename();

 private:
  AuthMetadata authMetadata_;
  bool ldapInUse;
};

#endif /* LDAPSERVER_H */
