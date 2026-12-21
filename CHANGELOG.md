# Changelog

Firmware versions are the `FW_VERSION` in `firmware/platformio.ini`; the
running one is on the System screen and in `/api/state` (`live.fw`).
Settings live in NVS and survive every update below — each entry says when
a settings blob was migrated.

## 1.9.0

- **ESP32-S3 support** (`pet-pc-s3`, `public-s3`), for the Waveshare
  ESP32-S3-Zero: same header positions as the C6-Zero, see WIRING.md. Built
  and checked, but not yet run on real hardware: experimental.
- The browser installer carries both chips and picks the right one by itself.
  It also links the update file for each chip.
- The Firmware update page names the chip when a file is for the wrong one. The
  device already refused it. New in `/api/state`: `live.chip`.
- The ESP32 platform is pinned to 55.03.312 (Arduino core 3.3.12) instead of
  following pioarduino's `stable` link, which has moved to core 4.
- No settings migration.

## 1.8.0

- **Browser installer** (`installer/`): a page that flashes a factory-fresh
  ESP32-C6 over USB from Chrome or Edge, and a GitHub Action that builds it.
- **Every board has its own password.** Without a `secrets.h`, a board makes up
  a random one on first boot and shows it on the setup card, the System screen
  and the serial console until you set your own (Network tab). It covers the
  web page and OTA.
- `secrets.h` is optional again and only seeds the first boot. A board updated
  with a build that has one keeps those passwords; updated with the public
  build, it makes up a new one.
- **Setup card**: with no WiFi configured, the OLED keeps showing the hotspot,
  address and login instead of moving on to the start screen.
- A board without an OLED no longer floods the log with I2C errors. A panel
  connected later is picked up after a restart.
- The hotspot of a never-configured board is named after its MAC; it was always
  `PET-PC-0000`.
- Settings: new blob `petpc/access` v1. The others are unchanged.

## 1.7.0

- **Firmware update from the browser** (System tab): pick `firmware.bin`,
  watch the progress, and the page reloads on the new version. The page shows
  the file's version first and warns if it is not PET-PC firmware;
  `firmware.factory.bin` is refused by both the page and the device.
- New route `POST /api/update` (the raw image as the body), behind the same
  login and Host/Origin checks as the rest. They run before the first flash write.
- To get this version onto a device, use USB or `pio run -e ota` once more.
  No settings migration.

## 1.6.0

- **Low-glow drive** (Display → Panel). U8g2 starts the SSD1306 with its
  pre-charge period and VCOMH level near the top, so even brightness 0 is
  fairly bright. With the option on they drop to 0x22 / 0x00, and the whole
  brightness range gets darker, the bottom end most. Opt-in, because some
  panels do not take VCOMH 0 cleanly.
- **High refresh rate** (Display → Panel): the panel oscillator at its
  maximum, which scans at about 130 Hz instead of about 90 Hz. Less flicker in
  peripheral vision and on camera; the brightness is unchanged.
- Both apply as soon as they are saved, so they can be tuned while looking
  at the panel.
- Settings: `petpc/panel` v1 → v2, `low_glow` and `high_refresh` appended
  (off); `two_colour` is carried over.

## 1.5.1

- **Host/Origin guard:** every route answers 403 unless `Host` is the
  device's IP, hotspot IP or hostname (DNS-rebinding guard), and POSTs whose
  `Origin` names another site are refused (CSRF guard; the browser would
  otherwise replay the cached Basic-auth login).
- **Weather over HTTP/1.1** (`Connection: close`, body read with
  `getString()`, which de-chunks). Some APIs now refuse HTTP/1.0.

## 1.5.0

- **OTA and web UI now require passwords.** `src/secrets.h` is mandatory
  (the build stops without it) and holds `OTA_PASSWORD` plus `WEB_USER` /
  `WEB_PASSWORD`. Every page and `/api/*` route uses HTTP Basic auth. The old
  `pet-pc` OTA fallback, which was also in `platformio.ini`, is gone, and
  `env:ota` reads `PETPC_OTA_PASSWORD` from the environment. No settings
  migration.
- **Keys tab: clearer Home Assistant actions.** "Call a Home Assistant
  service" is now "Run a Home Assistant action" (HA's current name), and the
  help text says which box takes what: the action (`automation.trigger`,
  `scene.turn_on`, `light.turn_off`) and the entity it acts on. An automation
  or scene ID typed into the Action box, a mistake that made the key fail, is
  flagged before saving. The README has a table of common cases. No settings
  change.

## 1.4.0 — 2026-10-14

- **Two-colour panel setting** (Display → Panel). The common yellow/blue
  0.96" OLEDs have a yellow band on rows 0–15 and a strip of bare glass before
  the blue part. With the option on, nothing is drawn across that strip:
  - Block clock: date and condition both in the yellow band, the digits in
    the blue part.
  - Clock: the time uses the 26 px face, below the band.
  - System: the host name moves into the header.
  - HOME: the footer moves up under the title, so all six entities are blue.
  - Weather, the toast card and the plain boot card move clear of the band.
  The live mirror on the web page shows the yellow band too.
