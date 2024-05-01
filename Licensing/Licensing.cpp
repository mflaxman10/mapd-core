#include "Licensing/Licensing.h"
#include "Logger/Logger.h"
#include "Shared/StringTransform.h"
#include "Shared/SysDefinitions.h"
#include "Shared/ThriftClient.h"
#include "Shared/heavyai_shared_mutex.h"
#include "gen-cpp/LicenseServer.h"
#ifndef _WIN32
#include "libjwt.hpp"
#endif

#include "rapidjson/document.h"
#include "rapidjson/prettywriter.h"

#include <thrift/protocol/TBinaryProtocol.h>
#include <boost/algorithm/string.hpp>
#include <boost/algorithm/string/regex.hpp>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <sstream>
#include <vector>

#ifdef __linux__
#if defined(HAVE_LICENSING) && !defined(OMNISCI_TEST)
#include <cpuid.h>
#endif
#endif
#include <openssl/sha.h>

#if defined(HAVE_LICENSING) && !defined(OMNISCI_TEST)
#include "Licensing/AWSMarketplace.h"
#endif

#define CLAIMS_HAS_MEMBER(member, exp) \
  if (document.HasMember(member)) {    \
    exp;                               \
  }

namespace Licensing {

#ifndef _WIN32
static heavyai::shared_mutex claims_mutex_;
#endif

License::License(const std::string& license_path) {
  num_gpus_in_use_ = 0;
#ifndef _WIN32
  license_path_ = boost::filesystem::path(license_path);
  updateClaimsFromPath(license_path_.string());
#endif
}

void License::setNewClaims(const std::string& token_in,
                           const std::string& base_data_path) {
#if defined(HAVE_LICENSING) && !defined(OMNISCI_TEST)
  license_path_ =
      boost::filesystem::path(base_data_path) / shared::kDefaultLicenseFileName;
  auto token =
      boost::algorithm::erase_all_regex_copy(token_in, boost::regex("[[:space:]]"));
  boost::trim_if(token, boost::is_any_of("."));

  updateClaims(token);

  std::ofstream outfile;
  try {
    outfile.open(license_path_.string(), std::ios_base::out | std::ios_base::app);
    outfile << token << std::endl;
    outfile.close();
  } catch (std::exception& e) {
    throw std::runtime_error("Failed to write to license file");
  }

#endif  // HAVE_LICENSING
}

bool License::inStandardPeriod() const {
#if defined(HAVE_LICENSING) && !defined(OMNISCI_TEST)
  auto cur_ts = static_cast<long int>(std::time(0));
  return claims_.not_before < cur_ts && cur_ts < claims_.remind_start &&
         cur_ts < claims_.soft_exp && cur_ts < claims_.expires_at;
#else
  return true;
#endif  // HAVE_LICENSING
}

bool License::inValidPeriod() const {
#if defined(HAVE_LICENSING) && !defined(OMNISCI_TEST)
  auto cur_ts = static_cast<long int>(std::time(0));
  return claims_.not_before < cur_ts && cur_ts < claims_.expires_at;
#else
  return true;
#endif  // HAVE_LICENSING
}

bool License::inRemindPeriod() const {
#if defined(HAVE_LICENSING) && !defined(OMNISCI_TEST)
  auto cur_ts = static_cast<long int>(std::time(0));
  return claims_.remind_start < cur_ts && cur_ts < claims_.expires_at;
#else
  return false;
#endif  // HAVE_LICENSING
}

bool License::inSoftExpirationPeriod() const {
#if defined(HAVE_LICENSING) && !defined(OMNISCI_TEST)
  auto cur_ts = static_cast<long int>(std::time(0));
  return claims_.soft_exp < cur_ts && cur_ts < claims_.expires_at;
#else
  return false;
#endif  // HAVE_LICENSING
}

void License::updateClaimsFromPath(const std::string& license_path,
                                   bool ignore_expiration) {
  std::vector<std::string> licenses;
#if defined(HAVE_LICENSING) && !defined(OMNISCI_TEST)
  std::ifstream infile(license_path);
  std::string line;
  try {
    while (std::getline(infile, line, '\n')) {
      if (line.size() > 0) {
        licenses.push_back(line);
      }
    }
  } catch (std::exception& e) {
  }
  infile.close();

  if (licenses.size() > 0) {
    updateClaims(licenses.back(), ignore_expiration);
  }
#else
  updateClaims("");
#endif  // HAVE_LICENSING
}

#if defined(HAVE_LICENSING) && !defined(OMNISCI_TEST)
namespace {
const std::string kNodeLockedValidationType{"NODE_LOCKED"};
const std::string kLicenseServerValidationType{"LICENSE_SERVER"};
const std::string kProductSerialFilePath{"/sys/class/dmi/id/product_serial"};
const std::string kProductUuidFilePath{"/sys/class/dmi/id/product_uuid"};
constexpr int32_t kProductSerialFileId{1};
constexpr int32_t kProductUuidFileId{2};
constexpr uint32_t kCpuIdManufacturerInfoLevel{0};
constexpr uint32_t kCpuIdProcessorInfoLevel{1};
constexpr uint32_t kMinLicenseVersion{2};

void validate_host_id(const std::string& host_id_claim) {
  auto host_id = get_host_id();
  if (host_id.empty()) {
    throw std::runtime_error("Node locked licenses cannot be used on this machine.");
  }
  if (host_id != host_id_claim) {
    LOG(ERROR) << "HostID mismatch. Expected HostID: " << host_id
               << ", License HostID Claim: " << host_id_claim;
    throw Licensing::HostIdMismatchException("License is not valid for this machine.");
  }
}

#ifdef __linux__
std::string get_cpu_id(uint32_t level, bool skip_ebx_output) {
  std::string cpu_id;
  uint32_t eax{0}, ebx{0}, ecx{0}, edx{0};
  auto result = __get_cpuid(level, &eax, &ebx, &ecx, &edx);
  if (result && (eax != 0 || ebx != 0 || ecx != 0 || edx != 0)) {
    cpu_id = std::to_string(eax);
    if (!skip_ebx_output) {
      cpu_id += "-" + std::to_string(ebx);
    }
    cpu_id += "-" + std::to_string(ecx) + "-" + std::to_string(edx);
  } else {
    LOG(WARNING) << "Could not get CPU information for " << level
                 << ", result: " << result;
  }
  return cpu_id;
}
#endif

std::string sha256_hash_text(const std::string& plain_text) {
  if (plain_text.empty()) {
    LOG(WARNING) << "Empty hash plain text";
    return plain_text;
  }
  unsigned char hash[SHA256_DIGEST_LENGTH];
  auto result = SHA256(reinterpret_cast<const unsigned char*>(plain_text.c_str()),
                       plain_text.length(),
                       hash);
  if (result) {
    std::stringstream ss;
    for (int32_t i = 0; i < SHA256_DIGEST_LENGTH; i++) {
      ss << std::hex << std::setw(2) << std::setfill('0')
         << static_cast<int32_t>(hash[i]);
    }
    return ss.str();
  } else {
    throw std::runtime_error{"An error occurred when attempting to hash plain text."};
  }
}

// The file_id parameter is used for logging, since logging the file_path can leak
// implementation details.
std::string get_file_content(const std::string& file_path, int32_t file_id) {
  if (!std::filesystem::exists(file_path)) {
    LOG(WARNING) << "File does not exist. File id: " << file_id;
    return {};
  }
  std::ifstream file{file_path};
  if (!file.good()) {
    LOG(WARNING) << "An error occurred when attempting to open file. File id: "
                 << file_id;
    return {};
  }
  std::string file_content{std::istream_iterator<char>{file}, {}};
  if (file_content.empty()) {
    LOG(WARNING) << "File is empty. File id: " << file_id;
  }
  return file_content;
}

// Log messages are deliberately vague in this function in order to avoid leaking Host ID
// generation implementation details.
std::string generate_host_id() {
  LOG(INFO) << "Generating HostID";
  std::string host_id;
#ifdef __linux__
  auto host_id_component = get_cpu_id(kCpuIdManufacturerInfoLevel, false);
  if (host_id_component.empty()) {
    LOG(WARNING) << "Could not get HostID component (1). HostID could not be generated";
    return {};
  }
  host_id += host_id_component;

  // Skip non-static information that is contained in the EBX register.
  host_id_component = get_cpu_id(kCpuIdProcessorInfoLevel, true);
  if (host_id_component.empty()) {
    LOG(WARNING) << "Could not get HostID component (2). HostID could not be generated";
    return {};
  }
  host_id += ":" + host_id_component;
  host_id_component = get_file_content(kProductSerialFilePath, kProductSerialFileId);
  if (host_id_component.empty()) {
    // Serial number can be missing on some servers. However, a unique/host ID can still
    // be generated in this case if product UUID is present. Log a warning and proceed.
    LOG(WARNING) << "Could not get HostID component (3)";
  }
  host_id += ":" + host_id_component;
  host_id_component = get_file_content(kProductUuidFilePath, kProductUuidFileId);
  if (host_id_component.empty()) {
    LOG(WARNING) << "Could not get HostID component (4). HostID could not be generated";
    return {};
  }
  host_id += ":" + host_id_component;
  LOG(INFO) << "HostID generated";
#else
  LOG(WARNING) << "Host ID is not supported for this operating system.";
#endif
  return host_id;
}

std::shared_ptr<TBinaryProtocol> create_thrift_protocol(const std::string& hostname,
                                                        int32_t port) {
  auto client_connection = std::make_shared<ThriftClientConnection>();
  auto transport = client_connection->open_buffered_client_transport(hostname, port, {});
  transport->open();
  return std::make_shared<TBinaryProtocol>(transport);
}
}  // namespace
#endif

std::string get_host_id() {
#if defined(HAVE_LICENSING) && !defined(OMNISCI_TEST)
  static auto host_id = sha256_hash_text(generate_host_id());
#else
  static auto host_id = "";
#endif
  return host_id;
}

void License::updateClaims(const std::string& token,
                           bool ignore_expiration,
                           bool skip_license_server_validation) {
#ifndef _WIN32
  heavyai::lock_guard<heavyai::shared_mutex> write_lock(claims_mutex_);
#endif
  rapidjson::Document document;

#if defined(HAVE_LICENSING) && !defined(OMNISCI_TEST)
  GoInt token_len = token.size();
  GoString token_str = {token.c_str(), token_len};
  auto claims_json = ValidateToken(token_str);
  if (claims_json.r1 != nullptr) {
    LOG(ERROR) << std::string(claims_json.r1);
    throw std::runtime_error(claims_json.r1);
  }
  document.Parse(claims_json.r0);

  auto cur_ts = static_cast<long int>(std::time(0));
  auto nbf = document["nbf"].GetInt64();
  auto exp = document["exp"].GetInt64();
  std::string iss = document["iss"].GetString();

  bool has_valid_license_version{false};
  if (document.HasMember("license_version")) {
    const uint32_t license_version = document["license_version"].GetUint();
    has_valid_license_version = (license_version >= kMinLicenseVersion);
  }

  if (!has_valid_license_version) {
    throw std::runtime_error("Your license version is incompatible with the " +
                             join(current_product_version_, ".") +
                             " release. Please contact HEAVY.AI support to request a "
                             "version compatible license.");
  }

  if (!validate_server(iss)) {
    throw std::runtime_error("license not valid for this machine / instance type");
  }

  if (!ignore_expiration && cur_ts < nbf && iss != "MapD-QA-Override") {
    throw std::runtime_error(
        "license not valid yet: current time: " + std::to_string(cur_ts) +
        " not before: " + std::to_string(nbf));
  } else if (!ignore_expiration && cur_ts > exp && iss != "MapD-QA-Override") {
    throw std::runtime_error("license expired: current time: " + std::to_string(cur_ts) +
                             " expiration: " + std::to_string(exp));
  }

  std::string validation_type;
  if (document.HasMember("validation_type")) {
    validation_type = document["validation_type"].GetString();
  }
  if (validation_type == kNodeLockedValidationType) {
    std::string host_id;
    if (document.HasMember("host_id")) {
      host_id = document["host_id"].GetString();
    }

    if (host_id.empty()) {
      throw std::runtime_error(
          "Invalid license. Node locked license does not have a Host ID.");
    }
    validate_host_id(host_id);
  } else if (validation_type == kLicenseServerValidationType &&
             !skip_license_server_validation) {
    std::string hostname;
    if (document.HasMember("license_server_hostname")) {
      hostname = document["license_server_hostname"].GetString();
    }

    if (hostname.empty()) {
      throw std::runtime_error(
          "Invalid license. License server validated license does not have a "
          "hostname.");
    }

    int32_t port{-1};
    if (document.HasMember("license_server_port")) {
      port = document["license_server_port"].GetInt();
    }

    if (port == -1) {
      throw std::runtime_error(
          "Invalid license. License server validated license does not have a port.");
    }
    sendLicenseServerValidationRequest(hostname, port, token);
  }

  if (document.HasMember("max_release_version")) {
    std::string max_release_version = document["max_release_version"].GetString();
    if (!max_release_version.empty()) {
      std::array<int32_t, 3> max_release_version_arr;
      boost::smatch match;
      const static boost::regex version_regex{"^(\\d+)\\.(\\d+)\\.(\\d+)$"};
      if (boost::regex_match(max_release_version, match, version_regex)) {
        CHECK_EQ(match.size(), size_t(4));
        max_release_version_arr = {
            std::stoi(match[1]), std::stoi(match[2]), std::stoi(match[3])};
      } else {
        throw std::runtime_error(
            "Invalid license. License has an unexpected format for the "
            "max_release_version claim \"" +
            max_release_version + "\"");
      }
      if (current_product_version_ > max_release_version_arr) {
        throw std::runtime_error(
            "Unable to upgrade to " + join(current_product_version_, ".") +
            ". The maximum release version allowed for this license is: " +
            max_release_version + ". Contact Customer Success for more information.");
      }
    }
  }

  claims_.json = claims_json.r0;
#else
  auto claims = R"JSON(
    {
      "edition": "enterprise",
      "is_trial": false,
      "iss": "HEAVYAI",
      "num_sessions": -1,
      "num_gpus": -1,
      "num_nodes": -1,
      "nbf": 0,
      "remind_start": 99999999999,
      "soft_exp": 99999999999,
      "exp": 99999999999,
      "email": "",
      "company": "",
      "name": "",
      "allow_ldap": true,
      "allow_distributed": true,
      "allow_ha": true,
      "allow_rendering": true,
      "allow_rf_prop": true,
      "immerse_edition": "advanced",
      "nonce": "",
      "user_id": ""
    }
  )JSON";
  document.Parse(claims);
  claims_.json = claims;
#endif  // HAVE_LICENSING
  CLAIMS_HAS_MEMBER("edition", claims_.edition = document["edition"].GetString());
  CLAIMS_HAS_MEMBER("iss", claims_.issuer = document["iss"].GetString());
  CLAIMS_HAS_MEMBER("nbf", claims_.not_before = document["nbf"].GetInt64());
  CLAIMS_HAS_MEMBER("remind_start",
                    claims_.remind_start = document["remind_start"].GetInt64());
  CLAIMS_HAS_MEMBER("soft_exp", claims_.soft_exp = document["soft_exp"].GetInt64());
  CLAIMS_HAS_MEMBER("exp", claims_.expires_at = document["exp"].GetInt64());
  CLAIMS_HAS_MEMBER("email", claims_.email = document["email"].GetString());
  CLAIMS_HAS_MEMBER("company", claims_.company = document["company"].GetString());
  CLAIMS_HAS_MEMBER("name", claims_.name = document["name"].GetString());
  CLAIMS_HAS_MEMBER("num_sessions",
                    claims_.num_sessions = document["num_sessions"].GetInt());
  CLAIMS_HAS_MEMBER("num_gpus", claims_.num_gpus = document["num_gpus"].GetInt());
  CLAIMS_HAS_MEMBER("num_nodes", claims_.num_nodes = document["num_nodes"].GetInt());
  CLAIMS_HAS_MEMBER("allow_ldap", claims_.allow_ldap = document["allow_ldap"].GetBool());
  CLAIMS_HAS_MEMBER("allow_distributed",
                    claims_.allow_distributed = document["allow_distributed"].GetBool());
  CLAIMS_HAS_MEMBER("allow_ha", claims_.allow_ha = document["allow_ha"].GetBool());
  CLAIMS_HAS_MEMBER("allow_rendering",
                    claims_.allow_rendering = document["allow_rendering"].GetBool());
  // default: allow_rf_prop to false: if license exists but member is missing
  claims_.allow_rf_prop = false;
  CLAIMS_HAS_MEMBER("allow_rf_prop",
                    claims_.allow_rf_prop = document["allow_rf_prop"].GetBool());
  CLAIMS_HAS_MEMBER("immerse_edition",
                    claims_.immerse_edition = document["immerse_edition"].GetString());
  CLAIMS_HAS_MEMBER("user_id", claims_.user_id = document["user_id"].GetString());
  CLAIMS_HAS_MEMBER("validation_type",
                    claims_.validation_type = document["validation_type"].GetString());
  CLAIMS_HAS_MEMBER("host_id", claims_.host_id = document["host_id"].GetString());
  CLAIMS_HAS_MEMBER(
      "max_release_version",
      claims_.max_release_version = document["max_release_version"].GetString());
  CLAIMS_HAS_MEMBER(
      "license_server_host_id",
      claims_.license_server_host_id = document["license_server_host_id"].GetString());
  CLAIMS_HAS_MEMBER(
      "license_server_hostname",
      claims_.license_server_hostname = document["license_server_hostname"].GetString());
  CLAIMS_HAS_MEMBER(
      "license_server_port",
      claims_.license_server_port = document["license_server_port"].GetInt());

