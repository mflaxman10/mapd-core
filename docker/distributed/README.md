Docker Compose configs that starts up a local two-node cluster.

Requires `nvidia-docker2` to be installed and requires at least version 1.19.0 of `docker-compose`.

By default this will pull the [omnisci/omnisci-ee-cuda](https://hub.docker.com/r/omnisci/omnisci-ee-cuda) image from Docker Hub. This image includes OmniSci Enterprise Edition (required to use distributed). A trial license is available from https://www.omnisci.com/platform/downloads/

Cluster and node config files are in `./config`, data dirs are in `./data`.

To start, simply run:

    docker-compose up

And test Immerse:

    http://<ip address>:6273

Note: since distributed mode requires Enterprise Edition, Immerse will require you to enter a license key on first run.

## Using custom builds of OmniSci

The `docker-compose.yml` config assumes the image+tag to use is `omnisci/omnisci-ee-cuda:latest`. You can grab any recent image off our internal Docker registry and re-tag as that:

    export SHA1=384c023231e323114c177a21444f12fac9bd9b35
    docker pull docker-internal.mapd.com/mapd/mapd-render:$SHA1
    docker tag docker-internal.mapd.com/mapd/mapd-render:$SHA1 omnisci/omnisci-ee-cuda:latest

Every `master` Jenkins job generates a container and pushes it to the internal registry. You can also generate and push containers for branches by enabling the `build_container` option in `mapd2-multi`.

For more info on the internal Docker registry, see: [MapD Wiki - Containers](https://mapdgpu.atlassian.net/wiki/spaces/EN/pages/67665963/Containers)
