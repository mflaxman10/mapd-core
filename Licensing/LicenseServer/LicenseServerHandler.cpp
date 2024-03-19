/*
 * Copyright 2024 HEAVY.AI, Inc.
 */

#include "LicenseServerHandler.h"

#include "Logger/Logger.h"

namespace {
const std::string kLicenseServerValidationType{"LICENSE_SERVER"};

void throw_license_server_exception(const std::string& error_message) {
  LOG(ERROR) << error_message;

  TLicenseServerException exception;
  exception.error_msg = error_message;
  throw exception;
}

DeploymentEventStore::DeploymentEvent create_deployment_event(
    const TValidationRequest& request) {
  if (request.num_gpus_in_use < 0) {
    std::stringstream ss;
    ss << "Invalid num_gpus_in_use value (" << request.num_gpus_in_use
       << ") set in request.";
    throw_license_server_exception(ss.str());
  }
  return {request.deployment_id, request.license_key, uint32_t(request.num_gpus_in_use)};
}
}  // namespace

LicenseServerHandler::LicenseServerHandler(Licensing::License&& license,
                                           std::unique_ptr<DeploymentEventStore> store)
    : license_(std::move(license)), store_(std::move(store)) {}

void LicenseServerHandler::validate_license(const TValidationRequest& request) {
  if (request.deployment_id.empty()) {
    throw_license_server_exception("Deployment ID cannot be empty.");
  }

  if (request.license_key.empty()) {
    throw_license_server_exception("License key cannot be empty.");
  }

  if (!request.old_deployment_id.empty() &&
      request.old_deployment_id != request.deployment_id) {
    // This can happen when the HeavyDB server does not shut down properly and still keeps
    // the old deployment ID.
    if (store_->deleteEntryForDeploymentAndLicense(
            {request.old_deployment_id, request.license_key})) {
      LOG(INFO) << "Deleted entry for old deployment ID: " << request.old_deployment_id;
    }
  }

  Licensing::License license;
  try {
    license.updateClaims(request.license_key, true, true);
  } catch (const Licensing::HostIdMismatchException& e) {
    throw_license_server_exception(
        "License key cannot be used for license server validation.");
  } catch (const std::exception& e) {
    throw_license_server_exception("License key could not be processed: " +
                                   std::string{e.what()});
  }

  const auto claims = license.getClaims();
  if (claims.validation_type != kLicenseServerValidationType) {
    throw_license_server_exception(
        "License key cannot be used for license server validation.");
  }

  const auto host_id = Licensing::get_host_id();
  CHECK(!host_id.empty());
  if (claims.license_server_host_id != host_id) {
    LOG(ERROR) << "HostID mismatch. Expected HostID: " << host_id
               << ", License HostID Claim: " << claims.license_server_host_id;
    throw_license_server_exception("License key has the wrong host ID.");
  }

  auto entries = store_->getEntriesForLicenseKey(request.license_key);

  if (claims.num_nodes > 0 && entries.size() == size_t(claims.num_nodes)) {
    const auto entry = store_->getEntryForDeploymentAndLicense(
        {request.deployment_id, request.license_key});
    if (!entry.has_value()) {
      throw_license_server_exception(
          "The maximum number of allowed deployments has been exceeded for this license "
          "key.");
    }
  }

  if (claims.num_gpus > 0) {
    uint32_t total_num_gpus{0};
    for (const auto& entry : entries) {
      if (entry.deployment_id != request.deployment_id) {
        total_num_gpus += entry.num_gpus;
      }
    }
    if (total_num_gpus + request.num_gpus_in_use > uint32_t(claims.num_gpus)) {
      throw_license_server_exception(
          "The maximum number of allowed GPUs across all deployments has been exceeded "
          "for this license key.");
    }
  }

  store_->addEntry(create_deployment_event(request));
  LOG(INFO) << "Added a new entry for deployment ID: " << request.deployment_id;

  LOG(INFO) << "Successfully validated deployment ID: " << request.deployment_id;

  // TODO: Implement request/response signing
}

void LicenseServerHandler::deregister_deployment(const TDeregisterRequest& request) {
  if (store_->deleteEntryForDeploymentAndLicense(
          {request.deployment_id, request.license_key})) {
    LOG(INFO) << "Deregistered deployment ID: " << request.deployment_id;
  } else {
    throw_license_server_exception("No entry found for deployment ID: " +
                                   request.deployment_id);
  }
}
