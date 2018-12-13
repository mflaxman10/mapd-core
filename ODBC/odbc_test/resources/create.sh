#!/bin/bash
openssl genrsa -out server.key 2048
openssl req -new -key server.key -out server.csr
openssl x509 -req -days 365 -in server.csr -signkey server.key -out server.crt

openssl x509 -in server.crt -noout -text
keytool -importcert  -file server.crt -keystore server.jks
