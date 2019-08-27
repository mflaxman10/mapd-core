/*
 * Copyright 2019 OmniSci Technologies, Inc.
 *
 */

/*
 * @file    Cluster.cpp
 * Copyright (c) 2019 OmniSci Technologies, Inc.  All rights reserved.
 */

#ifndef CLUSTEROPTIONS_H
#define CLUSTEROPTIONS_H

#include "LeafHostInfo.h"

namespace Distributed {

class AggregatorOptions {
 public:
  unsigned leafConnTimeout();
  unsigned leafRecvTimeout();
  unsigned leafSendTimeout();

 private:
  explicit AggregatorOptions();
  unsigned leaf_conn_timeout = LeafHostInfo::default_connect_timeout;
  unsigned leaf_recv_timeout = LeafHostInfo::default_send_timeout;
  unsigned leaf_send_timeout = LeafHostInfo::default_recv_timeout;

  friend class Cluster;
  friend class ClusterOptions;
};

class StringDictionaryOptions {
 public:
  bool cacheStringHash();

 private:
  explicit StringDictionaryOptions();
  bool cacheStringHash_ = false;
  friend class Cluster;
  friend class ClusterOptions;
};

class ClusterOptions {
 public:
  AggregatorOptions aggreatorOptions;
  StringDictionaryOptions stringDictionaryOptions;
  static constexpr bool default_dynamic = false;

 private:
  explicit ClusterOptions();
  friend class Cluster;
};

};  // namespace Distributed

#endif