  claims_.edition = to_lower(claims_.edition);

  if (claims_.edition == "free") {
    if (claims_.num_sessions < 0) {
      claims_.num_sessions = 3;
    }
  }

  license_key_ = token;

  VLOG(1) << "License claims:";
  VLOG(1) << "    Edition: " << claims_.edition;
  VLOG(1) << "    Issuer: " << claims_.issuer;
  VLOG(1) << "    IsTrial: " << claims_.is_trial;
  VLOG(1) << "    NumSessions: " << claims_.num_sessions;
  VLOG(1) << "    NumGPUs: " << claims_.num_gpus;
  VLOG(1) << "    NumNodes: " << claims_.num_nodes;
  VLOG(1) << "    NotBefore: " << claims_.not_before;
  VLOG(1) << "    RemindStart: " << claims_.remind_start;
  VLOG(1) << "    SoftExpiration: " << claims_.soft_exp;
  VLOG(1) << "    ExpiresAt: " << claims_.expires_at;
  VLOG(1) << "    Email: " << claims_.email;
  VLOG(1) << "    Company: " << claims_.company;
  VLOG(1) << "    Name: " << claims_.name;
  VLOG(1) << "    AllowLDAP: " << claims_.allow_ldap;
  VLOG(1) << "    AllowDistributed: " << claims_.allow_distributed;
  VLOG(1) << "    AllowHA: " << claims_.allow_ha;
  VLOG(1) << "    AllowRendering: " << claims_.allow_rendering;
  VLOG(1) << "    AllowRfProp: " << claims_.allow_rf_prop;
  VLOG(1) << "    ImmerseEdition: " << claims_.immerse_edition;
  VLOG(1) << "    Nonce: " << claims_.nonce;
  VLOG(1) << "    UserID: " << claims_.user_id;
  VLOG(1) << "    ValidationType: " << claims_.validation_type;
  VLOG(1) << "    HostID: " << claims_.host_id;
  VLOG(1) << "    MaxReleaseVersion: " << claims_.max_release_version;
  VLOG(1) << "    LicenseServerHostID: " << claims_.license_server_host_id;

