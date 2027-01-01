#!/usr/bin/env python3
"""mods/mvp27.pack for a release: packs what --make-mod-pack has written ("MVP27PK1") once more as a whole ("MVP27PK2", see runtime/src/mod_pack.inc). Nothing is lost.

    python3 tools/release/shrink_pack.py big.pack mvp27.pack [level] [threads]        level 19 takes 700 MB and long, level 10 200 MB and a minute for 5 % more
"""
import struct
import sys
import zstandard


def main():
    src, dst = sys.argv[1:3]
    level = int(sys.argv[3]) if len(sys.argv) > 3 else 19
    threads = int(sys.argv[4]) if len(sys.argv) > 4 else 2       # 0: one thread, and much less memory
    with open(src, "rb") as f, open(dst, "wb") as o:
        head = f.read(20)
        assert head[:8] == b"MVP27PK1", "not a pack made by --make-mod-pack"
        files = struct.unpack("<I", head[8:12])[0]
        room = 0
        for _ in range(files):                     # how much the folders will need on the player's drive
            n = struct.unpack("<H", f.read(2))[0]
            f.seek(n + 1, 1)
            size, _crc, length = struct.unpack("<QIQ", f.read(20))
            room += (size + 4095) // 4096 * 4096
            f.seek(length, 1)
        assert f.read(1) == b"", "the pack is longer than it says"
        f.seek(20)
        o.write(b"MVP27PK2" + head[8:20] + struct.pack("<Q", room))
        p = zstandard.ZstdCompressionParameters.from_level(level, window_log=25, enable_ldm=True, write_checksum=1, threads=threads)
        zstandard.ZstdCompressor(compression_params=p).copy_stream(f, o, read_size=1 << 20, write_size=1 << 20)
    print(files, "files,", room >> 20, "MB in the game folder")


main()
