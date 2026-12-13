#!/bin/bash
# Copyright (c) 2026 jrvrc
# SPDX-License-Identifier: Apache-2.0
# Build the cyclemodel plugin against the local QEMU source tree.
#
# SIL Kit is optional. Point SILKIT_ROOT at an installation that contains
# include/silkit/SilKit.hpp and lib/libSilKit.so, or provide a silkit.pc so
# that pkg-config finds it. Without SIL Kit the plugin is built without the
# silkit=/io= options.
set -e
cd "$(dirname "$0")/../plugin"

INCLUDES="-I ../qemu-11.1.4/include/plugins -I ../silkit/include $(pkg-config --cflags glib-2.0)"
LIBS="$(pkg-config --libs glib-2.0)"

SILKIT_CFLAGS=""
SILKIT_LIBS=""
if [ -n "${SILKIT_ROOT:-}" ]; then
    SILKIT_CFLAGS="-I$SILKIT_ROOT/include"
    SILKIT_LIBS="-L$SILKIT_ROOT/lib -L$SILKIT_ROOT/lib64 -Wl,-rpath,$SILKIT_ROOT/lib -Wl,-rpath,$SILKIT_ROOT/lib64 -lSilKit"
elif pkg-config --exists silkit 2> /dev/null; then
    SILKIT_CFLAGS="$(pkg-config --cflags silkit)"
    SILKIT_LIBS="$(pkg-config --libs silkit)"
fi

if [ -n "$SILKIT_CFLAGS" ]; then
    echo "cyclemodel: building with SIL Kit"
    gcc -c -fPIC -O2 -Wall -Wextra -Wno-unused-parameter -DHAVE_SILKIT \
        $INCLUDES $SILKIT_CFLAGS cyclemodel.c -o cyclemodel.o
    g++ -c -fPIC -O2 -Wall -Wextra -std=c++17 -DHAVE_SILKIT \
        $INCLUDES $SILKIT_CFLAGS silkit_bridge.cpp -o silkit_bridge.o
    g++ -shared cyclemodel.o silkit_bridge.o -o libcyclemodel.so $LIBS $SILKIT_LIBS
    rm -f cyclemodel.o silkit_bridge.o
else
    echo "cyclemodel: building without SIL Kit (set SILKIT_ROOT to enable)"
    gcc -shared -fPIC -O2 -Wall -Wextra -Wno-unused-parameter \
        $INCLUDES cyclemodel.c -o libcyclemodel.so $LIBS
fi
ls -la libcyclemodel.so