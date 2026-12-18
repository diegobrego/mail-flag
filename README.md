# Mail Flag

A little mailbox whose flag goes up when real email arrives. An ESP32 board checks your inbox every minute. When a new mail comes in, a servo raises the flag and a 128x32 screen shows **New Mail**, followed by the sender and the subject. Press the button, or read the mail on your phone, and the flag goes back down.

- Works with **Gmail, iCloud, Yahoo, any IMAP server, and Outlook / Hotmail / Microsoft 365** (through Microsoft sign-in).
- **Ignores spam, promotions and newsletters.** Gmail counts only the Primary tab and Outlook only the Focused Inbox. Bulk mail and mailing lists are skipped.
- **Never changes your mailbox.** It opens your inbox read-only, so nothing is marked as read, moved or deleted.
- **Everything is set up from your phone**, through a web page the device serves itself. No app or cloud service is involved.

---

## 1. Parts

| Part | Notes |
|---|---|
| ESP32 board | **Seeed Studio XIAO ESP32S3** (default) or **XIAO ESP32C3**, with the antenna that comes with it. An **ESP32-C3 SuperMini** or **ESP32-C3-DevKitM-1** works too. |
| KY66 / SG90 micro servo | Any 9 g, 3-wire, 5 V hobby servo. |
| 0.91" OLED, 128x32, SSD1306, **I2C** | The 4-pin kind (GND, VCC, SCL, SDA). |
| Push button | Any small momentary button (6x6 mm tactile is fine). |
| 470 µF electrolytic capacitor, 10 V or more | Across the servo's power. It stops servo moves from resetting the board. |
| USB-C cable + 5 V USB charger | 1 A or more. A laptop port works for testing. |
| Wires, small perfboard, mailbox | |

No resistors are needed: the button uses the chip's internal pull-up.

## 2. Wiring

Every board uses the same chip pins (GPIO4 to 7); only the labels printed on the board differ. Each board also has its own pinout sheet with a layout drawing:
- [XIAO ESP32S3](docs/pinout-xiao-esp32s3.md) (build `xiao_s3`)
- [ESP32-C3 SuperMini](docs/pinout-esp32c3-supermini.md) (build `supermini`)

| Part | Wire | GPIO | XIAO ESP32S3 | XIAO ESP32C3 | SuperMini / DevKitM |
|---|---|---|---|---|---|
| **Servo** | signal (orange / yellow) | 4 | **D3** | **D2** | **4** |
| | + (red) | | **5V** | **5V** | **5V** |
| | − (brown / black) | | **GND** | **GND** | **GND** |
| **OLED** | SDA | 5 | **D4** | **D3** | **5** |
| | SCL | 6 | **D5** | **D4** | **6** |
| | VCC | | **3V3** | **3V3** | **3V3** |
| | GND | | **GND** | **GND** | **GND** |
| **Button** | one leg | 7 | **D8** | **D5** | **7** |
| | other leg | | **GND** | **GND** | **GND** |
| **Capacitor** | + (long leg) | | **5V** (at the servo) | **5V** | **5V** |
| | − (striped side) | | **GND** | **GND** | **GND** |

```
                XIAO ESP32S3, top view, USB-C at the top
                    +-----[USB-C]-----+
                 D0 |                 | 5V  ---- servo +, capacitor +
                 D1 |                 | GND ---- servo -, OLED GND, button, capacitor -
                 D2 |                 | 3V3 ---- OLED VCC
 servo signal -- D3 |                 | D10
 OLED SDA ------ D4 |                 | D9
 OLED SCL ------ D5 |                 | D8  ---- button (other leg to GND)
                 D6 |                 | D7
                    +-----------------+
            470 µF capacitor between 5V and GND, close to the servo
```

