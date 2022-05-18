/*
 * Copyright (C) 2022 HEAVY.AI, Inc.
 */

#include <boost/algorithm/string.hpp>
#include <boost/algorithm/string/split.hpp>
#include <iostream>
#include <string>
#include <vector>

#include "cpr/cpr.h"
#include "rapidjson/document.h"

#include "Licensing/AWSMarketplace.h"
#include "Licensing/AWSProductCodes.h"
#include "Licensing/Licensing.h"
#include "QueryEngine/JsonAccessors.h"

std::string const HEAVYAI_AWS_ISSUER = "HEAVYAI-AWS";

bool is_valid_product_code(const rapidjson::Document& doc,
                           const std::vector<std::string>& validProductCodes) {
  // Assume valid if no product codes provided to build
  if (validProductCodes.size() == 0 ||
      (validProductCodes.size() == 1 && validProductCodes[0] == "")) {
    return true;
  }
  const auto& productCodes = field(doc, "marketplaceProductCodes");
  if (productCodes.IsNull()) {
    return false;  // Print no error message for null, same as an empty array.
  }
  if (!productCodes.IsArray()) {
    throw std::runtime_error(
        "AWS: marketplaceProductCodes from instance metadata should be an array");
  }
  for (auto bp = productCodes.Begin(); bp != productCodes.End(); ++bp) {
    for (auto validProductCode : validProductCodes) {
      if (validProductCode == bp->GetString()) {
        return true;
      }
    }
  }
  return false;
}

rapidjson::Document download_instance_metadata() {
  // auto d =
  // cpr::Get(cpr::Url{"http://andrew-testing.frontend.builds.mapd.com/aws/rhel/document"});
  auto d = cpr::Get(
      cpr::Url{"http://169.254.169.254/latest/dynamic/instance-identity/document"},
      cpr::Timeout{5000});
  if (d.status_code != 200) {
    if (d.error.code == cpr::ErrorCode::OPERATION_TIMEDOUT) {
      throw std::runtime_error("AWS: could not contact instance metadata server");
    } else {
      throw std::runtime_error("AWS: failed to download instance metadata");
    }
  }
  rapidjson::Document metadata;
  metadata.Parse(d.text.c_str());
  return metadata;
}

#if defined(HAVE_LICENSING) && !defined(OMNISCI_TEST)
bool validate_server(std::string const& issuer) {
  if (issuer == HEAVYAI_AWS_ISSUER) {
    std::vector<std::string> productCodes;
    boost::split(productCodes, AWS_PRODUCT_CODES, boost::is_any_of(","));
    auto metadata = download_instance_metadata();
    return is_valid_product_code(metadata, productCodes);
  }
  return true;
}
#endif
