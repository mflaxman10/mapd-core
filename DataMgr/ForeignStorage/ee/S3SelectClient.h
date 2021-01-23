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
#include <aws/s3/model/SelectObjectContentRequest.h>
#include "Catalog/ForeignServer.h"
namespace foreign_storage {

using S3ScanRange = std::optional<std::pair<size_t, size_t>>;

// Wrapper for S3 CSV select, returning sets of columns or stats in text form
class S3SelectClient {
 public:
  S3SelectClient(const std::string& obj_key,
                 const ForeignServer* server_options,
                 std::shared_ptr<Aws::Auth::AWSCredentialsProvider> aws_credentials,
                 bool has_header = true);

  // Get num rows in scan range
  int getNumRows(S3ScanRange range = std::nullopt) const;
  // Get num rows in scan range
  std::vector<int> getNumRows(std::vector<S3ScanRange> ranges) const;
  // Get columns as comma seperated text
  std::string getColumns(const std::vector<int>& column_ids,
                         S3ScanRange range = std::nullopt) const;

  // Get columns stats as comma seperated text
  std::string getStats(const std::vector<std::pair<int, std::string>>& column_id_types,
                       S3ScanRange range = std::nullopt) const;

  // Get total size of file
  size_t getSize() const;

 private:
  Aws::S3::Model::SelectObjectContentRequest createRequest(
      std::string sql,
      S3ScanRange range = std::nullopt) const;

  std::string getSelectResult(Aws::S3::Model::SelectObjectContentRequest& request) const;
  std::vector<std::string> getSelectResults(
      std::vector<Aws::S3::Model::SelectObjectContentRequest>& requests) const;

  std::unique_ptr<Aws::S3::S3Client> s3_client_;
  std::string obj_key_;
  std::string bucket_name_;
  bool has_header_;
};
}  // namespace foreign_storage
