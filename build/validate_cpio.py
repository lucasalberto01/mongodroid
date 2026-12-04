#!/usr/bin/env python3
"""validate_cpio.py - lista e valida um initramfs cpio newc (gzip)."""
import sys, gzip

def main():
    path = sys.argv[1]
    raw = open(path, "rb").read()
    data = gzip.decompress(raw) if raw[:2] == b"\x1f\x8b" else raw
    off = 0
    n = len(data)
    print("total descomprimido:", n, "bytes")
    while off + 110 <= n:
        hdr = data[off:off+110]
        if hdr[:6] != b"070701":
            print("ERRO: magic invalido em offset", off, hdr[:6])
            return 1

        def f(i):
            return int(hdr[i:i+8], 16)

        mode = f(14)
        filesize = f(54)
        rdevmaj = f(78)
        rdevmin = f(86)
        namesize = f(94)
        name = data[off+110:off+110+namesize-1].decode("ascii", "replace")
        hdr_names = 110 + namesize
        pad1 = (4 - (hdr_names % 4)) % 4
        data_off = off + hdr_names + pad1
        pad2 = (4 - (filesize % 4)) % 4
        kind = "dir" if (mode & 0o170000) == 0o040000 else \
               "chr" if (mode & 0o170000) == 0o020000 else \
               "reg" if (mode & 0o170000) == 0o100000 else "?"
        extra = ""
        if kind == "chr":
            extra = " rdev=%d:%d" % (rdevmaj, rdevmin)
        print("  %-14s %-3s mode=%06o size=%d%s" % (name, kind, mode & 0o7777, filesize, extra))
        if name == "TRAILER!!!":
            print("OK: trailer encontrado.")
            return 0
        off = data_off + filesize + pad2
    print("ERRO: trailer nao encontrado")
    return 1

if __name__ == "__main__":
    sys.exit(main())
