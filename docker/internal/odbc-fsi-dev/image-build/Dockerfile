FROM docker-internal.mapd.com/mapd/core-build-ubuntu1804-cuda11.0

# Manually rotate repository signing keys https://forums.developer.nvidia.com/t/notice-cuda-linux-repository-key-rotation/212772
RUN rm /etc/apt/sources.list.d/cuda.list \
  && rm /etc/apt/sources.list.d/nvidia-ml.list \
  && apt-key del 7fa2af80 \
  && wget -q https://developer.download.nvidia.com/compute/cuda/repos/ubuntu1804/x86_64/cuda-keyring_1.0-1_all.deb \
  && dpkg -i cuda-keyring_1.0-1_all.deb

RUN apt-get update && \
  apt-get install -y \
  libsqliteodbc \
  odbc-postgresql \
  sqlite3 \
  gdb \
  vim \
  unixodbc \
  libsasl2-2 \
  libsasl2-modules-gssapi-mit \
  && rm -rf /var/lib/apt/lists/*

RUN wget https://s3.amazonaws.com/redshift-downloads/drivers/odbc/1.4.45.1000/AmazonRedshiftODBC-64-bit-1.4.45.1000-1.x86_64.deb
RUN sudo dpkg -i ./AmazonRedshiftODBC-64-bit-1.4.45.1000-1.x86_64.deb

RUN wget https://sfc-repo.snowflakecomputing.com/odbc/linux/2.24.5/snowflake-odbc-2.24.5.x86_64.deb
RUN sudo dpkg -i ./snowflake-odbc-2.24.5.x86_64.deb

RUN wget https://storage.googleapis.com/simba-bq-release/odbc/SimbaODBCDriverforGoogleBigQuery_2.5.0.1001-Linux.tar.gz
RUN tar -xzf ./SimbaODBCDriverforGoogleBigQuery_2.5.0.1001-Linux.tar.gz && \
  sudo mkdir -p /opt/simba/ && \
  sudo tar -xzf ./SimbaODBCDriverforGoogleBigQuery_2.5.0.1001-Linux/SimbaODBCDriverforGoogleBigQuery64_2.5.0.1001.tar.gz -C  /opt/simba/ && \
  sudo mv /opt/simba/SimbaODBCDriverforGoogleBigQuery64_2.5.0.1001 /opt/simba/bigqueryodbc && \
  sudo cp ./SimbaODBCDriverforGoogleBigQuery_2.5.0.1001-Linux/GoogleBigQueryODBC.did /opt/simba/bigqueryodbc/lib && \
  sudo cp -r /opt/simba/bigqueryodbc/ErrorMessages/en-US /opt/simba/bigqueryodbc/lib/
ENV bigquery_project="mapd-engineering"

RUN wget https://downloads.cloudera.com/connectors/hive-2.5.25.1020/Debian/clouderahiveodbc_2.5.25.1020-2_amd64.deb
RUN sudo dpkg -i ./clouderahiveodbc_2.5.25.1020-2_amd64.deb

RUN mkdir -p /usr/lib/odbc-drivers

RUN ln -s /usr/lib/x86_64-linux-gnu/odbc/libsqlite3odbc.so /usr/lib/odbc-drivers/libsqliteodbc.so

RUN ln -s /usr/lib/x86_64-linux-gnu/odbc/psqlodbca.so /usr/lib/odbc-drivers/libpgodbc.so

RUN ln -s /opt/amazon/redshiftodbc/lib/64/libamazonredshiftodbc64.so /usr/lib/odbc-drivers/libamazonredshiftodbc64.so

RUN ln -s /usr/lib/snowflake/odbc/lib/libSnowflake.so /usr/lib/odbc-drivers/libSnowflake.so

RUN ln -s /opt/simba/bigqueryodbc/lib/libgooglebigqueryodbc_sb64.so /usr/lib/odbc-drivers/libgooglebigqueryodbc_sb64.so

# TODO: Uncomment below COPY and update setup documentation with instructions
# on how to download OmniSci ODBC driver when the ODBC driver issue is fixed
# COPY ./libOmniSciODBC.so /usr/lib/odbc-drivers/

COPY ./odbc.ini /etc/odbc.ini
COPY ./odbcinst.ini /etc/odbcinst.ini

RUN mkdir -p /var/lib/odbc-fsi-dev/

RUN sqlite3 /var/lib/odbc-fsi-dev/test_db.sqlite

RUN echo "source /usr/local/mapd-deps/mapd-deps.sh" >> /root/.bashrc

RUN echo "LD_LIBRARY_PATH=/usr/lib/x86_64-linux-gnu:$LD_LIBRARY_PATH" >> /root/.bashrc

WORKDIR /odbc-fsi-src
