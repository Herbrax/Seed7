<p align="center"><img src="seed7.jpg" alt="Seed7" width="180"></p>

<h1 align="center">Seed7</h1>

<p align="center">
  <a href="https://github.com/Herbrax/seed7/releases"><img src="https://img.shields.io/github/downloads/Herbrax/seed7/total?color=B5661E&label=downloads" alt="Downloads"></a>
  <a href="https://github.com/Herbrax/seed7/stargazers"><img src="https://img.shields.io/github/stars/Herbrax/seed7?color=B5661E&label=stars" alt="Stars"></a>
  <a href="https://github.com/Herbrax/seed7/releases/latest"><img src="https://img.shields.io/github/v/release/Herbrax/seed7?color=B5661E&label=release" alt="Latest release"></a>
  <a href="LICENSE"><img src="https://img.shields.io/github/license/Herbrax/seed7?color=B5661E" alt="License"></a>
</p>

<p align="center"><b>A Switch 1 homebrew for sending payloads to a Switch 2 through the Civilization VII and Artemis exploits.</b></p>

Seed7 uses a Switch 1 running Atmosphère as the delivery platform for Switch 2 exploits. It drives two payload loaders running on the target: **CivSwitch RemoteJSLoader** inside **Civilization 7** (bootstrapped by an LDN chat injection) and **alula's Artemis Launcher** inside **Seedsow Lullaby Demo** (already installed in a save slot). Once a loader is up, Seed7 pushes payloads to it over Wi-Fi, including the semi-untethered **FS + kaiHEN** chain both routes carry.

> This project stands on the shoulders of a lot of public research. Full credit in [CREDITS.md](CREDITS.md). Unofficial and unaffiliated — see [DISCLAIMER.md](DISCLAIMER.md).




https://github.com/user-attachments/assets/9f7c7fd9-d343-4de7-93eb-8bcd5d8e3fbc



---

## How it works

### Civ 7 route

Your Switch 2 is running **Civilization VII** (cartridge, firmware 20.0.0–23.0.1). Seed7 injects a JavaScript payload into Civ 7 chat over the LAN using the LDN local wireless protocol — no router and no 90DNS required at this stage.

That payload bootstraps **Gezine's CivSwitch RemoteJSLoader** inside Civ 7. Once the JS loader is running, Seed7 can send further payloads over Wi-Fi:

- **Persist the RemoteJSLoader** into the save file so it survives a relaunch.
- **Run the FS + kaiHEN chain** — the same ns2jb-based filesystem exploit and kaiHEN launcher used by both routes, delivered here as a CIV 7 Payload.

### Seedsow route

Your Switch 2 is running **Seedsow Lullaby Demo** with **alula's Artemis Launcher** already installed in a save slot. Seed7 discovers the launcher over Wi-Fi and pushes Artemis payloads to it:

- **The same FS + kaiHEN chain**, embedded into the Seedsow save file and launched semi-untethered.

---

## Tools

| Tool | What it does |
|---|---|
| **Civ 7 – LDN Chat Injection** | Scans for local LDN lobbies and injects the CivSwitch payload into Civ 7 chat. No router needed. |
| **Civ 7 – Remote JS Loader** | Finds a Switch 2 running the RemoteJSLoader (`:9026`) over Wi-Fi and delivers payloads — persist, kaiHEN chain, etc. |
| **Seedsow – Artemis Loader** | Pushes Artemis payloads (kaiHEN launcher etc.) to a running Artemis server over Wi-Fi. |
| **Upgrade SW2 to 23.0.1** | Offline stock-firmware update for the Switch 2 over LDN — native Local Version Matching, no sysmodules or IPS patches. |
| **Scripts** | Lists `.Seed7` files from the SD card and sends the selected one over USB HID, the Remote JS Loader, the Artemis Loader, or LDN. |
| **Live input** | Real-time keyboard and gamepad mirroring over USB. **Carry Joy-Cons** mirrors the Switch 1 controller to the Switch 2. |
| **Webapp** | Local HTTP server for uploading `.Seed7` files and self-updating the NRO from a browser. |

---

## Requirements

**Switch 1 (sender)**
- Atmosphère CFW, hbmenu
- Same Wi-Fi network as the Switch 2 (for Remote JS Loader and Artemis Loader)
- **90DNS** set up on the console

