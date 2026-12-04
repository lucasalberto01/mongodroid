#!/usr/bin/env python3
"""
build_ramdisk.py - cria um initramfs cpio (newc) + gzip para o Mongodroid.

Inclui /init e os nos de dispositivo basicos SEM precisar de root/mknod,
escrevendo o cabecalho cpio newc manualmente (campo rdev para char devices).

Uso:
    python3 build_ramdisk.py <init_binario> <saida.cpio.gz>
"""
import sys, os, gzip, hashlib
import argparse
import json
import subprocess
from pathlib import Path
from tempfile import TemporaryDirectory

# ---------- helpers cpio newc ----------
def _hex(v):
    return "%08X" % (v & 0xFFFFFFFF)

def _pad4(n):
    return (4 - (n % 4)) % 4

def cpio_entry(name, mode, data=b"", ino=1, rdev=(0, 0), nlink=1):
    """Retorna bytes de uma entrada cpio newc."""
    name_b = name.encode("ascii") + b"\x00"
    namesize = len(name_b)
    filesize = len(data)
    hdr = (
        "070701"
        + _hex(ino)
        + _hex(mode)
        + _hex(0)          # uid
        + _hex(0)          # gid
        + _hex(nlink)
        + _hex(0)          # mtime
        + _hex(filesize)
        + _hex(0)          # devmajor
        + _hex(0)          # devminor
        + _hex(rdev[0])    # rdevmajor
        + _hex(rdev[1])    # rdevminor
        + _hex(namesize)
        + _hex(0)          # check
    ).encode("ascii")
    out = hdr + name_b
    out += b"\x00" * _pad4(len(hdr) + namesize)
    out += data
    out += b"\x00" * _pad4(filesize)
    return out

