#!/bin/bash
#
# Build the sqlite ODBC driver from source

set -x

mkdir /deps-build/
pushd /deps-build/

git clone https://github.com/sqlite/sqlite.git
pushd sqlite
CFLAGS=-fPIC ./configure --prefix=/opt/sqlite --enable-shared=no
autoconf
make
make install
popd

git clone https://github.com/softace/sqliteodbc
pushd sqliteodbc
./configure --with-sqlite3=/opt/sqlite --prefix=/opt/sqliteodbc --with-odbc=/usr/local/mapd-deps/ --enable-static=no
mkdir -p /opt/sqliteodbc/lib
make
make install
popd

popd

rm -fr /deps-build/
