#include "Licensing/Licensing.h"
#include "Logger/Logger.h"
#include "Shared/StringTransform.h"
#include "Shared/SysDefinitions.h"
#include "Shared/heavyai_shared_mutex.h"
#ifndef _WIN32
#include "libjwt.hpp"
#endif

#include "rapidjson/document.h"
#include "rapidjson/prettywriter.h"

#include <boost/algorithm/string.hpp>
#include <boost/algorithm/string/regex.hpp>
#include <chrono>
#include <fstream>
#include <iostream>
#include <vector>

#if defined(HAVE_LICENSING) && !defined(OMNISCI_TEST)
#include "Licensing/AWSMarketplace.h"
#endif

#define CLAIMS_HAS_MEMBER(member, exp) \
  if (document.HasMember(member)) {    \
    exp;                               \
  }

namespace Licensing {

#ifndef _WIN32
static heavyai::shared_mutex claims_mutex_;
#endif

License::License(const std::string& license_path) {
#ifndef _WIN32
  license_path_ = boost::filesystem::path(license_path);
  updateClaimsFromPath(license_path_.string());
#endif
}

void License::setNewClaims(const std::string& token_in,
                           const std::string& base_data_path) {
#if defined(HAVE_LICENSING) && !defined(OMNISCI_TEST)
  license_path_ =
      boost::filesystem::path(base_data_path) / shared::kDefaultLicenseFileName;
  auto token =
      boost::algorithm::erase_all_regex_copy(token_in, boost::regex("[[:space:]]"));
  boost::trim_if(token, boost::is_any_of("."));

  updateClaims(token);

  std::ofstream outfile;
  try {
    outfile.open(license_path_.string(), std::ios_base::out | std::ios_base::app);
    outfile << token << std::endl;
    outfile.close();
  } catch (std::exception& e) {
    throw std::runtime_error("Failed to write to license file");
  }

#endif  // HAVE_LICENSING
}

bool License::inStandardPeriod() const {
#if defined(HAVE_LICENSING) && !defined(OMNISCI_TEST)
  auto cur_ts = static_cast<long int>(std::time(0));
  return claims_.not_before < cur_ts && cur_ts < claims_.remind_start &&
         cur_ts < claims_.soft_exp && cur_ts < claims_.expires_at;
#else
  return true;
#endif  // HAVE_LICENSING
}

bool License::inValidPeriod() const {
#if defined(HAVE_LICENSING) && !defined(OMNISCI_TEST)
  auto cur_ts = static_cast<long int>(std::time(0));
  return claims_.not_before < cur_ts && cur_ts < claims_.expires_at;
#else
  return true;
#endif  // HAVE_LICENSING
}

bool License::inRemindPeriod() const {
#if defined(HAVE_LICENSING) && !defined(OMNISCI_TEST)
  auto cur_ts = static_cast<long int>(std::time(0));
  return claims_.remind_start < cur_ts && cur_ts < claims_.expires_at;
#else
  return false;
#endif  // HAVE_LICENSING
}

bool License::inSoftExpirationPeriod() const {
#if defined(HAVE_LICENSING) && !defined(OMNISCI_TEST)
  auto cur_ts = static_cast<long int>(std::time(0));
  return claims_.soft_exp < cur_ts && cur_ts < claims_.expires_at;
#else
  return false;
#endif  // HAVE_LICENSING
}

void License::updateClaimsFromPath(const std::string& license_path,
                                   bool ignore_expiration) {
  std::vector<std::string> licenses;
#if defined(HAVE_LICENSING) && !defined(OMNISCI_TEST)
  std::ifstream infile(license_path);
  std::string line;
  try {
    while (std::getline(infile, line, '\n')) {
      if (line.size() > 0) {
        licenses.push_back(line);
      }
    }
  } catch (std::exception& e) {
  }
  infile.close();

  if (licenses.size() > 0) {
    updateClaims(licenses.back(), ignore_expiration);
  }
#else
  updateClaims("");
#endif  // HAVE_LICENSING
}

void License::updateClaims(const std::string& token, bool ignore_expiration) {
#ifndef _WIN32
  heavyai::lock_guard<heavyai::shared_mutex> write_lock(claims_mutex_);
#endif
  rapidjson::Document document;

#if defined(HAVE_LICENSING) && !defined(OMNISCI_TEST)
  GoInt token_len = token.size();
  GoString token_str = {token.c_str(), token_len};
  auto claims_json = ValidateToken(token_str);
  if (claims_json.r1 != nullptr) {
    LOG(ERROR) << std::string(claims_json.r1);
    throw std::runtime_error(claims_json.r1);
  }
  document.Parse(claims_json.r0);

  auto cur_ts = static_cast<long int>(std::time(0));
  auto nbf = document["nbf"].GetInt64();
  auto exp = document["exp"].GetInt64();
  std::string iss = document["iss"].GetString();

  if (!validate_server(iss)) {
    throw std::runtime_error("license not valid for this machine / instance type");
  }

  if (!ignore_expiration && cur_ts < nbf && iss != "MapD-QA-Override") {
    throw std::runtime_error(
        "license not valid yet: current time: " + std::to_string(cur_ts) +
        " not before: " + std::to_string(nbf));
  } else if (!ignore_expiration && cur_ts > exp && iss != "MapD-QA-Override") {
    throw std::runtime_error("license expired: current time: " + std::to_string(cur_ts) +
                             " expiration: " + std::to_string(exp));
  }

  claims_.json = claims_json.r0;
#else
  auto claims = R"JSON(
    {
      "edition": "enterprise",
      "is_trial": false,
      "iss": "HEAVYAI",
      "num_sessions": -1,
      "num_gpus": -1,
      "num_nodes": -1,
      "nbf": 0,
      "remind_start": 99999999999,
      "soft_exp": 99999999999,
      "exp": 99999999999,
      "email": "",
      "company": "",
      "name": "",
      "allow_ldap": true,
      "allow_distributed": true,
      "allow_ha": true,
      "allow_rendering": true,
      "allow_rf_prop": true,
      "immerse_edition": "advanced",
      "nonce": "",
      "user_id": ""
    }
  )JSON";
  document.Parse(claims);
  claims_.json = claims;
#endif  // HAVE_LICENSING
  CLAIMS_HAS_MEMBER("edition", claims_.edition = document["edition"].GetString());
  CLAIMS_HAS_MEMBER("iss", claims_.issuer = document["iss"].GetString());
  CLAIMS_HAS_MEMBER("nbf", claims_.not_before = document["nbf"].GetInt64());
  CLAIMS_HAS_MEMBER("remind_start",
                    claims_.remind_start = document["remind_start"].GetInt64());
  CLAIMS_HAS_MEMBER("soft_exp", claims_.soft_exp = document["soft_exp"].GetInt64());
  CLAIMS_HAS_MEMBER("exp", claims_.expires_at = document["exp"].GetInt64());
  CLAIMS_HAS_MEMBER("email", claims_.email = document["email"].GetString());
  CLAIMS_HAS_MEMBER("company", claims_.company = document["company"].GetString());
  CLAIMS_HAS_MEMBER("name", claims_.name = document["name"].GetString());
  CLAIMS_HAS_MEMBER("num_sessions",
                    claims_.num_sessions = document["num_sessions"].GetInt());
  CLAIMS_HAS_MEMBER("num_gpus", claims_.num_gpus = document["num_gpus"].GetInt());
  CLAIMS_HAS_MEMBER("num_nodes", claims_.num_nodes = document["num_nodes"].GetInt());
  CLAIMS_HAS_MEMBER("allow_ldap", claims_.allow_ldap = document["allow_ldap"].GetBool());
  CLAIMS_HAS_MEMBER("allow_distributed",
                    claims_.allow_distributed = document["allow_distributed"].GetBool());
  CLAIMS_HAS_MEMBER("allow_ha", claims_.allow_ha = document["allow_ha"].GetBool());
  CLAIMS_HAS_MEMBER("allow_rendering",
                    claims_.allow_rendering = document["allow_rendering"].GetBool());
  // default: allow_rf_prop to false: if license exists but member is missing
  claims_.allow_rf_prop = false;
  CLAIMS_HAS_MEMBER("allow_rf_prop",
                    claims_.allow_rf_prop = document["allow_rf_prop"].GetBool());
  CLAIMS_HAS_MEMBER("immerse_edition",
                    claims_.immerse_edition = document["immerse_edition"].GetString());
  CLAIMS_HAS_MEMBER("user_id", claims_.user_id = document["user_id"].GetString());

