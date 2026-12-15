#!/bin/sh
# Use a Buildx builder with linux/amd64 and linux/arm64 support.
# Export only to local files. No push or registry login.
set -eu
cd "$(dirname "$0")"
tag=ghcr.io/wlodeka/fhs-stock-bridge:v1.1.1
base=fhs-stock-bridge-v1.1.1
docker buildx build --platform linux/arm64,linux/amd64 --tag "$tag" \
    --output "type=oci,dest=$base.oci.tar" .
for arch in arm64 amd64; do
    docker buildx build --platform "linux/$arch" --tag "$tag" \
        --output "type=docker,dest=$base-$arch.tar" .
done
