#include "SamlServer.h"
#include <glog/logging.h>
#include <saml/SAMLConfig.h>
#include <saml/binding/SecurityPolicy.h>
#include <saml/binding/SecurityPolicyRule.h>
#include <saml/saml2/core/Protocols.h>
#include <saml/saml2/metadata/Metadata.h>
#include <saml/saml2/metadata/MetadataCredentialCriteria.h>
#include <saml/saml2/metadata/MetadataProvider.h>
#include <saml/signature/SignatureProfileValidator.h>
#include <xmltooling/XMLObject.h>
#include <xmltooling/XMLObjectBuilder.h>
#include <xmltooling/XMLToolingConfig.h>
#include <xmltooling/security/Credential.h>
#include <xmltooling/security/SignatureTrustEngine.h>
#include <xmltooling/security/TrustEngine.h>
#include <xmltooling/signature/SignatureValidator.h>
#include <xmltooling/util/ParserPool.h>
#include <xmltooling/validation/Validator.h>
#include <boost/algorithm/string/trim.hpp>
#include <boost/archive/iterators/base64_from_binary.hpp>
#include <boost/archive/iterators/binary_from_base64.hpp>
#include <boost/archive/iterators/transform_width.hpp>
#include <fstream>
#include <sstream>
#include "Catalog/Catalog.h"

using namespace opensaml;
using namespace opensaml::saml2;
using namespace opensaml::saml2md;
using namespace xercesc;
using namespace xmltooling;

static DOMDocument* get_idp_metadata_provider_xml(const std::string& metadata_path) {
  std::string xml_provider_str =
      R"(<FilesystemMetadataProvider path=")" + metadata_path + R"(" validate="0"/>)";
  std::stringstream ss(xml_provider_str);
  return XMLToolingConfig::getConfig().getParser().parse(ss);
}

SamlServer::SamlServer() : authMetadata_(nullptr) {
  LOG(INFO) << "No SAML SSO server defined, will not attempt to authenticate via SAML";
  samlInUse_ = false;
}

SamlServer::~SamlServer() {
  std::for_each(rules_.begin(), rules_.end(), xmltooling::cleanup<SecurityPolicyRule>());
  if (sp_url_) {
    XMLString::release(&sp_url_);
  }
}

SamlServer::SamlServer(const AuthMetadata& authMetadata)
    : authMetadata_(&authMetadata), samlInUse_(false) {
  samlInUse_ = false;
  if (!authMetadata_->samlIdpMetadataFile.empty() &&
      !authMetadata_->samlSpTargetUrl.empty()) {
    // init opensaml globals
    XMLToolingConfig::getConfig().log_config();
    XMLToolingConfig::getConfig().init();
    SAMLConfig::getConfig().init();
    // init security policy to check ttl and destination
    rules_.push_back(SAMLConfig::getConfig().SecurityPolicyRuleManager.newPlugin(
        CONDITIONS_POLICY_RULE, nullptr, false));
    rules_.push_back(SAMLConfig::getConfig().SecurityPolicyRuleManager.newPlugin(
        BEARER_POLICY_RULE, nullptr, false));
    policy_.reset(new SecurityPolicy());
    policy_->getRules().assign(rules_.begin(), rules_.end());
    sp_url_ = XMLString::transcode(authMetadata_->samlSpTargetUrl.c_str());
    policy_->getAudiences().push_back(sp_url_);  // NOLINT
    // read IdP metadata from file system via provider (used for authentication later)
    auto md_provider_xml =
        get_idp_metadata_provider_xml(authMetadata_->samlIdpMetadataFile);
    XercesJanitor<xercesc::DOMDocument> provider_janitor(md_provider_xml);
    try {
      idp_metadata_.reset(SAMLConfig::getConfig().MetadataProviderManager.newPlugin(
          XML_METADATA_PROVIDER, md_provider_xml->getDocumentElement(), false));
      idp_metadata_->init();
      idp_metadata_->lock();
      // read IdP metadata into XML to get it's entity ID. For some reason we can't do it
      // via idp_metadata_
      std::ifstream in(authMetadata_->samlIdpMetadataFile);
      auto md_xml = XMLToolingConfig::getConfig().getParser().parse(in);
      XercesJanitor<xercesc::DOMDocument> md_janitor(md_xml);
      XMLCh* entity_id_str = XMLString::transcode("entityID");
      const XMLCh* entity_id = md_xml->getDocumentElement()->getAttribute(entity_id_str);
      descriptor_ =
          idp_metadata_->getEntityDescriptor(MetadataProvider::Criteria(entity_id)).first;
      XMLString::release(&entity_id_str);
      RoleDescriptor* role = descriptor_->getIDPSSODescriptors().front();
      if (!descriptor_ || !role) {
        LOG(ERROR) << "Couldn't parse SAML IdP Metadata: no information about IdP";
        return;
      }
      MetadataCredentialCriteria cc(*role);
      credential_ = idp_metadata_->resolve(&cc);
      if (!credential_) {
        LOG(ERROR) << "IdP Metadata doesn't seem to provide signature credentials";
        return;
      }
    } catch (const std::exception& e) {
      LOG(ERROR) << "Can not read IdP metadata file. " << e.what();
      return;
    }

    LOG(INFO) << "SAML being used for authentication. IdP: "
              << descriptor_->getEntityID();
    samlInUse_ = true;
  }
}

