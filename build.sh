#!/bin/bash
# Build the ROM from an MSYS2 shell with devkitPro's gba-dev installed.
# From PowerShell:
#   C:\msys64\usr\bin\bash.exe -lc "/c/path/to/fletcher-gba/build.sh"
# Butano's location: set LIBBUTANO (default ../butano/butano, next to this folder), e.g.
#   LIBBUTANO=/c/devkit_extras/butano-21.10.1/butano ./build.sh
# Butano's asset tools need a `python` on PATH; set PYTHON_DIR to add a Windows Python to it.
source /etc/profile.d/devkit-env.sh
if [ -n "$PYTHON_DIR" ]; then
    export PATH="$PATH:$PYTHON_DIR"
fi
cd "$(dirname "$0")"
make -j"$(nproc)" "$@"