**Switch 2 (target) — Civ 7 route**
- Civilization VII cartridge (Switch 1 version)
- Firmware 20.0.0–23.0.1
- LDN lobby open in Civ 7
- Seed7 on the Switch 1 must run in **applet mode** or over Civ 7 for LDN to work

**Switch 2 (target) — Seedsow route**
- Seedsow Lullaby Demo installed
- alula's Artemis Launcher already set up in a save slot
- Same Wi-Fi as the Switch 1

---

## Install

1. Copy `seed7.nro` to `/switch/` on the Switch 1's SD card.
2. Launch from hbmenu (applet mode recommended if using LDN).
3. On first launch Seed7 writes its bundled payload files into `sdmc:/switch/Seed7/`.

### Offline Switch 2 firmware upgrade

`Upgrade SW2 to 23.0.1` needs the firmware and your Switch 1 keys on the SD card:

```text
sdmc:/switch/Seed7/localupdate/
  firmwares/
    NX2_23_0_1/        .cnmt + .cnmt.nca + .nca
  prod.keys            Switch 1 Lockpick_RCM keys
  config.ini           optional (carrier title, nickname, ...)
```

Launch Seed7 from the **Album** (Applet mode), open the tool, and read the
requirements screen: it marks `prod.keys`, the firmware bundle (folder present
and complete) and Album mode green or red, with the exact path to fix. Then
verify the firmware once and follow the on-screen LDN steps on the Switch 2. No
keys or firmware files are bundled with Seed7.

---

## The `.Seed7` format

`.Seed7` files are plain-text payload containers. The type tag on the first line tells Seed7 how to deliver them:

| Tag | Delivery method |
|---|---|
| `---TEXT` | Typed over USB HID |
| `---SCRIPT` | USB HID macro (timed key/pad events) |
| `---CIV7LDN` | LDN chat injection |
| `---CIV 7 PAYLOAD` | TCP to the RemoteJSLoader (`:9026`) |
| `---ARTEMIS PAYLOAD` | HTTP to the Artemis Launcher |

CIV 7 Payload files support multi-step sends and inline asset expansion. See [Seed7-FORMAT.md](Seed7-FORMAT.md).

---

## Self-update

Point a browser or curl at the Webapp (`http://<switch1-ip>:4267`) and upload a new `seed7.nro`. The app closes; reopen it from hbmenu.

```bash
curl -X POST http://<switch1-ip>:4267/api/update --data-binary @seed7.nro
```

---

## Building

Requires [devkitPro](https://devkitpro.org/) with `switch-dev`.

```bash
make deps   # first time: builds libmicrohttpd, generates assets
make        # → seed7.nro
make dist   # → dist/switch/ SD-ready layout
```

What's new in each version is in [release.md](release.md).

---

## Credits

This project is built on top of a lot of public research and tooling. See [CREDITS.md](CREDITS.md) for the full list. Key people:

**Civ 7 chain** — Gezine (CivSwitch, RemoteJSLoader), xiaolizi23 (civswitch-ldn-nx), s8n (CivSwitchFS + kaiHEN), ItsNerisma (CivSwitchFS), n0llptr (remote_lua_loader), Slapah + Kurumuz (ns2jb port)

**Seedsow chain** — alula (Artemis Launcher), DialingSpoon527 (Seedsow Lua Editor), Malev0 (seedsow-fs-kaihen), rushinz (semi-untethered Lua port), ignotusbucius (seedsow2kaihen + kaihen-switch1-titles)

**kaiHEN / ns2jb** — ouncebrew (kaiHEN, ounce-devkit), kurumuz (kaiHEN, ns2jb fork), pepsipu (ns2jb original research)

**Switch 2 firmware update (LDN)** — JmpCallPoo ([the 23.0.1 LDN procedure](https://gbatemp.net/threads/updating-a-switch-2-to-23-0-1-from-a-modded-switch-1.686892/)) and nx2-local-updater

**Platform** — switchbrew/devkitPro, GNU libmicrohttpd, Dear ImGui, RecurCiv

Built by [Herbrax (Simo Hakim)](https://github.com/Herbrax).

---

<p align="center"><sub><i>Unofficial and unaffiliated — not endorsed by Nintendo, 2K / Take-Two / Firaxis, Aniplex or iMel. Trademarks belong to their owners. See <a href="DISCLAIMER.md">DISCLAIMER.md</a> and <a href="LICENSES.md">LICENSES.md</a>.</i></sub></p>
