/*
 * Copyright 2018 OmniSci, Inc.
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#include "gssapi_authentication.h"
#include <gssapi/gssapi_ext.h>
#include <gssapi/gssapi_generic.h>
#include <gssapi/gssapi_krb5.h>
#include <algorithm>
#include <array>
#include <boost/format.hpp>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#include "Shared/Logger.h"
#include "gen-cpp/omnisci_types.h"

/*
 * Smart pointer to manage resources allocated by the gssapi function
 */
using Name_ptr = std::unique_ptr<gss_name_struct, std::function<void(gss_name_struct*)>>;
using Buffer_ptr =
    std::unique_ptr<gss_buffer_desc, std::function<void(gss_buffer_desc*)>>;
using Cred_ptr =
    std::unique_ptr<gss_cred_id_struct, std::function<void(gss_cred_id_struct*)>>;

class LGSS {
  /*
   * Opaque (Pimpl) class
   */
 public:
  OM_uint32 gss_flags_ = GSS_C_MUTUAL_FLAG | GSS_C_REPLAY_FLAG;
  Name_ptr gss_service_name_;
  gss_ctx_id_t gss_context_ = GSS_C_NO_CONTEXT;
  Cred_ptr xcred_;
  gss_OID_set_desc mechs_;
};

// TODO: this is copied from DBHandler
// should be moved to a common include.
#define THROW_MAPD_EXCEPTION(errstr) \
  TOmniSciException ex;              \
  ex.error_msg = errstr;             \
  LOG(ERROR) << ex.error_msg;        \
  throw ex

/** L_Gss_string_buffer **/
struct L_Gss_string_buffer {
  /*
   * Simple wrapper used for gss_buffer_desc that
   * are passed to gssapi functions.
   *
   * The smart pointer type Buffer_ptr is used for
   * gss_buffer_desc that are dynamically allocated
   * and returned from the api.
   */
 public:
  explicit L_Gss_string_buffer(const std::string str) : str_(str) {
    buffer_.value = (void*)str_.data();
    buffer_.length = str_.length();
  }
  // Conversion operator to return a reference to buffer_
  operator const gss_buffer_desc&() const { return buffer_; }
  // operater & returns the address of buffer_
  const gss_buffer_t operator&() { return const_cast<gss_buffer_t>(&buffer_); }
  const std::string str_;
  gss_buffer_desc buffer_;
}; /** L_Gss_string_buffer **/

#ifdef KRB5_DEBUG
/*
 * Three debug functions to allow for the printing/comparision
 * of krb tokens.
 */
static auto l_print = [](unsigned char x) {
  static int i = 0;
  std::cout << std::setw(2) << std::setfill('0') << std::hex << +x << " ";
  if ((i++ % 16) == 15) {
    std::cout << "\n";
  }
};

static void print_token(std::string tok) {
  auto flags = std::cout.flags();
  std::for_each(tok.begin(), tok.end(), l_print);
  std::cout.flags(flags);
}

static void print_token(gss_buffer_t tok) {
  unsigned char* p = (unsigned char*)tok->value;
  auto flags = std::cout.flags();
  std::for_each(p, p + tok->length, l_print);
  std::cout.flags(flags);
}
#endif
/*
 * Local routines to extract gss error codes
 */
static void get_gssapi_status_line(OM_uint32 code, int type, std::stringstream& str) {
  std::string status;
  gss_buffer_desc msg;
  OM_uint32 msg_ctx;

  msg_ctx = 0;
  while (true) {
    OM_uint32 min_stat;
    (void)gss_display_status(&min_stat, code, type, GSS_C_NULL_OID, &msg_ctx, &msg);
    str << "[" << code << "]" << (char*)msg.value;
    (void)gss_release_buffer(&min_stat, &msg);
    if (!msg_ctx)
      break;
  }
}

std::string get_gssapi_status(OM_uint32 maj_stat, OM_uint32 min_stat) {
  std::stringstream ss;
  ss << "GSS_CODE:";
  get_gssapi_status_line(maj_stat, GSS_C_GSS_CODE, ss);
  ss << "\nMECH_CODE:";
  get_gssapi_status_line(min_stat, GSS_C_MECH_CODE, ss);
  return ss.str();
}

/*
 * Smart pointer 'deleter' function to manage gss_buffer_desc
 */

