/*
 * Copyright 2024 HEAVY.AI, Inc.
 */

#pragma once

#include <map>
#include <optional>
#include <string>

class DeploymentEventStore {
 public:
  struct DeploymentEvent {
    std::string deployment_id;
    std::string license_key;
  };

  virtual ~DeploymentEventStore() {}

  virtual void addEntry(const DeploymentEvent& deployment_event) = 0;
  virtual void deleteEntry(const DeploymentEvent& deployment_event) = 0;
  virtual void updateDeploymentId(const std::string& old_deployment_id,
                                  const std::string& new_deployment_id) = 0;
  virtual std::optional<DeploymentEvent> getEntryForLicenseKey(
      const std::string& license_key) const = 0;
  virtual std::optional<DeploymentEvent> getEntryForDeploymentId(
      const std::string& deployment_id) const = 0;
};

class LocalDeploymentEventStore : public DeploymentEventStore {
 public:
  void addEntry(const DeploymentEvent& deployment_event) override;
  void deleteEntry(const DeploymentEvent& deployment_event) override;
  void updateDeploymentId(const std::string& old_deployment_id,
                          const std::string& new_deployment_id) override;
  std::optional<DeploymentEvent> getEntryForLicenseKey(
      const std::string& license_key) const override;
  std::optional<DeploymentEvent> getEntryForDeploymentId(
      const std::string& deployment_id) const override;

 private:
  std::map<std::string, DeploymentEvent> store_;
};

// TODO: Add a store for the cloud use case.
