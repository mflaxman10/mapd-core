/*
 * Copyright 2024 HEAVY.AI, Inc.
 */

#include "DeploymentEventStore.h"

void LocalDeploymentEventStore::addEntry(
    const DeploymentEventStore::DeploymentEvent& deployment_event) {
  store_[deployment_event.license_key] = deployment_event;
}

void LocalDeploymentEventStore::deleteEntry(
    const DeploymentEventStore::DeploymentEvent& deployment_event) {
  store_.erase(deployment_event.license_key);
}

void LocalDeploymentEventStore::updateDeploymentId(const std::string& old_deployment_id,
                                                   const std::string& new_deployment_id) {
  for (auto& [license_key, entry] : store_) {
    if (entry.deployment_id == old_deployment_id) {
      entry.deployment_id = new_deployment_id;
      break;
    }
  }
}

std::optional<DeploymentEventStore::DeploymentEvent>
LocalDeploymentEventStore::getEntryForLicenseKey(const std::string& license_key) const {
  if (const auto it = store_.find(license_key); it != store_.end()) {
    return it->second;
  }
  return {};
}

std::optional<DeploymentEventStore::DeploymentEvent>
LocalDeploymentEventStore::getEntryForDeploymentId(
    const std::string& deployment_id) const {
  for (auto& [license_key, entry] : store_) {
    if (entry.deployment_id == deployment_id) {
      return entry;
    }
  }
  return {};
}
