#!/bin/bash
openssl genrsa -out server.key 2048
openssl req -new -key server.key -out server.csr
openssl x509 -req -days 365 -in server.csr -signkey server.key -out server.crt

openssl x509 -in server.crt -noout -text
keytool -importcert  -file server.crt -keystore server.jks


openssl pkcs12 -export -in server.txt -out server.p12
keytool -importkeystore -v -srckeystore server.p12  -srcstoretype PKCS12 -destkeystore xxx.jks -deststoretype pkcs12
