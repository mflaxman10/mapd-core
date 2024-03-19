#!/bin/bash

set -e
set -m

if [[ "${PWD##*/}" != "build" ]]; then
  echo "This script should be executed from within the build directory."
  exit 1
fi

function shutdown_servers() {
  if [[ -n $HEAVYDB_SERVER_PID ]]; then
    echo "Stopping HeavyDB server ($HEAVYDB_SERVER_PID)"
    sudo kill $HEAVYDB_SERVER_PID
  fi

  if [[ -n $LICENSE_SERVER_PID ]]; then
    echo "Stopping license server ($LICENSE_SERVER_PID)"
    sudo kill $LICENSE_SERVER_PID
  fi
}

trap shutdown_servers ERR SIGINT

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

echo "Launching HeavyDB server"
LICENSING_TEST_STORAGE_DIR=Tests/licensing_test_storage
if [[ -d $LICENSING_TEST_STORAGE_DIR ]]; then
  sudo rm -rf $LICENSING_TEST_STORAGE_DIR
fi

mkdir -p $LICENSING_TEST_STORAGE_DIR
./bin/initheavy --skip-geo -f $LICENSING_TEST_STORAGE_DIR
sudo LD_LIBRARY_PATH=$LD_LIBRARY_PATH ./bin/heavydb --data $LICENSING_TEST_STORAGE_DIR --license-test-public-key-file-path $PUBLIC_KEY_PATH &
HEAVYDB_SERVER_PID=$!

echo "Waiting for HeavyDB to start"
while ! echo "\status" | ./bin/heavysql -p HyperInteractive 2>/dev/null | grep -q "Server Version"; do
  sleep 1
done

echo "Launching license server"
sudo ./bin/license_server --storage $LICENSING_TEST_STORAGE_DIR --license-test-public-key-file-path $PUBLIC_KEY_PATH &
LICENSE_SERVER_PID=$!

sleep 5

cd Tests
echo "Executing integration tests"
sudo ./LicensingIntegrationTest --license-gen-private-key-file-path $PRIVATE_KEY_PATH

shutdown_servers
