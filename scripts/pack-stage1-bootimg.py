#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Pack BootShim.bin + SILICIUM_UEFI.fd + stock FDT (+ optional ramdisk) into
an Android v0 boot image for safe `fastboot boot` testing on Xiaomi 14 Pro.
"""
import argparse
import gzip
import hashlib
import struct
from pathlib import Path

PAGE_SIZE = 4096
BASE_ADDR = 0x00000000
KERNEL_ADDR = BASE_ADDR + 0x00008000
RAMDISK_ADDR = BASE_ADDR + 0x01000000
SECOND_ADDR = BASE_ADDR + 0x00F00000
TAGS_ADDR = BASE_ADDR + 0x00000100


def pad(data: bytes, page: int = PAGE_SIZE) -> bytes:
    rem = len(data) % page
    return data if rem == 0 else data + b'\x00' * (page - rem)


def sha1_id(kernel: bytes, ramdisk: bytes) -> bytes:
    h = hashlib.sha1()
    for blob in (kernel, ramdisk, b''):
        h.update(blob)
        h.update(struct.pack('<I', len(blob)))
    return h.digest().ljust(32, b'\x00')


def build_v0(kernel: bytes, ramdisk: bytes, cmdline: str = '') -> bytes:
    hdr = bytearray(PAGE_SIZE)
    struct.pack_into(
        '<8s10I16s512s32s1024s',
        hdr,
        0,
        b'ANDROID!',
        len(kernel), KERNEL_ADDR,
        len(ramdisk), RAMDISK_ADDR,
        0, SECOND_ADDR,
        TAGS_ADDR, PAGE_SIZE,
        0,  # header_version = 0
        0,  # os_version
        b'',
        cmdline.encode('ascii')[:512],
        sha1_id(kernel, ramdisk),
        b'',
    )
    return bytes(hdr) + pad(kernel) + pad(ramdisk)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--shim', required=True, type=Path)
    ap.add_argument('--fd', required=True, type=Path)
    ap.add_argument('--dtb', required=True, type=Path)
    ap.add_argument('--ramdisk', type=Path)
    ap.add_argument('--out', required=True, type=Path)
    args = ap.parse_args()

    shim = args.shim.read_bytes()
    fd = args.fd.read_bytes()
    dtb = args.dtb.read_bytes()
    if len(fd) != 0x300000:
        raise SystemExit(f'unexpected FD size {len(fd):#x}, expected 0x300000')
    if dtb[:4] != b'\xd0\x0d\xfe\xed':
        raise SystemExit('invalid DTB magic')
    if shim[56:60] != b'ARM\x64':
        raise SystemExit('BootShim missing ARM64 header magic')

    gz = gzip.compress(shim + fd, mtime=0)
    kernel = gz + dtb
    ramdisk = args.ramdisk.read_bytes() if args.ramdisk else b''
    img = build_v0(kernel, ramdisk)

    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_bytes(img)
    print(f'out:     {args.out} ({len(img)} bytes)')
    print(f'sha256:  {hashlib.sha256(img).hexdigest()}')
    print(f'kernel:  {len(kernel)} bytes (gzip={len(gz)} + dtb={len(dtb)})')
    print(f'ramdisk: {len(ramdisk)} bytes')


if __name__ == '__main__':
    main()
