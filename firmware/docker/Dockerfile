# syntax=docker/dockerfile:1.7

# nRF Connect SDK v3.4.2 container extending ghcr.io/tobiwan88/zephyr_docker:arm
ARG BASE_IMAGE=ghcr.io/tobiwan88/zephyr_docker:arm
FROM ${BASE_IMAGE}

ARG NCS_VERSION=v3.4.2

USER root

RUN --mount=type=cache,target=/var/cache/apt,sharing=locked \
    --mount=type=cache,target=/var/lib/apt,sharing=locked \
    apt-get update && apt-get install -y --no-install-recommends \
    pkgconf \
    libssl-dev \
    libffi-dev \
    curl \
    jq \
    clang-format \
    cppcheck \
    xxd \
    python3-tk \
    && rm -rf /var/lib/apt/lists/* \
    && mkdir -p /workspace \
    && chown -R zephyr:zephyr /workspace

COPY --chown=zephyr:zephyr firmware/docker/entrypoint.sh /usr/local/bin/tree-entrypoint.sh
RUN chmod +x /usr/local/bin/tree-entrypoint.sh

USER zephyr

# Install NCS / MCUboot / test Python dependencies into the existing venv
RUN pip install --no-cache-dir \
    intelhex \
    imgtool \
    cbor2 \
    cryptography \
    click \
    pyyaml \
    pyelftools \
    protobuf \
    pytest \
    pre-commit \
    gcovr \
    psutil \
    packaging \
    tqdm \
    jsonschema \
    west \
    && pip cache purge

WORKDIR /workspace

ENTRYPOINT ["/usr/local/bin/tree-entrypoint.sh"]

LABEL org.opencontainers.image.title="tree01-ncs" \
      org.opencontainers.image.description="nRF Connect SDK ${NCS_VERSION} container for TREE-01 Christmas Ornament" \
      ncs.version="${NCS_VERSION}"
