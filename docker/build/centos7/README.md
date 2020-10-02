# MapD CentOS 7 Docker Image

## MapD docker image

The MapD docker image starts from the nvidia/cuda image based on centos7, i.e. "nvidia/cuda:11.0-devel-centos7" and installs all required dependencies to run MapD.

### Building the image

    docker build -t docker-internal.mapd.com/mapd/core-build-centos7-cuda11.0:test1 .

NOTE: Do not use the nvidia-docker or nvidia runtime docker when creating this image. Doing so may result in driver stubs being created in the image which reference your system's version of the drivers, which will lead to issues when starting the image with different drivers.

If the image is tested and successful, make sure to push it to the repo.

## MapD Jenkins build docker image

The MapD Jenkins build docker image starts from the image built from the Dockerfile in this directory, currently tagged "docker-internal.mapd.com/mapd/core-build-centos7-cuda11.0". It installs docker and initializes the "jenkins-slave" user for access from jenkins.

### Building the image

First, make sure to have the latest version of the "docker-internal.mapd.com/mapd/core-build-centos7-cuda11.0" build. The dockerfile ("Dockerfile.jenkins-ssh") does not specify a version to build from, so it will default to the :latest tag of the "docker-internal.mapd.com/mapd/core-build-centos7-cuda11.0" image. Ensure the "docker-internal.mapd.com/mapd/core-build-centos7-cuda11.0:latest" image matches the one you would like to build from.

    docker build -f Dockerfile.jenkins-ssh -t docker-internal.mapd.com/mapd/core-build-centos7-cuda11.0-jenkins-ssh:test1 .

NOTE: Do not use the nvidia-docker or nvidia runtime docker when creating this image.

If the image is tested and successful, make sure to push it to the repo.

### Running the container

    docker run -d --runtime=nvidia \
      -e NVIDIA_VISIBLE_DEVICES=2,3 \
      -p 2200:22 \
      -v /home/jenkins-slave/workspace/a:/home/jenkins-slave/workspace \
      -v /var/run/docker.sock:/var/run/docker.sock \
      docker-internal.mapd.com/mapd/core-build-centos7-cuda11.0-jenkins-ssh:20190705 \
      /usr/sbin/sshd -D

- `--runtime=nvidia` The image is run with the nvidia runtime
- `-e NVIDIA_VISIBLE_DEVICES=2,3` with the specified cards visible
- `-p 2200:22` port 2200 on the host machine mapped to the container SSH port. Make sure to set this port to one is available on the host machine, and set Jenkins to hit that port.
- `-v /home/jenkins-slave/workspace/a:/home/jenkins-slave/workspace` the container workspace is mapped to a directory on the host
- `-v /var/run/docker.sock:/var/run/docker.sock` the container is allowed access to the host's docker socker to run `docker` commands on the host (required for part of the build process)
- ` /usr/sbin/sshd -D` the cmd for the container is the SSH daemon
