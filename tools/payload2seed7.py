#!/usr/bin/env python3
"""payload2seed7.py - convert a CIVPAY1 .payload container to a CIV 7 Payload .Seed7.

Thin wrapper around mkseed7.py's --from-payload. See mkseed7.py for the full
pack/inspect/convert tool.

Usage:
    python3 tools/payload2seed7.py input.payload -o output.Seed7
"""

import sys

from mkseed7 import from_payload


def main():
    if len(sys.argv) < 3 or sys.argv[1] in ("-h", "--help"):
        print(__doc__)
        return
    if sys.argv[1] == "-o":
        if len(sys.argv) < 4:
            print(__doc__)
            return
        out, path = sys.argv[2], sys.argv[3]
    elif len(sys.argv) >= 4 and sys.argv[2] == "-o":
        path, out = sys.argv[1], sys.argv[3]
    else:
        print(__doc__)
        return
    from_payload(path, out)


if __name__ == "__main__":
    main()
