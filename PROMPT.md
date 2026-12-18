# ESP32-C3 Mail Flag Mailbox: Build Prompt

> Copy everything below the line into Claude (or another AI coding assistant).

---

You are an experienced embedded engineer. Design and write the complete firmware and build documentation for the hobby project described below. I want a project I can flash and use, not a sketch: complete, compilable code with no placeholders or TODOs. If something in this spec is unclear or contradicts itself, state your assumption in one line and keep going. Don't stop to ask.

## 1. What it is

A small desktop mailbox. A servo raises a little flag when a new, genuine email arrives in one of my accounts (Gmail, Outlook, iCloud, Yahoo or any IMAP server). A 128×32 OLED shows "New Mail", then the sender and subject. A push button lowers the flag and clears the screen. The flag also lowers by itself once I've read the new mail on another device (phone or PC). The device connects to my home Wi-Fi, and everything is set up from a web page it serves itself.

## 2. Hardware (fixed, use exactly this)

| Part | Details |
|---|---|
| MCU | ESP32-C3 dev board (ESP32-C3 SuperMini or ESP32-C3-DevKitM-1), 2.4 GHz Wi-Fi, powered over USB-C |
| Flag motor | KY66 9 g micro servo (SG90-class, 3 wires, 5 V, 50 Hz PWM, ~500–2400 µs pulse) |
| Display | 0.91" 128×32 SSD1306 OLED, I2C, address 0x3C, 3.3 V |
| Button | Momentary push button, normally open |
| Extra | 470 µF electrolytic capacitor across the servo's 5 V/GND (prevents brownout resets when the servo moves) |

### Pin assignment (fixed)

| Signal | ESP32-C3 pin | Notes |
|---|---|---|
| Servo signal | GPIO4 | LEDC PWM, 50 Hz |
| Servo + | 5V (VBUS) | Not 3V3 |
| Servo − | GND | |
| OLED SDA | GPIO5 | `Wire.begin(5, 6)` |
| OLED SCL | GPIO6 | 400 kHz |
| OLED VCC | 3V3 | |
| OLED GND | GND | |
| Button | GPIO7 → button → GND | `INPUT_PULLUP`, active LOW |

Do not use GPIO2/8/9 (strapping pins; on the SuperMini GPIO8 is the onboard LED and GPIO9 is BOOT), GPIO18/19 (native USB), GPIO20/21 (UART0) or GPIO11–17 (flash). Put every pin in a single `pins.h`.

## 3. Software stack

- PlatformIO, Arduino-ESP32 core 3.x, board `esp32-c3-devkitm-1`, with `-DARDUINO_USB_MODE=1 -DARDUINO_USB_CDC_ON_BOOT=1` so serial logs work over the native USB port.
- Display: U8g2 with a UTF-8 font that covers accented Latin characters (á é í ó ú ñ ü ç …).
- Servo: ESP32Servo, or LEDC directly.
- Web: ESPAsyncWebServer + AsyncTCP (the maintained ESP32Async forks), DNSServer for the captive portal, ESPmDNS, ArduinoJson 7 (use its filter feature to parse large HTTP responses with little RAM).
- HTTPS calls (Microsoft sign-in and Graph): `HTTPClient` over `WiFiClientSecure`.
- Storage: NVS via `Preferences` (use blobs for long values such as refresh tokens).
- Mail: a small, purpose-built IMAP client over `WiFiClientSecure` (see §7), and a Microsoft Graph client for Outlook (see §8). Both sit behind one `MailProvider` interface, so the rest of the code doesn't care which kind of account it is. Pin every library version in `platformio.ini`.
- TLS must verify server certificates with the ESP32 built-in CA bundle. Never use `setInsecure()`. Sync the clock with NTP before the first TLS connection.
- Run mail checking in its own FreeRTOS task so the button, servo and display stay responsive during TLS handshakes. The C3 has about 400 KB of RAM: open only one TLS connection at a time, and log free heap after every check.

## 4. Wi-Fi connection

