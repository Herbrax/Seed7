# Starting a Civ 7 local game for Speed7 (CivSwitch)

This is for the **Civ 7 – LDN Chat Injection** route. Civ 7 creates a
**local-wireless (LDN)** lobby; Speed7 on the other console joins that lobby
and types the payload into Civ 7's chat. No router or 90DNS is needed for the
join itself.

## Before you start

- **Two consoles.** Switch 2 runs **Civ 7** (the host/target). Switch 1 runs this tool.
- **Airplane mode off** on both; local wireless enabled. No internet is needed
  for the LDN step.
- **Supported Civ 7 build.** This route targets the version CivSwitch was built
  for (Civ 7 **1.0.0**).

## On the Switch 2 (host) — create the lobby

1. Launch **Civilization VII**.
2. Choose **Multiplayer** → **Wireless** — **not** Internet.
3. **Create game** → **Host Lobby**
4. Leave the console there. Its lobby is now discoverable over local wireless.

## On the Switch 1 (tool) — join it

1. Make sure the console's **wireless is on**.
2. Launch Speed7 in **Applet mode** (or over Civ 7).
*If you open over another game, LDN won't work.*
3. Open **Civ 7 – LDN Chat Injection**.
4. **Scan** (it starts automatically). The list shows real lobbies in LDN.
5. Select the lobby → **Join**. The host should see a player join.
6. With the lobby joined, choose the payload — select
   **`CIV7-RemoteJSLoader.Speed7`** and use **Inject loader** (or send a test chat
   first with **Y**).
7. The lines are typed into the Civ 7 chat on the host; the host game then loads
   the RemoteJS loader.

## After the loader is up (Wi-Fi step)

The loader flips the host from local wireless back to **infrastructure Wi-Fi** and
listens on **`:9026`**. At that point both consoles must be on the **same Wi-Fi
network** (90DNS recommended), and you use **Civ 7 – Remote JS Loader** on the tool
to find the host and send the JS payload.

Important : Make sure you followed proper method to setup 90DNS, if your console reach Nintendo's servers, it will blacklist Civ7 on your console and this entry point will be lost.

## If it doesn't work

- **No lobby found:** confirm the host is on the **lobby** screen (not the main
  menu), local wireless is on, and both consoles are close. Rescan.
- **Join fails / version error:** the Civ 7 build differs from the supported one.
- **LDN unavailable:** the tool is not in **Applet mode / over Civ7**.
- **Loader not reachable at `:9026`:** both consoles must be on the same real
  Wi-Fi; the LDN step is over.

## Next step

Injecting the loader is only the first half. Once the RemoteJSLoader is running
inside Civ 7, switch to the **Civ 7 - Remote JS Loader** tool to send scripts
over Wi-Fi - see the **Civ 7 - Remote JS Loader** guide.
