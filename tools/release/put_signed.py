#!/usr/bin/env python3
"""Puts the signed MVP27.exe into the finished release zip. Everything else in the zip stays as it is, byte for byte.

    python3 put_signed.py RELEASE.zip SIGNED_MVP27.exe NEW.zip

Needs nothing but Python 3. RELEASE.zip and the program are only read; NEW.zip must not exist yet.
It refuses a program that isn't the one in the zip plus a signature: signing changes only the checksum, the place where the signature is noted, and what comes after the program's end.
Prints the size and the SHA-256 of the new zip.
"""
import hashlib
import os
import struct
import sys
import zipfile
import zlib

NAME = "MVP27.exe"


def stop(why):
    sys.exit("NOT DONE: " + why)


def pe_places(d):
    """where the checksum and the note about the signature stand"""
    if d[:2] != b"MZ":
        stop("this is not a Windows program")
    pe = struct.unpack_from("<I", d, 0x3C)[0]
    if d[pe:pe + 4] != b"PE\0\0":
        stop("this is not a Windows program")
    opt = pe + 24
    plus = struct.unpack_from("<H", d, opt)[0] == 0x20B
    return opt + 64, opt + (112 if plus else 96) + 4 * 8


def without_signature(d):
    checksum, note = pe_places(d)
    at, size = struct.unpack_from("<II", d, note)
    d = bytearray(d)
    d[checksum:checksum + 4] = b"\0" * 4
    d[note:note + 8] = b"\0" * 8
    if not size:
        return bytes(d), None
    if at + size != len(d):
        stop("the signature is not at the end of the program")
    return bytes(d[:at]), size


def main():
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    src, exe, dst = sys.argv[1:]
    if os.path.exists(dst):
        stop("%s is there already" % dst)
    signed = open(exe, "rb").read()
    with zipfile.ZipFile(src) as z:
        infos = z.infolist()
        if [i.filename for i in infos].count(NAME) != 1:
            stop("there is no %s in %s" % (NAME, src))
        old, start_cd = z.read(NAME), z.start_dir
        if z.comment:
            stop("the zip has a comment, it is not one of ours")
    a, was_signed = without_signature(old)
    b, is_signed = without_signature(signed)
    if not is_signed:
        stop("%s has no signature" % exe)
    if was_signed:
        stop("the program in the zip is signed already")
    if b[:len(a)] != a or len(b) - len(a) > 8 or any(b[len(a):]):
        stop("%s is another program than the one in the zip (another build?)" % exe)

    part = dst + ".part"
    with open(src, "rb") as f, open(part, "wb") as o:
        def copy(n):
            while n:
                c = f.read(min(n, 1 << 20))
                if not c:
                    stop("the zip ends too early")
                o.write(c)
                n -= len(c)
        places = {}
        pack = zlib.compressobj(9, zlib.DEFLATED, -15)
        data = pack.compress(signed) + pack.flush()
        new = struct.pack("<III", zlib.crc32(signed), len(data), len(signed))
        for i in sorted(infos, key=lambda i: i.header_offset):
            f.seek(i.header_offset)
            head = bytearray(f.read(30))
            if head[:4] != b"PK\3\4" or i.flag_bits & 8:
                stop("%s is written in a way this script doesn't know" % i.filename)
            rest = sum(struct.unpack_from("<HH", head, 26))
            places[i.header_offset] = o.tell()
            if i.filename != NAME:
                o.write(head)
                copy(rest + i.compress_size)
                continue
            struct.pack_into("<H", head, 8, zipfile.ZIP_DEFLATED)
            head[14:26] = new
            o.write(head)
            copy(rest)
            o.write(data)
        # the list at the end: the same lines, with the new places
        begin = o.tell()
        f.seek(start_cd)
        for _ in infos:
            line = bytearray(f.read(46))
            if line[:4] != b"PK\1\2":
                stop("the list of the zip can't be read")
            n, x, c = struct.unpack_from("<HHH", line, 28)
            tail = f.read(n + x + c)
            struct.pack_into("<I", line, 42, places[struct.unpack_from("<I", line, 42)[0]])
            if tail[:n].decode() == NAME:
                struct.pack_into("<H", line, 10, zipfile.ZIP_DEFLATED)
                line[16:28] = new
            o.write(line + tail)
        o.write(struct.pack("<4sHHHHIIH", b"PK\5\6", 0, 0, len(infos), len(infos), o.tell() - begin, begin, 0))

    # looked at once more, as any unzip would
    with zipfile.ZipFile(src) as x, zipfile.ZipFile(part) as y:
        bad = y.testzip()
        if bad:
            stop("%s is damaged in the new zip" % bad)
        p, q = [{i.filename: (i.CRC, i.file_size, i.compress_size, i.date_time) for i in z.infolist()} for z in (x, y)]
        if list(p) != list(q) or [n for n in p if p[n] != q[n]] != [NAME] or y.read(NAME) != signed:
            stop("the new zip is not the old one with the signed program")
    size = os.path.getsize(part)
    if size >= 2 ** 31:
        stop("the new zip has %d bytes, too many for GitHub" % size)
    h = hashlib.sha256()
    with open(part, "rb") as f:
        for c in iter(lambda: f.read(1 << 20), b""):
            h.update(c)
    os.rename(part, dst)
    print("DONE: %s\n%d files, only %s is new, signature of %d bytes\n%d bytes\nSHA-256 %s" % (dst, len(p), NAME, is_signed, size, h.hexdigest()))


main()
