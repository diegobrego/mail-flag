# Pinout: Seeed Studio XIAO ESP32S3

Firmware build: `xiao_s3` (the default). Settings page: **http://mailbox-s3.local** (or http://mailbox-s3/).

```powershell
pio run -e xiao_s3 -t upload
```

## Wiring

| Part | Wire | Board pin | Chip pin |
|---|---|---|---|
| **Servo** | signal (orange / yellow) | **D3** | GPIO4 |
| | + (red) | **5V** | |
| | − (brown / black) | **GND** | |
| **OLED 128x32** | SDA | **D4** | GPIO5 |
| | SCL | **D5** | GPIO6 |
| | VCC | **3V3** | |
| | GND | **GND** | |
| **Button** | one leg | **D8** | GPIO7 |
| | other leg | **GND** | |
| **Capacitor 470 µF** | + (long leg) | **5V** | |
| | − (striped side) | **GND** | |

## Board layout

Top view, USB-C at the top:

```
                    +-----[USB-C]-----+
                 D0 |                 | 5V  ---- servo +, capacitor +
                 D1 |                 | GND ---- servo -, OLED GND, button, capacitor -
                 D2 |                 | 3V3 ---- OLED VCC
 servo signal -- D3 |                 | D10
 OLED SDA ------ D4 |                 | D9
 OLED SCL ------ D5 |                 | D8  ---- button (other leg to GND)
                 D6 |                 | D7
                    +-----------------+
```

## Notes

- **Clip the antenna on.** The board has no antenna of its own, only a small gold connector for the one in the box. Press it on until it clicks.
- **Servo on 5V, not 3V3.** The 5V pin carries the USB power.
- **Unused on purpose:** D2 (GPIO3) decides how the chip boots. D6 and D7 are the serial port.
- **Buttons on the board:** **B** is BOOT and **R** is RESET. If an upload can't find the board, hold B, tap R, release B and upload again.
- **Wi-Fi:** 2.4 GHz only. Full transmit power.
