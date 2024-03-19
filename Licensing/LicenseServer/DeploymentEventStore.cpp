/*
 * Copyright 2024 HEAVY.AI, Inc.
 */

#include "DeploymentEventStore.h"

void LocalDeploymentEventStore::addEntry(
    const DeploymentEventStore::DeploymentEvent& deployment_event) {
  deleteEntryForDeploymentAndLicense(deployment_event);
  store_[deployment_event.license_key].emplace_back(deployment_event);
}

bool LocalDeploymentEventStore::deleteEntryForDeploymentAndLicense(
    const DeploymentEventStore::DeploymentEvent& deployment_event) {
  auto& entries = store_[deployment_event.license_key];
  for (auto it = entries.begin(); it != entries.end(); it++) {
    if (it->deployment_id == deployment_event.deployment_id) {
      entries.erase(it);
      return true;
    }
  }
  return false;
}

const std::vector<DeploymentEventStore::DeploymentEvent>&
LocalDeploymentEventStore::getEntriesForLicenseKey(const std::string& license_key) {
  return store_[license_key];
}

std::optional<DeploymentEventStore::DeploymentEvent>
LocalDeploymentEventStore::getEntryForDeploymentAndLicense(
    const DeploymentEvent& deployment_event) const {
  if (const auto it = store_.find(deployment_event.license_key); it != store_.end()) {
    for (const auto& entry : it->second) {
      if (entry.deployment_id == deployment_event.deployment_id) {
        return entry;
      }
    }
  }
  return {};
}
