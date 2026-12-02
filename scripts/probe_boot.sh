#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."

log=build/probe_boot.log

make --no-print-directory build/kernel.elf
truncate -s 1M build/probe.img
status=0
timeout 20s qemu-system-aarch64 \
    -M virt -cpu cortex-a57 -smp 1 -m 256M \
    -global virtio-mmio.force-legacy=false \
    -kernel build/kernel.elf -nographic \
    -drive if=none,file=build/probe.img,format=raw,id=hd0 \
    -device virtio-blk-device,drive=hd0 \
    -device virtio-gpu-device,xres=480,yres=320 \
    -device virtio-keyboard-device \
    -audiodev wav,id=snd0,path=build/probe.wav \
    -device virtio-sound-device,audiodev=snd0 \
    < /dev/null > "$log" 2>&1 || status=$?
cat "$log"
echo "QEMU exit=$status"
[[ $status -eq 0 ]] || exit "$status"

grep -Fxq 'probe_complete devices=4; PSCI SYSTEM_OFF' "$log"
for device in '2 (blk)' '16 (gpu)' '18 (keyboard)' '25 (sound)'; do
    grep -Fq " Version=2 DeviceID=$device VendorID=0x" "$log"
done
echo 'Gate A PASS'
