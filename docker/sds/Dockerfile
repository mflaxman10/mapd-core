FROM ubuntu:16.04 AS extract

WORKDIR /omnisci/
COPY omnisci-latest-Linux-x86_64.tar.gz /omnisci/
RUN tar xvf omnisci-latest-Linux-x86_64.tar.gz --strip-components=1 && \
    rm -rf omnisci-latest-Linux-x86_64.tar.gz

FROM ubuntu:16.04
LABEL maintainer "Andrew Seidl <andrew@mapd.com>"

COPY --from=extract /omnisci /omnisci
RUN ln -sf /omnisci /mapd
RUN mkdir -p /omnisci-storage/sds

WORKDIR /omnisci

EXPOSE 6277

CMD /omnisci/bin/omnisci_sd_server --port 6277 --path /omnisci-storage/sds
