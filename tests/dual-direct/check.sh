#!/bin/sh
set -eu
cd "$(dirname "$0")/../.."
mkdir -p .build/host-tests

for profile in stock dual; do
    flags=""
    if [ "$profile" = dual ]; then
        flags="-DHYPERK_DUAL_DIRECT=1"
    fi
    if [ "${SANITIZE:-0}" = 1 ]; then
        flags="$flags -O1 -g -fno-omit-frame-pointer -fsanitize=address,undefined -fno-sanitize-recover=all"
    fi
    ${CXX:-c++} -std=c++17 -Wall -Wextra -Werror -Wno-unused-function \
        -DARDUINO_ARCH_ESP32 -DWEBSERVER_USE_ETHERNET -DGLEDOPTO_GL_C_616WL \
        -DUSE_ASYNC_WEBSERWER -DAPP_NAME='"Hyperk"' $flags \
        -Itests/dual-direct/stubs -Iinclude src/main.cpp tests/dual-direct/main_test.cpp \
        -o ".build/host-tests/$profile"
    if [ "$profile" = stock ]; then
        ".build/host-tests/$profile" stock
    else
        for scenario in dual late no-creds overlap teardown-failed teardown-partial; do
            ".build/host-tests/$profile" "$scenario"
        done
    fi
done
