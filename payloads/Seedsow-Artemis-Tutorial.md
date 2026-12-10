# Seedsow - Artemis Loader

Push Artemis payloads to a Switch 2 running **Seedsow Lullaby** with Alula's
Artemis Launcher, over Wi-Fi.

## Before you start

- The Switch 2's Seedsow save must already carry the Artemis Launcher.
- Both consoles must be on the same Wi-Fi, with 90DNS enabled on the Switch 2
  (see the 90DNS guide).

## On the Switch 2

1. Open **Seedsow Lullaby**.
2. Launch the **Artemis Launcher** slot from the Lua Editor's slot list.
3. Press **Y** on the launcher to start its HTTP server on port 8080.

## On this console

1. Open the **Seedsow - Artemis Loader** tool.
2. Press **A** (Scan Wi-Fi) to find the console, or **+** to type its IP by
   hand. Pick the one answering on port 8080 and press **A** to connect.
3. Choose an **Artemis Payload** `.Speed7` from the list.
4. Press **A** to push it. The payload replays as HTTP requests against the
   launcher; Seedsow can hang for a minute or two - leave both consoles alone.
5. When it finishes, close Seedsow and reopen it, then press **A** at the
   launcher to run what you pushed.

## Troubleshooting

- **No console found:** make sure you pressed Y on the Artemis Launcher so its
  server is listening, and that both consoles share the Wi-Fi.
- **Push failed:** reopen the launcher's HTTP server and try again.
