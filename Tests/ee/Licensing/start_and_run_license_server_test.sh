#!/bin/bash

# This script should be executed from within the build directory.
set -e
set -m

function shutdown_license_server() {
  if [[ -n $$LICENSE_SERVER_PID ]]; then
    echo "Stopping license server ($LICENSE_SERVER_PID)"
    sudo kill $LICENSE_SERVER_PID
  fi
}

trap shutdown_license_server ERR SIGINT

PRIVATE_KEY_FILE_NAME=license_private_key.pem
PUBLIC_KEY_FILE_NAME=license_public_key.pem

if [[ ! -f $PRIVATE_KEY_FILE_NAME || ! -f $PUBLIC_KEY_FILE_NAME ]]; then
  if [[ -f $PRIVATE_KEY_FILE_NAME ]]; then
    rm $PRIVATE_KEY_FILE_NAME
  fi

  if [[ -f $PUBLIC_KEY_FILE_NAME ]]; then
    rm $PUBLIC_KEY_FILE_NAME
  fi

  echo "Generating private key with file name: $PRIVATE_KEY_FILE_NAME"
  openssl genrsa -out $PRIVATE_KEY_FILE_NAME 2048

  echo "Generating public key with file name: $PUBLIC_KEY_FILE_NAME"
  openssl rsa -in $PRIVATE_KEY_FILE_NAME -pubout -outform PEM -out $PUBLIC_KEY_FILE_NAME
fi

PRIVATE_KEY_PATH=$(readlink -f $PRIVATE_KEY_FILE_NAME)
PUBLIC_KEY_PATH=$(readlink -f $PUBLIC_KEY_FILE_NAME)

echo "Launching license server"
sudo ./bin/license_server --license-test-public-key-file-path $PUBLIC_KEY_PATH &
LICENSE_SERVER_PID=$!

sleep 5

cd Tests
echo "Executing integration tests"
sudo ./LicenseServerIntegrationTest --license-gen-private-key-file-path $PRIVATE_KEY_PATH

shutdown_license_server
