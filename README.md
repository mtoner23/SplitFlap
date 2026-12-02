Michael's custom version of a split flap display. copied heavily and inspired by other great open source versions of this project. <insert here>, <here>, and <here>.

## Folders

- **firmware/** - ESP32 firmware (PlatformIO + ESP-IDF) that drives the displays and hosts a wifi web UI.
- **pcb/** - KiCad PCB design files (V1-i2c and V2-Spi revisions).

## Firmware setup

1. Open `firmware/` in VS Code with the PlatformIO extension (or use the `pio` CLI).
2. Copy `firmware/src/credentials.hpp.example` to `firmware/src/credentials.hpp` and fill in your wifi SSID/password:
   ```
   #define WIFI_SSID "your_network_name"
   #define WIFI_PASSWORD "your_password"
   ```
   `credentials.hpp` is gitignored and will never be committed.
3. Check `platformio.ini` for the correct `upload_port` (COM port) for your machine.
4. Build and upload: `pio run -t upload`

## PCB

Open the `.kicad_pro` files in `pcb/V1-i2c/` or `pcb/V2-Spi/` with KiCad.
