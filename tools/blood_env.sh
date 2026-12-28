#!/usr/bin/env bash
# Source this script on Linux or macOS to add Blood v0.0.25 and optional CUDA to PATH:
#   source ./tools/blood_env.sh

BLOOD_BIN="${BLOOD_BIN:-$HOME/.local/share/blood/v0.0.25/bin}"
if [ -d "$BLOOD_BIN" ]; then
    export PATH="$BLOOD_BIN:$PATH"
fi

if [ -n "${CUDA_PATH:-}" ] && [ -d "$CUDA_PATH/bin" ]; then
    export PATH="$CUDA_PATH/bin:$PATH"
elif [ -d "/usr/local/cuda/bin" ]; then
    export CUDA_PATH="/usr/local/cuda"
    export PATH="/usr/local/cuda/bin:$PATH"
fi
