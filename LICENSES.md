# Licences

This file summarises the licensing of Seed7 and the third‑party components it
uses. It is a summary, not legal advice. Always check each upstream repository for
the authoritative licence text.

## This project

- **Seed7** is distributed under the **GNU General Public License v3.0**
  (see [`LICENSE`](LICENSE)).
- Copyright © the Seed7 authors.

## Bundled / linked third‑party components

| Component | Used for | Licence |
|---|---|---|
| **libnx** (switchbrew) | Switch homebrew runtime | ISC |
| **devkitPro / devkitA64** | build toolchain | mixed (see devkitPro) |
| **GNU libmicrohttpd** | embedded HTTP server | LGPL‑2.1‑or‑later |
| **Dear ImGui** (Omar Cornut) | UI (`vendor/imgui`) | MIT |
| **Proggy Clean TT** (Tristan Grimmer) | font | per upstream (Proggy) |
| **RecurCiv / Plume USB composite** | USB HID backend | per upstream |

## Payload content bundled as preloads

The shipped `.Seed7` payloads are built from upstream projects. Their licences are
those of the upstream authors; where a payload embeds or derives from their code,
their terms apply.

| Payload | Derived from | Upstream licence |
|---|---|---|
| `Seedsow-KaiHEN-Artemis-20261128.Seed7` | seedsow-fs-kaihen (Malev0), seedsow-semi-untethered (rushinz) | see upstream |
| `CIV7-RemoteJSLoader.Seed7`, `CIV7-Reach-Chat-Input.Seed7` | CivSwitch (Gezine) | see upstream |
| Artemis launcher files (served, not embedded) | alula/switch-artemis-launcher | see upstream |

## kaiHEN / ns2jb

kaiHEN, ns2jb and the code ported from them are distributed under **GPL‑2.0** by
their authors (`ouncebrew/kaihen`, `kurumuz`, `pepsipu`). This project does not
relicense them.

## Notes

- GPL‑2.0‑only components (kaiHEN/ns2jb) are **not** relicensed under this
  project's GPL‑3.0; they remain under their own terms. If you redistribute a
  combined work, review the compatibility of GPL‑2.0‑only and GPL‑3.0 code.
- If an entry above is wrong or incomplete, open an issue and it will be
  corrected.

---

*Trademarks belong to their owners; this project is unofficial and unaffiliated.* See [DISCLAIMER.md](DISCLAIMER.md).

---

## Fork Modification Notice (GPLv3 §5)

- **Speed7** is a modified fork of [Herbrax/Seed7](https://github.com/Herbrax/Seed7), maintained by **StormPrompt** (modified December 10, 2026).
- Distributed under the same **GNU General Public License v3.0** (LICENSE).