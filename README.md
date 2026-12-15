# Philips EP3347 Smart Coffee (ESP32-C3)

ESP32-C3 board for my Philips EP3347 so I can control it from Home Assistant.

The board goes between the display panel and the mainboard and passes everything through, so the
buttons on the machine still work like normal.

Made and tested on the EP3347 only. Other Philips models might work (the original component has
codes for the EP2220, EP2235, EP3243 and EP3246). If you get it working on another model, open an
issue and let me know.

![Board](photos/board-top.jpg)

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

Parts:

- ESP32-C3-WROOM-02
- SN74LVC2G34 buffer for the two lines coming from the machine
- TPS22918 + AO3400A to switch the display's 5V (so the ESP can restart the display)
- TPS62291 for 3.3V
- 2x 8 pin connectors, CN1 for the mainboard and CN2 for the display
- USB-C for flashing and logs

| GPIO | Use |
|---|---|
| 5 / 6 | mainboard RX / TX |
| 3 / 4 | display RX / TX |
| 10 | display power (HIGH = off) |
| 8 | status LED |
| 9 | boot button |
| 7 | spare 3 pin JST XH (3.3V, GPIO7, GND), not used yet. For adding a sensor, button or servo later |

## Flashing

Do this first, on your desk, before it goes in the machine. You need [Python 3](https://www.python.org/downloads/).

### secrets.yaml

ESPHome keeps the passwords and keys in `secrets.yaml`, outside the main config. The steps below copy
`secrets.example.yaml` to `secrets.yaml`. Open it, put your own values between the quotes and save.
It ends up something like this:

```yaml
api_key: "3q2+7wXyZ1aBcDeFgHiJkLmNoPqRsTuVwXyZ0123456="  # random key, HA asks for it
ap_ssid: "Philips-Coffee-Setup"   # setup hotspot, you can leave the name
ap_password: "coffee1234"         # at least 8 characters
web_username: "admin"             # login for the board's web page
web_password: "mypassword"
```

To get an `api_key`, open the [ESPHome API page](https://esphome.io/components/api/#configuration-variables),
go to Configuration Variables and copy the key under "If you need a key, you can use the key below".
It's a new random one every time the page loads. Paste it between the quotes. The other values are
just names and passwords you make up.

Don't upload your `secrets.yaml`, it's already in `.gitignore`.

### Steps

Open a terminal in the repo folder, plug the board in with USB-C and follow the steps for your computer.

<details>
<summary>Mac</summary>

```
python3 -m venv venv
source venv/bin/activate
pip install esphome
cd firmware
cp secrets.example.yaml secrets.yaml
open -e secrets.yaml
```

Fill it in (see above), save, then:

```
esphome run philips-coffee.yaml
```

</details>

<details>
<summary>Linux</summary>

```
python3 -m venv venv
source venv/bin/activate
pip install esphome
cd firmware
cp secrets.example.yaml secrets.yaml
nano secrets.yaml
```

Fill it in (see above), save with Ctrl+O, Enter, Ctrl+X, then:

```
esphome run philips-coffee.yaml
```

If it can't open the USB port, run `sudo usermod -aG dialout $USER`, log out and back in, and try
again.

</details>

<details>
<summary>Windows</summary>

When you install Python, tick "Add python.exe to PATH". Then in Command Prompt:

```
py -m venv venv
venv\Scripts\activate
pip install esphome
cd firmware
copy secrets.example.yaml secrets.yaml
notepad secrets.yaml
```

Fill it in (see above), save, then:

```
esphome run philips-coffee.yaml
```

</details>

When it asks how to upload, pick the USB port. After it's flashed:

1. Connect to the `Philips-Coffee-Setup` hotspot from your phone and pick your Wi-Fi.
2. HA should find it by itself. Add it and use the `api_key` from your secrets file.

After that you can update it over Wi-Fi, also once it's in the machine.

## Installing

**Be careful, the machine can give a very nasty shock even after it's unplugged (learned that the
hard way). Unplug it 30-40 minutes before you open it, and push the plugs into place with something
plastic, not your fingers.**

Opening the machine is at your own risk and will probably void the warranty.

You need a second 8 pin Molex Picoflex ribbon cable (1.27 mm), the same kind as the one between the
display and the mainboard. The connectors on the board are Molex Picoflex 90325-0008.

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
| Americano | `D5 55 00 01 05 01 17 08 00 00 05 2D` |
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
- ESPHome reboots every 15 min if HA is offline. I set `reboot_timeout: 0s` because the machine
  doesn't need HA to work.
- I tried logging every message that goes through and it made the board too slow. The power button
  on the machine stopped working until I took it out.

## To do

- [ ] HA dashboard that looks like the machine's panel (working on it)
- [ ] Coffee schedules (time and days, it turns on, warms up and makes the drinks)
- [ ] Phone notifications for bin full, water low and coffee ready
- [ ] Learn how long drinks and combinations take over time so the time left gets more accurate
- [ ] 3D printed case

## Credits

The `philips_coffee_machine` component is based on
[ESPHome-Philips-Smart-Coffee](https://github.com/TillFleisch/ESPHome-Philips-Smart-Coffee) by Till
Fleisch. His board uses an ESP8266, which struggled to keep the display on for me, so I made this
ESP32-C3 board and added the EP3347 and the extra stuff. It keeps its original license, see
`firmware/components/philips_coffee_machine/LICENCE`.

## License

[CC BY-NC-SA 4.0](LICENSE). Free for anyone to build and change, just don't sell it. If you see
someone selling it, please open an issue.