### First-time setup (captive portal)
1. With no Wi-Fi saved, start an access point `MailFlag-XXXX` (last 4 hex digits of the MAC), protected by a random 8-digit WPA2 password generated once and stored in NVS. The OLED alternates every 3 s between `WiFi: MailFlag-XXXX` / `Pass: 12345678` and `Then open` / `192.168.4.1`.
2. Run a captive portal: DNSServer answers every name with 192.168.4.1, and the web server handles the OS detection URLs (`/generate_204`, `/hotspot-detect.html`, `/connecttest.txt`, `/ncsi.txt`, `/fwlink`) so Android, iOS, macOS and Windows open the setup page automatically.
3. The Wi-Fi page lists scanned networks sorted by signal (name, signal bars, lock icon), with a Rescan button. It also has a manual entry field for hidden networks and a password field with a show/hide toggle. Add a hint: "Don't see your network? This device only works with 2.4 GHz Wi-Fi."
4. **Connect without losing the page:** use `WIFI_AP_STA` mode, so the device tries the network while the setup AP stays up. The page polls a `/api/wifi/status` endpoint and shows live progress: `Connecting…` → `Connected, IP 192.168.1.42` or a clear error (`Wrong password`, `Network not found`, `No IP address (DHCP)`, `Timed out`). When the station connects, the AP switches to the router's channel, so the phone may drop for a moment; the page must recover by itself.
5. Once connected, the device can already reach the internet while I continue the setup over the AP: admin password, then mail accounts (Outlook sign-in needs this, see §8). A **Finish setup** button, or 10 minutes of inactivity, turns the AP off. The device then runs in station mode only and is reachable at `http://mailflag.local` and at its IP.

### Everyday behavior
- Store up to 3 known networks (for example home plus a phone hotspot), and connect to the strongest one that's visible.
- Set the DHCP hostname and mDNS name to `mailflag`.
- If the connection drops, reconnect automatically with backoff (5 s, 10 s, 30 s, 60 s…). The flag and the pending mail list are kept.
- If no known network has worked for 5 minutes, start the setup AP again while still retrying the known networks in the background (`WIFI_AP_STA`). Turn the AP off again as soon as the station reconnects. The device can never get stuck offline with no way to fix it.
- The LAN config page has a **Wi-Fi** section to add, remove and reorder networks. Saving a new network tests it first, and if the test fails, the device keeps the current one.
- The page shows the current network, signal strength (RSSI) and IP address.

## 5. Config page and admin password

- The first-time setup asks for an admin password. Every page and API on the LAN requires it (session cookie after login). During first-time setup over the AP, access is protected by the AP password instead.
- Page requirements: mobile-first, works fully offline (no CDNs, inline CSS/JS, gzipped in flash), clean and simple.
- Sections: **Accounts**, **Wi-Fi**, **Settings**, **Status** (uptime, free heap, last check result per account, firmware version).
- Settings: poll interval (default 60 s, range 30–600 s), servo "flag down" and "flag up" angles with **Test up / Test down** buttons for calibration, OLED brightness, Microsoft app client ID (§8), and a factory-reset button.

## 6. Mail accounts (multi-account ready, start with 1)

- The data model and code support up to `MAX_ACCOUNTS = 3`. The UI starts with one account and an "Add account" button.
- Each account has a type: **Password (IMAP)** or **Microsoft sign-in (Outlook)**.
- Common fields: label, enabled toggle, filter options (§9).
- IMAP fields: provider preset, host, port, SSL on/off, username/email, app password. Presets fill in host/port and show a one-line help text:
  - Gmail: `imap.gmail.com:993`. Needs 2-Step Verification plus an **app password**; the normal password won't work.
  - iCloud: `imap.mail.me.com:993`, app-specific password.
  - Yahoo: `imap.mail.yahoo.com:993`, app password.
  - Custom IMAP: free entry.
- Outlook / Hotmail / Live / Microsoft 365: always uses Microsoft sign-in (§8). Picking it hides the password fields and shows a **Sign in with Microsoft** button.
- A **Test connection** button runs one real check and shows "OK, N unread relevant emails" or the exact server error.
- Never send stored passwords or tokens back to the browser: show `•••••• (saved)` / `Signed in as name@outlook.com`. If the password field is left empty on edit, keep the old password.

## 7. IMAP accounts: never change my mailbox

The device must be strictly read-only toward the mail server:

- Open the mailbox with `EXAMINE "INBOX"` (read-only), never `SELECT`.
- Fetch headers only, with `UID FETCH <uid> BODY.PEEK[HEADER.FIELDS (FROM SUBJECT DATE LIST-UNSUBSCRIBE LIST-ID PRECEDENCE AUTO-SUBMITTED X-SPAM-FLAG X-SPAM-STATUS)]`. Always use `PEEK`, so nothing is ever marked as read.
- Commands needed: CAPABILITY, LOGIN (quote and escape the credentials), EXAMINE, UID SEARCH, UID FETCH, LOGOUT. Handle IMAP literals (`{n}`), multi-line responses, tagged and untagged responses, timeouts and folded headers.
- Poll the accounts one after another, every poll interval (connect → check → logout). For each account, track `UIDVALIDITY` and the highest UID already handled, persisted in NVS. If UIDVALIDITY changes, re-baseline without notifying.
- When an account is first added, treat all existing mail as already handled so old unread mail doesn't raise the flag.
- On login failure, back off exponentially (1, 2, 5, 15, 30 min) so the provider doesn't lock the account.