/* deleter function to manage gss_name_struct */
void gss_name_deleter(gss_name_struct* name) {
  if (name != GSS_C_NO_NAME) {
    OM_uint32 min_stat;
    OM_uint32 maj_stat;
    if ((maj_stat = gss_release_name(&min_stat, &name)) != GSS_S_COMPLETE) {
      LOG(ERROR) << "Error releasing name " << maj_stat << ":" << min_stat;
    }
  }
}

/* deleter function to manage gss_buffer_desc */
void gss_buffer_deleter(gss_buffer_desc* buffer) {
  if (buffer != nullptr) {
    OM_uint32 min_stat;
    OM_uint32 maj_stat;
    if ((maj_stat = gss_release_buffer(&min_stat, buffer)) == GSS_S_FAILURE) {
      LOG(ERROR) << "Error releasing buffer " << maj_stat << ":" << min_stat;
    }
  }
}

/*  deleter function to manage gss_cred_id_t */
void gss_cred_deleter(gss_cred_id_struct* cred) {
  if (cred != GSS_C_NO_CREDENTIAL) {
    OM_uint32 min_stat;
    OM_uint32 maj_stat;
    if ((maj_stat = gss_release_cred(&min_stat, &cred)) == GSS_S_FAILURE) {
      LOG(ERROR) << "Error releasing cred " << maj_stat << ":" << min_stat;
    }
  }
}

/* convert a name as a string to a gss_name_struct wrapped in a Name_ptr */
static Name_ptr get_name(const std::string& name, gss_OID type) {
  OM_uint32 min_stat;
  OM_uint32 maj_stat;
  L_Gss_string_buffer gss_buffer_user_name(name);
  gss_name_struct* gss_user_name = GSS_C_NO_NAME;
  if ((maj_stat = gss_import_name(
           &min_stat, &gss_buffer_user_name, type, &gss_user_name)) != GSS_S_COMPLETE) {
    THROW_MAPD_EXCEPTION("ERROR Gss Import name [" + name + "].\nDetails [" +
                         get_gssapi_status(maj_stat, min_stat) + "]");
  }
  return Name_ptr(gss_user_name, gss_name_deleter);
}

/* Note the use of the opaque wrapper 'LGSS' means the
 * default destructor line is required for the program
 * to compile*/
GSS_Client::~GSS_Client() = default;

GSS_Client::GSS_Client(const std::string& user_name, const std::string& service)
    : lgss_(std::make_unique<LGSS>()) {
  OM_uint32 min_stat;
  OM_uint32 maj_stat;

  Name_ptr client_name = get_name(user_name, gss_nt_user_name);

  lgss_->mechs_.count = 0;
  lgss_->mechs_.elements = nullptr;
  gss_OID_set_desc* mp = GSS_C_NO_OID_SET;
  gss_cred_id_struct* cred = GSS_C_NO_CREDENTIAL;
  maj_stat = gss_acquire_cred(
      &min_stat, client_name.get(), 0, mp, GSS_C_INITIATE, &cred, NULL, NULL);
  lgss_->xcred_ = Cred_ptr(cred, gss_cred_deleter);
  if (maj_stat != GSS_S_COMPLETE) {
    THROW_MAPD_EXCEPTION("ERROR Gss aquire cred [" + user_name + "].\nDetails [" +
                         get_gssapi_status(maj_stat, min_stat) + "]");
  }
  lgss_->gss_service_name_ = get_name(service, gss_nt_service_name);
  LOG(INFO) << "gss_service_name |" << service << "| imported";
}

