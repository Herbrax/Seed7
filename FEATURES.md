# Seed7 — feature overview

Seed7 is a Switch 1 homebrew that drives a Switch 2. It presents itself as a
USB HID **gamepad + keyboard** (RecurCiv composite) for typing and gamepad input,
talks over Wi‑Fi to the Civ 7 and Seedsow exploitation stacks, and can serve a
stock Switch 2 firmware update entirely offline over LDN.

UI resolution is 1920×1080. The app opens on the **Choose a tool** home screen.
**B** returns to the home screen from any tool. The top‑right USB/Wi‑Fi chip is
hidden on the home screen; L/R do nothing.

---

## Home — “Choose a tool”

Three primary tool cards plus a **TOOLS** row of four:

| Card | Opens |
|---|---|
| **Civ 7 – LDN Chat Injection** | LDN screen |
| **Civ 7 – Remote JS Loader** | Remote JS Loader screen |
| **Seedsow – Artemis Loader** | Artemis HTTP payload push |

Tools row: **Upgrade SW2 to 23.0.1**, **Scripts**, **Live input**, **Webapp**.

---

## Upgrade SW2 to 23.0.1 (offline firmware)

Ported from `nx2-local-updater`: updates a **stock Switch 2** to firmware 23.0.1
over native LDN *Local Version Matching*, with no sysmodules, no IPS patches and
no Mario Kart on the Switch 1. Everything is served from the SD card.

SD layout: `sdmc:/switch/Seed7/localupdate/` with `firmwares/<NAME>/`
(`.cnmt` + `.cnmt.nca` + `.nca`), `prod.keys` and an optional `config.ini`.

1. **Firmware**: a requirements screen checks `prod.keys`, the selected firmware
   bundle (folder present and complete: SystemUpdate `.cnmt` + meta/content
   NCAs) and Album/Applet mode before anything runs. Then pick a folder under
   `localupdate/firmwares/`.
2. **Verify**: every SystemUpdate sub-meta and content NCA is checked for
   presence, exact size and full 32-byte SHA-256; the HMAC key (`ns`) and LCS
   passphrase (`qlaunch`) are extracted in RAM from `prod.keys`.
3. **Lobby**: Seed7 opens an `ldn:s` AP (`LdnProtocol_NX`, scene 1), advertises
   the `LcsAdvertiseData[256]` carrier and runs the `nn::lcs` lobby on TCP
   `55555` plus nim Contents Delivery on TCP `55556`.
4. **Update**: on the Switch 2, open *System Settings → System → System Update →
   Via local users*, join the lobby, then press **A** in Seed7 (or enable
   **Auto-start**). NCAs stream over TCP `55556` and the console reboots to
   install.

