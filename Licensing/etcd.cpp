/*
 * Copyright 2019 OmniSci, Inc.
 *
 */

#include "Licensing/etcd.hpp"

// goc tool requires the imported c code to be available
// as an object file, otherwise it won't link.
// So we provide one here in order for this module to link.
// The real implementaion of these function is elsewhere
// and will be linked in later. At some point
// we'll redo how be build the all golang sources.

extern "C" void etcd_onLeader_thunk(void* self) {}
extern "C" void etcd_onMemberUpdate_thunk(void* self,
                                          char* member_name,
                                          char* hostip_cstr,
                                          int port) {}
