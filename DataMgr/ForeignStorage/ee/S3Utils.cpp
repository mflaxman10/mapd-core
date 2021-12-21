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

#include "DataMgr/ForeignStorage/ee/S3Utils.h"

#include <aws/core/auth/AWSCredentialsProviderChain.h>
#include <aws/s3/model/ListObjectsV2Request.h>
#include <boost/filesystem.hpp>

#include "Catalog/ForeignServer.h"
#include "Catalog/ForeignTable.h"
#include "Catalog/ee/UserMapping.h"
#include "DataMgr/ForeignStorage/AbstractFileStorageDataWrapper.h"
#include "DataMgr/ForeignStorage/ForeignStorageException.h"
#include "DataMgr/ForeignStorage/S3FilePathUtil.h"
#include "DataMgr/OmniSciAwsSdk.h"

extern bool g_allow_s3_server_privileges;

namespace foreign_storage {

Aws::Client::ClientConfiguration get_s3_config(const ForeignServer* server_options) {
  Aws::Client::ClientConfiguration s3_config;
  s3_config.region =
      server_options->options.find(AbstractFileStorageDataWrapper::AWS_REGION_KEY)
          ->second;
  auto ssl_config = omnisci_aws_sdk::get_ssl_config();
  s3_config.caPath = ssl_config.ca_path;
  s3_config.caFile = ssl_config.ca_file;
  return s3_config;
}

Aws::S3::Model::GetObjectRequest create_request(const std::string& bucket_name,
                                                const std::string& obj_name,
                                                size_t start,
                                                size_t end) {
  CHECK(start <= end);
  Aws::S3::Model::GetObjectRequest object_request;
  object_request.WithBucket(bucket_name).WithKey(obj_name);
  if (end > 0) {
    object_request.SetRange(std::string("bytes=") + std::to_string(start) + "-" +
                            std::to_string(end));
  }
  return object_request;
}

std::shared_ptr<Aws::Auth::AWSCredentialsProvider> get_credentials(
    const UserMapping* user_mapping) {
  if (user_mapping) {
    const auto options = user_mapping->getUnencryptedOptions();
    if (options.find(AbstractFileStorageDataWrapper::S3_ACCESS_KEY) != options.end() &&
        options.find(AbstractFileStorageDataWrapper::S3_SECRET_KEY) != options.end()) {
      if (options.find(AbstractFileStorageDataWrapper::S3_SESSION_TOKEN) !=
          options.end()) {
        return std::make_shared<Aws::Auth::SimpleAWSCredentialsProvider>(
            options.find(AbstractFileStorageDataWrapper::S3_ACCESS_KEY)->second,
            options.find(AbstractFileStorageDataWrapper::S3_SECRET_KEY)->second,
            options.find(AbstractFileStorageDataWrapper::S3_SESSION_TOKEN)->second);
      }
      return std::make_shared<Aws::Auth::SimpleAWSCredentialsProvider>(
          options.find(AbstractFileStorageDataWrapper::S3_ACCESS_KEY)->second,
          options.find(AbstractFileStorageDataWrapper::S3_SECRET_KEY)->second);
    }
  } else if (g_allow_s3_server_privileges) {
    return std::make_shared<Aws::Auth::DefaultAWSCredentialsProviderChain>();
  }
  return std::make_shared<Aws::Auth::AnonymousAWSCredentialsProvider>();
}

namespace {
Aws::S3::Model::ListObjectsV2Outcome s3_list_objects_v2(
    const std::unique_ptr<Aws::S3::S3Client>& s3_client,
    const Aws::S3::Model::ListObjectsV2Request& objects_request) {
  auto timer = DEBUG_TIMER(__func__);
  return s3_client->ListObjectsV2(objects_request);
}
}  // namespace

std::vector<S3FileInfo> list_files_s3(const std::unique_ptr<Aws::S3::S3Client>& s3_client,
                                      const std::string& prefix_name,
                                      const std::string& bucket_name,
                                      const ForeignTable* foreign_table) {
  Aws::S3::Model::ListObjectsV2Request objects_request;
  std::vector<S3FileInfo> file_infos;
  objects_request.WithBucket(bucket_name);
  objects_request.WithPrefix(prefix_name);
  auto list_objects_outcome = s3_list_objects_v2(s3_client, objects_request);
  if (list_objects_outcome.IsSuccess()) {
    auto object_list = list_objects_outcome.GetResult().GetContents();
    if (0 == object_list.size()) {
      throw_file_not_found_error(get_file_path(bucket_name, prefix_name));
    }

    if (foreign_table) {
      object_list = s3_objects_filter_sort_files(
          object_list,
          foreign_table->getOption(AbstractFileStorageDataWrapper::REGEX_PATH_FILTER_KEY),
          foreign_table->getOption(
              AbstractFileStorageDataWrapper::FILE_SORT_ORDER_BY_KEY),
          foreign_table->getOption(AbstractFileStorageDataWrapper::FILE_SORT_REGEX_KEY));
    }

    // Instantiate FileReaderS3 for each valid object
    for (auto const& obj : object_list) {
      std::string objkey = obj.GetKey().c_str();

      // skip keys with trailing / (directories) or basename with heading '.'
      // (hidden/system files)
      boost::filesystem::path path{objkey};
      if (0 == obj.GetSize()) {
        continue;
      }
      if ('/' == objkey.back()) {
        continue;
      }
      if ('.' == path.filename().string().front()) {
        continue;
      }
      file_infos.emplace_back(S3FileInfo(objkey, obj.GetSize()));
    }
  } else {
    if (list_objects_outcome.GetError().GetResponseCode() ==
        Aws::Http::HttpResponseCode::NOT_FOUND) {
      throw_file_not_found_error(get_file_path(bucket_name, prefix_name));
    } else {
      throw_file_access_error(
          get_file_path(bucket_name, prefix_name),
          get_error_message(list_objects_outcome.GetError().GetExceptionName(),
                            list_objects_outcome.GetError().GetMessage()));
    }
  }
  return file_infos;
}

}  // namespace foreign_storage
