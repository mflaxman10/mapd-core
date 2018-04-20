Example REST-based authentication server, attempts to mimic server used by customer for SSO.

Hard-coded to run on port 5000.

To run:

    go run RestSSOServer.go -token foobar -users /path/to/users.csv

where:

- `token` is the server token the must be provided in all requests
- `users` is the path to a two column CSV file with accepted user+password pairs

To use with https support enabled, first grab a valid certificate and key. Alternatively you can generate a self-signed one using the `generate_cert` program bundled with MapD Core:

    ./path/to/bin/generate_cert --host localhost --ca

You can then run with https enabled with:

    go run RestSSOServer.go -token foobar -users users.csv --enable-https --key key.pem --cert cert.pem

where:

- `enable-https` indicates to enable https support, default off
- `key` is the path to the key file, default `key.pem`
- `cert` is the path to the cert file, default `cert.pem`

You can test using both GET and POST using curl:

    curl "localhost:5000/authenticate?email_address=fake@example.com&token=foobar&password=fakefake"

To test https with a self-signed certificate, you must first grab the ca cert:

    openssl s_client -showcerts -servername server -connect localhost:5000 > cacert.pem

and then pass it to curl:

    curl --cacert cacert.pem "https://localhost:5000/authenticate?email_address=fake@example.com&token=foobar&password=fakefake"
