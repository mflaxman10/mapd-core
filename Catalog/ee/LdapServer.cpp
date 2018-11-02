/*
 * File:   LdapServer.cpp
 * Author: michael
 *
 * Created on January 26, 2016, 11:50 PM
 */

#include "LdapServer.h"
#include <lber.h>
#include <boost/regex.hpp>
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

void LdapServer::perform_ldap_login(const std::string& dbname,
                                    const std::string& username,
                                    const std::string& password) {
  auto& syscat = Catalog_Namespace::SysCatalog::instance();
  Catalog_Namespace::DBMetadata db_meta;
  syscat.getMetadataForDB(dbname, db_meta);

  std::vector<std::string> ldap_roles;
  if (!authenticate_user(username, password, ldap_roles)) {
    throw std::runtime_error("Invalid credentials.");
  }

  auto cat = Catalog_Namespace::Catalog::get(dbname);
  if (cat == nullptr) {
    cat = std::make_shared<Catalog_Namespace::Catalog>(syscat.basePath_,
                                                       db_meta,
                                                       syscat.dataMgr_,
                                                       *syscat.string_dict_hosts_,
                                                       syscat.calciteMgr_,
                                                       false);
    Catalog_Namespace::Catalog::set(dbname, cat);
  }

  std::string& superUserRoleName = get_superuser_rolename();
  bool superuser = std::find(ldap_roles.begin(), ldap_roles.end(), superUserRoleName) !=
                   ldap_roles.end();

  Catalog_Namespace::UserMetadata user_meta;
  bool userPresent = syscat.getMetadataForUser(username, user_meta);

  if (!userPresent) {
    syscat.createUser(username, "", superuser);
  } else {
    if (superuser && !user_meta.isSuper) {
      syscat.alterUser(user_meta.userId, nullptr, &superuser);
    } else if (!superuser && user_meta.isSuper) {
      syscat.alterUser(user_meta.userId, nullptr, &superuser);
    }
  }

  std::vector<std::string> current_roles = {};
  {
    auto* user_rl = syscat.getUserGrantee(user_meta.userName);
    if (user_rl) {
      current_roles = user_rl->getRoles();
    }
  }

  // first remove obsolete ones
  for (auto& current_role_name : current_roles) {
    if (current_role_name != username) {
      bool is_in_ldap_roles =
          std::find(ldap_roles.begin(), ldap_roles.end(), current_role_name) !=
          ldap_roles.end();
      if (!is_in_ldap_roles) {
        syscat.revokeRole(current_role_name, username);
      }
    }
  }

  // now re-add them
  for (auto& ldap_role_name : ldap_roles) {
    auto* rl = syscat.getRoleGrantee(ldap_role_name);
    if (rl) {
      syscat.grantRole(ldap_role_name, username);
    }
  }
}

