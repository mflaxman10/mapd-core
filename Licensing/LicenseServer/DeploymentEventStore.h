/*
 * Copyright 2024 HEAVY.AI, Inc.
 */

#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

class DeploymentEventStore {
 public:
  struct DeploymentEvent {
    std::string deployment_id;
    std::string license_key;
    uint32_t num_gpus;
  };

  virtual ~DeploymentEventStore() {}

  virtual void addEntry(const DeploymentEvent& deployment_event) = 0;
  virtual bool deleteEntryForDeploymentAndLicense(
      const DeploymentEvent& deployment_event) = 0;
  virtual const std::vector<DeploymentEvent>& getEntriesForLicenseKey(
      const std::string& license_key) = 0;
  virtual std::optional<DeploymentEvent> getEntryForDeploymentAndLicense(
      const DeploymentEvent& deployment_event) const = 0;
};

class LocalDeploymentEventStore : public DeploymentEventStore {
 public:
  void addEntry(const DeploymentEvent& deployment_event) override;
  bool deleteEntryForDeploymentAndLicense(
      const DeploymentEvent& deployment_event) override;
  const std::vector<DeploymentEvent>& getEntriesForLicenseKey(
      const std::string& license_key) override;
  std::optional<DeploymentEvent> getEntryForDeploymentAndLicense(
      const DeploymentEvent& deployment_event) const override;

 private:
  std::map<std::string, std::vector<DeploymentEvent>> store_;
};

// TODO: Add a store for the cloud use case.