  // 2021-03-01: Desktop licenses are only valid on macOS
#ifndef __APPLE__
  if (claims_.edition == "desktop") {
    throw std::runtime_error("license not valid for target platform");
  }
#endif
}

Claims License::getClaims() const {
#ifndef _WIN32
  heavyai::shared_lock<heavyai::shared_mutex> read_lock(claims_mutex_);
#endif
  return claims_;
}

std::string License::getSignedClaims(const std::string& nonce) {
#ifdef _WIN32
  updateClaims("");
  return "";
#else
#ifndef HAVE_LICENSING
  updateClaims("");
#else
  if (claims_.json.size() < 1) {
    return "";
  }
#endif  // HAVE_LICENSING
  heavyai::shared_lock<heavyai::shared_mutex> read_lock(claims_mutex_);
  GoInt nonce_len = nonce.size();
  GoString nonce_str = {nonce.c_str(), nonce_len};
  GoInt json_len = claims_.json.size();
  GoString json_str = {claims_.json.c_str(), json_len};

  auto signed_token = SignToken(json_str, nonce_str);
  if (signed_token.r1 != nullptr) {
    LOG(ERROR) << std::string(signed_token.r1);
    throw std::runtime_error(signed_token.r1);
  }
  return std::string(signed_token.r0);
#endif  // _WIN32
}

