FROM ubuntu:18.04 AS extract

WORKDIR /mapd/
COPY mapd-latest-Linux-x86_64.tar.gz /mapd/
RUN tar xvf mapd-latest-Linux-x86_64.tar.gz --strip-components=1 && \
    rm -rf mapd-latest-Linux-x86_64.tar.gz

FROM ubuntu:18.04
LABEL maintainer "Andrew Seidl <andrew@mapd.com>"

COPY --from=extract /mapd /mapd
RUN mkdir -p /mapd-storage/sds

WORKDIR /mapd

EXPOSE 6277

CMD /mapd/bin/StringDictionaryServer --port 6277 --path /mapd-storage/sds
