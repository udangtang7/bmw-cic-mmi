#!/bin/sh
set -eu
cd "$(dirname "$0")/../.."
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT HUP INT TERM
cc=${CC:-cc}
$cc -std=gnu99 -D_POSIX_C_SOURCE=200809L -Wall -Wextra -Werror -pthread ${TEST_CFLAGS:-} \
  -DCICAA_HOST_TEST -DCICAA_EXPERIMENTAL_RADIO -Iaa/tests/fakes -Ishared -Iaa/src/libcicaa \
  aa/tests/test_cicaa_radio_worker.c aa/src/libcicaa/cicaa.c \
  aa/src/libcicaa/aa_radio_runtime.c aa/src/libcicaa/aa_radio_projection.c \
  aa/src/libcicaa/aa_radio_ipc.c aa/src/libcicaa/aa_tcp.c \
  aa/src/libcicaa/aa_wl_worker.c aa/src/libcicaa/aa_wl_bootstrap.c -o "$work/worker"
python3 aa/tests/test_cicaa_radio_worker.py "$work/worker"
