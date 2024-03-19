/*
 * Copyright 2024 HEAVY.AI, Inc.
 */

#pragma once

#include <chrono>
#include <fstream>
#include <sstream>
#include <string>

#include <jwt-cpp/jwt.h>

#include "Licensing/Licensing.h"

class TestLicenseUtil {
 public:
  TestLicenseUtil(const std::string& private_key_path) {
    setPrivateKey(private_key_path);
  }

  std::string generateLicense(const Licensing::Claims& claims) {
    auto license_token =
        jwt::create()
            .set_type("JWT")
            .set_issuer("HEAVYAI")
            .set_payload_claim("edition", createClaim(claims.edition))
            .set_payload_claim("nbf", createClaim(claims.not_before))
            .set_payload_claim("remind_start", createClaim(claims.remind_start))
            .set_payload_claim("soft_exp", createClaim(claims.soft_exp))
            .set_payload_claim("exp", createClaim(claims.expires_at))
            .set_payload_claim("email", createClaim(claims.email))
            .set_payload_claim("company", createClaim(claims.company))
            .set_payload_claim("name", createClaim(claims.name))
            .set_payload_claim("num_sessions", createClaim(claims.num_sessions))
            .set_payload_claim("num_gpus", createClaim(claims.num_gpus))
            .set_payload_claim("num_nodes", createClaim(claims.num_nodes))
            .set_payload_claim("allow_ldap", createClaim(claims.allow_ldap))
            .set_payload_claim("allow_distributed", createClaim(claims.allow_distributed))
            .set_payload_claim("allow_ha", createClaim(claims.allow_ha))
            .set_payload_claim("allow_rendering", createClaim(claims.allow_rendering))
            .set_payload_claim("allow_rf_prop", createClaim(claims.allow_rf_prop))
            .set_payload_claim("immerse_edition", createClaim(claims.immerse_edition))
            .set_payload_claim("validation_type", createClaim(claims.validation_type))
            .set_payload_claim("host_id", createClaim(claims.host_id))
            .set_payload_claim("license_server_host_id",
                               createClaim(claims.license_server_host_id))
            .set_payload_claim("license_server_hostname",
                               createClaim(claims.license_server_hostname))
            .set_payload_claim("license_server_port",
                               createClaim(claims.license_server_port))
            .set_payload_claim("max_release_version",
                               createClaim(claims.max_release_version))
            .set_payload_claim("license_version", createClaim(claims.license_version))
            .set_payload_claim("uid", createClaim(claims.user_id))
            .set_payload_claim("is_trial", createClaim(claims.is_trial))
            .set_payload_claim("nonce", createClaim(claims.nonce))
            .sign(jwt::algorithm::rs256("", private_key_, "", ""));
    return license_token;
  }

  using JsonValue = jwt::traits::kazuho_picojson::value_type;

  std::map<std::string, JsonValue> getTokenPayloadAsJson(const std::string& token) {
    return jwt::decode(token).get_payload_json();
  }

 private:
  template <typename T>
  static jwt::claim createClaim(const T& claim) {
    return jwt::claim(JsonValue(claim));
  }

  static jwt::claim createClaim(int32_t claim) { return createClaim(int64_t(claim)); }

  static jwt::claim createClaim(uint32_t claim) { return createClaim(int64_t(claim)); }

  void setPrivateKey(const std::string& private_key_path) {
    std::ifstream file(private_key_path);
    std::stringstream ss;
    ss << file.rdbuf();
    private_key_ = ss.str();
  }

  std::string private_key_;
};
