#!/usr/bin/env python3
"""Create a packfs disk with a read-only directory and a fixed writable save slot."""
import argparse
import struct
from pathlib import Path

SECTOR = 512
ENTRY = struct.Struct("<24sII")
SAVE_HEADER = struct.Struct("<8s6I")

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("--file", action="append", default=[], metavar="NAME=PATH")
    parser.add_argument("--game", action="store_true", help="include Javreak-Out and both BGM tracks")
    parser.add_argument("--omit", action="append", default=[], metavar="NAME",
                        help="omit this named resource from the directory")
    parser.add_argument("--save-sectors", type=int, default=1024)
    parser.add_argument("--slot-file", type=Path, metavar="FILE",
                        help="seed the save area with a raw slot or a header and payload")
    parser.add_argument("--corrupt-slot", action="store_true",
                        help="flip one byte of the seeded payload, preserving its checksum")
    args = parser.parse_args()
    omitted = set(args.omit)
    if args.game:
        assets = Path(__file__).resolve().parents[1] / "assets"
        for subdir, name in (("roms", "Javreak-Out.gba"), ("music", "bgm1.wav"), ("music", "bgm2.wav")):
            path = assets / subdir / name
            if name not in omitted and not path.is_file():
                parser.error(f"missing game resource: {path}")
            args.file.append(f"{name}={path}")
    if not 1 <= args.save_sectors <= 0xffffffff:
        parser.error("--save-sectors must be a positive 32-bit sector count")
    entries, resources, names = bytearray(), [], set()
    sector = 1
    for spec in args.file:
        name, sep, path = spec.partition("=")
        if sep and name in omitted:
            continue
        encoded = name.encode("utf-8")
        if not sep or not 1 <= len(encoded) <= 23 or "\0" in name or name in names:
            parser.error(f"invalid or duplicate resource: {spec!r}")
        content = Path(path).read_bytes()
        if len(names) == 15 or len(content) > 0xffffffff or sector > 0xffffffff:
            parser.error("resource exceeds packfs directory limits")
        names.add(name)
        entries.extend(ENTRY.pack(encoded, sector, len(content)))
        resources.append(content)
        sector += (len(content) + SECTOR - 1) // SECTOR
    unknown = omitted.difference(spec.partition("=")[0] for spec in args.file)
    if unknown:
        parser.error("unknown --omit resource: " + ", ".join(sorted(unknown)))
    if sector > 0xffffffff:
        parser.error("resource data exceeds packfs address range")
    slot = bytearray(args.slot_file.read_bytes()) if args.slot_file else bytearray()
    if len(slot) > args.save_sectors * SECTOR:
        parser.error("--slot-file exceeds the physical save area")
    if args.corrupt_slot:
        if len(slot) < SAVE_HEADER.size:
            parser.error("--corrupt-slot needs a seeded --slot-file")
        magic, version, header_size, _, _, state_size, _ = SAVE_HEADER.unpack_from(slot)
        if (magic != b"KBOYSV01" or version != 1 or header_size != SAVE_HEADER.size
                or state_size == 0 or state_size > len(slot) - header_size):
            parser.error("--corrupt-slot needs a complete version 1 save payload")
        slot[header_size + state_size // 2] ^= 1
    header = struct.pack("<8sIII4x", b"KBOYPK01", len(names), sector, args.save_sectors)
    with args.output.open("wb") as disk:
        disk.write((header + entries).ljust(SECTOR, b"\0"))
        for content in resources:
            disk.write(content)
            disk.write(b"\0" * (-len(content) % SECTOR))
        disk.write(slot)
        disk.truncate((sector + args.save_sectors) * SECTOR)

if __name__ == "__main__":
    main()
