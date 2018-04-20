/*
 * File:   LdapServer.h
 * Author: michael
 *
 * Created on January 26, 2016, 11:50 PM
 */

#ifndef LDAPSERVER_H
#define LDAPSERVER_H

#include "Catalog/AuthMetadata.h"

#include <string>
#include <glog/logging.h>
#include <ldap.h>

class LdapServer {
 public:
  LdapServer();
  LdapServer(const AuthMetadata& authMetadata);
  bool authenticate_user(const std::string& userName, const std::string& passwd);
  bool inUse();

 private:
  AuthMetadata authMetadata_;
  bool ldapInUse;
};

#endif /* LDAPSERVER_H */