#ifdef ENABLE_LICENSE_TESTING
void License::setTestPublicKey(const std::string& public_key_file_path) {
  std::ifstream file(public_key_file_path);
  std::stringstream ss;
  ss << file.rdbuf();
  auto public_key_str = ss.str();
  GoInt public_key_len = public_key_str.size();
  GoString public_key_go_str{public_key_str.c_str(), public_key_len};
  SetTestPublicKey(public_key_go_str);
}
#endif

void License::setDeploymentIds(const std::optional<std::string>& old_deployment_id,
                               const std::string& deployment_id) {
  old_deployment_id_ = old_deployment_id;
  deployment_id_ = deployment_id;
}

void License::deregisterDeployment() {
#if defined(HAVE_LICENSING) && !defined(OMNISCI_TEST)
  if (!deployment_id_.empty() && !claims_.license_server_hostname.empty()) {
    try {
      LicenseServerClient license_server_client{create_thrift_protocol(
          claims_.license_server_hostname, claims_.license_server_port)};
      TDeregisterRequest request;
      request.deployment_id = deployment_id_;
      request.license_key = license_key_;
      license_server_client.deregister_deployment(request);
    } catch (const std::exception& e) {
      LOG(WARNING) << "A error occurred while attempting to deregister deployment from "
                      "the license server. Error message: "
                   << e.what();
    }
  }
#endif
}

