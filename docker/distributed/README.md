Docker Compose configs that starts up a local two-node cluster.

Requires `nvidia-docker2` to be installed and the `nvidia` runtime set as the default. One way to set the default runtime is with the following `/etc/docker/daemon.json` (might be distro-dependent):

    {
        "default-runtime": "nvidia",
        "runtimes": {
            "nvidia": {
                "path": "/usr/bin/nvidia-container-runtime",
                "runtimeArgs": []
            }
        }
    }

Next the `docker-compose.yml` config assumes the image+tag to use is `mapd/mapd:latest`. You can grab any image off our internal Docker registry and re-tag as that:

    export SHA1=384c023231e323114c177a21444f12fac9bd9b35
    docker pull docker-internal.mapd.com/mapd/mapd-render:$SHA1
    docker tag docker-internal.mapd.com/mapd/mapd-render:$SHA1 mapd/mapd:latest

Every `master` Jenkins job generates a container and pushes it to the internal registry. You can also generate and push containers for branches by enabling the `build_container` option in `mapd2-multi`.

For more info on the internal Docker registry, see: [MapD Wiki - Containers](https://mapdgpu.atlassian.net/wiki/spaces/EN/pages/67665963/Containers)

Then start the cluster:

    docker-compose up

ctrl-c to kill it.

Cluster and node config files are in `./config`, data dirs are in `./data`.
