/*
 * Copyright (C) 2022 HEAVY.AI, Inc.
 */

#pragma once

#if defined(HAVE_LICENSING) && !defined(OMNISCI_TEST)
bool validate_server(std::string const& issuer);
#else
bool validate_server(std::string const&) {
  return true;
};
#endif