**A** starts/triggers, **Y** toggles auto-start, **X** re-verifies, **B** stops
and returns home. LDN requires Seed7 to run from the **Album (Applet mode)**;
a title takeover returns `0xc2cb`. While the lobby is live the radio belongs to
LDN, so Wi-Fi and the web server pause. Log: `localupdate/sw2_upgrade.log`.
In-app guide: **Menu → Help → Upgrade SW2 to 23.0.1** (also embedded in the NRO).
Procedure/protocol credit: **JmpCallPoo** —
[the 23.0.1 LDN guide](https://gbatemp.net/threads/updating-a-switch-2-to-23-0-1-from-a-modded-switch-1.686892/).

---

## Scripts (USB macros)

Lists `.Seed7` files in `sdmc:/switch/Seed7/` and sends the selected
one over USB HID.

- Supports all USB‑deliverable modes: Text, Script, Civ7LDN/chat.
- **Artemis Payload** entries redirect to *Seedsow – Artemis Loader*.
- If USB isn’t connected, starting a USB send opens the **USB modal**.
- Detail pane previews the payload’s first lines and type tags.
- Start: 5‑second countdown → focus the Switch 2 field.

---

## Live input

Real‑time keyboard/gamepad over USB.

- On‑screen keys and a gamepad surface.
- **Carry Joy‑Cons**: mirror the Switch 1 controller to the Switch 2 (touchscreen
  used for the app UI while carrying).

---

## Webapp

A local HTTP server (default port 4267, changeable in **Menu → Settings**) with a
single minimal browser page:

- **Upload `.Seed7`** — drag/drop or browse; only `.Seed7` is accepted; saved to
  `/switch/Seed7/`.
- **Update Seed7** — upload a new `seed7.nro`; the app closes and must
  be reopened from hbmenu.
- **Debug** — a button that shows `GET /api/debug`.

The UI tabs (Send/Live/LDN/JS/Status), script list and send controls were
removed; the web page is an uploader only.

### HTTP API

Only these remain:

- `GET /api/debug`
- `POST /api/upload?name=<file.Seed7>` (raw body; `.Seed7` only)
- `POST /api/update` (raw `.nro` body)

Everything else under `/api/` returns 404.

---

## Civ 7 – LDN Chat Injection

Injects a `Civ7LDN` payload into Civ 7 chat over local wireless.

- Scans for lobbies and lists only real LDN lobbies (Wi‑Fi access points with no
  player slots are filtered out).
- **Y / X**: rescan; **A**: join; then send the loader/payload or a test chat.
- Requires the app in **Applet mode** or over Civ 7 on the Switch 1 (persistent
  “Important” note). LDN needs no router/90DNS.

---

## Civ 7 – Remote JS Loader

Sends JavaScript payloads over Wi‑Fi to a Switch 2 running the CivSwitch
**Remote JS Loader** (TCP `:9026`), ported from `civ-payload-sender`.

1. **Connect**: **Y** scans the LAN for loaders (a TCP connect probe on `:9026`)
   and lists them; **A** selects one; **+** types an IP (optionally `ip:port`).
2. **Payload list**: **CIV 7 Payload** `.Seed7` files and plain `.js` files in
   `sdmc:/switch/Seed7/`. **A** sends the selected payload.
- The loader evaluates raw JavaScript per TCP connection: connect → write JS →
  half‑close → the console runs it and streams `log` back until it closes.
  `globalThis` survives between connections, so a multi‑step payload is sent as a
  sequence of messages in file order.
- A CIV 7 Payload `.Seed7` is the text form of the CIVPAY1 `.payload` container:
  `---PORT`/`---ASSET`/`---MSG` blocks, with `{{ASSET:name[@start+len]}}` tokens
  expanded at send time (see `Seed7-FORMAT.md`).
- The **persist** payloads (`CIV7-RemoteJSLoader-persist.Seed7`,
  `civswitch-kaihen-persist-20261201.Seed7`,
  `civswitch-kaihen-persist-20261128.Seed7`) write the Civ 7 save once; **A**
  arms the write and a second **A** within 6 s confirms it.
- Progress, status and a log tail are shown during a send.

---

## Seedsow – Artemis Loader

Pushes `Artemis Payload` scripts to the Seedsow Artemis launcher over Wi‑Fi.

1. **Connect**: **Y** scans the LAN for Artemis servers (`:8080/status` →
   `nora2hax/seedsow`) and lists them; **A** selects one; **+** types an IP
   (validated via `/status`).
2. **Payload list**: `Artemis Payload` `.Seed7` files (e.g.
   `Seedsow-KaiHEN-Artemis-20261128.Seed7`). **A** pushes the selected payload; a
   **Change loader** row returns to the connect stage.
- Progress, current request and a log tail are shown. Payloads replay
  `PUT /save`, `DELETE /delete`, `POST /eval` in order.

---

## USB modal

Any USB feature started without a link shows a dismissible modal (tap anywhere or
**B**) with the cable instructions and live **Connected / Disconnected** status.

---

## Payload preload & updates

- The NRO embeds the shipped payloads and writes any missing ones into
  `sdmc:/switch/Seed7/` on launch; legacy filenames are removed.
- **Menu → Settings** changes the web server port.
- **Menu → About** shows project info.
- Self‑update: point a browser at `POST /api/update` with a new `.nro` (the app
  closes; reopen from hbmenu).

---

*Trademarks belong to their owners; this project is unofficial and unaffiliated.* See [DISCLAIMER.md](DISCLAIMER.md).
