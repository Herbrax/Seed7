#!/usr/bin/env python3
"""Embed the default Seed7 payloads and save installer into the NRO."""

from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
FILES = [
    ("seed7_preload_remote_js", "CIV7-RemoteJSLoader.Seed7"),
    ("seed7_preload_reach_chat", "CIV7-Reach-Chat-Input.Seed7"),
    ("seed7_preload_seedsow_artemis", "Seedsow-KaiHEN-Artemis-20261128.Seed7"),
    ("seed7_preload_doc_remotejs", "CIV7-RemoteJs-tutorial.md"),
    ("seed7_preload_doc_artemis", "Seedsow-Artemis-Tutorial.md"),
    ("seed7_preload_doc_90dns", "90dns-tutorial.md"),
    ("seed7_preload_doc_civswitch", "CIV7-CivSwitch-tutorial.md"),
    ("seed7_preload_doc_upgrade_sw2", "Upgrade-SW2-Tutorial.md"),
    ("seed7_preload_rjs_persist", "CIV7-RemoteJSLoader-persist.Seed7"),
    ("seed7_preload_kaihen_persist_20261201", "CIV7-civswitch-kaihen-persist-20261201.Seed7"),
    ("seed7_preload_kaihen_persist_20261128", "CIV7-civswitch-kaihen-persist-20261128.Seed7"),
    ("seed7_preload_kaihen_start_20261201", "CIV7-civswitch-kaihen-start-20261201.Seed7"),
    ("seed7_preload_kaihen_start_20261128", "CIV7-civswitch-kaihen-start-20261128.Seed7"),
]


def array_lines(data: bytes) -> str:
    out = []
    for i in range(0, len(data), 20):
        out.append("    " + ",".join(str(b) for b in data[i:i + 20]) + ",")
    return "\n".join(out)


def main() -> None:
    header = [
        "#pragma once",
        "#include <stddef.h>",
        "",
    ]
    source = ['#include "preload_data.h"', ""]
    for symbol, name in FILES:
        data = (ROOT / "payloads" / name).read_bytes()
        header.append(f"extern const unsigned char {symbol}[];")
        header.append(f"extern const size_t {symbol}_len;")
        source.append(f"const unsigned char {symbol}[] = {{")
        source.append(array_lines(data))
        source.append("};")
        source.append(f"const size_t {symbol}_len = sizeof({symbol});")
        source.append("")
    (ROOT / "include" / "preload_data.h").write_text("\n".join(header) + "\n")
    (ROOT / "source" / "preload_data.c").write_text("\n".join(source) + "\n")
    print("preload_data generated")


if __name__ == "__main__":
    main()
