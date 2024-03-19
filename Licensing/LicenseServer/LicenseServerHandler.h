/*
 * Copyright 2024 HEAVY.AI, Inc.
 */

#pragma once

#include "DeploymentEventStore.h"
#include "Licensing/Licensing.h"
#include "gen-cpp/LicenseServer.h"

class LicenseServerHandler : public LicenseServerIf {
 public:
  LicenseServerHandler(Licensing::License&& license,
                       std::unique_ptr<DeploymentEventStore> store);

  void validate_license(const TValidationRequest& request) override;
  void deregister_deployment(const TDeregisterRequest& request) override;

 private:
  const Licensing::License license_;
  std::unique_ptr<DeploymentEventStore> store_;
};