  claims_.edition = to_lower(claims_.edition);

  if (claims_.edition == "free") {
    if (claims_.num_sessions < 0) {
      claims_.num_sessions = 3;
    }
  }

  VLOG(1) << "License claims:";
  VLOG(1) << "    Edition: " << claims_.edition;
  VLOG(1) << "    Issuer: " << claims_.issuer;
  VLOG(1) << "    IsTrial: " << claims_.is_trial;
  VLOG(1) << "    NumSessions: " << claims_.num_sessions;
  VLOG(1) << "    NumGPUs: " << claims_.num_gpus;
  VLOG(1) << "    NumNodes: " << claims_.num_nodes;
  VLOG(1) << "    NotBefore: " << claims_.not_before;
  VLOG(1) << "    RemindStart: " << claims_.remind_start;
  VLOG(1) << "    SoftExpiration: " << claims_.soft_exp;
  VLOG(1) << "    ExpiresAt: " << claims_.expires_at;
  VLOG(1) << "    Email: " << claims_.email;
  VLOG(1) << "    Company: " << claims_.company;
  VLOG(1) << "    Name: " << claims_.name;
  VLOG(1) << "    AllowLDAP: " << claims_.allow_ldap;
  VLOG(1) << "    AllowDistributed: " << claims_.allow_distributed;
  VLOG(1) << "    AllowHA: " << claims_.allow_ha;
  VLOG(1) << "    AllowRendering: " << claims_.allow_rendering;
  VLOG(1) << "    AllowRfProp: " << claims_.allow_rf_prop;
  VLOG(1) << "    ImmerseEdition: " << claims_.immerse_edition;
  VLOG(1) << "    Nonce: " << claims_.nonce;
  VLOG(1) << "    UserID: " << claims_.user_id;

