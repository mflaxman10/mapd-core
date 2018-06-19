/*
 * File:   LdapServer.cpp
 * Author: michael
 *
 * Created on January 26, 2016, 11:50 PM
 */

#include "LdapServer.h"
#include "Catalog/Catalog.h"

LdapServer::LdapServer() {
  LOG(INFO) << "No LDAP server defined, will not attempt to authenticate via ldap";
  ldapInUse = false;
}

LdapServer::LdapServer(const AuthMetadata& authMetadata) : ldapInUse(false) {
  if (authMetadata.uri.empty()) {
    ldapInUse = false;
  } else {
    LOG(INFO) << "LDAP being used for Authentication, uri: " << authMetadata.uri
              << " DN: " << authMetadata.distinguishedName;
    ldapInUse = true;
    authMetadata_ = authMetadata;
  }
}

bool LdapServer::inUse() {
  return ldapInUse;
}


bool LdapServer::isRoleSyncInUse() {
  return inUse() && !authMetadata_.ldapQueryUrl.empty();
}

std::string& LdapServer::get_superuser_rolename() {
  return authMetadata_.ldapSuperUserRole;
}

void LdapServer::perform_ldap_login(const std::string& dbname, const std::string& username, const std::string& password) {
  throw std::runtime_error("Invalid credentials.");
}

bool LdapServer::authenticate_user(const std::string& userName,
                                   const std::string& passwd,
                                   std::vector<std::string>& ldap_user_roles) {
  LDAP* ldp;
  int rc, version;
  berval creds;
  int maxLength = userName.length() + authMetadata_.distinguishedName.length() + 10;
  char bind_dn[maxLength];

  snprintf(bind_dn, maxLength, authMetadata_.distinguishedName.c_str(), userName.c_str());
  LOG(INFO) << "User " << userName << " connecting as " << bind_dn;

  /* Open LDAP Connection */
  /* Get a handle to an LDAP connection. */
  rc = ldap_initialize(&ldp, authMetadata_.uri.c_str());
  if (rc != LDAP_SUCCESS) {
    LOG(ERROR) << "ldap_initialize failed " << ldap_err2string(rc);
    return false;
  }
  version = LDAP_VERSION3;

  ldap_set_option(ldp, LDAP_OPT_PROTOCOL_VERSION, &version);
  /* User authentication (bind) */
  std::vector<char> writable_passwd(passwd.begin(), passwd.end());
  writable_passwd.push_back('\0');
  creds.bv_val = &writable_passwd[0];
  creds.bv_len = passwd.length();
  rc = ldap_sasl_bind_s(ldp, bind_dn, NULL, &creds, NULL, NULL, NULL);
  if (rc != LDAP_SUCCESS) {
    LOG(ERROR) << "LDAP ldap_sasl_bind_s FAILURE: " << ldap_err2string(rc);
    return false;
  }
  LOG(INFO) << " User " << userName << " successfully logged in with LDAP authentication";
  ldap_unbind_ext_s(ldp, NULL, NULL);
  return true;
}