- Settings: new `petpc/panel` blob. An updated device starts with the option
  off, so it looks the same as before; nothing else is migrated.

## 1.3.2 — 2026-10-10

- The bottom text row no longer loses its last pixel line while the burn-in
  shift is in its lower position: HOME, LIST and the BASIC terminal now shift
  1 px up instead of down. Most visible on the HOME footer.

## 1.3.1 — 2026-10-03

- A weather response without a weather code now shows the condition as `?`
  instead of falling back to "Overcast", so a broken reading can no longer pass
  for real weather.

## 1.3.0 — 2026-09-28

- **Configurable outer keys.** Left and right each have a press and a hold
  action: an HTTP request (POST/GET, http or https), show a screen, next or
  previous screen, refresh the weather, toggle an HA entity, or call any HA
  service (`scene.turn_on`, `input_select.select_next`…). The centre key is
  unchanged. Replaces the fixed desk presets.
- Settings: new `petpc/keys` blob, seeded from the old desk presets, so an
  updated device keeps doing what it did. A fresh device gets previous/next
  screen on the outer keys; the author's desk URLs are gone from the
  defaults. The `desk` JSON key and `POST /api/desk` are removed; use
  `keys` and `POST /api/key?key=left|center|right&hold=0|1`.
- **New configuration page.** Tabs (Live, Keys, Screens, Display, Home
  Assistant, Weather & time, Network, System), help text on every setting,
  virtual keys with the live screen, time-zone presets, settings download.
  PET look: scanlines, phosphor glow, CRT power-on, tab wipe, green / amber /
  white — CSS only, with an off switch.
- **Safer saving.** Save is disabled until the settings have loaded (the
  blank-form problem is gone), only changed fields are sent, fields are
  validated first, and WiFi / HA URL changes ask before they take effect. The
  device ignores a blank device name, time zone, time server or weather host.
- **Hotspot retry.** A box that fell back to its hotspot at boot restarts
  every five minutes, while nobody is connected to the hotspot, to try the
  home network again — no more stranding after a power cut.
- Long URLs with many spaces are no longer cut off.

## 1.2.2 — 2026-09-28

- **Start screen is a setting.** A *Start screen* dropdown in the Display
  card picks the screen shown after the boot banner; new devices start on the
  **Block clock**. The box no longer remembers the last screen used, so a key
  press never writes to flash.

## 1.2.1 — 2026-09-28

- **Value / Switch per HA entity.** Each Home Assistant entity is marked
  *Value* (shown read-only) or *Switch* (ON/OFF, toggled from the HOME
  screen). Typing an entity id pre-selects the type from its domain.
- Settings: `petpc/ha` v1 → v2. Existing entities are typed from their domain;
  URL and token carry over.
- HOME footer reads `C:PICK A SWITCH`.

## 1.2.0 — 2026-09-28

- **Home Assistant.** A HOME screen shows up to six HA entities, read over the
  REST API with a long-lived token; on HOME, centre press highlights the next
  light, centre hold toggles it (`homeassistant/toggle`). HOME joins the
  rotation after Weather once HA is configured.
- Web page: Home Assistant card — URL (http or https), write-only token,
  entities with labels, read interval, live values, *Test connection*
  (`POST /api/ha/test`).
- Changing the HA URL without re-entering the token clears the token.
- Settings: new `petpc/ha` blob; `petpc/retro` v1 → v2 switches the HOME
  screen on without touching the other retro options.
- Flash grows ~120 KB for TLS (~1.36 MB of 1.9 MB).

## 1.1.0 — 2026-09-28

- **Retro screens.** Block clock (PETSCII block digits), LIST (live data as a
  BASIC listing), BASIC prompt (the centre key types and runs commands;
  attract mode after 30 s idle).
- **Boot banner** — `*** PET-PC ***`, `BASIC 4.0`, free heap counting up,
  `READY.`
- **Tape loading** — `PRESS PLAY ON TAPE #1` … `LOADING` around every weather
  fetch, then `RUN` prints the reading.
- **Screensaver** — the `10 PRINT` maze for a minute after 20 idle minutes.
- **CRT effects** — scan-line wipe between screens, vertical roll for
  automatic changes, collapse to a dot at night blank and expand on wake.
- Web page: Retro card (screens in the rotation, screensaver time, effects,
  tape, boot banner).
- Screens animate at 25 fps, still screens stay at 5 fps.
- A first weather fetch that failed for lack of WiFi is now retried when
  WiFi comes back.
- Settings: new `petpc/retro` blob; `petpc/cfg` untouched.

## 1.0.0 — 2026-09-27

- ESP32-C6-Zero port of mini-esp-pc, the author's earlier ESP8266 desk box:
  Clock, Weather and System screens; Megadesk presets on the outer keys;
  config page, REST API and live screen mirror; NVS settings; OTA; hotspot
  fallback; burn-in shift and night blank.
- Desk POSTs send an explicit `Content-Length: 0` (ESPHome rejects them
  without it on the ESP32 client).
- OTA per-chunk timeout raised to 10 s for the weak signal inside the case.
- No buzzer: the hardware is keys and display only.