Things to watch:
- **XIAO boards: clip the antenna on.** They have no antenna on the board, only a small gold connector for the one in the box. Without it, Wi-Fi barely reaches across the room.
- **The servo goes on 5V, not 3V3.** 3V3 can't supply enough current, and the board will keep rebooting.
- **Check the OLED's pin order.** Some modules are labeled VCC-GND-SCL-SDA, others GND-VCC-SCL-SDA.
- **Check the servo's wire colors** on the seller's listing. Red is almost always +.
- **Pins I avoided on purpose:**
  - ESP32-C3: GPIO2, 8 and 9 decide how the chip boots (GPIO8 is also the SuperMini's LED). GPIO18 and 19 are the USB port, GPIO20 and 21 the serial port, and GPIO11–17 connect to the flash chip.
  - ESP32-S3: GPIO0, 3, 45 and 46 decide how the chip boots. GPIO19 and 20 are the USB port.
- To use other pins, change [include/pins.h](include/pins.h).

## 3. Flashing the firmware

### The easy way: from your browser

Open **https://diegobrego.github.io/mail-flag/** in Chrome or Edge on a computer, plug in the board, pick it and click **Install**. Nothing to install. The page is rebuilt from this repository on every push (see `tools/build_installer.py` and `.github/workflows/installer.yml`).

### Building it yourself

You need **VS Code** with the **PlatformIO** extension.

1. Open this folder in VS Code (File → Open Folder).
2. In the PlatformIO toolbar at the bottom, pick the environment for your board:
   - `env:xiao_s3` for the XIAO ESP32S3 (this is the default).
   - `env:xiao_c3` for the XIAO ESP32C3.
   - `env:supermini` for the ESP32-C3 SuperMini.
   - `env:devkitm` for the ESP32-C3-DevKitM-1.
3. Plug in the board and click **Upload** (→). The first build downloads the libraries, which takes a few minutes.
4. Click **Serial Monitor** (plug icon) to watch the logs at 115200 baud.

From a terminal, the same steps are:

```powershell
pio run -e xiao_s3 -t upload
```

```powershell
pio device monitor
```

**If the upload can't find the board:** hold **BOOT** (on the XIAO: the **B** button), tap **RESET** (**R**), release BOOT, then upload again. After the first flash this is usually no longer needed.

## 4. First-time setup

Setup happens in two steps, on two pages:
- **The setup hotspot only connects Mail Flag to your home Wi-Fi.**
- **Everything else is on a settings page on your home Wi-Fi:** mail accounts, the flag and backup networks. It's at **http://mailbox-s3.local** (each board type has its own name, see [Good to know](#9-good-to-know)), and it's protected by a password.

**Step 1: connect it to your Wi-Fi**

1. **Power it on.** The screen alternates between `WiFi: MailFlag-XXXX` / `Pass: 12345678` and `Then open` / `192.168.4.1`. The password is random and differs per device.
   **No screen connected yet?** Keep the board on the PC's USB and open the **Serial Monitor** (115200 baud). The hotspot name and password are printed every 10 seconds, and pressing Enter in the monitor prints them again. See "Setting it up before wiring" below.
2. **On your phone, join that Wi-Fi network** with the password from the screen. A "Sign in to network" page should pop up. If it doesn't, open **http://192.168.4.1** in a browser.
3. **Tap your home network**, enter its password and tap **Connect**. Your phone may briefly lose the hotspot while Mail Flag connects; the page waits and then shows the result. *Only 2.4 GHz networks work.*
4. **The page shows Mail Flag's address, `http://mailbox-s3.local`** (or the name for your board), plus the IP address as a backup. The hotspot switches itself off a minute later.

**Step 2: set it up on your home Wi-Fi**

5. **Switch your phone back to your home Wi-Fi** and open **http://mailbox-s3.local** (SuperMini: http://mailbox-c3.local). If your phone can't find it (some Android phones don't support `.local` names), try **http://mailbox-s3/**, which most home routers answer, or the IP address.
6. **Create a password for the settings page.** You'll use it to log in from any phone or PC at home.
7. **Status tab → Add mail account** (see section 5 for each provider). Use **Test connection** to check it.

Done. To find the address again later, hold the button 2 s and the screen shows it. It's also printed on the serial monitor and listed in your router's device list as "mailbox".

### Setting it up before wiring

You can flash the bare board and do the whole setup before connecting the servo, screen or button:
- **Without a screen**, the setup details go to the USB serial monitor:

  ```
  ==== Setup hotspot ====
    Wi-Fi network: MailFlag-1A2B
    Password:      12345678
    Then open:     http://192.168.4.1
  ```

  Once the device is on your Wi-Fi, the monitor also prints the settings page address. The web page shows everything the screen would: new mail, errors and the Microsoft sign-in code.
- **Without the servo or button**, nothing changes. The flag position and button actions just have no effect yet, and the web page's **Lower the flag** button works instead.
- **Connect the parts later with the board unplugged.** The screen is detected automatically, even when it's connected after start-up. The web page's Status tab shows `Screen: connected` or `not found`, which is a quick way to check the wiring.

You can save up to **3 Wi-Fi networks**: add backup networks on the settings page's Wi-Fi tab. The device picks the strongest one in range. If Wi-Fi is down for 5 minutes, it opens the setup hotspot again so you can choose another network, and it keeps retrying your network in the background. To move it to a new Wi-Fi yourself, hold the button 5 s for the hotspot.

## 5. Mail accounts

### Gmail

Gmail needs an **app password**. Your normal password won't work.

1. Turn on **2-Step Verification** for your Google account.
2. Go to **myaccount.google.com/apppasswords**, create a password called "Mail Flag", and copy the 16 letters.
3. On the device page, choose **Gmail**, enter your Gmail address and paste the app password. Spaces don't matter.

**Only the Primary tab** is on by default, so Promotions, Social, Updates and Forums never raise the flag.

### iCloud and Yahoo

These also need an app-specific password:
- **iCloud:** account.apple.com → Sign-In and Security → App-Specific Passwords. Use your full @icloud.com address.
- **Yahoo:** Account Security → Generate app password.

### Other providers (IMAP)

Choose **Other (IMAP)** and enter the server, which is usually port 993 with SSL. Use an app password if your provider offers one.

### Outlook / Hotmail / Microsoft 365

Microsoft no longer lets devices log in with a password. Instead, you sign in once on Microsoft's own page, and the device keeps a sign-in token (never your password). To get there, you register a free "app" with Microsoft once; it takes about 10 minutes.

**A. Register the app** (one time only):

1. Open **entra.microsoft.com** and sign in.
   - **Personal account (outlook.com / hotmail.com):** Microsoft requires app registrations to live in a "directory". If the portal says you don't have one, create one by signing up for a free Azure account at **azure.microsoft.com/free**. Azure may ask for a card to verify your identity; registering an app costs nothing.
   - **Work or school account:** your IT admin may need to do these steps, or approve the app.
2. Go to **App registrations → New registration**.
   - Name: `Mail Flag`
   - Supported account types: **Accounts in any organizational directory and personal Microsoft accounts**
   - Redirect URI: leave empty.
   - Click **Register**.
3. Copy the **Application (client) ID** from the overview page.
4. **Authentication** → set **Allow public client flows** to **Yes**, then **Save**.
5. **API permissions → Add a permission → Microsoft Graph → Delegated permissions.** Add **Mail.Read**, **User.Read** and **offline_access**.

**B. Sign in from the device:**

1. Accounts tab → Add account → **Outlook**. Paste the client ID. Keep account type **common** unless you know you need another.
2. Tap **Save and sign in with Microsoft**. A code appears on the page and on the device's screen.
3. On any phone or PC, open **microsoft.com/devicelogin**, type the code, sign in and accept the permissions.
4. Within a few seconds the page shows "Signed in as you@outlook.com".

**Only the Focused Inbox** is on by default, so mail sorted into "Other" never raises the flag. If you've turned Focused Inbox off in Outlook, untick that option.

If the screen ever shows `Sign in again`, repeat step B. Microsoft cancels the device's token when you change your password or remove the app's access.

### Filters for every account

- **Ignore newsletters and mailing lists:** skips mail with an unsubscribe link or a mailing-list header. Untick it if you want those too.
- **Never raise the flag for:** a comma-separated list of addresses or domains, like `boss@work.com, @facebookmail.com, linkedin.com`.
- **Always raise the flag for:** same format. These senders beat every other filter, including Gmail's Primary-only and Outlook's Focused-only.
- **Always skipped:** mail in the spam folder (only the inbox is watched), mail the server marked as spam, bulk mail and automatic replies.

## 6. Using it

### The button

| Action | What happens |
|---|---|
| **Short press** | Flag down, screen off. Your mail stays unread on your phone and PC. |
| **Hold 2 s** | Shows the device's address (for example mailbox-s3.local and its IP) for 10 s. |
| **Hold 5 s** | Opens the setup hotspot, to move the device to a new Wi-Fi or clear a forgotten settings password. |
| **Hold 10 s** | **Factory reset**: erases Wi-Fi, accounts and settings. |

While you hold the button, the screen tells you what letting go will do. Release it earlier to cancel.

### When the flag goes down by itself

The flag remembers which mails raised it. Once you've **read all of them** (on your phone, PC or webmail), it goes down within a minute. Older unread mail that was already in your inbox before setup doesn't keep it up. Moving or deleting a mail counts as read.

### What the screen shows

At power-on a short animation plays (about 4 s): a letter flies in, wiggles, then slides aside and uncovers the name **Mailbox**. New mail plays the same animation, uncovering **New Mail**. Otherwise the screen says what's going on. When there's more to say, it rotates through up to three pages. `preview/screens.png` shows every screen, and `preview/splash.gif` and `preview/newmail.gif` show the animations.

| Screen | Meaning |
|---|---|
| `WiFi: MailFlag-XXXX` / `Pass: ...`, then `Then open` / `192.168.4.1`, then `Config missing` / `Home WiFi (SSID)` | First setup: join the hotspot with that password and choose your home Wi-Fi. |
| `Connecting WiFi` / your network | Joining your Wi-Fi. |
| `mailbox-s3.local` / its IP (5 s) | Just connected. Holding the button 2 s shows this again. |
| `Config missing` / `No mail account`, then `Set up at` / `mailbox-s3.local`, then `or open` / the IP | Online, but no mail account yet. |
| `Checking mail...`, then `All set!` / `Watching 1 inbox` (5 s) | The accounts are being checked; then everything works. |
| *(dark)* | Nothing new, everything OK. |
| The letter flies in, wiggles and uncovers `New Mail` (4 s), then sender / subject | New mail. Long text scrolls. With several mails, it rotates every 8 s and shows `+N`. After 10 minutes it dims. |
| `microsoft.com/devicelogin` / `Code: ...` | Waiting for you to finish the Microsoft sign-in. |
| An account name plus an error, then `Fix it at` / `mailbox-s3.local` | That account can't be checked, for example a wrong password or `Sign in again`. The details are on the Status tab of the web page. |
| `WiFi lost:` / your network, then `Retrying...` / `Hotspot in N min` | Can't reach your Wi-Fi. After 5 minutes the setup hotspot turns on too, and the screen shows how to join it. |

To regenerate the previews with a board on USB, send `splash`, `newmail` or `screens` in the serial monitor: the board prints every frame as hex.

### Calibrating the flag

Settings tab → **Flag servo**. Enter an angle for "down" and for "up", tap **Test** to see each one, then tap **Save settings**. The defaults are 0° (down) and 90° (up). The servo moves slowly and switches off once it gets there, so it doesn't buzz.

## 7. Test plan

Run these once after building it:

1. **Power-on:** the screen shows the hotspot name and password, and the flag goes to the down position.
2. **Wi-Fi:** connect through the hotspot page. Try a wrong password first: the page should say the password is wrong. Then use the right one. The page shows the new address, and the hotspot disappears a minute later.
3. **Settings page:** on your home Wi-Fi, open the address. It asks you to create a password. Open it from a second phone or PC: that one must ask you to log in.
4. **Account:** add it and tap **Test connection**. It should say "Login OK" with the number of unread mails. The flag must stay down even if your inbox already has unread mail.
5. **New mail:** send yourself a mail from another account. Within about a minute, the flag goes up and the screen shows New Mail, then the sender and subject.
6. **Button:** a short press lowers the flag and clears the screen. The mail is still unread on your phone.
7. **Read on phone:** send another mail, wait for the flag, then open the mail on your phone. Within a minute the flag goes down.
8. **Filters:**
   - Gmail: a mail that lands in Promotions must not raise the flag.
   - A newsletter (any mail with an unsubscribe link) must not raise it.
   - Add a sender to "Never raise the flag for" and check that it's ignored.
9. **Wi-Fi loss:** switch off your router. The screen shows `WiFi lost`, and after 5 minutes the hotspot appears. Switch the router back on: the device reconnects by itself.
10. **Power cut:** unplug while the flag is up. When plugged back in, the flag comes back up with the same mail.
11. **Outlook** (if used): sign in, send a mail to the Outlook address, and repeat steps 5–7.

## 8. Troubleshooting

| Problem | Fix |
|---|---|
| Board keeps rebooting when the flag moves | Power the servo from **5V**, add the 470 µF capacitor, and use a 1 A charger. |
| Weak Wi-Fi on a XIAO board | Clip the antenna onto the board's gold connector. The serial command `radio` prints the power, the router's signal and the channel. |
| Screen stays black | Check SDA→GPIO5 and SCL→GPIO6 (XIAO ESP32S3: D4 and D5), and VCC on 3V3. The OLED must be the I2C kind (4 pins). The web page's Status tab says whether the device can see it. |
| Serial log says `drawing fails` or `stopped responding` | A loose SDA/SCL wire. The device stops using the screen and tries again every 15 s, so it keeps working meanwhile. Connect or disconnect the screen only with the power off. |
| No screen, and the hotspot password is unknown | Open the serial monitor at 115200 baud and press Enter. |
| Home network not in the list | It's probably 5 GHz only. Enable 2.4 GHz on the router or add a 2.4 GHz network. |
| Hotspot not visible, or it can't join the router (SuperMini) | Many SuperMini boards have a badly tuned antenna that barely transmits at full power. The `supermini` build caps the power at 8.5 dBm (`WIFI_TX_POWER` in `platformio.ini`), which fixes most of them. If a board still fails, try `WIFI_POWER_5dBm` or another board. |
| Gmail: "Login failed" | Use an app password, not your normal password. If you just created it, wait a minute. |
| Microsoft: "public client flows" error | App registration → Authentication → Allow public client flows = **Yes**. |
| Microsoft: "app not found" / wrong account type | Check the client ID. The app must allow "personal Microsoft accounts" when you use outlook.com / hotmail.com. |
| Microsoft: "needs admin approval" | Work or school account: ask your IT admin to approve the app. |
| Flag goes up for something it shouldn't | Add the sender to "Never raise the flag for". The serial log shows why each mail was accepted or skipped. |
| Can't find the settings page | Your phone must be on your home Wi-Fi, not on the MailFlag hotspot. If http://mailbox-s3.local (or your board's name) doesn't open (some Android phones), try http://mailbox-s3/ or the IP address. Hold the button 2 s to see the IP, or look for "mailbox" in your router's device list. |
| Forgot the settings password | Hold the button 5 s, join the MailFlag hotspot and tap **Forgot the settings password?**. The next visit to the settings page asks for a new one. Accounts and Wi-Fi are kept. |

