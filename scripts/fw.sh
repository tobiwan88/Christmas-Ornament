#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
#
# Manage and run commands in the TREE-01 NCS v3.4.2 build container.
#
# Usage:
#   scripts/fw.sh image-build             Build local image tree01-ncs:v3.4.2
#   scripts/fw.sh up                      Start persistent container (mounts firmware/.ncs)
#   scripts/fw.sh down                    Stop and remove container
#   scripts/fw.sh init                    Initialize and update NCS v3.4.2 west workspace
#   scripts/fw.sh '<command>'             Run command in /workspace with NCS env active
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "$0")/.." && pwd)"
FW_CONTAINER="${FW_CONTAINER:-tree_build}"
FW_IMAGE="${FW_IMAGE:-tree01-ncs:v3.4.2}"
NCS_WS="${REPO_ROOT}/firmware/.ncs"

detect_runtime() {
    if command -v container >/dev/null 2>&1; then
        echo "container"
    elif command -v docker >/dev/null 2>&1; then
        echo "docker"
    else
        echo "fw.sh: neither Apple 'container' nor 'docker' found in PATH" >&2
        exit 1
    fi
}

cmd_image_build() {
    local rt
    rt="$(detect_runtime)"
    if [ "$rt" = "container" ]; then
        container build --cpus 4 --memory 4g -f "${REPO_ROOT}/firmware/docker/Dockerfile" -t "${FW_IMAGE}" "${REPO_ROOT}"
    else
        docker build -f "${REPO_ROOT}/firmware/docker/Dockerfile" -t "${FW_IMAGE}" "${REPO_ROOT}"
    fi
}

cmd_up() {
    local rt
    rt="$(detect_runtime)"
    mkdir -p "${NCS_WS}"
    if [ "$rt" = "container" ]; then
        if container ls -q | grep -qx "${FW_CONTAINER}"; then
            echo "fw.sh: container '${FW_CONTAINER}' already running"
            return 0
        fi
        container rm "${FW_CONTAINER}" >/dev/null 2>&1 || true
        container run -d --name "${FW_CONTAINER}" \
            --cpus 4 --memory 4g \
            -v "${NCS_WS}:/workspace" \
            -v "${REPO_ROOT}:/workspace/Christmas-Ornament" \
            "${FW_IMAGE}" sleep infinity
    else
        if docker ps --format '{{.Names}}' | grep -qx "${FW_CONTAINER}"; then
            echo "fw.sh: container '${FW_CONTAINER}' already running"
            return 0
        fi
        docker rm -f "${FW_CONTAINER}" >/dev/null 2>&1 || true
        docker run -d --name "${FW_CONTAINER}" \
            -v "${NCS_WS}:/workspace" \
            -v "${REPO_ROOT}:/workspace/Christmas-Ornament" \
            "${FW_IMAGE}" sleep infinity
    fi
}

cmd_down() {
    local rt
    rt="$(detect_runtime)"
    if [ "$rt" = "container" ]; then
        container stop "${FW_CONTAINER}" >/dev/null 2>&1 || true
        container rm "${FW_CONTAINER}" >/dev/null 2>&1 || true
    else
        docker rm -f "${FW_CONTAINER}" >/dev/null 2>&1 || true
    fi
}

run_in_env() {
    local inner_cmd="$1"
    local wrapped="source \"\${HOME}/.venv/bin/activate\" && export ZEPHYR_BASE=/workspace/zephyr && cd /workspace && ${inner_cmd}"

    if [ -d "/workspace/Christmas-Ornament/firmware" ] && [ -f "${HOME}/.venv/bin/activate" ]; then
        exec bash -c "${wrapped}"
    fi

    local rt
    rt="$(detect_runtime)"
    if [ "$rt" = "container" ]; then
        exec container exec "${FW_CONTAINER}" bash -lc "${wrapped}"
    else
        exec docker exec "${FW_CONTAINER}" bash -lc "${wrapped}"
    fi
}

cmd_init() {
    local init_cmd='
        rm -rf /workspace/Christmas-Ornament/.west
        if [ ! -f /workspace/.west/config ]; then
            mkdir -p /workspace/.west
            printf "[manifest]\npath = Christmas-Ornament/firmware\nfile = west.yml\n" > /workspace/.west/config
        fi
        west update --narrow -o=--depth=1
        west zephyr-export
        west packages pip --install || true
    '
    local wrapped="source \"\${HOME}/.venv/bin/activate\" && cd /workspace && ${init_cmd}"
    local rt
    rt="$(detect_runtime)"
    if [ "$rt" = "container" ]; then
        exec container exec "${FW_CONTAINER}" bash -lc "${wrapped}"
    else
        exec docker exec "${FW_CONTAINER}" bash -lc "${wrapped}"
    fi
}

if [ $# -eq 0 ]; then
    echo "Usage: $0 {image-build|up|down|init|<command>}" >&2
    exit 2
fi

case "$1" in
    image-build)
        cmd_image_build
        ;;
    up)
        cmd_up
        ;;
    down)
        cmd_down
        ;;
    init)
        cmd_init
        ;;
    *)
        run_in_env "$*"
        ;;
esac
