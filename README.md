# Seed7

**A Switch 1 homebrew for sending payloads to a Switch 2 through the Civilization VII and Artemis exploits.**

Seed7 uses a Switch 1 running Atmosphère as the delivery platform for Switch 2 exploits. It drives two separate exploit chains — one through Civilization 7's LDN chat injection (CivSwitch), one through Seedsow Lullaby Demo's Artemis Launcher — both targeting the same goal: KaiHEN running on the Switch 2.

> This project stands on the shoulders of a lot of public research. Full credit in [CREDITS.md](CREDITS.md). Unofficial and unaffiliated — see [DISCLAIMER.md](DISCLAIMER.md).

---

## How it works

### Civ 7 route

Your Switch 2 is running **Civilization VII** (cartridge, firmware 20.0.0–23.0.1). Seed7 injects a JavaScript payload into Civ 7 chat over the LAN using the LDN local wireless protocol — no router and no 90DNS required at this stage.

That payload bootstraps **Gezine's CivSwitch RemoteJSLoader** inside Civ 7. Once the JS loader is running, Seed7 can send further payloads over Wi-Fi:

- **Persist the RemoteJSLoader** into the save file so it survives a relaunch
- **Run the FS + kaiHEN chain** — the same ns2jb-based filesystem exploit and kaiHEN launcher used by both routes, delivered here as a JS payload

### Seedsow route

Your Switch 2 is running **Seedsow Lullaby Demo** with **alula's Artemis Launcher** already installed in a save slot. Seed7 discovers the launcher over Wi-Fi and pushes Artemis payloads to it:

- **The same FS + kaiHEN chain**, embedded into the Seedsow save file and launched semi-untethered

---

## Requirements

**Switch 1 (sender)**
- Atmosphère CFW, hbmenu
- Same Wi-Fi network as the Switch 2 (for Remote JS and Artemis)
- No USB cable needed for the exploit chains

**Switch 2 (target) — Civ 7 route**
- Civilization VII cartridge
- Firmware 20.0.0–23.0.1
- LDN lobby open in Civ 7
- Seed7 on the Switch 1 must run in **applet mode or over Civ 7** for LDN to work

**Switch 2 (target) — Seedsow route**
- Seedsow Lullaby Demo installed
- alula's Artemis Launcher already set up in a save slot
- Same Wi-Fi as the Switch 1

---

## Install

1. Copy `seed7.nro` to `/switch/` on the Switch 1's SD card.
2. Launch from hbmenu (applet mode recommended if using LDN).
3. On first launch Seed7 writes its bundled payload files into `sdmc:/switch/Seed7/`.

---

## Tools

| Tool | What it does |
|---|---|
| **Civ 7 – LDN Chat Injection** | Scans for local LDN lobbies and injects the CivSwitch JS payload into Civ 7 chat. No router needed. |
| **Civ 7 – Remote JS Loader** | Finds a Switch 2 running the RemoteJSLoader (`:9026`) over Wi-Fi and delivers JS payloads — persist, kaiHEN chain, etc. |
| **Seedsow – Save Updater** | Installs alula's Artemis Launcher into an existing Seedsow Lua Editor save (no new save needed). |
| **Seedsow – Artemis Loader** | Pushes Artemis payloads (kaiHEN launcher etc.) to a running Artemis server over Wi-Fi. |
| **Scripts** | Lists `.Seed7` and `.SLE` files from the SD card and types them over USB HID. |
| **Live Input** | Real-time keyboard and gamepad mirroring over USB. |
| **Webapp** | Local HTTP server for uploading `.Seed7` files and self-updating the NRO from a browser. |

---

## Typical Civ 7 flow

```
Switch 2: open Civ 7 → start or join a lobby → open chat
Switch 1: Seed7 → LDN Chat Injection → scan → join → send loader
        → Civ 7 chat on Switch 2 now has the RemoteJSLoader running
Switch 1: Seed7 → Remote JS Loader → scan → connect → send persist payload
        → RemoteJSLoader is now saved to the Civ 7 save file
Switch 1: Seed7 → Remote JS Loader → send kaiHEN chain payload
        → KaiHEN running on Switch 2
```

---

## Typical Seedsow flow

```
Switch 2: open Seedsow → Artemis Launcher already in a save slot → launch it
Switch 1: Seed7 → Artemis Loader → scan → connect → send kaiHEN launcher payload
        → KaiHEN launcher written to the save file
Switch 2: reboot → load save → KaiHEN launches
```

---

## The `.Seed7` format

`.Seed7` files are plain-text payload containers. The type tag on the first line tells Seed7 how to deliver them:

| Tag | Delivery method |
|---|---|
| `---TEXT` | Typed over USB HID |
| `---SCRIPT` | USB HID macro (timed key/pad events) |
| `---CIV7LDN` | LDN chat injection |
| `---JS PAYLOAD` | TCP to the RemoteJSLoader (`:9026`) |
| `---ARTEMIS PAYLOAD` | HTTP to the Artemis Launcher |
| `---SLE` | Seedsow Lua Editor payload |

JS Payload files support multi-step sends and inline asset expansion. See [Seed7-FORMAT.md](Seed7-FORMAT.md).

---

## Building

Requires [devkitPro](https://devkitpro.org/) with `switch-dev`.

```bash
make deps   # first time: builds libmicrohttpd, generates assets
make        # → seed7.nro
make dist   # → dist/switch/ SD-ready layout
```

---

## Self-update

Point a browser or curl at the Webapp (`http://<switch1-ip>:6969`) and upload a new `seed7.nro`. The app closes; reopen it from hbmenu.

```bash
curl -X POST http://<switch1-ip>:6969/api/update --data-binary @seed7.nro
```

---

## Credits

This project is built on top of a lot of public research and tooling. See [CREDITS.md](CREDITS.md) for the full list. Key people:

**Civ 7 chain** — Gezine (CivSwitch, RemoteJSLoader), s8n (CivSwitchFS + kaiHEN), ItsNerisma (CivSwitchFS), n0llptr (remote_lua_loader), Slapah + Kurumuz (ns2jb port)

**Seedsow chain** — alula (Artemis Launcher), DialingSpoon527 (Seedsow Lua Editor), Malev0 (seedsow-fs-kaihen), rushinz (semi-untethered Lua port), ignotusbucius (seedsow2kaihen + kaihen-switch1-titles)

**kaiHEN / ns2jb** — ouncebrew (kaiHEN, ounce-devkit), kurumuz (kaiHEN, ns2jb fork), pepsipu (ns2jb original research)

**Platform** — switchbrew/devkitPro, GNU libmicrohttpd, Dear ImGui, RecurCiv

Built by [Herbrax](https://github.com/Herbrax). Related: [chiral-FTP](https://github.com/Herbrax/chiral-FTP).
