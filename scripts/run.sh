#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
make --no-print-directory build/kernel.elf build/disk.img
qemu=qemu-system-aarch64
available=$("$qemu" -audiodev help)
backend=
# Realize the same sound device with the CPU stopped. This opens the host
# playback voice and catches e.g. a compiled-in PipeWire without a server.
for candidate in ${AUDIO_BACKEND:-pa pipewire sdl}; do
    grep -Fxq -- "$candidate" <<<"$available" || continue
    if diagnostic=$(printf '%s\n' '{"execute":"qmp_capabilities"}' '{"execute":"quit"}' |
        timeout 5 "$qemu" -M virt -S -nodefaults -display none -serial none -monitor none \
        -qmp stdio -audiodev "$candidate,id=snd,out.frequency=48000,out.channels=2,out.format=s16" \
        -device virtio-sound-device,audiodev=snd 2>&1 >/dev/null) &&
        [[ "$diagnostic" != *"Could not create a backend for voice "*".out"* ]]; then
        backend=$candidate
        break
    fi
    printf 'Audio probe failed for %s\n%s\n' "$candidate" "$diagnostic" >&2
done
if [[ -z "$backend" ]]; then
    echo 'No working audio output. Check the host sound server or WSLg PulseServer.' >&2
    exit 1
fi
displays=$("$qemu" -display help)
if grep -Fxq gtk <<<"$displays"; then display=gtk
elif grep -Fxq sdl <<<"$displays"; then display=sdl
else echo 'QEMU needs a GTK or SDL display for interactive play.' >&2; exit 1
fi
printf 'kernboy demo: display=%s audio=%s disk=build/disk.img\n' "$display" "$backend"
exec "$qemu" -M virt,gic-version=2 -cpu cortex-a57 -smp 1 -m 256M -display "$display" \
    -global virtio-mmio.force-legacy=false -kernel build/kernel.elf -append "mode=play" \
    -monitor none -serial stdio \
    -drive if=none,file=build/disk.img,format=raw,id=hd0 -device virtio-blk-device,drive=hd0 \
    -device virtio-gpu-device,xres=480,yres=320 -device virtio-keyboard-device \
    -audiodev "$backend,id=snd,out.frequency=48000,out.channels=2,out.format=s16" \
    -device virtio-sound-device,audiodev=snd