## 9. Good to know

- **Passwords and tokens are stored on the device unencrypted.** Someone with the device and a USB cable could read them. That's why app passwords are used: you can revoke them anytime from your account page without changing your real password. The device never sends stored passwords back to the browser.
- **The settings page uses plain HTTP** on your home network and is protected by its password. Until that password is created, whoever opens the page first on your home Wi-Fi creates it, so do that right after connecting.
- **The setup hotspot can only change the Wi-Fi** and clear the settings password. Its own password is only shown on the device's screen (or the USB serial monitor), so it needs someone with the device in reach.
- **Mail is checked every 60 seconds** by default (Settings tab, 30–600 s), so expect up to a minute's delay.
- **The device keeps at most 10 pending mails per account**, the newest ones.
- **Up to 3 accounts** and 3 Wi-Fi networks.
- **Each board type has its own network name**, so several can run on one Wi-Fi:

  | Board | Build | Settings page |
  |---|---|---|
  | XIAO ESP32S3 | `xiao_s3` | http://mailbox-s3.local |
  | XIAO ESP32C3 | `xiao_c3` | http://mailbox-xc3.local |
  | ESP32-C3 SuperMini | `supermini` | http://mailbox-c3.local |
  | ESP32-C3-DevKitM-1 | `devkitm` | http://mailbox-devkit.local |

  The names are set with `DEVICE_HOSTNAME` in `platformio.ini`. Two boards of the same type need different names: change one before flashing it.

