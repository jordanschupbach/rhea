#!/usr/bin/env bash
# capture.sh THEA WORK: runs some tests of thea and keeps the OpenCL programs that they build in WORK/thea-gpu and WORK/thea-cpu
thea=$1 work=$2
gcc -O1 -shared -fPIC -I"$RHEA_OPENCL_HEADERS" "$(dirname "$0")/capture.c" -o "$work/capture.so" -ldl || exit
[ -e "$work/thea-cpu/test_core-0000.cl" ] && [ "$work/thea-cpu/test_core-0000.cl" -nt "$thea/build/rcc/libthea.so" ] && exit # still there
echo "running some tests of thea to collect its OpenCL programs"
mkdir -p "$work/thea-gpu" "$work/thea-cpu"
for dev in gpu cpu; do for t in core blas fft sparse solve random eig; do
  (cd "$work" && CAPTURE_DIR="$work/thea-$dev" LD_PRELOAD="$work/capture.so" THEA_DEVICE=$dev RHEA_DEVICES=$dev RHEA_GPU=nvidia timeout 100 "$thea/build/rcc/test_$t" > /dev/null 2>&1) &
done; wait; done