GSS_Client::Gss_state GSS_Client::init_context(const std::string& in, std::string& out) {
  OM_uint32 time_required = 0;      // 0 to set default time
  OM_uint32* time_valid = nullptr;  // nullptr if not required

  const gss_channel_bindings_t input_chan_bindings = nullptr;
  L_Gss_string_buffer in_token(in);

  gss_OID* actual_mech_type = nullptr;

  gss_buffer_desc x_out_token;
  Buffer_ptr out_token(&x_out_token, gss_buffer_deleter);
  OM_uint32 min_stat;
  OM_uint32 returned_flags;

  OM_uint32 maj_stat = gss_init_sec_context(
      &min_stat,
      lgss_->xcred_.get(),
      &lgss_->gss_context_,
      lgss_->gss_service_name_.get(),
      lgss_->mechs_.elements,
      lgss_->gss_flags_,
      time_required,
      input_chan_bindings,
      (((gss_buffer_desc)in_token).length == 0) ? GSS_C_NO_BUFFER : &in_token,
      actual_mech_type,
      out_token.get(),
      &returned_flags,
      time_valid);
  if (maj_stat != GSS_S_CONTINUE_NEEDED && maj_stat != GSS_S_COMPLETE) {
    gss_buffer_desc b;
    Buffer_ptr buff(&b, gss_buffer_deleter);
    gss_OID outOID;
    gss_display_name(&min_stat, lgss_->gss_service_name_.get(), buff.get(), &outOID);
    THROW_MAPD_EXCEPTION("ERROR Gss init sec[" + std::string((char*)buff->value) +
                         "].\nDetails [" + get_gssapi_status(maj_stat, min_stat) + "]");
  }

  if (maj_stat == GSS_S_CONTINUE_NEEDED) {
    out.assign((char*)out_token->value, (char*)out_token->value + out_token->length);
    return Gss_state::CONTIUNE_HANDSHAKE;
  }
  return Gss_state::HANDSHAKE_COMPLETE;
}
/**************************/
GSS_Server::~GSS_Server() = default;
GSS_Server::GSS_Server(const AuthMetadata& authMetadata)
    // GSS_Server::GSS_Server(const std::string& service_name, const std::string& keytab)
    : lgss_(nullptr), initialize_(false) {
  if (authMetadata.krb5Keytable.empty() || authMetadata.krb5ServiceName.empty()) {
    LOG(INFO) << "KRB5 authentication has not been activated";
    return;
  }
  lgss_ = std::make_unique<LGSS>();
  initialize_ = true;

  if (krb5_gss_register_acceptor_identity(authMetadata.krb5Keytable.c_str())) {
    THROW_MAPD_EXCEPTION("ERROR GSS_SERVER krb5_register_acceptor_identity.  Key tab[" +
                         authMetadata.krb5Keytable + "]");
  }
  L_Gss_string_buffer name(authMetadata.krb5ServiceName);
  lgss_->gss_service_name_ = get_name(authMetadata.krb5ServiceName, gss_nt_service_name);
  gss_OID_set mechs = GSS_C_NO_OID_SET;

  OM_uint32 min_stat;
  OM_uint32 maj_stat;
  gss_cred_id_struct* cred = GSS_C_NO_CREDENTIAL;
  maj_stat = gss_acquire_cred(&min_stat,
                              lgss_->gss_service_name_.get(),
                              0,
                              mechs,
                              GSS_C_ACCEPT,
                              &cred,
                              NULL,
                              NULL);
  lgss_->xcred_ = Cred_ptr(cred, gss_cred_deleter);
  if (maj_stat != GSS_S_COMPLETE) {
    THROW_MAPD_EXCEPTION("ERROR Gss aquire cred [" + authMetadata.krb5ServiceName +
                         "].\nDetails [" + get_gssapi_status(maj_stat, min_stat) + "]");
  }
}

bool GSS_Server::init_context(const std::string& in,
                              std::string& out,
                              std::string& username) {
  if (initialize_ == false) {
    LOG(WARNING) << "Attempting to use KRB5  authentication when activated";
    return false;
  }
  gss_ctx_id_t context = GSS_C_NO_CONTEXT;
  OM_uint32 min_stat;
  gss_OID doid;
  OM_uint32 ret_flags;

  L_Gss_string_buffer in_token(in);
  gss_buffer_desc b;
  Buffer_ptr out_token(&b, gss_buffer_deleter);
  gss_name_t client_name;
  OM_uint32 maj_stat = gss_accept_sec_context(&min_stat,
                                              &context,
                                              lgss_->xcred_.get(),
                                              &in_token,
                                              GSS_C_NO_CHANNEL_BINDINGS,
                                              &client_name,
                                              &doid,
                                              out_token.get(),
                                              &ret_flags,
                                              NULL,
                                              NULL);

  if (out_token->length != 0) {
    out.assign((char*)out_token->value, (char*)out_token->value + out_token->length);
  }
  if (maj_stat != GSS_S_COMPLETE) {
    THROW_MAPD_EXCEPTION("ERROR Gss accept context.\nDetails [" +
                         get_gssapi_status(maj_stat, min_stat) + "]");
  }

  gss_OID outOID;
  gss_buffer_desc buff;
  gss_display_name(&min_stat, client_name, &buff, &outOID);
  username.assign((char*)buff.value, (char*)buff.value + buff.length);
  return true;
}