void License::setNumGpusInUse(uint32_t num_gpus_in_use) {
  num_gpus_in_use_ = num_gpus_in_use;
}

void License::validateWithLicenseServer() {
#if defined(HAVE_LICENSING) && !defined(OMNISCI_TEST)
  if (claims_.validation_type == kLicenseServerValidationType) {
    CHECK(!claims_.license_server_hostname.empty());  // ptodo
    CHECK(!license_key_.empty());                     // ptodo
    sendLicenseServerValidationRequest(
        claims_.license_server_hostname, claims_.license_server_port, license_key_);
  }
#endif
}

void License::sendLicenseServerValidationRequest(const std::string& hostname,
                                                 int32_t port,
                                                 const std::string& token) {
#if defined(HAVE_LICENSING) && !defined(OMNISCI_TEST)
  TValidationRequest request;
  if (old_deployment_id_.has_value()) {
    request.old_deployment_id = old_deployment_id_.value();
    old_deployment_id_ = {};
  }
  request.deployment_id = deployment_id_;
  request.num_gpus_in_use = num_gpus_in_use_;
  request.license_key = token;

  try {
    LicenseServerClient license_server_client{create_thrift_protocol(hostname, port)};
    license_server_client.validate_license(request);
  } catch (const TLicenseServerException& e) {
    throw std::runtime_error("License server error: " + e.error_msg);
  } catch (const apache::thrift::TException& e) {
    throw std::runtime_error("License server error: " + std::string{e.what()});
  }
#endif
}
}  // namespace Licensing
