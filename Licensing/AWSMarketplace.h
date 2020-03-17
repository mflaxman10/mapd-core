#ifndef LICENSING_AWSMARKETPLACE_H
#define LICENSING_AWSMARKETPLACE_H

#if defined(HAVE_LICENSING_AWS) && !defined(OMNISCI_TEST)
bool validate_server();
#else
bool validate_server() {
  return true;
};
#endif

#endif  // LICENSING_AWSMARKETPLACE_H
