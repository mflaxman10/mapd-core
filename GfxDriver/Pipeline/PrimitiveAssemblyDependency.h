#pragma once

#include <unordered_set>

#include "GfxDriver/Pipeline/PrimitiveAssembly.h"

namespace GfxDriver {

class PrimitiveAssemblyDependency {
 public:
  ~PrimitiveAssemblyDependency() { removeAllDependents(); }

  void removeAllDependents() {
    for (auto const& pa_ptr : dependent_ptrs_) {
      pa_ptr->removeDependency(this);
    }
    dependent_ptrs_.clear();
  }

  void markPrimitiveAssembliesDirty() {
    for (auto const& pa_ptr : dependent_ptrs_) {
      pa_ptr->markDirty();
    }
  }

  void addDependent(PrimitiveAssembly* pa_ptr) { dependent_ptrs_.insert(pa_ptr); }

  void removeDependent(PrimitiveAssembly* pa_ptr) { dependent_ptrs_.erase(pa_ptr); }

 private:
  std::unordered_set<PrimitiveAssembly*> dependent_ptrs_;
};

}  // namespace GfxDriver
