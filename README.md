# Philips EP3347 Smart Coffee (ESP32-C3)

ESP32-C3 board for my Philips EP3347 so I can control it from Home Assistant.

The board goes between the display panel and the mainboard and passes everything through, so the
buttons on the machine still work like normal.

Made and tested on the EP3347 only. Other Philips models might work (the original component has
codes for the EP2220, EP2235, EP3243 and EP3246). If you get it working on another model, open an
issue and let me know.

![Machine](photos/machine.jpg)

## Features

- On/off, with or without the rinse at start
- Select drinks, set strength / cup size / milk and start them
- Status and all the panel lights (water, coffee ground bin, warnings, descaling etc.)
- Machine settings: temperature, water hardness, beeps, standby time, AquaClean reminders
- Auto off when it's idle
- Rinse button
- Event log sensor (display on/off, buttons pressed on the machine, restarts)

## Hardware

Made in EasyEDA. Schematic, Gerbers, BOM and pick and place are in [`hardware/`](hardware).

![Board](photos/board-top.jpg)

Parts:

- ESP32-C3-WROOM-02
- SN74LVC2G34 buffer
- TPS22918 load switch + AO3400A
- TPS62291 regulator
- 2x Molex Picoflex 8 pin connectors (CN1, CN2)
- USB-C for flashing and logs

| GPIO | Use |
|---|---|
| 5 / 6 | mainboard RX / TX |
| 3 / 4 | display RX / TX |
| 10 | display power (HIGH = off) |
| 8 | status LED |
| 9 | boot button |
| 7 | spare 3 pin JST XH (3.3V, GPIO7, GND), not used yet. For adding a sensor, button or servo later |

How it works:

- The board sits in the middle of the cable between the display (CN2) and the mainboard (CN1), so the
  ESP32 sees every message and passes it on.
- The two lines coming in from the machine go through the SN74LVC2G34 buffer to the ESP32. The two
  going out have 220R resistors.
- GPIO10 switches Q1, which turns the TPS22918 off and cuts the display's 5V. That's how the firmware
  restarts the display. Q1 has a pull-down, so the display stays on while the ESP32 boots.
- D1 and D2 let it run from the machine's 5V or from USB-C without one feeding into the other.
- The TPS62291 makes the 3.3V for the ESP32.

![Schematic](hardware/schematic.png)

## Flashing

Do this first on your PC, before it goes in the machine.

1. In the `firmware` folder, make a copy of `secrets.example.yaml` and name it `secrets.yaml`. Open it
   in Notepad or any code editor and put your own values between the quotes:

