/*
 * Copyright 2022 HEAVY.AI, Inc.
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

#if defined(HAVE_AWS_S3)
#include <mutex>
#include <string>
#include <unordered_map>

#include <arrow/filesystem/s3fs.h>

#include "Logger/Logger.h"

namespace foreign_storage {

// Resolves the true home region of an S3 bucket via Arrow's unsigned
// bucket-region probe (a HEAD against the global endpoint, reading the
// x-amz-bucket-region response header that S3 returns even on 301/403).
//
// The AWS_REGION foreign server option is a per-server pin baked into the
// Arrow S3 client at construction; S3 cross-region 301 redirects are not
// followed by that client, so a mis-pinned region makes every object
// request fail. Probing the bucket once per process and overriding the pin
// makes region configuration advisory rather than fatal.
//
// The configured region is returned unchanged when probing is inappropriate
// (custom endpoint override, e.g. S3-compatible object stores that do not
// issue region redirects) or when the probe fails, so behavior in those
// cases is identical to not probing at all. Successful probes are cached
// per bucket for the process lifetime; failures are not cached, so a
// transient network error does not permanently disable resolution.
inline std::string resolve_s3_bucket_region(const std::string& configured_region,
                                            const std::string& bucket,
                                            const std::string& endpoint_override) {
  if (bucket.empty() || !endpoint_override.empty()) {
    return configured_region;
  }
  static std::mutex cache_mutex;
  static std::unordered_map<std::string, std::string> region_cache;
  {
    std::lock_guard<std::mutex> lock(cache_mutex);
    const auto itr = region_cache.find(bucket);
    if (itr != region_cache.end()) {
      return itr->second;
    }
  }
  auto result = arrow::fs::ResolveS3BucketRegion(bucket);
  if (!result.ok()) {
    LOG(WARNING) << "Unable to resolve region for S3 bucket '" << bucket
                 << "'; falling back to configured region '" << configured_region
                 << "'. Probe error: " << result.status().message();
    return configured_region;
  }
  const auto resolved = result.ValueOrDie();
  if (resolved != configured_region) {
    LOG(INFO) << "Resolved region '" << resolved << "' for S3 bucket '" << bucket
              << "', overriding configured region '" << configured_region << "'";
  }
  std::lock_guard<std::mutex> lock(cache_mutex);
  region_cache[bucket] = resolved;
  return resolved;
}

}  // namespace foreign_storage
#endif  // defined(HAVE_AWS_S3)
