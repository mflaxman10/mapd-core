/*
 * Copyright 2022 HEAVY.AI, Inc.
 */

#ifndef RESTSERVER_H
#define RESTSERVER_H

#include "Catalog/AuthMetadata.h"

#include <string>

class RestServer {
 public:
  RestServer();
  RestServer(const AuthMetadata& authMetadata);
  bool authenticate_user(const std::string& userName, const std::string& passwd);
  bool inUse();

 private:
  const AuthMetadata* authMetadata_;
  bool restInUse_;
};

#endif /* RESTSERVER_H */
