struct TValidationRequest {
  1: string old_deployment_id;
  2: string deployment_id;
  3: string license_key;
  4: i16 num_gpus_in_use;
}

struct TDeregisterRequest {
  1: string deployment_id;
  2: string license_key;
}

exception TLicenseServerException {
  1: string error_msg;
}

service LicenseServer {
void validate_license(1: TValidationRequest request) throws (1: TLicenseServerException e)

void deregister_deployment(1: TDeregisterRequest request) throws (1: TLicenseServerException e)
}