  // 2021-03-01: Desktop licenses are only valid on macOS
#ifndef __APPLE__
  if (claims_.edition == "desktop") {
    throw std::runtime_error("license not valid for target platform");
  }
#endif
}

Claims License::getClaims() const {
#ifndef _WIN32
  heavyai::shared_lock<heavyai::shared_mutex> read_lock(claims_mutex_);
#endif
  return claims_;
}

std::string License::getSignedClaims(const std::string& nonce) {
#ifdef _WIN32
  updateClaims("");
  return "";
#else
#ifndef HAVE_LICENSING
  updateClaims("");
#else
  if (claims_.json.size() < 1) {
    return "";
  }
#endif  // HAVE_LICENSING
  heavyai::shared_lock<heavyai::shared_mutex> read_lock(claims_mutex_);
  GoInt nonce_len = nonce.size();
  GoString nonce_str = {nonce.c_str(), nonce_len};
  GoInt json_len = claims_.json.size();
  GoString json_str = {claims_.json.c_str(), json_len};

  auto signed_token = SignToken(json_str, nonce_str);
  if (signed_token.r1 != nullptr) {
    LOG(ERROR) << std::string(signed_token.r1);
    throw std::runtime_error(signed_token.r1);
  }
  return std::string(signed_token.r0);
#endif  // _WIN32
}

}  // namespace Licensing
