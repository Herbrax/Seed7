#!/usr/bin/env python3
"""mkseed7.py - wrap a CIVPAY1 `.payload` in a `.Seed7` "CIV 7 Payload" file.

The `.Seed7` carries the EXACT `.payload` bytes (base64) inside a ---PAYLOAD---
block, so the app decodes them and runs the same CIVPAY1 parser/sender as
civ-payload-sender (payload.c / net.c / main.c). No re-interpretation.

    <Title> - CIV 7 Payload - desc:"..."
    ---BEGIN---
    ---PAYLOAD---
    <base64 of the whole .payload file>
    ---END---

Usage:
    ./mkseed7.py --from-payload in.payload -o out.Seed7 [--name TITLE]
    ./mkseed7.py --inspect out.Seed7
"""

import argparse
import base64
import struct
import sys

MAGIC = b"CIVPAY1\n"
BEGIN = "---BEGIN---"
END = "---END---"
PAYLOAD_TAG = "---PAYLOAD---"
WRAP = 76


def _title(name: str) -> str:
    # single line; collapse " - " (the header field separator)
    t = " ".join(name.replace("\r", " ").replace("\n", " ").split())
    t = t.replace(" - ", " ")
    return t[:127] or "payload"


def _b64_wrap(b: bytes) -> str:
    s = base64.b64encode(b).decode("ascii")
    return "\n".join(s[i:i + WRAP] for i in range(0, len(s), WRAP))


def from_payload(path, out, name=None, desc=None):
    blob = open(path, "rb").read()
    if blob[:8] != MAGIC:
        raise SystemExit("not a CIVPAY1 container (bad magic)")
    if len(blob) * 4 // 3 + 64 > 4 * 1024 * 1024:
        raise SystemExit("payload too large to embed in a 4 MiB .Seed7")
    title = name if name else path.rsplit("/", 1)[-1].rsplit(".", 1)[0]
    lines = [
        '%s - CIV 7 Payload - desc:"%s"' % (_title(title), (desc or "CIVPAY1 container")),
        BEGIN,
        PAYLOAD_TAG,
        _b64_wrap(blob),
        END,
    ]
    data = "\n".join(lines) + "\n"
    with open(out, "w", encoding="utf-8", newline="\n") as f:
        f.write(data)
    print("wrote %s (%d bytes, payload %d bytes)" % (out, len(data.encode()), len(blob)))


def read_payload(path):
    text = open(path, "r", encoding="utf-8", newline="").read()
    i = text.find(PAYLOAD_TAG)
    if i < 0:
        raise SystemExit("no %s block in %s" % (PAYLOAD_TAG, path))
    body = text[i + len(PAYLOAD_TAG):]
    j = body.find(END)
    if j >= 0:
        body = body[:j]
    b64 = "".join(body.split())
    return base64.b64decode(b64)


def inspect(path):
    blob = read_payload(path)
    print("file:", path)
    print("CIVPAY1 payload: %d bytes" % len(blob))
    if blob[:8] != MAGIC:
        print("  BAD MAGIC")
        return
    pos = 8
    while pos + 8 <= len(blob):
        tag = blob[pos:pos + 4]
        size = struct.unpack("<I", blob[pos + 4:pos + 8])[0]
        data = blob[pos + 8:pos + 8 + size]
        if len(data) != size:
            print("  truncated chunk %r" % tag)
            return
        if tag == b"ASET":
            nlen = struct.unpack("<H", data[:2])[0]
            aname = data[2:2 + nlen].decode("utf-8", "replace")
            print("  ASET  %-24s base64=%d bytes" % (aname, len(data) - 2 - nlen))
        elif tag == b"MSGS":
            print("  MSGS  %d bytes" % len(data))
        elif tag == b"PORT":
            print("  PORT  %d" % struct.unpack("<I", data)[0])
        elif tag == b"NAME":
            print("  NAME  %s" % data.decode("utf-8", "replace"))
        elif tag == b"END_":
            print("  END_")
        else:
            print("  %-5s %d bytes (unknown)" % (tag.decode("latin1"), len(data)))
        pos += 8 + size


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("-o", "--output", help="output .Seed7 path")
    ap.add_argument("--name", help="title to put in the header (default: payload basename)")
    ap.add_argument("--desc", help="description to put in the header")
    ap.add_argument("--from-payload", metavar="PATH", help="CIVPAY1 .payload to wrap")
    ap.add_argument("--inspect", metavar="PATH", help="decode a .Seed7 and dump its CIVPAY1 chunks")
    args = ap.parse_args()

    if args.inspect:
        inspect(args.inspect)
        return
    if not args.from_payload:
        ap.error("--from-payload or --inspect is required")
    if not args.output:
        ap.error("-o/--output is required")
    from_payload(args.from_payload, args.output, args.name, args.desc)


if __name__ == "__main__":
    main()
