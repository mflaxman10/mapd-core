/*
 * Copyright 2021 OmniSci, Inc.
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#pragma once
#include <aws/core/Aws.h>
#include <aws/core/auth/AWSCredentialsProvider.h>
#include <aws/s3/S3Client.h>
#include <aws/sts/STSClient.h>
#include <aws/sts/model/Credentials.h>
#include <aws/sts/model/GetSessionTokenRequest.h>
#include <gtest/gtest.h>

#include "Catalog/ForeignServer.h"
#include "DataMgr/ForeignStorage/ee/S3Utils.h"

bool is_valid_aws_key(std::pair<std::string, std::string> key) {
  return (key.first.size() > 0) && (key.second.size() > 0);
}
// Extract AWS key from environment (either environment variables or user profile file)
std::pair<std::string, std::string> get_aws_keys_from_env() {
  std::string user_key;
  std::string secret_key;
  Aws::Auth::EnvironmentAWSCredentialsProvider env_provider;

  user_key = env_provider.GetAWSCredentials().GetAWSAccessKeyId();
  secret_key = env_provider.GetAWSCredentials().GetAWSSecretKey();

  if (!is_valid_aws_key({user_key, secret_key})) {
    auto file_provider =
        Aws::Auth::ProfileConfigFileAWSCredentialsProvider("omnisci_test");
    user_key = file_provider.GetAWSCredentials().GetAWSAccessKeyId();
    secret_key = file_provider.GetAWSCredentials().GetAWSSecretKey();
  }

  return {user_key, secret_key};
}

Aws::STS::Model::Credentials generate_sts_credentials(
    const std::pair<std::string, std::string>& source_key,
    const foreign_storage::ForeignServer* server_options,
    const int duration_seconds = 900) {
  const auto credentials =
      Aws::Auth::SimpleAWSCredentialsProvider(source_key.first, source_key.second)
          .GetAWSCredentials();
  CHECK(!credentials.IsExpiredOrEmpty())
      << "Failed to get AWSCredentials which are expired or empty";
  CHECK(server_options) << "AWS STSClient requires a client configuration.";

  /* Session Tokens created by IAM users range from 900s to 129,600s.
   * Session Tokens created by AWS account owners range from 900s to 3,600s
   * If the duration_seconds is > 3600s for an AWS account owner, then
   * duration_seconds is defaulted to 3,600s */
  Aws::STS::Model::GetSessionTokenRequest session_token_request;
  session_token_request.SetDurationSeconds(
      std::min(129600, std::max(900, duration_seconds)));
  return Aws::STS::STSClient(credentials, foreign_storage::get_s3_config(server_options))
      .GetSessionToken(session_token_request)
      .GetResult()
      .GetCredentials();
}