S_IFREG = 0o100000
S_IFDIR = 0o040000
S_IFCHR = 0o020000

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--app", action="append", type=Path, default=[])
    parser.add_argument("--wifi-layout", type=Path,
                        default=Path(__file__).resolve().parents[1]
                        / "devices/samsung/sm-a015m/wifi-files.json")
    parser.add_argument("--gpu-firmware-dir", type=Path)
    parser.add_argument("--gpu-firmware-manifest", type=Path)
    parser.add_argument("inputs", nargs="+")
    args = parser.parse_args()
    sys.argv[1:] = args.inputs
    if len(sys.argv) not in (3, 5, 6, 8, 9):
        print("uso: build_ramdisk.py [--app pacote.hlapp] [--gpu-firmware-dir DIR --gpu-firmware-manifest JSON] <init_binario> <saida.cpio.gz> [vendor-original.img pasta-wcnss [busybox [curl ca-bundle [umtprd]]]]")
        sys.exit(1)
    init_path, out_path = sys.argv[1:3]

    with open(init_path, "rb") as f:
        init_data = f.read()

    buf = bytearray()
    ino = 1

    # diretorios
    for d in ("dev", "proc", "sys", "tmp"):
        buf += cpio_entry(d, S_IFDIR | 0o755, b"", ino=ino, nlink=2); ino += 1

    buf += cpio_entry("dev/input", S_IFDIR | 0o755, ino=ino, nlink=2)
    ino += 1

    # Os primeiros 32 devices evdev também ficam disponíveis sem devtmpfs.
    devs = [
        ("dev/console", 0o600, (5, 1)),
        ("dev/null",    0o666, (1, 3)),
        ("dev/random",  0o666, (1, 8)),
        ("dev/urandom", 0o666, (1, 9)),
        ("dev/kmsg",    0o600, (1, 11)),
        ("dev/fb0",     0o600, (29, 0)),
    ]
    if args.gpu_firmware_dir:
        devs.append(("dev/kgsl-3d0", 0o660, (236, 0)))
    devs.extend(("dev/input/event%d" % index, 0o600, (13, 64 + index))
                for index in range(32))
    for name, perm, rdev in devs:
        buf += cpio_entry(name, S_IFCHR | perm, b"", ino=ino, rdev=rdev); ino += 1

    # o programa init
    buf += cpio_entry("init", S_IFREG | 0o755, init_data, ino=ino); ino += 1

    if len(sys.argv) >= 5:
        for directory in ("wifi",):
            buf += cpio_entry(directory, S_IFDIR | 0o755, ino=ino, nlink=2)
            ino += 1
        layout = json.loads(args.wifi_layout.read_text(encoding="utf-8"))
        with TemporaryDirectory() as workspace:
            for source in layout["vendor"]:
                name = Path(source).name
                output = Path(workspace) / name
                subprocess.run(["/usr/sbin/debugfs", "-R", f"dump {source} {output}",
                                sys.argv[3]], check=True)
                payload = output.read_bytes()
                if not payload:
                    raise ValueError(f"Arquivo stock vazio: {source}")
                buf += cpio_entry(f"wifi/{name}", S_IFREG | 0o644, payload, ino=ino)
                ino += 1
        for name in layout["firmware"]:
            payload = (Path(sys.argv[4]) / name).read_bytes()
            if not payload:
                raise ValueError(f"Firmware stock vazio: {name}")
            buf += cpio_entry(f"wifi/{name}", S_IFREG | 0o644, payload, ino=ino)
            ino += 1

    if len(sys.argv) >= 6:
        for directory in ("bin", "etc"):
            buf += cpio_entry(directory, S_IFDIR | 0o755, ino=ino, nlink=2)
            ino += 1
        files = {
            "bin/busybox": sys.argv[5],
            "bin/wpa_supplicant": "artifacts/work/wpa_supplicant",
            "bin/wpa_cli": "artifacts/work/wpa_cli",
            "wifi/dhcp.sh": "src/network/dhcp.sh",
            "wifi/connect": "src/network/wifi-connect.sh",
            "etc/Ubuntu-font-LICENSE.txt": "src/graphics/Ubuntu-font-LICENSE.txt",
        }
        if len(sys.argv) >= 8:
            files["bin/curl"] = sys.argv[6]
            files["etc/curl-ca.pem"] = sys.argv[7]
        if len(sys.argv) == 9:
            files["bin/umtprd"] = sys.argv[8]
            files["etc/umtprd.conf"] = "reference/umtprd.conf"
            files["etc/umtprd.LICENSE"] = str(Path(sys.argv[8]).with_suffix(".LICENSE"))
        for name, source in files.items():
            payload = Path(source).read_bytes()
            if name.startswith("wifi/"):
                payload = payload.replace(b"\r\n", b"\n")
            buf += cpio_entry(name, S_IFREG | (0o644 if name.startswith("etc/") else 0o755), payload, ino=ino)
            ino += 1

    if args.app:
        buf += cpio_entry("apps", S_IFDIR | 0o755, ino=ino, nlink=2)
        ino += 1
        for package in args.app:
            buf += cpio_entry(f"apps/{package.name}", S_IFREG | 0o644,
                              package.read_bytes(), ino=ino)
            ino += 1

    # GPU firmware is extracted locally from the matching AP/BL stock ROM.
    if bool(args.gpu_firmware_dir) != bool(args.gpu_firmware_manifest):
        raise SystemExit("--gpu-firmware-dir and --gpu-firmware-manifest must be used together")
    if args.gpu_firmware_dir:
        gpu_fw = args.gpu_firmware_dir
        fw_manifest = json.loads(args.gpu_firmware_manifest.read_text(encoding="utf-8"))
        fw_entries = fw_manifest.get("firmware", [])
        if not fw_entries:
            raise SystemExit("GPU firmware manifest contains no files")
        expected_fw = {
            entry["name"]: (entry["size"], entry["sha256"])
            for entry in fw_entries
        }
        missing_fw = sorted(name for name in expected_fw if not (gpu_fw / name).is_file())
        if missing_fw:
            raise SystemExit("GPU firmware set is incomplete; missing: " + ", ".join(missing_fw))
        payloads = {}
        for name, (expected_size, expected_sha256) in expected_fw.items():
            payload = (gpu_fw / name).read_bytes()
            actual_sha256 = hashlib.sha256(payload).hexdigest()
            if len(payload) != expected_size or actual_sha256 != expected_sha256:
                raise SystemExit(
                    "Invalid %s: size=%d sha256=%s; expected size=%d sha256=%s"
                    % (name, len(payload), actual_sha256, expected_size, expected_sha256)
                )
            payloads[name] = payload
        for directory in ("lib", "lib/firmware"):
            buf += cpio_entry(directory, S_IFDIR | 0o755, ino=ino, nlink=2)
            ino += 1
        for name, payload in payloads.items():
            buf += cpio_entry(f"lib/firmware/{name}", S_IFREG | 0o644, payload, ino=ino)
            ino += 1
            print("  GPU firmware: lib/firmware/%s (%d bytes)" % (name, len(payload)))

    # trailer
    buf += cpio_entry("TRAILER!!!", 0, b"", ino=0, nlink=1)

    raw = bytes(buf)
    with gzip.open(out_path, "wb", compresslevel=9) as gz:
        gz.write(raw)

    print("arquivos no ramdisk:")
    print("  dev/ dev/console dev/null dev/kmsg dev/fb0")
    print("  init (%d bytes)" % len(init_data))
    print("cpio cru: %d bytes" % len(raw))
    print("saida: %s (%d bytes gz)" % (out_path, os.path.getsize(out_path)))

if __name__ == "__main__":
    main()