void SamlServer::login(std::string& username, const std::string& saml_response_base64) {
  auto& syscat = Catalog_Namespace::SysCatalog::instance();
  std::vector<std::string> saml_roles;
  if (!authenticate_user(username, saml_response_base64, saml_roles)) {
    throw std::runtime_error("Invalid credentials.");
  }
  if (isRoleSyncInUse()) {
    // TODO(max): I'm not sure if there is any admin roles in SAML.
    // I suppose an administrator should manually create it as any other role
    // and manually grant everything on everything to this role.
    syscat.syncUserWithRemoteProvider(username, saml_roles, nullptr);
  }
}

// code from
// https://stackoverflow.com/questions/7053538/how-do-i-encode-a-string-to-base64-using-only-boost
// NOTE (max): most likely opensaml has a way to decode from base64 into saml response or
// at least into XML, but I couldn't find one.
static inline std::string decode64(const std::string& val) {
  using namespace boost::archive::iterators;
  using It = transform_width<binary_from_base64<std::string::const_iterator>, 8, 6>;
  return boost::algorithm::trim_right_copy_if(
      std::string(It(std::begin(val)), It(std::end(val))),
      [](char c) { return c == '\0'; });
}

static std::vector<std::string> getGroups(const saml2::Assertion* assertion) {
  std::vector<std::string> groups;
  XMLCh* attribute_name = XMLString::transcode("Groups");
  for (const AttributeStatement* attr_stmt : assertion->getAttributeStatements()) {
    for (const Attribute* attribute : attr_stmt->getAttributes()) {
      if (XMLString::equals(attribute->getName(), attribute_name)) {
        for (const XMLObject* attribute_value : attribute->getAttributeValues()) {
          char* group = XMLString::transcode(attribute_value->getTextContent());
          groups.push_back(group);  // NOLINT
          XMLString::release(&group);
        }
      }
    }
  }
  XMLString::release(&attribute_name);
  return groups;
}

bool SamlServer::authenticate_user(std::string& user_name,
                                   const std::string& saml_response_base64,
                                   std::vector<std::string>& saml_roles) {
  // parse assertion from string
  std::string response_str = decode64(saml_response_base64);
  std::stringstream ss(response_str);

  try {
    DOMDocument* response_doc = XMLToolingConfig::getConfig().getParser().parse(ss);
    XercesJanitor<DOMDocument> response_janitor(response_doc);

    std::unique_ptr<opensaml::saml2p::Response> response(
        dynamic_cast<opensaml::saml2p::Response*>(
            XMLObjectBuilder::getBuilder(response_doc->getDocumentElement())
                ->buildFromDocument(response_doc)));
    response_janitor.release();

    if (response->getAssertions().empty()) {
      LOG(ERROR) << "Error validating SAML response. SAML response doesn't contain any "
                    "assertions";
      return false;
    }
    const auto* assertion = response->getAssertions().front();

    // check that issuer and entity in metadata match
    if (!XMLString::equals(assertion->getIssuer()->getTextContent(),
                           descriptor_->getEntityID())) {
      LOG(ERROR) << "SAML assertion comes from an untrusted IdP:"
                 << "\nExpected: " << descriptor_->getEntityID()
                 << "\nGot: " << response->getIssuer();
      return false;
    }

    // validate signatures
    if (!assertion->getSignature() || !response->getSignature()) {
      LOG(ERROR) << "Error validationg SAML response. Either the response or the "
                    "assertion is not signed";
      return false;
    }
    try {
      SignatureProfileValidator spv;
      spv.validateSignature(*assertion->getSignature());
      spv.validateSignature(*response->getSignature());
      xmlsignature::SignatureValidator sv(credential_);
      sv.validate(assertion->getSignature());
      sv.validate(response->getSignature());
    } catch (const XMLToolingException& e) {
      LOG(ERROR) << "Error validationg SAML response. " << e.what();
      return false;
    }

    // validate that the assertion is not outdated and is issued for us
    // NOTE(max): I'm not sure why it's necessary. CONDITIONS_POLICY_RULE is supposed to
    // take care of dates. But it does so with delay (on my tests about 3 minutes).
    SubjectConfirmationData* data =
        dynamic_cast<SubjectConfirmationData*>(assertion->getSubject()
                                                   ->getSubjectConfirmations()
                                                   .front()
                                                   ->getSubjectConfirmationData());
    if (data && time(0) > data->getNotOnOrAfterEpoch()) {
      LOG(ERROR) << "Error validationg SAML response. It is no longer valid";
      return false;
    }

    policy_->reset();
    policy_->setTime(time(0));
    policy_->evaluate(*assertion);

    char* name = XMLString::transcode(assertion->getSubject()->getNameID()->getName());
    user_name = name;
    XMLString::release(&name);
    saml_roles = getGroups(assertion);
  } catch (const std::exception& e) {
    LOG(ERROR) << "Error validating SAML response. " << e.what();
    return false;
  }

  LOG(INFO) << " User " << user_name << " connecting with SAML authentication";
  return true;
}

bool SamlServer::inUse() const {
  return samlInUse_;
}

bool SamlServer::isRoleSyncInUse() const {
  return inUse() && authMetadata_->samlSyncRoles;
}