## 10. Project layout

```
platformio.ini        build settings, libraries, one environment per board
partitions.csv        4 MB flash layout (two app slots for future OTA updates)
include/pins.h        all pin numbers
src/main.cpp          start-up and main loop
src/config.*          saved settings, accounts, tokens (ESP32 Preferences)
src/app_state.*       the pending-mail list that keeps the flag up
src/wifi_manager.*    Wi-Fi, setup hotspot, captive portal, mDNS, clock
src/web_ui.*          the settings web server and its JSON API
src/web_page.h        the hotspot's Wi-Fi page and the home-network settings page (all inline)
src/mail_monitor.*    background task that checks every account
src/imap_client.*     minimal read-only IMAP client (EXAMINE + BODY.PEEK)
src/ms_oauth.*        Microsoft device-code sign-in and token refresh
src/graph_client.*    Microsoft Graph mail queries for Outlook
src/mail_filter.*     header decoding and spam / newsletter rules
src/ui.*              what the flag and the screen show, button actions
src/display.*         OLED driver, scrolling text
src/flag_servo.*      smooth servo movement
src/button.*          button debounce and hold timing
docs/                 one pinout sheet per board
installer/index.html  the browser installer page (GitHub Pages)
tools/build_installer.py  builds every board and bundles the installer site
.github/workflows/    builds and publishes the installer on every push
```

The firmware builds on the official PlatformIO ESP32 platform (Arduino core 2.0.17). The code is also written to compile on Arduino core 3.x (the community "pioarduino" platform). On Windows, though, the first install of that platform updates PlatformIO's own Python environment while PlatformIO is running, and it can break it. If you try it, do it with VS Code closed, from a terminal.

## License

Mail Flag is released under the [MIT License](LICENSE). The firmware images on the installer page also contain these libraries, each under its own license: [Arduino-ESP32](https://github.com/espressif/arduino-esp32) (LGPL-2.1), [ESPAsyncWebServer and AsyncTCP](https://github.com/ESP32Async) (LGPL-3.0), [U8g2](https://github.com/olikraus/u8g2) (BSD-2-Clause) and [ArduinoJson](https://github.com/bblanchon/ArduinoJson) (MIT). Everything needed to rebuild them is in this repository.