bool LdapServer::authenticate_user(const std::string& userName,
                                   const std::string& passwd,
                                   std::vector<std::string>& ldap_user_roles) {
  LDAP* ldp;
  int rc, version;
  berval creds;
  int maxLength = userName.length() + authMetadata_.distinguishedName.length() + 10;
  char bind_dn[maxLength];

  boost::regex usernameRE("\\$USERNAME");
  std::string userDN =
      boost::regex_replace(authMetadata_.distinguishedName, usernameRE, userName);
  snprintf(bind_dn, maxLength, userDN.c_str(), userName.c_str());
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

  if (isRoleSyncInUse()) {
    // code evolved from https://gist.github.com/syzdek/1470233

    /// @brief stores data for interactive SASL authentication
    using LDAPAuth = struct ldapexample_auth;
    struct ldapexample_auth {
      const char* dn;        ///< DN to use for simple bind
      const char* saslmech;  ///< SASL mechanism to use for authentication
      const char* authuser;  ///< user to authenticate
      const char* user;      ///< pre-authenticated user
      const char* realm;     ///< SASL realm used for authentication
      BerValue cred;         ///< the credentials of "user" (i.e. password)
    };

    /// @brief stores data for interactive SASL authentication

    using LDAPConfig = struct ldapexample_config;
    struct ldapexample_config {
      int verbose;
      char ldap_url[10240];
      const char* ldap_ca;
      int ldap_tls;
      int ldap_version;
      int search_limit;
      struct timeval search_timeout;
      struct timeval tcp_timeout;
      LDAPURLDesc* ludp;
      LDAPAuth auth;
    };

    LDAPConfig config;

    struct timeval* timeoutp;
    int msgid;
    int msgtype;
    int msgcount;
    int err;
    // char * errmsg;
    LDAPMessage* res;
    const char* attribute;
    BerElement* ber;
    BerValue** vals;
    int pos;

    // reset config data
    memset(&config, 0, sizeof(LDAPConfig));

    // add the search portion to the URI
    std::string fullURI =
        boost::regex_replace(authMetadata_.ldapQueryUrl, usernameRE, userName);
    strncpy(config.ldap_url, fullURI.c_str(), 10240);

    config.ldap_version = LDAP_VERSION3;
    timeoutp = NULL;

    if ((ldap_url_parse(fullURI.c_str(), &config.ludp))) {
      LOG(ERROR) << "Invalid LDAP query URL: " << fullURI;
      return false;
    };

    snprintf(config.ldap_url,
             10240,
             "%s://%s:%i",
             config.ludp->lud_scheme,
             config.ludp->lud_host,
             config.ludp->lud_port);

    ldap_search_ext(ldp,                      // LDAP            * ld
                    config.ludp->lud_dn,      // char            * base
                    config.ludp->lud_scope,   // int               scope
                    config.ludp->lud_filter,  // char            * filter
                    config.ludp->lud_attrs,   // char            * attrs[]
                    0,                        // int               attrsonly
                    NULL,                     // LDAPControl    ** serverctrls
                    NULL,                     // LDAPControl    ** clientctrls
                    timeoutp,                 // struct timeval  * timeout
                    config.search_limit,      // int               sizelimit
                    &msgid                    // int             * msgidp
    );

    // loops through results from search
    msgtype = LDAP_RES_SEARCH_ENTRY;
    for (msgcount = 0; msgtype != LDAP_RES_SEARCH_RESULT; msgcount++) {
      // retrieves result
      err = ldap_result(ldp, msgid, 0, timeoutp, &res);
      switch (err) {
        case -1:
          ldap_get_option(ldp, LDAP_OPT_RESULT_CODE, &err);
          LOG(ERROR) << "ldap_result(): " << ldap_err2string(err);
          return false;
        case 0:
          LOG(ERROR) << "ldap_result(): timeout expired";
          ldap_abandon_ext(ldp, msgid, NULL, NULL);
          ldap_unbind_ext_s(ldp, NULL, NULL);
          return false;
        default:
          break;
      };

      // determines result type
      msgtype = ldap_msgtype(res);
      if (msgtype != LDAP_RES_SEARCH_ENTRY) {
        continue;
      }

      // loops through attributes and values
      attribute = ldap_first_attribute(ldp, res, &ber);
      while ((attribute)) {
        vals = ldap_get_values_len(ldp, res, attribute);
        for (pos = 0; pos < ldap_count_values_len(vals); pos++) {
          std::string s = vals[pos]->bv_val;
          boost::regex roleRegex(authMetadata_.ldapRoleRegex);
          boost::smatch result;
          if (boost::regex_search(s, result, roleRegex) && result.size() > 1) {
            std::string submatch(result[1].first, result[1].second);
            ldap_user_roles.push_back(submatch);
          }
        }

        ldap_value_free_len(vals);
        attribute = ldap_next_attribute(ldp, res, ber);
      };
      ber_free(ber, 0);

      // frees result
      ldap_memfree(res);
    };

    // parses search result
    ldap_parse_result(ldp, res, &err, NULL, NULL, NULL, NULL, 0);
    ldap_memfree(res);

    //
    //  ends connection and frees resources
    //
    ldap_free_urldesc(config.ludp);
  }

  ldap_unbind_ext_s(ldp, NULL, NULL);

  std::string roles;
  for (auto const& s : ldap_user_roles) {
    roles += s;
    roles += ", ";
  }
  LOG(INFO) << " User " << userName << " belongs to following roles: " << roles;

  return true;
}