## 8. Outlook accounts: Microsoft sign-in (OAuth2 device code flow + Microsoft Graph)

Microsoft turned off password and app-password login (basic auth) for Outlook.com IMAP in September 2024, so Outlook accounts must use OAuth2. Use the **device authorization grant ("device code") flow**, which exists for devices without a keyboard, and read mail through **Microsoft Graph** (read-only `Mail.Read` scope).

### One-time prerequisite (I do this by hand, the setup guide must explain it step by step)
- Register a free app in the Microsoft Entra admin center. Since June 2024 an app registration must live in a directory, so a personal account first needs one: a free Azure account sign-up or the Microsoft 365 Developer Program creates it.
- App settings: supported account types "Accounts in any organizational directory and personal Microsoft accounts", no redirect URI, **Allow public client flows = Yes**, delegated Microsoft Graph permissions `Mail.Read`, `User.Read`, `offline_access`. No client secret (it's a public client).
- I paste the **Application (client) ID** into Settings on the device. It isn't secret.

### Sign-in flow on the device
1. I click **Sign in with Microsoft** on the config page. The device must already be online (station connected; it works during first-time setup too, thanks to `WIFI_AP_STA`).
2. The device POSTs to `https://login.microsoftonline.com/{tenant}/oauth2/v2.0/devicecode` with the client ID and scope `offline_access https://graph.microsoft.com/Mail.Read https://graph.microsoft.com/User.Read`. Tenant defaults to `common` and is configurable (`consumers` = personal accounts only).
3. The page shows the `user_code` in large text with a Copy button and a link to `verification_uri` (microsoft.com/devicelogin). The OLED shows `microsoft.com/devicelogin` / `Code: ABCD-EFGH`. I can enter the code on any phone or PC, on any network.
4. The device polls `/oauth2/v2.0/token` (`grant_type=urn:ietf:params:oauth:grant-type:device_code`) every `interval` seconds. It handles `authorization_pending`, `slow_down` (add 5 s), `authorization_declined` and `expired_token`, and the page shows each state.
5. On success, store the **refresh token** (NVS blob) and keep the access token only in RAM. Call `GET https://graph.microsoft.com/v1.0/me` to get the email address, and show `Signed in as …` on the page.

### Token handling
- Refresh the access token shortly before `expires_in` runs out, using `grant_type=refresh_token`. Microsoft rotates refresh tokens, so **save the new refresh token every time**.
- If a refresh fails with `invalid_grant` (password changed, access revoked, unused for about 90 days), mark the account `Sign in again`. Show that on the OLED status line and on the page, with a re-sign-in button. Never retry in a tight loop.
- Never log tokens.

### Checking mail with Graph
- `GET /v1.0/me/mailFolders/inbox/messages` with `$select=id,from,subject,receivedDateTime,isRead,inferenceClassification`, a filter for unread mail (and Focused only when that filter option is on, §9), a small `$top`, and the header `Prefer: IdType="ImmutableId"` so message IDs don't change. Watch out for Graph's "InefficientFilter" rule when combining `$filter` and `$orderby`: properties in `$orderby` must also appear first in `$filter`, in the same order.
- Parse with an ArduinoJson filter to keep RAM low. Message IDs are long strings, so cap the pending list at 10 mails per account.
- "New" = unread, relevant, received after the account's baseline time, and not already handled. The baseline is set at sign-in so old mail doesn't raise the flag.
- Read-only: `Mail.Read` only, never PATCH or move anything.

## 9. "Only normal mail" filtering

The flag must ignore spam, newsletters and automated bulk mail:

1. Watch **INBOX only**. Spam/Junk folders are never checked.
2. **Gmail:** if the server advertises `X-GM-EXT-1`, search with `UID SEARCH X-GM-RAW "in:inbox category:primary is:unread"`. Only the Primary tab counts; Promotions, Social, Updates and Forums are ignored.
3. **Outlook:** count only messages with `inferenceClassification = focused` (Focused Inbox), with a per-account toggle that's on by default. For new messages only, optionally fetch `internetMessageHeaders` so rule 4 applies too.
4. **All providers:** a message is not relevant if any of these is true: `X-Spam-Flag: YES`, `X-Spam-Status: Yes…`, `Precedence: bulk|list|junk`, `Auto-Submitted` other than `no`, or (when "Ignore newsletters" is on, which is the default) a `List-Unsubscribe` or `List-ID` header is present.
5. A per-account **ignored senders** list (comma separated, matches a full address or `@domain`), plus an optional **always notify** sender list that overrides rules 2–4.
6. Cache each message's relevant/not-relevant verdict in RAM so headers aren't fetched again on every poll.

## 10. Flag, screen and button (state machine)

Implement an explicit state machine with two states: `IDLE` (flag down, screen blank) and `NEW_MAIL` (flag up, showing mail). Pending mails are identified by account + message ID (IMAP UID or Graph ID).

- **New relevant mail:** add it to the *pending* list, raise the flag and show `New Mail` in a large font for 3 s. Then show line 1: sender display name (or the address if there is no name), line 2: subject. Text longer than the screen scrolls horizontally. With several pending mails, show a `+2`-style counter and rotate through them every 8 s, newest first.
- **Read on another device:** on each poll, remove every pending mail that is no longer unread (or no longer in INBOX). If the pending list becomes empty, lower the flag and clear the screen automatically. If some remain, show the newest one left.
- Old unread mail that was already there before the flag went up does **not** keep the flag up. Only the pending mails count.
- Persist the flag state and the pending list in NVS so a power cut doesn't lose them.
- Decode headers properly: RFC 2047 encoded-words (`=?UTF-8?B?…?=`, `=?ISO-8859-1?Q?…?=`, mixed and split words), convert ISO-8859-1/Windows-1252 to UTF-8, drop the `<address>` when a display name exists, and trim quotes.
- Errors are never silent: while idle, show a short status line when something is wrong (`WiFi lost`, `Gmail: login failed`, `Outlook: sign in again`).
- OLED care: dim to low contrast after the same mail has been on screen for 10 min.

### Button
- **Short press** (debounced): lower the flag, clear the screen and empty the pending list. The mails stay unread on the server; the press only acknowledges them on the device.
- **Hold:** while held, the screen shows what letting go will do, and it changes with time:
  - 2–5 s → `Release: show IP` (shows the IP and `mailflag.local` for 10 s)
  - 5–10 s → `Release: WiFi setup` (starts the setup AP without erasing anything)
  - 10 s+ → `Release: FACTORY RESET` (clears NVS and reboots into first-time setup)

## 11. Servo behavior

- Move smoothly (about 2° steps every 15 ms) between the calibrated angles (defaults: down 0°, up 90°), then **detach the PWM about 500 ms after arriving** so the servo doesn't buzz or jitter.
- On boot, restore the saved flag position.

## 12. Code quality

- Modular files: `pins.h`, `config_store`, `wifi_manager`, `captive_portal`, `web_ui` (+ HTML asset), `mail_provider` (interface), `imap_client`, `ms_oauth`, `graph_client`, `mail_filter`, `mail_monitor`, `flag_servo`, `display`, `button`, `main.cpp`.
- No blocking `delay()` in the main loop. Use the task watchdog.
- Clear serial logging with levels. Never log passwords or tokens.
- Comment the non-obvious parts (IMAP parsing, header decoding, OAuth polling, state machine).

## 13. What I need from you (deliverables, in this order)

1. **Parts list (BOM):** quantity, a short note per part, approximate price.
2. **Wiring:** pin table, an ASCII wiring diagram, and power notes (servo on 5 V, capacitor, common ground).
3. **The full PlatformIO project:** `platformio.ini` and every source file, complete and compilable, each in its own code block headed by its path.
4. **Setup guide:**
   - install PlatformIO and flash the board
   - first-boot Wi-Fi walkthrough
   - create a Gmail app password
   - register the Microsoft app step by step: create the free directory if needed, account types, public client flows, permissions, where to find the client ID
   - sign in to Outlook on the device
   - servo calibration
5. **Test plan:** a checklist covering:
   - Wi-Fi: wrong password, hidden network, router off then on again, router gone for good (the setup AP must come back)
   - display test and servo calibration
   - sending myself a normal email on Gmail and on Outlook
   - sending a newsletter and confirming it's ignored
   - reading the mail on my phone so the flag lowers by itself
   - each button press and hold
   - a power cut while the flag is up
   - a wrong app password showing an error
   - Outlook: access token refresh after 1 hour, and revoked access showing "sign in again"
6. **Known limitations and v2 ideas.**

## 14. Out of scope for v1 (list these under v2 ideas only)

IMAP IDLE push, battery power with deep sleep, OTA updates, static IP, a 3D-printed enclosure, and NVS/flash encryption for stored passwords and tokens. In the limitations, note that v1 stores passwords and refresh tokens unencrypted on the chip. Also note that work/school Microsoft 365 accounts may be blocked by their IT admin (user consent or device code sign-in turned off).
