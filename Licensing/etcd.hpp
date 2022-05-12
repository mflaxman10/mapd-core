/*
 * Copyright 2022 HEAVY.AI, Inc.
 */

extern "C" void etcd_onMemberUpdate_thunk(void* self,
                                          char* member_name,
                                          char* hostip_cstr,
                                          int port);
