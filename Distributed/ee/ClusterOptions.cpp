/*
 * Copyright 2019 OmniSci Technologies, Inc.
 *
 */

/*
 * @file    Cluster.cpp
 * Copyright (c) 2019 OmniSci Technologies, Inc.  All rights reserved.
 */

#include "ClusterOptions.h"

namespace Distributed {

AggregatorOptions::AggregatorOptions() {}

unsigned AggregatorOptions::leafConnTimeout() {
  return leaf_conn_timeout;
}

unsigned AggregatorOptions::leafRecvTimeout() {
  return leaf_recv_timeout;
}
unsigned AggregatorOptions::leafSendTimeout() {
  return leaf_send_timeout;
}

StringDictionaryOptions::StringDictionaryOptions() {}

ClusterOptions::ClusterOptions() {}

};  // namespace Distributed