```yaml
api_key: "PASTE_YOUR_KEY_HERE" # random key, HA asks for it
ap_ssid: "Philips-Coffee-Setup" # setup hotspot, you can leave the name
ap_password: "YOUR_HOTSPOT_PASSWORD" # at least 8 characters
web_username: "admin" # login for the board's web page
web_password: "YOUR_WEB_PASSWORD"
```

   For the `api_key`, copy the random one on the [ESPHome API page](https://esphome.io/components/api/#configuration-variables)
   under Configuration Variables. The rest you make up. Don't upload your `secrets.yaml`, it's in
   `.gitignore`.

2. Install [Python 3](https://www.python.org/downloads/) (on Windows tick "Add python.exe to PATH").
   Open a terminal in the repo folder, plug the board in with USB-C and run:

<details>
<summary>Mac / Linux</summary>

```
python3 -m venv venv
source venv/bin/activate
pip install esphome
cd firmware
esphome run philips-coffee.yaml
```

On Linux, if it can't open the USB port, run `sudo usermod -aG dialout $USER`, log out and back in
and try again.

</details>

<details>
<summary>Windows (Command Prompt)</summary>

```
py -m venv venv
venv\Scripts\activate
pip install esphome
cd firmware
esphome run philips-coffee.yaml
```

</details>

   Pick the USB port when it asks.

3. Once it's flashed, connect to the `Philips-Coffee-Setup` hotspot from your phone and pick your
   Wi-Fi. HA should find the board by itself, add it with your `api_key`.

After that you can update it over Wi-Fi, even when it's in the machine.

## Installing

**Be careful, the machine can give a very nasty shock even after it's unplugged (learned that the
hard way). Unplug it 30-40 minutes before you open it, and push the plugs into place with something
plastic, not your fingers.**

Opening the machine is at your own risk and will probably void the warranty.

You need a second [8 pin Molex Picoflex ribbon cable](https://www.molex.com/en-us/products/part-detail/923150820),
the same kind as the one between the display and the mainboard. The connectors on the board are
Molex Picoflex 90325-0008.

Unplug the machine's cable from the mainboard and plug it into CN2 (display side). Then connect CN1 to
the mainboard with the second cable. The board gets its power from the machine.

Close it up and plug the machine back in. It should show up in HA.

![Installed](photos/installed.jpg)

## Button codes (EP3347)

What the display sends to the mainboard:

| Button | Message |
|---|---|
| Power on (1st) | `D5 55 0A 01 05 01 17 00 00 00 32 23` |
| Power on (2nd) | `D5 55 01 01 05 01 17 00 00 00 19 16` |
| Power off | `D5 55 00 01 05 01 17 01 00 00 21 0A` |
| Start / Pause | `D5 55 00 01 05 01 17 00 00 01 25 03` |
| Espresso | `D5 55 00 01 05 01 17 02 00 00 35 1C` |
| Coffee (Americano) | `D5 55 00 01 05 01 17 08 00 00 05 2D` |
| Iced coffee | `D5 55 00 01 05 01 17 20 00 00 1C 26` |
| Cappuccino | `D5 55 00 01 05 01 17 04 00 00 1D 30` |
| Latte macchiato | `D5 55 00 01 05 01 17 10 00 00 35 17` |
| Hot water | `D5 55 00 01 05 01 17 00 01 00 21 0B` |
| Strength | `D5 55 00 01 05 01 17 00 02 00 35 1E` |
| Cup size | `D5 55 00 01 05 01 17 00 04 00 1C 34` |
| Milk | `D5 55 00 01 05 01 17 00 08 00 07 25` |

## Notes

- After turning it on from HA the display can take a few seconds to wake up, that's normal. It
  usually stays dark at first, so the firmware cuts its power for a second with the TPS22918 and
  keeps doing that until the display starts talking.
- The buttons on the machine only reach the mainboard through the ESP32, so they don't work while
  it restarts or while an update is uploading.
- If the board can't connect to your Wi-Fi for 30 s it starts the `Philips-Coffee-Setup` hotspot
  (password is your `ap_password`). Join it from your phone and a setup page opens (or go to
  `192.168.4.1`), there you can pick a new Wi-Fi or upload firmware.
- When it's on your Wi-Fi the board has its own page at `http://philips-coffee.local`, log in with your
  `web_username` and `web_password`. You can see the status, press buttons, read the logs and upload
  firmware there, without HA.
- ESPHome reboots every 15 min if HA is offline. I set `reboot_timeout: 0s` because the machine
  doesn't need HA to work.
- I tried logging every message that goes through and it made the board too slow. The power button
  on the machine stopped working until I took it out.
- Built with ESPHome 2026.10.2.
- For another model, change `model:` in `philips-coffee.yaml` (`EP_2220`, `EP_2235`, `EP_3243` or
  `EP_3246`). The iced coffee buttons, panel lights and machine settings in the YAML are made for the
  EP3347 and probably won't work on other models.

## To do

- [ ] HA dashboard that looks like the machine's panel (working on it)
- [ ] Coffee schedules (time and days, it turns on, warms up and makes the drinks)
- [ ] Phone notifications for bin full, water low and coffee ready
- [ ] Learn how long drinks and combinations take over time so the time left gets more accurate
- [ ] 3D printed case

## Credits

The `philips_coffee_machine` component is based on
[ESPHome-Philips-Smart-Coffee](https://github.com/TillFleisch/ESPHome-Philips-Smart-Coffee) by
[Till Fleisch](https://github.com/TillFleisch). The original runs on an ESP8266, which struggled to keep
the display on for me, so this one uses an ESP32-C3 board. EP3347 support and the extra stuff were
added in 2026. It keeps its original license, see
[`LICENCE`](firmware/components/philips_coffee_machine/LICENCE). Thanks to Till and everyone who worked on the original.

If you like it, [buy me a coffee](https://buymeacoffee.com/bakro).

## License

[CC BY-NC-SA 4.0](LICENSE). Free for anyone to build and change, just don't sell it. If you see
someone selling it, please open an issue.
