# Seed7 — feature overview

Seed7 is a Switch 1 homebrew that drives a Switch 2. It presents itself as a
USB HID **gamepad + keyboard** (RecurCiv composite) for typing and gamepad input,
and also talks over Wi‑Fi to the Civ 7 and Seedsow exploitation stacks.

UI resolution is 1920×1080. The app opens on the **Choose a tool** home screen.
**B** returns to the home screen from any tool. The top‑right USB/Wi‑Fi chip is
hidden on the home screen; L/R do nothing.

---

## Home — “Choose a tool”

Four primary tools (cards) plus a **TOOLS** row:

| Card | Opens |
|---|---|
| **Civ 7 – LDN Chat Injection** | LDN screen |
| **Civ 7 – Remote JS Loader** | RemoteJS screen |
| **Seedsow – Save Updater** | Artemis sidecar installer |
| **Seedsow – Artemis Loader** | Artemis HTTP payload push |

Tools row: **Scripts**, **Live input**, **Webapp**.

---

## Scripts (USB macros)

Lists `.Seed7` and `.SLE` files in `sdmc:/switch/Seed7/` and sends the selected
one over USB HID.

- Supports all USB‑deliverable modes: Text, Script, Civ7LDN/chat, SLE.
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
- Also drivable from the Webapp’s Live input tab.

---

## Webapp

A local HTTP server (default port 6969, changeable in **Menu → Settings**) with a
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
2. **Payload list**: `JS Payload` `.Seed7` files and plain `.js` files in
   `sdmc:/switch/Seed7/`. **A** sends the selected payload.
- The loader evaluates raw JavaScript per TCP connection: connect → write JS →
  half‑close → the console runs it and streams `log` back until it closes.
  `globalThis` survives between connections, so a multi‑step payload is sent as a
  sequence of messages in file order.
- A `JS Payload` `.Seed7` is the text form of the CIVPAY1 `.payload` container:
  `---PORT`/`---ASSET`/`---MSG` blocks, with `{{ASSET:name[@start+len]}}` tokens
  expanded at send time (see `Seed7-FORMAT.md`).
- The **persist** payloads (`remotejsloader-persist.Seed7`,
  `civswitch-kaihen-persist.Seed7`) write the Civ 7 save once; **A** arms the
  write and a second **A** within 6 s confirms it.
- Progress, status and a log tail are shown during a send.

---

## Seedsow – Save Updater

Installs **Alula’s Artemis Launcher** into an existing Seedsow Lua Editor save
(no new save/transfer).

- Fields: **Uploader slot**, **Launcher slot**, **Port**.
- **Launch Server Only** starts the local TCP server for the uploader.
- **INSTALL (review + send)**: writes the generated `.SLE`, starts the server and
  types the uploader over USB. A confirmation names the same‑Wi‑Fi and 90DNS
  requirements and gates the USB send.
- On entry, a popup explains recovery (“Launch Server Only”), the possible hang,
  and that the feature is unstable and only for editor‑only saves.
- USB modal appears when the cable isn’t connected.

---

## Seedsow – Artemis Loader

Pushes `Artemis Payload` scripts to the Seedsow Artemis launcher over Wi‑Fi.

1. **Connect**: **Y** scans the LAN for Artemis servers (`:8080/status` →
   `nora2hax/seedsow`) and lists them; **A** selects one; **+** types an IP
   (validated via `/status`).
2. **Payload list**: `Artemis Payload` `.Seed7` files (e.g.
   `Seedsow-KaiHEN-Artemis.Seed7`). **A** pushes the selected payload; a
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
