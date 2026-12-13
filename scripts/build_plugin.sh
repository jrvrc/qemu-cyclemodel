#!/bin/bash
# Copyright (c) 2026 jrvrc
# SPDX-License-Identifier: Apache-2.0
# Build the cyclemodel plugin against the local QEMU source tree.
set -e
cd "$(dirname "$0")/../plugin"
gcc -shared -fPIC -O2 -Wall -Wextra -Wno-unused-parameter \
    -I ../qemu-11.1.4/include/plugins $(pkg-config --cflags glib-2.0) \
    cyclemodel.c -o libcyclemodel.so $(pkg-config --libs glib-2.0)
ls -la libcyclemodel.so
