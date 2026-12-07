# Upgrade SW2 to 23.0.1

Update a stock Nintendo Switch 2 to firmware **23.0.1** completely offline, over
native LDN *Local Version Matching*. No sysmodules, no IPS patches, no Mario
Kart, and no Nintendo servers are involved. The Switch 1 running Seed7 serves
the firmware from its SD card.

## What you need

- Switch 1 running Seed7 (Atmosphere, hbmenu) and the Switch 2 you want to
  update.
- The **23.0.1 firmware folder** for the Switch 2: the `.cnmt` file, its
  `.cnmt.nca`, and every `.nca` the update references.
- `prod.keys` dumped from the **Switch 1** with Lockpick_RCM. Switch 1 HOS
  20.0.0+ needs Lockpick_RCM_PRO (classic Lockpick_RCM stops at HOS 19.0.0).

## SD card layout

Put everything in one folder on the Switch 1 microSD card:

```text
sdmc:/switch/Seed7/localupdate/
  firmwares/
    NX2_23_0_1/        your 23.0.1 folder (.cnmt + .cnmt.nca + .nca)
  prod.keys            your Switch 1 keys
  config.ini           optional
```

Any subfolder of `firmwares/` that contains a `.cnmt` file is detected; if
there are several you can pick between them. No keys or firmware files are
bundled with Seed7.

Optional `config.ini` overrides (defaults shown):

```ini
carrier_title_id=0x0100152000022000
carrier_version=0x40000
carrier_display_version=4.0.1
nickname=Seed7
#fw_dir=firmwares/NX2_23_0_1
variation_id=12
group_id=8
auto_start=0
```

## Steps

1. Launch Seed7 **from the Album** (Applet mode). LDN needs it. Launching over
   another title returns `0xc2cb`.
2. Open **Upgrade SW2 to 23.0.1** from the Tools row on the home screen.
   A requirements screen checks three things before anything else: **prod.keys**,
   the **Switch 2 firmware** (folder present and complete: a SystemUpdate `.cnmt`
   plus its meta/content NCAs), and that Seed7 runs in **Album (Applet) mode**.
   Red rows tell you exactly what is missing and where it goes.
3. Pick the firmware folder with **Up** / **Down**, then press **A** to verify
   it. Seed7 checks every SystemUpdate sub-meta and content NCA for presence,
   exact size and full SHA-256, then reads `prod.keys` to extract the HMAC key
   and the LCS passphrase in RAM. This can take a few minutes for a full
   firmware; the screen stays responsive.
4. When the check passes, press **A** to start the lobby. Seed7 opens the LDN
   access point and advertises the update. Wi-Fi and the web server pause while
   the lobby is live.
5. On the Switch 2, open **System Settings -> System -> System Update ->
   Via local users** and join this lobby. If your firmware layout uses the
   carrier game instead, highlight that game, press **+**, choose
   **Software Update -> Via local users**, then **Join**.
6. When the Switch 2 has joined (the screen says so), press **A** in Seed7 to
   send the update trigger. Or press **Y** to enable **Auto-start**, which
   sends it about 1.5 seconds after the console joins.
7. Watch the progress bar. Seed7 streams the NCAs over TCP 55556. Do not touch
   either console while it runs.
8. When the transfer finishes, the Switch 2 verifies the firmware and reboots
   to install 23.0.1. Keep it plugged in until it comes back up.

**X** re-verifies the firmware. **B** stops the lobby and returns home.

## Troubleshooting

- **`0xc2cb` / "Album mode required":** Seed7 was started over a game. Close it
  and relaunch from the Album. LAN-style title takeover cannot open the LDN
  network with qlaunch's identity.
- **`2211-0525` on the Switch 2:** the console already has 23.0.1 (and the same
  exFAT state). Nothing to install.
- **"Firmware check failed":** the log at the left names the missing or
  corrupt file. Re-copy the firmware folder; every `.nca` must match its CNMT
  size and SHA-256.
- **"prod.keys is missing or unusable":** make sure `prod.keys` is in
  `localupdate/` and comes from the Switch 1, not the Switch 2.
- **No lobby appears on the Switch 2:** confirm Seed7 says *Lobby live*, that
  the Switch 2 is close by, and that no other LDN session (Civ 7, local
  multiplayer) is running. Stop the lobby and start it again.
- **Web app unreachable while serving:** expected. The radio belongs to LDN
  until you stop the lobby; the web server comes back afterwards.

## Notes

- The Switch 2 stays completely stock: the update is the same local-wireless
  flow the system uses for a nearby console.
- Seed7 never writes to the Switch 2 itself; it only answers the console's
  firmware download requests.
- Log: `sdmc:/switch/Seed7/localupdate/sw2_upgrade.log`.
- Credit: the LDN Local Version Matching procedure and field testing come from
  **JmpCallPoo**'s guide,
  <https://gbatemp.net/threads/updating-a-switch-2-to-23-0-1-from-a-modded-switch-1.686892/>.
  The catalog, key extraction, LCS and nim servers are ported from
  nx2-local-updater.
