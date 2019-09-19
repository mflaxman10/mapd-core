#pragma once

#include <unordered_set>

#include "GfxDriver/Pipeline/PrimitiveAssembly.h"

namespace GfxDriver {

class PrimitiveAssemblyDependency {
 public:
  ~PrimitiveAssemblyDependency() { removeAllDependents(); }

  void removeAllDependents() {
    for (auto const& dependent : dependents_) {
      dependent->removeDependency(this);
    }
    dependents_.clear();
  }

  void markPrimitiveAssembliesDirty() {
    for (auto const& dependent : dependents_) {
      dependent->markDirty();
    }
  }

  void addDependent(PrimitiveAssembly* dependent) { dependents_.insert(dependent); }

  void removeDependent(PrimitiveAssembly* dependent) { dependents_.erase(dependent); }

 private:
  std::unordered_set<PrimitiveAssembly*> dependents_;
};

}  // namespace GfxDriver
