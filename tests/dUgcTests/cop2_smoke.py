"""Private-client integration test. Run beside the configured UgcServer and COP2 binaries."""
import gzip
import hashlib
import json
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET
import zlib


def inflate(packed):
    assert packed[:5] == b"sd0\x01\xff"
    offset = 5
    chunks = []
    while offset < len(packed):
        size, = struct.unpack_from("<I", packed, offset)
        offset += 4
        chunks.append(zlib.decompress(packed[offset:offset + size]))
        offset += size
    assert offset == len(packed)
    return b"".join(chunks)


def check(folder, file):
    raw = inflate((folder / (file + ".sd0")).read_bytes())
    assert raw == gzip.decompress((folder / (file + ".gz")).read_bytes())
    meta = ET.parse(folder / (file + ".checksum"))
    assert meta.findtext("MD5") == hashlib.md5(raw).hexdigest()
    assert int(meta.findtext("Filesize")) == len(raw)
    return raw


def main():
    binary = Path("UgcServer.exe" if os.name == "nt" else "UgcServer").resolve()
    source = Path(sys.argv[1]).resolve()
    original = source.read_bytes()
    with tempfile.TemporaryDirectory(prefix="COP2 smoke ") as temporary:
        root = Path(temporary)
        chunk = zlib.compress(original)
        packed = root / "source.sd0"
        packed.write_bytes(b"sd0\x01\xff" + struct.pack("<I", len(chunk)) + chunk)
        for name, value in [
            ("rocket", "1:4713+1:4714+1:4715"),
            ("car", "1:8129+1:8130+1:8131+1:8132+1:8133+1:8134+1:8135"),
            ("model", source), ("packed", packed),
        ]:
            mode = "--make-model" if isinstance(value, Path) else "--make-modular"
            dest = root / name
            subprocess.run([binary, mode, value, dest, "cpu"], check=True, timeout=90)
            icon = check(dest, "icon.dds")
            assert icon.startswith(b"DDS ") and len(icon) == 16512
            assert (dest / "icon.png").read_bytes().startswith(b"\x89PNG")
            if mode == "--make-model":
                baked = check(dest, "model.nif")
                assert baked.startswith(b"Gamebryo")
                before = gzip.decompress((dest / "model.noao.nif.gz").read_bytes())
                assert before.startswith(b"Gamebryo") and before != baked
                stats = json.loads((dest / "stats.json").read_bytes())
                assert len(stats["lods"]) == 3
                for i, lod in enumerate(stats["lods"]):
                    assert lod["lod"] == i and lod["opaqueBefore"] >= lod["opaqueAfter"]
                if name == "packed":
                    for file in ["icon.dds", "model.nif"]:
                        assert check(root / "model", file) == check(dest, file)
        assert source.read_bytes() == original
        bad = root / "invalid.lxfml"
        bad.write_bytes(b"<LXFML>")
        failed = root / "bad"
        assert subprocess.run([binary, "--make-model", bad, failed], timeout=30,
                              capture_output=True).returncode != 0
        assert not failed.exists()
        print("Rocket, car, plain and SD0 builds, previews, checksums and failure cleanup passed")


if __name__ == "__main__":
    main()
