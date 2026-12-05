# The wheels pack: the steering wheel bases and what their makers publish

Which base a game controller is, and what its maker publishes about it: its peak torque, its rotation, its drive, the
program it comes with, and the particularities of its firmware the port acts on. Data only: no model is named in the
code (`platforms/pc/shared/orf_wheels.c` reads these files). Manual: `docs/PORTING_PC.md`, "The wheels' makers".

One file per maker (`<maker>.ini`), one section per model. A line starts with `;` for a comment: each value's source is
the comment above it, its page in full.

| Key | What |
|---|---|
| `[Name]` | the model, as the launcher and the log name it |
| `Maker` | its maker |
| `Usb` | its USB identities, `VVVV:PPPP` in hexadecimal (vendor, product), spaces between them: a base with two firmwares, or two modes, has two |
| `Words` | words its product name (as DirectInput gives it) holds, whole words, any case |
| `Not` | words it must not hold (a `V12` that is not a `V12 Lite`) |
| `Drive` | `gear`, `belt`, `hybrid` (belt and gears), `direct` |
| `PeakTorque` | its peak torque, N m, its maker's figure: the force at a level of 1 |
| `PeakTorqueAlt` | another figure its maker gives for the same identity (a stronger power supply, an older or a newer firmware, another of its pages): the player says which is his |
| `HoldingTorque` | its continuous torque when its maker gives one besides the peak (shown only) |
| `RotationMax`, `RotationMin`, `RotationDefault` | degrees lock to lock: the most and the least its program offers, its default; `unlimited` when its maker says so |
| `Software` | its maker's program as Windows lists it among the installed programs: words, `\|` between alternatives |
| `Traits` | `sine_only`: its firmware plays only sines: the port makes every periodic effect a sine on it |

## The rule of recognition

