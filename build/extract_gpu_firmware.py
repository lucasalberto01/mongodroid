#!/usr/bin/env python3
"""Extract and verify SM-A015M GPU firmware from its stock partitions.

The proprietary firmware payloads are read from vendor.img and NON-HLOS.bin;
this script stores them only in a local output directory, never in the repo.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import math
import re
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[1]
DEFAULT_MANIFEST = REPO_ROOT / "devices/samsung/sm-a015m/gpu-firmware.json"
DEFAULT_OUTPUT = REPO_ROOT / "local/samsung/sm-a015m/gpu-fw"


def load_manifest(path: Path):
    data = json.loads(path.read_text(encoding="utf-8"))
    if data.get("rom") != "A015MUBS5CWI3" or data.get("device") != "SM-A015M":
        raise ValueError(f"unsupported firmware manifest: {path}")

    expected = {}
    vendor_paths = {}
    zap_short_names = {}
    for item in data.get("firmware", []):
        name = item.get("name", "")
        size = item.get("size")
        checksum = item.get("sha256", "")
        source_path = item.get("source_path", "")
        partition = item.get("partition", "")
        if (not re.fullmatch(r"[a-z0-9_.-]+", name) or not isinstance(size, int) or size <= 0 or
                not re.fullmatch(r"[0-9a-f]{64}", checksum) or name in expected):
            raise ValueError(f"invalid firmware entry in {path}: {item!r}")
        expected[name] = (size, checksum)
        if partition == "AP/super/vendor.img":
            if not source_path.startswith("/firmware/"):
                raise ValueError(f"invalid vendor firmware path: {source_path}")
            vendor_paths[name] = source_path
        elif partition == "BL/NON-HLOS.bin":
            fat_path = source_path.strip("/").split("/")
            if len(fat_path) != 2 or fat_path[0].upper() != "IMAGE":
                raise ValueError(f"invalid NON-HLOS firmware path: {source_path}")
            zap_short_names[fat_path[1].upper()] = name
        else:
            raise ValueError(f"unsupported firmware partition: {partition}")

    if not expected or len(expected) != len(vendor_paths) + len(zap_short_names):
        raise ValueError(f"incomplete GPU firmware manifest: {path}")
    return data, expected, vendor_paths, zap_short_names


def verify_payload(name: str, payload: bytes, expected) -> None:
    expected_size, expected_hash = expected[name]
    actual_hash = hashlib.sha256(payload).hexdigest()
    if len(payload) != expected_size or actual_hash != expected_hash:
        raise ValueError(
            f"{name}: got {len(payload)} bytes sha256={actual_hash}; "
            f"expected {expected_size} bytes sha256={expected_hash}"
        )


def verify_directory(directory: Path, expected) -> None:
    for name, (size, expected_hash) in expected.items():
        path = directory / name
        if not path.is_file():
            raise ValueError(f"missing firmware file: {path}")
        verify_payload(name, path.read_bytes(), expected)
        print(f"OK {path.name}: {size} bytes sha256={expected_hash}")


def extract_debugfs_file(debugfs: str, image: Path, source: str) -> bytes:
    result = subprocess.run(
        [debugfs, "-R", f"cat {source}", str(image)],
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        check=False,
    )
    if result.returncode:
        message = result.stderr.decode("utf-8", errors="replace").strip()
        raise RuntimeError(f"debugfs failed reading {source}: {message}")
    return result.stdout


class Fat16:
    """Minimal bounded, read-only FAT16 reader for the Samsung IMAGE folder."""

    def __init__(self, path: Path):
        self.path = path
        self.file = path.open("rb")
        boot = self.file.read(512)
        if len(boot) != 512 or boot[510:512] != b"\x55\xaa":
            raise ValueError(f"{path} has no valid FAT boot-sector signature")

        self.bytes_per_sector = struct.unpack_from("<H", boot, 11)[0]
        self.sectors_per_cluster = boot[13]
        self.reserved_sectors = struct.unpack_from("<H", boot, 14)[0]
        self.fat_count = boot[16]
        self.root_entries = struct.unpack_from("<H", boot, 17)[0]
        total16 = struct.unpack_from("<H", boot, 19)[0]
        self.total_sectors = total16 or struct.unpack_from("<I", boot, 32)[0]
        self.sectors_per_fat = struct.unpack_from("<H", boot, 22)[0]

        if (self.bytes_per_sector != 512 or not self.sectors_per_cluster or
                self.sectors_per_cluster & (self.sectors_per_cluster - 1) or
                not self.reserved_sectors or self.fat_count < 1 or
                not self.root_entries or not self.sectors_per_fat or
                not self.total_sectors):
            raise ValueError(f"unsupported FAT geometry in {path}")

        self.root_dir_sectors = math.ceil(self.root_entries * 32 / self.bytes_per_sector)
        self.fat_offset = self.reserved_sectors * self.bytes_per_sector
        self.root_offset = self.fat_offset + self.fat_count * self.sectors_per_fat * self.bytes_per_sector
        self.data_offset = self.root_offset + self.root_dir_sectors * self.bytes_per_sector
        self.cluster_size = self.sectors_per_cluster * self.bytes_per_sector
        self.cluster_count = (self.total_sectors - self.data_offset // self.bytes_per_sector) // self.sectors_per_cluster
        if not 4085 <= self.cluster_count < 65525:
            raise ValueError(f"{path} is not a FAT16 volume (clusters={self.cluster_count})")
        if self.total_sectors * self.bytes_per_sector > path.stat().st_size:
            raise ValueError(f"FAT volume in {path} is truncated")

    def close(self) -> None:
        self.file.close()

    def _read_at(self, offset: int, length: int) -> bytes:
        self.file.seek(offset)
        data = self.file.read(length)
        if len(data) != length:
            raise ValueError(f"truncated FAT data in {self.path}")
        return data

    def _next_cluster(self, cluster: int) -> int:
        return struct.unpack("<H", self._read_at(self.fat_offset + cluster * 2, 2))[0]

    @staticmethod
    def _short_name(entry: bytes) -> str:
        raw_name = bytearray(entry[:8])
        if raw_name[0] == 0x05:
            raw_name[0] = 0xE5
        base = raw_name.decode("ascii", errors="replace").rstrip()
        extension = entry[8:11].decode("ascii", errors="replace").rstrip()
        return f"{base}.{extension}" if extension else base

    def _entries(self, data: bytes):
        for offset in range(0, len(data) - 31, 32):
            entry = data[offset:offset + 32]
            first = entry[0]
            if first == 0x00:
                return
            if first == 0xE5 or entry[11] == 0x0F:  # deleted / long-name entry
                continue
            attributes = entry[11]
            if attributes & 0x08:  # volume label
                continue
            name = self._short_name(entry)
            if name in (".", ".."):
                continue
            yield {
                "name": name.upper(),
                "directory": bool(attributes & 0x10),
                "cluster": struct.unpack_from("<H", entry, 26)[0],
                "size": struct.unpack_from("<I", entry, 28)[0],
            }

    def read_root_entries(self):
        data = self._read_at(self.root_offset, self.root_dir_sectors * self.bytes_per_sector)
        return list(self._entries(data))

    def directory_entries(self, first_cluster: int):
        cluster = first_cluster
        visited = set()
        entries = []
        while 2 <= cluster < 0xFFF0:
            if cluster in visited or len(visited) >= self.cluster_count:
                raise ValueError("cycle or invalid cluster chain in FAT directory")
            visited.add(cluster)
            offset = self.data_offset + (cluster - 2) * self.cluster_size
            data = self._read_at(offset, self.cluster_size)
            entries.extend(self._entries(data))
            if any(data[i] == 0 for i in range(0, len(data), 32)):
                break
            next_cluster = self._next_cluster(cluster)
            if next_cluster >= 0xFFF8:
                break
            if next_cluster in (0, 1, 0xFFF7) or 0xFFF0 <= next_cluster <= 0xFFF6:
                raise ValueError(f"invalid FAT link {next_cluster:#x} in directory")
            cluster = next_cluster
        return entries

    def read_file(self, first_cluster: int, size: int) -> bytes:
        if size <= 0 or first_cluster < 2:
            raise ValueError("invalid FAT file entry")
        result = bytearray()
        cluster = first_cluster
        visited = set()
        while len(result) < size:
            if cluster in visited or len(visited) >= self.cluster_count:
                raise ValueError("cycle in FAT file chain")
            if cluster < 2 or cluster >= 0xFFF0:
                raise ValueError("invalid cluster in FAT file chain")
            visited.add(cluster)
            offset = self.data_offset + (cluster - 2) * self.cluster_size
            result.extend(self._read_at(offset, self.cluster_size))
            next_cluster = self._next_cluster(cluster)
            if len(result) < size and next_cluster >= 0xFFF8:
                raise ValueError("FAT file chain ended before declared file size")
            if next_cluster in (0, 1, 0xFFF7) or 0xFFF0 <= next_cluster <= 0xFFF6:
                raise ValueError(f"invalid FAT link {next_cluster:#x} in file")
            cluster = next_cluster
        return bytes(result[:size])

    def extract_zap_files(self, short_names: dict[str, str]) -> dict[str, bytes]:
        root = {entry["name"]: entry for entry in self.read_root_entries()}
        image_dir = root.get("IMAGE")
        if not image_dir or not image_dir["directory"]:
            raise ValueError("NON-HLOS FAT image has no IMAGE directory")
        files = {entry["name"]: entry for entry in self.directory_entries(image_dir["cluster"])}
        output = {}
        for source_name, output_name in short_names.items():
            entry = files.get(source_name)
            if not entry or entry["directory"]:
                raise ValueError(f"{source_name} not found in NON-HLOS:/IMAGE")
            output[output_name] = self.read_file(entry["cluster"], entry["size"])
        return output


def extract(vendor_image: Path, non_hlos: Path, output_dir: Path,
            expected, vendor_paths, zap_short_names) -> None:
    debugfs = shutil.which("debugfs")
    if not debugfs:
        raise SystemExit("debugfs ausente; no Ubuntu/WSL instale e2fsprogs")
    if not vendor_image.is_file() or not non_hlos.is_file():
        raise SystemExit("vendor.img e NON-HLOS.bin precisam existir")

    payloads = {
        name: extract_debugfs_file(debugfs, vendor_image, source)
        for name, source in vendor_paths.items()
    }
    fat = Fat16(non_hlos)
    try:
        payloads.update(fat.extract_zap_files(zap_short_names))
    finally:
        fat.close()

    for name, payload in payloads.items():
        verify_payload(name, payload, expected)

    output_dir.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix=".gpu-fw-", dir=output_dir.parent) as temp:
        staged = Path(temp)
        for name, payload in payloads.items():
            (staged / name).write_bytes(payload)
        output_dir.mkdir(parents=True, exist_ok=True)
        for name in expected:
            shutil.move(str(staged / name), output_dir / name)
            digest = hashlib.sha256(payloads[name]).hexdigest()
            print(f"Extracted {output_dir / name}: {len(payloads[name])} bytes sha256={digest}")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--manifest", type=Path, default=DEFAULT_MANIFEST,
                        help="tracked metadata manifest for this exact stock ROM")
    source = parser.add_mutually_exclusive_group(required=True)
    source.add_argument("--vendor-image", type=Path,
                        help="ext4 vendor.img from the stock AP super image")
    source.add_argument("--verify-dir", type=Path,
                        help="verify an already extracted firmware directory")
    parser.add_argument("--non-hlos", type=Path,
                        help="decompressed NON-HLOS.bin from the stock BL")
    parser.add_argument("--output-dir", type=Path, default=DEFAULT_OUTPUT,
                        help=f"local output directory (default: {DEFAULT_OUTPUT})")
    args = parser.parse_args()

    try:
        _data, expected, vendor_paths, zap_short_names = load_manifest(args.manifest)
        if args.verify_dir:
            verify_directory(args.verify_dir, expected)
        else:
            if args.non_hlos is None:
                parser.error("--non-hlos is required with --vendor-image")
            extract(args.vendor_image, args.non_hlos, args.output_dir,
                    expected, vendor_paths, zap_short_names)
    except (OSError, RuntimeError, ValueError) as exc:
        print(f"GPU firmware extraction failed: {exc}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
