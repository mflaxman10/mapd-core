/*
 * Copyright 2019 OmniSci, Inc.
 */

extern "C" void etcd_onLeader_thunk(void* self);
extern "C" void etcd_onMemberUpdate_thunk(void* self,
                                          char* member_name,
                                          char* hostip_cstr,
                                          int port);
