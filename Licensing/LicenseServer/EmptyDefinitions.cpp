/*
 * Copyright 2024 HEAVY.AI, Inc.
 */

#include <string>

// Empty definition for AWS server validation.
bool validate_server(std::string const&) {
  return true;
};

// cgo requires this function to be defined when linking libjwt. However, the license
// server does not use etcd.
extern "C" void etcd_onMemberUpdate_thunk(void* self,
                                          char* member_name,
                                          char* hostip_cstr,
                                          int port) {}
