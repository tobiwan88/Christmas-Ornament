#!/usr/bin/env bash
set -e

if [ -n "${VIRTUAL_ENV:-}" ] && [ -f "${VIRTUAL_ENV}/bin/activate" ]; then
    # shellcheck disable=SC1091
    source "${VIRTUAL_ENV}/bin/activate"
elif [ -f "${HOME}/.venv/bin/activate" ]; then
    # shellcheck disable=SC1091
    source "${HOME}/.venv/bin/activate"
fi

if [ $# -eq 0 ]; then
    echo "TREE-01 NCS build environment ready (ZEPHYR_SDK_INSTALL_DIR=${ZEPHYR_SDK_INSTALL_DIR:-unset})"
    exec /bin/bash
else
    exec "$@"
fi
