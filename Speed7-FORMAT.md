# The `.Speed7` file format

A `.Speed7` file is a small text container that tells **Speed7** what to do. It is
not Lua, JavaScript or a binary: it is a header plus a body of instructions or
payload text. The app reads the header to pick a *mode*, then interprets the body.

- **Encoding:** UTF-8. A UTF-8 BOM is tolerated. CRLF and LF both work.
- **Maximum size:** 4 MiB (`SEED7_MAX_BYTES`).
- **Extension:** `.Speed7` (case-insensitive).

---

## 1. Structure

```text
<Title> - <Type>[ - <Type2>][ - desc:"<description>"]
---BEGIN---
...body...
---END---
```

- **Line 1 — header.** Fields are separated by ` - ` (space, hyphen, space).
  - The **first field** is the title (free text, truncated to 128 bytes).
  - Any following field that matches a **type token** adds that type.
  - `desc:"..."` may appear anywhere; it is captured as the description
    (256 bytes). Unknown fields are ignored.
  - Type tokens are **case-insensitive**.
- **Line 2 — `---BEGIN---`.** Required for a normal (headered) file. If it is
  missing, the whole file is treated as body.
- **Body.** Everything after `---BEGIN---` up to `---END---` or end of file.
  Trailing empty lines are stripped.
- **`---END---`** is optional and ends the file early.

If the header declares no recognised type, the app falls back to sniffing:
a body whose first line starts with `@` is a **Script**, otherwise **Text**.

### Optional `---POPUP` confirmation

A `.Speed7` may open its body with a `---POPUP` / `---ENDPOPUP` block. When
present, launching the file first shows its text in a modal; **A** confirms and
runs the payload, **B** cancels. The block is stripped before any mode handler
sees the body, so it works for every type (Text, Script, Civ7LDN, CIV 7 Payload,
Artemis Payload). Use it on files that touch risky state (save overwrites, FS
exploits).

The popup renders the same lightweight Markdown subset as the in-app readme
viewer: `# H1`, `## H2`, `### H3` (colored headings), `- item` (bulleted item
with a dot), `---` on its own line (horizontal rule), blank line = gap, anything
else is body text. Each line is word-wrapped to the modal width:

```text
<Title> - <Type>
---BEGIN---
---POPUP
## I confirm that my Switch 2:
- runs the firmware 23.0.1
- Has a MicroSD with KaiHEN 20261201
- the FS exploit has brick risks that I accept solely
---ENDPOPUP
...body...
---END---
```

Up to 1024 bytes of text; must be the first thing after `---BEGIN---`.

---

## 2. Types at a glance

| Token | Meaning | Transport |
|---|---|---|
| `Text` | Type each body line, then press Enter | USB HID keyboard |
| `Civ7LDN` | Inject body lines into Civ 7 chat | LDN (local wireless) |
| `Script` | Timed keyboard/gamepad macro (`@wait`, `@key`, `@pad`) | USB HID |
| `CIV 7 Payload` | JavaScript for the CivSwitch Remote JS Loader (`:9026`) | Wi‑Fi |
| `Artemis Payload` | Ordered HTTP operations for the Seedsow Artemis loader | Wi‑Fi (`:8080`) |

A file may carry two types (e.g. `Text - Civ7LDN`).

---

## 3. `Text` mode

Each non-empty body line is typed as text and **Enter** is pressed after it.

```text
Hello - Text
---BEGIN---
hello from Speed7
second line works
---END---
```

Timing: 40 ms key hold, 40 ms gap on repeated keys, 40 ms Enter, 250 ms between
lines.

---

## 4. `Civ7LDN` mode

Body lines are Civ 7 chat messages (the CivSwitch technique). A file may be
`Text - Civ7LDN` so it can be delivered either over USB chat or over LDN.

- **`Civ7LDN` only** → the **LDN** screen injects the lines into Civ 7 chat over
  local wireless (no USB, no router, no 90DNS). Requires the app to run in
  **Applet mode** or over Civ 7 on the Switch 1.
- **`Text - Civ7LDN`** → the **Scripts** screen types it over USB with the chat
  choreography:

```text
(a preamble of 5 × A, 800 ms apart)
per line: Esc → pad A → type the line (40 ms/key) → Enter → 200 ms → Enter
then, for the next line: 800 ms → pad A
```

Each line should stay ≤ ~250 characters (the web converter reserves ~10 chars
for an `i/N` progress prefix).

---

## 5. `Script` mode

A timed macro. The last keyboard/gamepad state stays active until another
directive changes it; `@wait` holds the current state for N milliseconds.

```text
My Macro - Script
---BEGIN---
@wait 500
@key 0 4
@wait 80
@key 0 0
@wait 500
@pad 4 8 128 128 128 128
@wait 80
@pad 0 8 128 128 128 128
---END---
```

### Directives

| Directive | Effect |
|---|---|
| `@wait <ms>` | Hold the current key/pad state for that many ms |
| `@key <modifier> <key>` | Set keyboard state (`@key 0 0` releases all keys) |
| `@pad <buttons> <hat> <lx> <ly> <rx> <ry>` | Set gamepad state (sticks 0–255, centre 128) |

