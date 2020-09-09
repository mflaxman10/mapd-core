#pragma once

#include <unordered_set>

#include "GfxDriver/Pipeline/PrimitiveAssembly.h"

namespace gfx {

class PrimitiveAssemblyDependency {
 public:
  ~PrimitiveAssemblyDependency() { removeAllDependents(); }

 protected:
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

 private:
  void addDependent(PrimitiveAssembly* dependent) const { dependents_.insert(dependent); }
  void removeDependent(PrimitiveAssembly* dependent) const {
    dependents_.erase(dependent);
  }

  mutable std::unordered_set<PrimitiveAssembly*> dependents_;

  friend class PrimitiveAssembly;
};

}  // namespace gfx
