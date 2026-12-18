# Pinout: ESP32-C3 SuperMini

Firmware build: `supermini`. Settings page: **http://mailbox-c3.local** (or http://mailbox-c3/).

```powershell
pio run -e supermini -t upload
```

## Wiring

The SuperMini prints the GPIO number itself next to each pin.

| Part | Wire | Board pin |
|---|---|---|
| **Servo** | signal (orange / yellow) | **4** |
| | + (red) | **5V** |
| | − (brown / black) | **G** (GND) |
| **OLED 128x32** | SDA | **5** |
| | SCL | **6** |
| | VCC | **3.3** |
| | GND | **G** |
| **Button** | one leg | **7** |
| | other leg | **G** |
| **Capacitor 470 µF** | + (long leg) | **5V** |
| | − (striped side) | **G** |

## Board layout

Top view, USB-C at the top. Check the labels printed on your board: a few clones order the pins differently.

```
                     +----[USB-C]----+
 servo +, cap + --- 5V               5 --- OLED SDA
 servo -, OLED GND - G               6 --- OLED SCL
 OLED VCC ------- 3.3                7 --- button (other leg to G)
 servo signal ---- 4                 8
                   3                 9
                   2                10
                   1                20
                   0                21
                     +---------------+
```

## Notes

- **Weak antenna.** Many SuperMini boards have a badly tuned antenna that barely transmits at full power. The `supermini` build caps the power at 8.5 dBm (`WIFI_TX_POWER` in `platformio.ini`), so the hotspot is visible and it can join the router. Range is shorter than the XIAO boards with their external antenna, and joining sometimes takes two or three tries.
- **Servo on 5V, not 3.3.**
- **Unused on purpose:** 2, 8 and 9 decide how the chip boots (8 is also the blue LED, 9 the BOOT button). 20 and 21 are the serial port.
- **Buttons on the board:** **BOOT** and **RST**. If an upload can't find the board, hold BOOT, tap RST, release BOOT and upload again.
- **Wi-Fi:** 2.4 GHz only.
