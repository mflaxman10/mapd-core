/*
 * Copyright 2022 HEAVY.AI, Inc.
 */

#include "RestServer.h"
#include "Logger/Logger.h"
#include "cpr/cpr.h"
#include "rapidjson/document.h"

namespace Catalog_Namespace {
extern bool g_log_user_id;
}

RestServer::RestServer() : authMetadata_(nullptr) {
  LOG(INFO) << "No REST SSO server defined, will not attempt to authenticate via REST";
  restInUse_ = false;
}

RestServer::RestServer(const AuthMetadata& authMetadata)
    : authMetadata_(&authMetadata), restInUse_(false) {
  if (authMetadata_->restUrl.empty()) {
    restInUse_ = false;
  } else {
    LOG(INFO) << "REST being used for authentication, url: " << authMetadata_->restUrl;
    restInUse_ = true;
  }
}

bool RestServer::inUse() {
  return restInUse_;
}

const std::map<cpr::ErrorCode, std::string> cprErrors{
    {cpr::ErrorCode::CONNECTION_FAILURE, "connection failure"},
    {cpr::ErrorCode::EMPTY_RESPONSE, "empty response"},
    {cpr::ErrorCode::HOST_RESOLUTION_FAILURE, "host resolution failure"},
    {cpr::ErrorCode::INTERNAL_ERROR, "internal error"},
    {cpr::ErrorCode::INVALID_URL_FORMAT, "invalid URL format"},
    {cpr::ErrorCode::NETWORK_RECEIVE_ERROR, "network receive error"},
    {cpr::ErrorCode::NETWORK_SEND_FAILURE, "network send failure"},
    {cpr::ErrorCode::OPERATION_TIMEDOUT, "operation timed out"},
    {cpr::ErrorCode::PROXY_RESOLUTION_FAILURE, "proxy resolution failure"},
    {cpr::ErrorCode::SSL_CONNECT_ERROR, "SSL connect error"},
    {cpr::ErrorCode::SSL_LOCAL_CERTIFICATE_ERROR, "SSL local certificate error"},
    {cpr::ErrorCode::SSL_REMOTE_CERTIFICATE_ERROR, "SSL remote certificat error"},
    {cpr::ErrorCode::SSL_CACERT_ERROR, "SSL cacert error"},
    {cpr::ErrorCode::GENERIC_SSL_ERROR, "generic SSL error"},
    {cpr::ErrorCode::UNSUPPORTED_PROTOCOL, "unsupported protocol"},
    {cpr::ErrorCode::UNKNOWN_ERROR, "unknown error"},
};

bool RestServer::authenticate_user(const std::string& userName,
                                   const std::string& passwd) {
  std::string const loggable =
      Catalog_Namespace::g_log_user_id ? std::string("") : userName + ' ';
  LOG(INFO) << " User " << loggable << "connecting with REST authentication";

  auto response = cpr::Post(cpr::Url{authMetadata_->restUrl},
                            cpr::Timeout{5000},
                            cpr::Parameters{{"email_address", userName},
                                            {"password", passwd},
                                            {"token", authMetadata_->restToken}});
  if (response.status_code != 200) {
    auto error = cprErrors.find(response.error.code);
    if (error != cprErrors.end()) {
      throw std::runtime_error(error->second + ", server: " + authMetadata_->restUrl);
    } else {
      throw std::runtime_error(
          "failed to authenticate, status code: " + std::to_string(response.status_code) +
          ", text: " + response.text);
    }
  }
  rapidjson::Document metadata;
  metadata.Parse(response.text.c_str());
  const auto& data = metadata["data"];
  if (!data.IsArray()) {
    throw std::runtime_error("improperly formatted JSON returned");
  }
  for (auto d = data.Begin(); d != data.End(); ++d) {
    auto& auth = (*d)["authenticated"];
    if (auth.IsBool()) {
      return auth.GetBool();
    }
  }
  return false;
}