A device is the model whose `Usb` lists its vendor and product and whose `Words` (when it has any) are in its name; else
the model of that identity without `Words` (an identity several bases share: the Fanatec CSL DD, Gran Turismo DD Pro and
ClubSport DD; the MOZA R16 and R21; the Simagic Alpha series); else a model whose `Words` are all in its name (a base
whose USB identity no source gives: the Simucube 2, or a new firmware's identity). The USB identity is the base's own:
a rim that changes the product name (Logitech's `G HUB` before it, a Fanatec rim) does not change it. Unknown: the
calibration measures everything and asks the player for what cannot be measured.

## How each value was chosen

- **Sources**: the makers' own pages and manuals first. Several makers' sites refuse automated reading (Thrustmaster's)
  or draw their figures by script: their figures are their pages' as a search's summary of those pages gave them, the
  page named. A third party is used only where no maker's page gives it, and said: the USB identities come from Linux's
  drivers (the kernel's `hid-ids.h`, `hid-lg4ff`, `new-lg4ff`, `hid-tmff2`, `hid-fanatecff`, `simagic-ff`: numbers,
  read as facts; none of their code is used), or from a log of the port with that very base (the maintainer's CAMMUS
  DDWB, a tester's PXN VD6 and Logitech G29).
- **Confidence**: *maker* (its page or manual), *maker, through a summary* (its page as a search's summary gave it),
  *retailer* (a retailer's listing of the maker's figures), *third party* (a Linux driver), *observed* (a port's log).
  A value no source gives is left out, never guessed: the calibration measures it, or asks the player once.
- **Peak or held**: the port's torque is the force at a level of 1, a base's peak; where a maker gives both, the peak
  is `PeakTorque` and the held one `HoldingTorque` (the CAMMUS C5 and C12, the PXN VD series, the Fanatec DD2).

## The models

| Model | USB | Drive | Peak torque | Rotation | Its program | Traits | Confidence |
|---|---|---|---|---|---|---|---|
| Logitech G25 | 046D:C299 | gear | | 900 | G HUB | | maker (press release 2006); USB third party |
| Logitech G27 | 046D:C29B | gear (helical, two motors) | | 40 to 900 | G HUB | | maker (support); USB third party |
| Logitech G29 Driving Force | 046D:C24F | gear (helical, two motors) | 2.3 | 40 to 900, 900 by default | G HUB | | maker; USB observed and third party |
| Logitech G920 Driving Force | 046D:C262 | gear | 2.3 | 40 to 900, 900 by default | G HUB | | maker; USB third party |
| Logitech G923 TRUEFORCE | 046D:C266, C267, C26D, C26E | | 2.3 | | G HUB | | maker; USB third party |
| Logitech PRO Racing Wheel | (by its name) | direct | 11 | | G HUB | | maker |
| Logitech Driving Force GT, Driving Force Pro | 046D:C29A, C298 | | | 40 to 900 | G HUB | | third party |
| Logitech MOMO Racing | 046D:C295, CA03 | | | 40 to 270 | G HUB | | third party |
| Logitech Driving Force EX, or a Logitech wheel in its compatibility mode | 046D:C294 | | | 40 to 270 | G HUB | | third party |
| Thrustmaster T150 | (by its name) | hybrid | | 270 to 1080 | Thrustmaster | | maker, through a summary |
| Thrustmaster TMX | (by its name) | | | 270 to 900 | Thrustmaster | | maker, through a summary |
| Thrustmaster T300 RS (and the T-GT II, which shows its identity) | 044F:B66E, B66F, B66D | | | 40 to 1080 | Thrustmaster | | maker, through a summary; USB third party |
| Thrustmaster T248 | 044F:B696 | hybrid | | | Thrustmaster | | maker, through a summary; USB third party |
| Thrustmaster TX, TS-XW, TS-PC Racer | 044F:B669, B692, B689 | | | | Thrustmaster | | third party |
| Thrustmaster T-GT | (by its name) | belt | | | Thrustmaster | | maker, through a summary |
| Thrustmaster T818 | (by its name) | direct | 10 | | Thrustmaster | | maker, through a summary |
| Fanatec CSL DD | 0EB7:0020 and its name | direct | 5, or 8 with the Boost Kit 180 | | Fanatec | | maker, through a summary; USB third party |
| Fanatec Gran Turismo DD Pro | 0EB7:0020 and its name | direct | 5, or 8 with the Boost Kit 180 | | Fanatec | | the same |
| Fanatec ClubSport DD (DD+) | 0EB7:0020 and its name | direct | 15 (12 before its firmware V1.4.2.3) | | Fanatec | | the same |
| Fanatec CSL DD, GT DD Pro or ClubSport DD (the name not telling) | 0EB7:0020 | direct | asked | | Fanatec | | third party |
| Fanatec Podium DD1 | 0EB7:0006 | direct | 20 | | Fanatec | | maker, through a summary; USB third party |
| Fanatec Podium DD2 | 0EB7:0007 | direct | 25 (20 held) | | Fanatec | | the same |
| Fanatec CSL Elite, ClubSport V2, V2.5, CSR Elite | 0EB7:0E03 and 0005, 0001, 0004, 0011 | | | | Fanatec | | third party |
| MOZA R3 | 346E:0005, 0015 | direct | 3.9 | no limit | Pit House | | maker, through a summary; USB third party |
| MOZA R5 | 346E:0004, 0014 | direct | 5.5 | 2700 at most (retailer) | Pit House | | the same |
| MOZA R9 | 346E:0002, 0012 | direct | 9 | | Pit House | | the same |
| MOZA R12 | 346E:0006, 0016 | direct | 12 | | Pit House | | the same |
| MOZA R16 (Ultra: 18 boosted) | 346E:0000, 0010 and its name | direct | 16 or 18 | | Pit House | | the same |
| MOZA R21 (Ultra: 23 boosted) | 346E:0000, 0010 and its name | direct | 21 or 23 | | Pit House | | the same |
| CAMMUS DDWB | 3416:1001 | direct | 15 | | | | maker, through a summary; USB observed |
| CAMMUS C5 | 3416:0301 | direct | 7 (5 held) | | | | maker, through a summary; USB third party |
| CAMMUS C12 | 3416:0302 | direct | 15 (12 held; one page: 12 at most) | | | | the same |
| Simagic Alpha Mini, Alpha, Alpha U | 0483:0522 and their names | direct | 10, 15, 23 | | SimPro | sine_only | maker, through a summary; USB and trait third party |
| Simagic Alpha EVO Sport, EVO, EVO Pro | 3670:0500, 0501, 0502 and their names | direct | 9, 12, 18 | | SimPro | sine_only | the same |
| Simucube 2 Sport, Pro, Ultimate | (by their names) | direct | 17, 25, 32 | | | | maker, through a summary (the user guide 3.2 for the Ultimate) |
| VRS DirectForce Pro | 0483:A355 | direct | 20 (or 9: its upgradeable version) | | | | retailer; USB third party |
| Asetek Invicta, Forte, La Prima | 2433:F300, F301, F303 | direct | 27, 18, 12 | | RaceHub | | maker, through a summary; USB third party |
| Asetek Tony Kanaan | 2433:F306 | direct | | | RaceHub | | third party |
| PXN VD6 | 36E6:400F | direct | 7 (6 held) | 90 to 2700 | | | maker, through a summary; USB observed |
| PXN VD10, VD4 | (by their names) | direct | 12 (10 held), 5 (4 held) | 90 to 2700 (VD10) | | | maker, through a summary |
| PXN V12 Lite | 11FF:1112, 1211 | direct | 6 | | | sine_only | maker (its store); USB and trait third party |
| PXN V12, V10, Lite Star GT987 | 11FF:1212, 3245, 2141 | | (V10: 3.2) | | | sine_only | third party (V10's torque: maker) |
| FFBeast Wheel, Turtle Beach VelocityOne Race | 045B:59D7, 10F5:7077 | | | | | | third party |

Not found in a source, so not in the pack (welcome, with their source): the Logitech PRO's and RS50's USB identities and
rotation, the Thrustmaster T150, TMX, T-GT, T818 and T598's USB identities, the Simucube 2's, the CSL Elite's torque.

## The firmware's particularities

What Linux's drivers of these wheels document, read for what the port's use of DirectInput meets on Windows (their
code is not used: described here in words). On Windows a wheel's force feedback goes through its maker's driver or
Windows' own HID force feedback driver, which those firmwares are made for; Linux's drivers correct where Linux's own
HID force feedback code differs. What depends on what a program sends is what the port can meet:

| Particularity (driver) | Wheels | On Windows, the port | Done |
|---|---|---|---|
| Periodic effects played only as sines (universal-pidff, simagic-ff) | PXN V10, V12, V12 Lite, Lite Star GT987; Simagic | the game's periodic effects (the steering's vibration at effects level 4, the pedals') may ask a square, a triangle or a sawtooth: refused, or played wrongly | trait `sine_only`: a sine of the same period and magnitude; on any wheel, a waveform refused is made again as a sine (`~Wheel Firmware Fixes`) |
| A condition effect's direction fixed along the wheel's axis (universal-pidff) | MOZA | the game's friction, damper and springs are given on their axis with a direction along it (+1 or −1): what the Linux fix forces. The calibration's own friction effect had a direction of 0 | the calibration's friction effect along its axis, as the game's |
| The device's gain set only when the device has one (pidff) | any PID wheel | a driver that refuses DirectInput's device gain leaves the game's force slider without effect | the game's gain carried by each effect (`~Wheel Firmware Fixes`); the log says it |
| An infinite duration (pidff: 0 or 0xFFFF) | PID wheels | the port asks DirectInput's `INFINITE`, which Windows' driver turns into the PID's own | nothing to do |
| A start delay missing (pidff) | PID wheels | the port's start delay is 0, as the game's | nothing to do |
| The centre point offset of a spring ignored (simagic-ff, also on Windows) | Simagic | the game's springs have an offset of 0 | nothing to do |
| A flood of parameter updates fills the queue (simagic-ff) | Simagic | the port sends the steering's level only when it changed, 400 times a second at most; the others at a car's change | nothing to do; the calibration measures a wheel that loses force at updates |
| Commands every 2 ms at most give nothing more (new-lg4ff); a driver timer of 8 ms by default, 2 ms works (hid-tmff2), 2 ms (hid-fanatecff) | Logitech, Thrustmaster, Fanatec | the port sends every 2.5 ms at most | nothing to do |
| A compatibility mode until the driver switches the wheel (hid-lg4ff) | Logitech Driving Force Pro, G25, Driving Force GT, G27, G29 | shown as a Driving Force EX (046D:C294), 270 degrees at most | recognised as such: the launcher and the log say it, and that its program was not found |
