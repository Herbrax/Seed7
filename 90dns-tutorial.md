# Setting up 90DNS on the Switch 2 (without touching Nintendo's servers)

90DNS is a public DNS service that answers Nintendo's connectivity checks and
blocks the rest, so the console can be online for local/network tools **without
reaching Nintendo** (no updates, eShop, telemetry or online play). It is not a
ban guarantee, and you must not go back to a non‑90DNS network after doing
bannable things.

Public servers (from the official guide, <https://a.gitlab.io/90dns/>):

- Primary: `207.246.121.77`
- Secondary: `163.172.141.219`

> Do the DNS connectivity test on a PC/phone first (see the official guide's
> “Testing DNS connectivity”); some ISPs hijack DNS and 90DNS won't work.

---

## The “fake password first” method

The idea: save the Wi‑Fi network with a **wrong password** so the console never
connects and never leaks, then edit that saved network's DNS before you put the
real password in.

### 0. Safety before you start
- If **airplane mode is on** and a Wi‑Fi network is already saved: **power off
  your router or walk out of range** before you disable airplane mode. Otherwise
  the console can connect with normal DNS and leak.
- In **System Settings → Internet → Internet Settings**, **delete every network
  you are not using**. If you're using wired, fix its settings too.

### 1. Save the network with a fake password
1. Open **System Settings → Internet → Internet Settings**.
2. Select your Wi‑Fi SSID.
3. Enter a **wrong password of at least 8 characters** (e.g. `12345678`) and
   confirm. The console **saves the network** but fails to connect.
4. Do **not** let it connect/test yet.

### 2. Edit that saved network
1. Select the saved network → open its **settings/details**
   (“Change Settings”).
2. **DNS Settings → Manual**.
3. Set **Primary DNS** and **Secondary DNS** to the 90DNS addresses for your
   region (see above).
4. **Switch 2 only, essential:** **disable IPv6** (the toggle just above the DNS
   settings).
5. Scroll back up and **enter the correct Wi‑Fi password**.
6. **Save.**

---

## Notes and gotchas

- 90DNS blocks **Nintendo** servers: eShop, updates, online play and
  social features won't work. That is expected.
- Use a **trusted LAN**; local wireless (LDN) and LAN tools do not need 90DNS, but
  the console's Wi‑Fi connection does.
- Don't switch to a normal‑DNS network after doing bannable things — that can get
  you banned.
- The Switch 2 “ultranag” (“This feature is not available” for webkit features)
  can appear when the console is offline/behind 90DNS. It's expected and does not
  block the local network or the entry‑point games.
- If DNS doesn't resolve correctly, your ISP may hijack DNS; see the official
  guide's ISP‑hijacking notes or self‑host 90DNS.
