/*
 * Copyright 2024 HEAVY.AI, Inc.
 */

#include <thrift/protocol/TBinaryProtocol.h>
#include <thrift/server/TThreadedServer.h>
#include <thrift/transport/TBufferTransports.h>
#include <thrift/transport/TServerSocket.h>

#include "CommandLineOptions.h"
#include "LicenseServerHandler.h"
#include "Licensing/Licensing.h"
#include "Shared/ThriftOutput.h"
#include "Logger/Logger.h"

int main(int argc, char** argv) {
  if (Licensing::get_host_id().empty()) {
    throw std::runtime_error(
        "Host ID cannot be generated for this machine. Please ensure that the license "
        "server is launched by a superuser (e.g. using sudo).");
  }

  const Licensing::CommandLineOptions options{argc, argv};

  LOG(INFO) << "Starting License Server on port " << options.getPort();
  if (!options.isThriftLogsEnabled()) {
    heavyai::set_thrift_output_function([](const char* msg) {});
  }

  Licensing::License license;
#ifdef ENABLE_LICENSE_TESTING
  const auto& file_path = options.getTestLicensePublicKeyFilePath();
  if (file_path.has_value()) {
    license.setTestPublicKey(file_path.value());
  }
#endif
  auto handler = std::make_shared<LicenseServerHandler>(
      std::move(license), std::make_unique<LocalDeploymentEventStore>());
  auto processor = std::make_shared<LicenseServerProcessor>(handler);
  auto server_socket =
      std::make_shared<::apache::thrift::transport::TServerSocket>(options.getPort());
  auto transport_factory =
      std::make_shared<::apache::thrift::transport::TBufferedTransportFactory>();
  auto protocol_factory =
      std::make_shared<::apache::thrift::protocol::TBinaryProtocolFactory>();

  // TODO: Add TLS support

  ::apache::thrift::server::TThreadedServer server(
      processor, server_socket, transport_factory, protocol_factory);
  server.serve();

  return 0;
}
