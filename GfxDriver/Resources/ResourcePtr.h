/*
 * @file   ResourcePtr.h
 * @author Steve Blackmon <steve.blackmon@omnisci.com>
 * @brief  Graphics resource unique and shared pointer wrapper
 * @description Graphics resources require complex lifetime management that
 *              goes beyond standard memory objects, including host / device
 *              synchronization. This requires creation and destruction to be
 *              carefully managed at a system level. To help prevent leaks,
 *              leverage unique_ptr and shared_ptr with a custom deleter. The
 *              deleter uses a private "cookie" only accessible by the
 *              ResourceManager to enforce usage of the proper resource sinks.
 *              Failure to properly destroy a resource will result in an CHECK
 *              when the pointer expires.
 *
 *              Along with the Deleter functor, there are alias templates for
 *              unique_ptr and shared_ptr, along with a set of make_resource_ptr
 *              helper functions to simplify construction and improve exception
 *              safety.
 */
#pragma once

#include <memory>
#include <type_traits>

#include "GfxDriver/Resources/Resource.h"
#include "Shared/Logger.h"

namespace GfxDriver {

class ResourceManager;

template <typename T>
struct ResourceDeleter {
  ResourceDeleter() = default;
  void operator()(T* r) {
#ifndef __CUDACC__
    CHECK(allow_delete_) << "Resource leak, use appropriate ResourceManager sink";
#else
    CHECK(allow_delete_);
#endif
  }

 private:
  bool allow_delete_{false};
  friend class ResourceManager;
};

// The deleter must be default constructible for resource_ptr to work with
// standard containers
static_assert(std::is_default_constructible<ResourceDeleter<void*>>::value,
              "ResourceDeleter must be default constructible");

template <typename RESOURCE_TYPE>
using resource_ptr = std::unique_ptr<RESOURCE_TYPE, ResourceDeleter<RESOURCE_TYPE>>;

// Shared_resource_ptrs should only be constructed by converting a resource_ptr
// As with any shared_ptr, the Deleter will be handled automatically so it doesn't
// need to be respecified
template <typename RESOURCE_TYPE>
using shared_resource_ptr = std::shared_ptr<RESOURCE_TYPE>;

//
// make_resource_ptr helpers
//

// Construct a new object forwarding ctor arguments to new. Usage is intended for wrapped
// resource types that add meta information to more generic types (e.g. BufferWrapper and
// Buffer)
template <typename RESOURCE_TYPE, typename CREATE_TYPE, typename... ARGS>
inline resource_ptr<RESOURCE_TYPE> make_resource_ptr(ARGS&&... args) {
  return resource_ptr<RESOURCE_TYPE>(new CREATE_TYPE(std::forward<ARGS>(args)...));
}

// Wrap a constructed resource in a resource_ptr of the same type (will deduce
// RESOURCE_TYPE from the passed pointer's type)
template <typename RESOURCE_TYPE>
inline resource_ptr<RESOURCE_TYPE> make_resource_ptr(RESOURCE_TYPE* r) {
  ResourceDeleter<RESOURCE_TYPE> del;
  return resource_ptr<RESOURCE_TYPE>(r, del);
}

// Wrap a constructed resource of BASE type in resource_ptr of RESOURCE type with
// automatic static_casting. Requires explicit RESOURCE_TYPE declaration
template <typename RESOURCE_TYPE, typename RESOURCE_BASE>
inline resource_ptr<RESOURCE_TYPE> make_resource_ptr(RESOURCE_BASE* r) {
  ResourceDeleter<RESOURCE_TYPE> del;
  return resource_ptr<RESOURCE_TYPE>(static_cast<RESOURCE_TYPE*>(r), del);
}

//
// make_shared_resource_ptr helpers
//
//  Since we currently do not make use of shared_resource_ptr, only a single helper
//  is provided to allow testing the mechanism. When we need to take advantage of
//  of shared resources these can be expanded if needed.

template <typename RESOURCE_TYPE>
shared_resource_ptr<RESOURCE_TYPE> make_shared_resource_ptr(
    resource_ptr<RESOURCE_TYPE>&& p) {
  // shared_ptr's constructor will handle the deleter for us, but check the typeid
  // for safety
  CHECK(typeid(p.get_deleter()) == typeid(ResourceDeleter<RESOURCE_TYPE>));
  return shared_resource_ptr<RESOURCE_TYPE>(std::move(p));
};

}  // namespace GfxDriver
