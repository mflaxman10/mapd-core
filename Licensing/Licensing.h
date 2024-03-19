#ifndef LICENSING_H
#define LICENSING_H

#include <array>
#include <cstdint>
#include <optional>
#include <string>

#include <boost/filesystem.hpp>

#include "MapDRelease.h"

namespace Licensing {

struct Claims {
  std::string edition;
  std::string issuer;
  bool is_trial;
  int32_t num_sessions;
  int32_t num_gpus;
  int32_t num_nodes;
  int64_t not_before;
  int64_t remind_start;
  int64_t soft_exp;
  int64_t expires_at;
  std::string email;
  std::string company;
  std::string name;
  bool allow_ldap;
  bool allow_distributed;
  bool allow_ha;
  bool allow_rendering;
  bool allow_rf_prop;
  std::string immerse_edition;
  std::string json;
  std::string nonce;
  std::string user_id;
  std::string validation_type;
  std::string host_id;
  std::string max_release_version;
  std::string license_server_host_id;
  std::string license_server_hostname;
  int32_t license_server_port;
  uint32_t license_version;

  Claims()
      : edition("ce")
      , issuer("HEAVYAI")
      , is_trial(false)
      , num_sessions(-1)
      , num_gpus(-1)
      , num_nodes(1)
      , not_before(0)
      , remind_start(0)
      , soft_exp(0)
      , expires_at(0)
      , allow_ldap(false)
      , allow_distributed(false)
      , allow_ha(false)
      , allow_rendering(true)
      , allow_rf_prop(true)
      , json("")
      , nonce("")
      , user_id("")
      , validation_type("")
      , host_id("")
      , max_release_version("")
      , license_server_host_id("")
      , license_server_hostname("")
      , license_server_port(-1)
      , license_version(0) {}
};

class License {
 public:
  License() : num_gpus_in_use_(0){};
  License(const std::string& license_path);
  License(const Claims& claims) : claims_(claims), num_gpus_in_use_(0){};
  virtual ~License() = default;
  Claims claims_;
  boost::filesystem::path license_path_;
  void setNewClaims(const std::string& token, const std::string& base_data_path);
  bool inStandardPeriod() const;
  bool inValidPeriod() const;
  bool inRemindPeriod() const;
  bool inSoftExpirationPeriod() const;
  void updateClaimsFromPath(const std::string& license_path,
                            bool ignore_expiration = false);
  void updateClaims(const std::string& token,
                    bool ignore_expiration = false,
                    bool skip_license_server_validation = false);
  Claims getClaims() const;
  virtual std::string getSignedClaims(const std::string& nonce);

#ifdef ENABLE_LICENSE_TESTING
  void setTestPublicKey(const std::string& public_key_file_path);
#endif

  void setDeploymentIds(const std::optional<std::string>& old_deployment_id,
                        const std::string& deployment_id);
  void deregisterDeployment();
  void setNumGpusInUse(uint32_t num_gpus_in_use);
  void validateWithLicenseServer();

 private:
  void sendLicenseServerValidationRequest(const std::string& hostname,
                                          int32_t port,
                                          const std::string& token);

  static constexpr std::array<int32_t, 3> current_product_version_{MAPD_VERSION_MAJOR,
                                                                   MAPD_VERSION_MINOR,
                                                                   MAPD_VERSION_PATCH};

  std::optional<std::string> old_deployment_id_;
  std::string deployment_id_;
  std::string license_key_;
  uint32_t num_gpus_in_use_;
};

std::string get_host_id();

class HostIdMismatchException : public std::runtime_error {
 public:
  HostIdMismatchException(const std::string& error_message)
      : std::runtime_error(error_message) {}
};

}  // namespace Licensing

#endif  // LICENSING_H
