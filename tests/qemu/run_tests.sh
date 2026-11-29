#!/usr/bin/env bash
# Build and test the kernel.
#   1. compile every source of the LPC55S69 project (kernel, syscalls, VFS,
#      drivers, start-up) against the real NXP headers;
#   2. build 4 test scenarios for QEMU mps2-an505 (Cortex-M33), at -O0 and -O2,
#      and run them.
#
# Requirements: arm-none-eabi-gcc and qemu-system-arm (QEMU >= 7.2) in PATH,
# or set ARM_GCC_BIN / QEMU_BIN to the folders that contain them.
#
# Usage: bash tests/qemu/run_tests.sh
set -u

HERE="$(cd "$(dirname "$0")" && pwd)"
FW="$HERE/../../firmware"
OUT="${OUT:-$HERE/build}"
GCC="${ARM_GCC_BIN:+$ARM_GCC_BIN/}arm-none-eabi-gcc"
QEMU="${QEMU_BIN:+$QEMU_BIN/}qemu-system-arm"
CPU="-mcpu=cortex-m33 -mthumb -mfpu=fpv5-sp-d16 -mfloat-abi=hard"

rm -rf "$OUT" && mkdir -p "$OUT/lpc"
fail=0

echo "== 1. Compile the LPC55S69 project sources"
INC="-I$FW/CMSIS -I$FW/LPC55S69/drivers -I$FW/LPC55S69/mcuxpresso -I$FW/board \
 -I$FW/component/lists -I$FW/component/serial_manager -I$FW/component/uart \
 -I$FW/device -I$FW/drivers -I$FW/source -I$FW/startup -I$FW/utilities -I$FW/trustzone"
DEF="-DCPU_LPC55S69JBD100 -DCPU_LPC55S69JBD100_cm33 -DCPU_LPC55S69JBD100_cm33_core0 \
 -DSDK_DEBUGCONSOLE=0 -D__MCUXPRESSO -D__USE_CMSIS -DDEBUG -D__NEWLIB__"
for f in "$FW"/kernel/*.c "$FW"/source/*.c "$FW"/device/*.c "$FW"/startup/*.c "$FW"/startup/svc.s; do
    o="$OUT/lpc/$(basename "$f").o"
    if "$GCC" $CPU -O0 -g -std=gnu99 -Wall -c $INC $DEF "$f" -o "$o" 2> "$o.log"; then
        if grep -q "warning" "$o.log"; then echo "   warnings in $(basename "$f"):"; grep "warning" "$o.log" | sed 's/^/     /'; fi
    else
        echo "   FAIL $(basename "$f")"; sed 's/^/     /' "$o.log" | head -20; fail=1
    fi
done
[ $fail -eq 0 ] && echo "   ok"

echo "== 2. Kernel tests on QEMU mps2-an505"
TINC="-I$HERE -I$FW/CMSIS -I$FW/kernel -I$FW/source -I$FW/device"
SRC="$HERE/startup.c $HERE/test_main.c $FW/kernel/kernel.c $FW/kernel/list.c $FW/source/oslib.c $FW/startup/svc.s"
names=("" "round robin (preemption)" "task_wait / task_yield / task_kill" "semaphores (producer/consumer, mutex)" "VFS + interrupt-driven blocking read")
for opt in O0 O2; do
    for t in 1 2 3 4; do
        extra=""; [ $t -eq 4 ] && extra="$FW/device/vfs.c"
        elf="$OUT/test${t}_$opt.elf"
        if ! "$GCC" $CPU -$opt -g -std=gnu99 -Wall -DTEST=$t $TINC \
              -nostartfiles --specs=nano.specs --specs=nosys.specs \
              -T "$HERE/an505.ld" -Wl,--gc-sections $SRC $extra -o "$elf" > "$elf.log" 2>&1; then
            echo "   [$opt] test $t: BUILD FAIL"; grep -v "is not implemented and will always fail" "$elf.log" | head -20; fail=1; continue
        fi
        res=$(timeout 30 "$QEMU" -M mps2-an505 -cpu cortex-m33 -nographic -monitor none -serial none \
              -semihosting-config enable=on,target=native,userspace=on -kernel "$elf" 2>&1)
        code=$?
        if [ $code -eq 0 ] && echo "$res" | grep -q "RESULT: PASS"; then
            echo "   [$opt] test $t ${names[$t]}: PASS"
        else
            echo "   [$opt] test $t ${names[$t]}: FAIL (exit $code)"; echo "$res" | sed 's/^/     /' | tail -10; fail=1
        fi
        echo "$res" | grep -v RESULT | sed 's/^/       /'
    done
done

echo
[ $fail -eq 0 ] && echo "ALL TESTS PASSED" || echo "SOME TESTS FAILED"
exit $fail
