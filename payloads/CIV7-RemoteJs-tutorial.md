# Civ 7 - Remote JS Loader

Send JavaScript payloads to a Switch 2 running Civilization VII with the
CivSwitch **RemoteJSLoader** injected, over Wi-Fi.

## Before you start

- The RemoteJSLoader must already be running inside Civ 7 on the Switch 2.
  Inject it first with the **Civ 7 - LDN Chat Injection** tool (see that guide).
- Leave Civilization VII open on the Switch 2 after injecting. The loader lives
  inside the game and listens on TCP port 9026.
- Put both consoles on the same Wi-Fi, with 90DNS enabled on the Switch 2 (see
  the 90DNS guide) so Nintendo's servers stay blocked.

## Steps

1. Open the **Civ 7 - Remote JS Loader** tool on this console.
2. Press **A** (Scan Wi-Fi) to find the console, or **+** to type its IP by
   hand. Pick the one answering on port 9026 and press **A** to use it.
3. Choose a payload from the list (a `.js` file or a CIV 7 Payload `.Speed7`).
4. Press **A** to send it over Wi-Fi. A payload that writes the Civ 7 save
   (PERSIST) asks twice before it commits.
5. Watch Civilization VII on the Switch 2 for the result. A kaiHEN chain can
   take a few minutes - keep the game open until it finishes.

## Troubleshooting

- **No console found:** confirm Civ 7 is open with the loader injected, that both
  consoles share the Wi-Fi, and that nothing is blocking port 9026.
- **Lost the loader:** re-inject it from the LDN tool, then scan again.
