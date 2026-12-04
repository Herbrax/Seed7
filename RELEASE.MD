<p align="center"><img src="seed7.jpg" alt="Seed7" width="180"></p>

<h1 align="center">Seed7</h1>

[![Downloads](https://img.shields.io/github/downloads/Herbrax/seed7/v1.0.0/total?color=B5661E&label=downloads)](https://github.com/Herbrax/seed7/releases/tag/v1.0.0) [![Stars](https://img.shields.io/github/stars/Herbrax/seed7?color=B5661E&label=stars)](https://github.com/Herbrax/seed7/stargazers)

https://github.com/user-attachments/assets/9f7c7fd9-d343-4de7-93eb-8bcd5d8e3fbc

The first release of **Seed7**: a Switch 1 homebrew that acts as a toolkit to
send payloads to a Switch 2 running Civilization 7 or Seedsow Lullaby Demo.

Two independent routes, one goal:

- **Civ 7 route.** An LDN chat injection into Civilization VII drops Gezine's
  **CivSwitch Remote JS Loader** inside the game, then Seed7 finds the
  RemoteJSLoader running over Wi-Fi and pushes payloads to it — such as the
  semi-untethered **FS + kaiHEN** chain.
- **Seedsow route.** Over Wi-Fi, Seed7 finds **alula's Artemis Launcher**
  running inside **Seedsow Lullaby Demo** and, as with Civ 7, pushes payloads
  to it — such as the semi-untethered **FS + kaiHEN** chain.

---

### What's in it

- **Civ 7 — LDN Chat Injection.** Scans for Civ 7 LDN lobbies on local
  wireless and injects a payload into the chat to start the RemoteJSLoader.
  The Switch 1 running Seed7 must be in **applet mode** or running over
  Civ 7 for LDN to work.
- **Civ 7 — Remote JS Loader.** Finds a Switch 2 running the RemoteJSLoader
  and lets you upload payload files to the loader.
- **Seedsow — Artemis Loader.** Over Wi-Fi, scans for Artemis servers
  (`:8080/status` → `nora2hax/seedsow`) and pushes `Artemis Payload` scripts
  (such as `Seedsow-KaiHEN-Artemis-20261128.Seed7`) to start the kaiHEN chain.
- **Scripts.** Lists `.Seed7` files from the SD card and sends the selected
  one over USB HID, the Artemis Loader, the Remote JS Loader, or LDN.
- **Live input.** Real-time keyboard and gamepad over USB. **Carry Joy-Cons**
  mirrors the Switch 1 controller to the Switch 2 while the touchscreen
  drives the app UI. Useful for typing text into the Switch 2.
- **Webapp.** A minimal uploader on `:4267`: drag a `.Seed7` to save it
  under `/switch/Seed7/`, or a `.nro` to update the app.
- **The `.Seed7` format.** Plain-text payload containers. A tag on the first
  line tells Seed7 how to deliver them: `---TEXT`, `---SCRIPT`, `---CIV7LDN`,
  `---JS PAYLOAD`, `---ARTEMIS PAYLOAD`. `JS Payload` files support
  multi-step sends and inline asset expansion (`{{ASSET:name[@start+len]}}`).
  Full spec in [Seed7-FORMAT.md](https://github.com/Herbrax/seed7/blob/main/Seed7-FORMAT.md).
- **USB HID** goes through the RecurCiv composite backend as a gamepad and
  keyboard. A USB modal with cable instructions and a live
  **Connected / Disconnected** status appears any time a USB feature is
  started without a link.
- **Preloaded payloads.** On first launch Seed7 unpacks the shipped
  `.Seed7` payloads into `sdmc:/switch/Seed7/` and removes legacy filenames.
  Drop your own in the same folder and they show up in the tool lists.

---

### Requirements

**Switch 1 (sender)**

- Atmosphère CFW and hbmenu.
- Launched in **applet mode** (over Civ 7 is the other option) for anything
  that uses LDN.
- Same Wi-Fi network as the Switch 2 for the Remote JS Loader and the
  Artemis Loader.
- **90DNS** set up on the console, to keep it off Nintendo's servers.

**Switch 2 (target) — Civ 7 route**

- Firmware **20.0.0 – 23.0.1**.
- A **Civilization VII** cartridge.
- **No internet connection after November 11, 2026.** Civ 7's Supernag
  started blocking launch after that date; once it has run on a connected
  console, this route is closed.
- An LDN lobby open in Civ 7 on the Switch 2.

**Switch 2 (target) — Seedsow route**

- Firmware **23.0.1 or lower**.
- **Seedsow Lullaby Demo** (or another Artemis-compatible game), with
  **alula's Artemis Launcher** already in a save slot.
- **90DNS** set up on the console.

---

### Install

1. Download `seed7.nro` below and copy it to `/switch/` on the Switch 1's
   SD card.
2. Start it from hbmenu. For LDN, launch it in **applet mode** (hold **R**
   while opening a game and pick Seed7), or launch it over Civ 7 directly.
3. On first launch Seed7 unpacks its payloads into `sdmc:/switch/Seed7/` and
   opens on **Choose a tool**.

---

### Where the exploit paths stand

- **Civ 7 route.** The **Supernag** closed this path on November 11, 2026.
  A Switch 2 that has not connected to Nintendo's servers since then, and
  has 90DNS configured, can still run Civ 7 and still take the chat
  injection. A console that has connected and received the Supernag update
  no longer launches Civ 7.
- **Seedsow route.** The save-file delivery step this path relies on now
  requires an online handshake with Nintendo's servers. The chain itself
  (Artemis Loader pushing payloads to an already-installed Artemis
  Launcher) still works.

Keep the target console off the internet and keep 90DNS on. In Seed7 both
routes behave the same as they did in testing; the limits are on the
Switch 2 side, not in the app.

---

### Known issues and risks

- **Seed7 can crash unexpectedly on the Switch 1 it runs on.** These crashes
  happen inside the app itself, not in anything it sends — the Switch 2 is
  not affected by a Seed7 crash. Fixes are planned for the next release.
- **The FS exploit this chain uses on the Switch 2 is unstable and carries
  brick risks.** Before you run the FS + kaiHEN chain, read
  [BRICK_RISKS.md](https://github.com/s8n/CivSwitchFS-kaiHEN/blob/slop/BRICK_RISKS.md)
  in the CivSwitchFS-kaiHEN repo for the failure modes and the precautions
  that reduce them.
- Seed7 is provided **as is**, with no warranty of any kind. You run it on
  hardware you own and accept full responsibility for anything that happens
  as a result.

---
### Thanks

Seed7 is a thin layer over a lot of public research. Full list in
[CREDITS.md](https://github.com/Herbrax/seed7/blob/main/CREDITS.md); the
people whose work this release ships against:

- **Civ 7 chain** — **Gezine** (CivSwitch, Remote JS Loader), **xiaolizi23**
  (`civswitch-ldn-nx`, LDN chat injection), **s8n** (CivSwitchFS + kaiHEN),
  **ItsNerisma** (CivSwitchFS), **n0llptr** (`remote_lua_loader`), **Slapah**
  and **Kurumuz** (ns2jb port and fork).
- **Seedsow chain** — **alula** (switch-artemis-launcher), **DialingSpoon527**
  (Seedsow Lua Editor, artemis-installer), **Malev0** (seedsow-fs-kaihen),
  **rushinz** (seedsow-semi-untethered), **ignotusbucius** (seedsow2kaihen,
  kaihen-switch1-titles).
- **kaiHEN / ns2jb** — **ouncebrew** (kaiHEN, ounce-devkit, nx-hbloader,
  nx-hbmenu), **kurumuz** (kaiHEN, ns2jb fork), **pepsipu** (original ns2jb).
- **Platform** — **switchbrew / devkitPro** (libnx, toolchain), **GNU
  libmicrohttpd** (web server), **Dear ImGui** / Omar Cornut (UI),
  **Tristan Grimmer** (Proggy Clean TT), **RecurCiv** (USB composite HID).

Built by [Herbrax (Simo Hakim)](https://github.com/Herbrax).

---

*Unofficial and unaffiliated — not endorsed by Nintendo, 2K / Take-Two /
Firaxis, Aniplex or iMel. Trademarks belong to their owners. See
[DISCLAIMER.md](https://github.com/Herbrax/seed7/blob/main/DISCLAIMER.md)
and [LICENSES.md](https://github.com/Herbrax/seed7/blob/main/LICENSES.md).*
