# Seedsow – Save Updater tutorial

This adds **alula's Artemis Launcher** to a **free slot** of an existing
**Seedsow Lullaby Demo** save that already contains the **Seedsow Lua Editor**. You keep
the editor, its recovery slots and your programs; game startup is unchanged. No
new save and no console-to-console transfer is involved.

Use this only if you have the **Lua Editor** but **not** the Artemis Launcher.

> This feature is **unstable**. Read the whole page, especially *Recovery*.

## What you need

- A Switch 2 with **Seedsow Lullaby Demo** (demo, title `010042D022AEA000`) and the
  **Seedsow Lua Editor** save installed.
- A Switch 1 running **Seed7**.
- A **data-capable USB-C cable** (USB-C 3.1 recommended) between the consoles.
- Both consoles on the **same Wi-Fi network** (for the file transfer).
- **90DNS** configured on the Switch 2 (recommended before going online).
- **Two different free slots, 4–120**: one for the uploader, one for the launcher.
  Keep **slots 1–3** (editor/recovery). Slots 4–5 often contain examples — check
  the game's load menu and the editor's slot contents.

## 1. Prepare the target on Seedsow (Switch 2)

1. Launch **Seedsow Lullaby** and open the **Lua Editor** (normally slot 1).
2. **Choose slot** → the free **uploader slot** you picked.
3. The buffer must be **empty** and show **0 bytes**. (Opening an unused slot
     can pre-fill a Hello World example; In that case, delete everything there)
4. Make sure **TEXT** mode is active.
5. Select the text area and **Press X** to open the keyboard and be ready to type text.

Leave the editor on that empty buffer — but **do not type anything yet**.

## 2. Connect the USB cable

1. Plug the cable into the **bottom USB-C port of the Switch 2**, then into the
   **Switch 1**, both powered on.
   - Sometimes, the cable will not be detected properly, it can be because you need to flip the orientation of the cable, or flip cable ends between Switch 1 and 2. 
   - It must always be plugged into Switch 2 first.
   - This can take a few tries, some cables do seem to behave differently.
   - Some people use docked mode with a USB A to C cable with more success. It does seem to be very random.
2. In Seed7, the **Seedsow – Save Updater** tab shows
   **USB to Switch 2: ready** when the HID link is up. If a popup appears instead,
   the cable/link isn't ready — retry with a different USB-C data cable.

## 3. Configure the updater

In Seed7 → **Seedsow – Save Updater**:

- **Uploader slot** — the slot you created the empty file in.
- **Launcher slot** — a *different* free slot; the launcher is installed here.
- **Port** — the TCP port the app will serve on (default 39393). It must be free
  and reachable from the Switch 2 on the LAN.

The app uses Switch 1's current **Wi-Fi IP** and this port, and bakes them into the
uploader it generates.


## 4. Review and send the uploader

Press **INSTALL (review + send)**. A confirmation appears:

- **Both consoles on the same Wi-Fi** (it shows Switch 1's IP).
- **90DNS enabled on Switch 2.**
- Also shown: "This writes the launcher into the Seedsow save via the uploader."

If both are true, confirm. The app then:

1. Writes a fresh `.SLE` uploader (the three config lines + the uploader body). 
2. Starts the USB typing after a **5-second countdown** — during the countdown,
   keep the **empty buffer focused** on the Switch 2.

The app types the uploader into the editor. When it finishes, the editor's byte
count should match the value the app generated (for a 13-character IP it is
**3667 bytes**; always compare with the app's figure). If it's not, retry from start.

## 5. Save and publish

1. Confirm the buffer's byte count is correct.
2. Confirm the **uploader slot** is still selected.
3. **Save + publish**. Keep the **launcher slot empty** — the installer fills it.

## 6. Start the server (before running the uploader)

Press **Launch Server Only** and wait for it to report **Listening** on
`IP:port`. The server must be listening **before** the uploader runs — the
uploader has no retry/timeout, so running it too early can hang Seedsow.

## 7. Run the uploader

1. In Seedsow, with the uploader slot selected, choose **RUN buffer**.
2. The uploader connects to Switch 1 at the configured `IP:port` and receives the
   Artemis Launcher files (core, http, inject, exploita, font, sidecar).

**Seedsow can look frozen for a minute or two** while it writes and commits the
files — this is normal. Do not touch the console. If it's hang too long, do a hard shutdown of the console and reopen the game.

## 8. Verify the install

1. Fully close Seedsow (**HOME → X → Close**) and reopen it.
2. Open the **Lua Editor** (normally slot 1) so the load menu registers the new
   slot.
3. **Title screen → Load** → your **launcher slot**. You should see
   **`switch-artemis-launcher by alula`**.
4. At the launcher, press **Y** to start the HTTP server if you want to use it
   over the network.

## Recovery

If Seedsow crashes after the install, or hangs longer than a couple of minutes:

> If Seedsow crashed after install, click
> on **“Launch Server Only”**. then reopen your launcher slot on Seedsow. 
> Note that Seedsow can hang for a minute or two; after a successful installation. 
> Reopen slot 1, the editor is automatically gonna register the new slot.
> close Seedsow and reopen it — you should find Artemis Updater on the slot you selected.


## Troubleshooting

- **Uploader hangs / Seedsow frozen at 0 bytes written:** the server wasn't
  listening (or IP/port wrong). Close Seedsow, press **Launch Server Only**, wait
  for **Listening**, then **RUN buffer** again.
- **No connection from the Switch 2:** the server runs on Switch 1, so the Switch 2
  must be able to reach Switch 1's `IP:port` on the same reachable LAN. Guest Wi‑Fi
  with client isolation, or a firewall on the network, can block it.
- **Byte count wrong after typing:** stop; do not run the uploader. Undo/re‑type
  from the last good entry, or regenerate and re‑send.
- **`ARTEMIS_INSTALL_FAILED` or a missing log:** check the app's log tail and the
  launcher slot; keep the log text for a bug report.
- **Don't** overwrite slots 1–3, and keep a save backup if you have one.
