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
    const auto entry = store_->getEntryForDeploymentId(request.old_deployment_id);
    if (entry.has_value()) {
      store_->deleteEntry(entry.value());
      LOG(INFO) << "Deleted entry for old deployment ID: " << request.old_deployment_id;
    }
  }

  auto entry = store_->getEntryForLicenseKey(request.license_key);
  if (entry.has_value()) {
    if (entry.value().deployment_id != request.deployment_id) {
      throw_license_server_exception(
          "Multiple deployments are not allowed for this license key.");
    }
  } else {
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

    store_->addEntry({request.deployment_id, request.license_key});
    LOG(INFO) << "Added a new entry for deployment ID: " << request.deployment_id;
  }

  LOG(INFO) << "Successfully validated deployment ID: " << request.deployment_id;

  // TODO: Implement request/response signing
}

void LicenseServerHandler::deregister_deployment(const std::string& deployment_id) {
  const auto entry = store_->getEntryForDeploymentId(deployment_id);
  if (entry.has_value()) {
    store_->deleteEntry(entry.value());
    LOG(INFO) << "Deregistered deployment ID: " << deployment_id;
  } else {
    throw_license_server_exception("No entry found for deployment ID: " + deployment_id);
  }
}
