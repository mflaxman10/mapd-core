#ifndef RESTSERVER_H
#define RESTSERVER_H

#include "Catalog/AuthMetadata.h"

#include <string>
#include <glog/logging.h>

class RestServer {
 public:
  RestServer();
  RestServer(const AuthMetadata& authMetadata);
  bool authenticate_user(const std::string& userName, const std::string& passwd);
  bool inUse();

 private:
  AuthMetadata authMetadata_;
  bool restInUse_;
};

#endif /* RESTSERVER_H */
