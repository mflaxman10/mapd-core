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
#include <aws/core/Aws.h>
#include <aws/core/auth/AWSCredentialsProvider.h>
#include <aws/s3/S3Client.h>
#include <aws/s3/model/GetObjectRequest.h>

namespace foreign_storage {

struct ForeignServer;
struct UserMapping;

Aws::Client::ClientConfiguration get_s3_config(const ForeignServer* server_options);

Aws::S3::Model::GetObjectRequest create_request(const std::string& bucket_name,
                                                const std::string& obj_name,
                                                size_t start = 0,
                                                size_t end = 0);
inline std::string get_access_error_message(const std::string& bucket,
                                            const std::string& object_name,
                                            const std::string& exception_name,
                                            const std::string& message) {
  return "Unable to access s3 file: " + bucket + "/" + object_name + ". " +
         exception_name + ": " + message;
}

std::shared_ptr<Aws::Auth::AWSCredentialsProvider> get_credentials(
    const UserMapping* user_mapping);

}  // namespace foreign_storage