**Modifier bits:** L‑Ctrl 1, L‑Shift 2, L‑Alt 4, L‑GUI 8.

**Common HID keys:** A–Z `4`–`29`, 1–9 `30`–`38`, 0 `39`, Enter `40`, Esc `41`,
Backspace `42`, Tab `43`, Space `44`, `-` `45`, `=` `46`, `[` `47`, `]` `48`,
`\` `49`, `;` `51`, `'` `52`, `` ` `` `53`, `,` `54`, `.` `55`, `/` `56`,
arrows Right/Left/Down/Up `79`/`80`/`81`/`82`.

**Pad buttons:** Y 1, B 2, A 4, X 8, L 16, R 32, ZL 64, ZR 128, Minus 256,
Plus 512, L3 1024, R3 2048, Home 4096, Capture 8192.

**Hat:** Up 0, Up‑right 7, Right 6, Down‑right 5, Down 4, Down‑left 3, Left 2,
Up‑left 1, Neutral 8.

Neutral pad: `@pad 0 8 128 128 128 128`.

---

## 6. `Artemis Payload` mode (Seedsow Artemis loader)

A ordered set of HTTP operations replayed against the Seedsow Artemis launcher
(`http://<console>:8080`).

```text
Seedsow kaiHEN semi-untethered - Artemis Payload - desc:"console-only chain"
---BEGIN---
---PUT s2_rt.lua
<raw Lua bytes…>
---DELETE core2.lua
---EVAL
<raw Lua for POST /eval…>
---END---
```

| Directive | Request |
|---|---|
| `---PUT <name>` | `PUT /save?path=<name>` with the following body |
| `---DELETE <name>` | `DELETE /delete?path=<name>` |
| `---EVAL` | `POST /eval` with the following body |

The body of a `PUT`/`EVAL` runs until the next directive or `---END---`, kept
verbatim. Each `PUT` must fit the launcher's body cap (~28,672 bytes per file).

---

## 7. `CIV 7 Payload` mode (CivSwitch Remote JS Loader)

A text form of the CIVPAY1 `.payload` container. The header token is
`CIV 7 Payload`. The app streams the JavaScript to a Switch 2 running the
CivSwitch **Remote JS Loader** (TCP `:9026`), which evaluates raw JavaScript
per TCP connection:

1. connect to `<ip>:<port>`
2. write the JS body (UTF‑8)
3. half‑close the write side (`shutdown(WR)`) — EOF marks the end of the payload
4. the console runs it and streams `log` output back until it closes the socket

`globalThis` survives between connections, so a multi‑step payload (manifest →
base64 chunks → run) is just a sequence of messages, each sent over its own
connection in file order.

```text
CIV7-RemoteJSLoader-persist - CIV 7 Payload - desc:"boot-persistent trigger"
---BEGIN---
---ASSET template
<base64 text — whitespace ignored, may wrap across lines>
---MSG
(async () => { await log("hello"); })();
---MSG
(window.__tpl=window.__tpl||[]).push('{{ASSET:template@0+400000}}');
---END---
```

### Directives

| Directive | Meaning |
|---|---|
| `---ASSET <name>` | Named base64 asset; the body until the next directive is the base64 text |
| `---MSG` | Raw JavaScript message; the body until the next directive is sent verbatim |
| `---END---` | Optional terminator |

The loader always listens on TCP **9026**; the port is fixed and is not stored in
the file. (CIVPAY1's optional `PORT` chunk is accepted as `---PORT <n>` for
compatibility, but the shipped files omit it.)

A message body is the exact text between its `---MSG` line and the next
directive, with newlines preserved. An asset body is the base64 text with every
ASCII whitespace byte stripped, so it may wrap. A file may carry any number of
assets and messages; messages are sent in file order.

Inside a `---MSG` body, `{{ASSET:name}}` is replaced **at send time** with the
base64 text of the matching asset. A byte range of the base64 text can be
selected with `{{ASSET:name@start+len}}` (offsets in base64 characters); omit
`+len` to stream to the end. This mirrors the chunked upload used by the
upstream installers.

A plain `.js` file in `Speed7/` is treated as a single raw message (no assets).

> `tools/mkseed7.py` packs/inspects these files and converts a CIVPAY1
> `.payload` with `--from-payload`. `tools/payload2seed7.py` is an alias for the
> same conversion.

---

## 8. Placement and shipped files

All payloads live beside the app:

```text
sdmc:/switch/speed7.nro
sdmc:/switch/Speed7/
    CIV7-RemoteJSLoader.Speed7
    CIV7-Reach-Chat-Input.Speed7
    Seedsow-KaiHEN-Artemis-20261128.Speed7
    CIV7-RemoteJSLoader-persist.Speed7
    civswitch-kaihen-persist-20261201.Speed7
    civswitch-kaihen-persist-20261128.Speed7
    civswitch-kaihen-start-20261201.Speed7
    civswitch-kaihen-start-20261128.Speed7
```

On first launch the app writes any missing shipped payloads into
`Speed7/`. The web app uploads **only `.Speed7`**; the `.nro` self‑update uses
`POST /api/update`.

> Security: the Artemis launcher's `POST /eval` runs Lua with no authentication.
> Treat payloads and your LAN as trusted.
