# The steering pack: the real cars behind rFactor 1's cars

The steering wheel's rotation (lock to lock) and the power steering of each car of rFactor 1 itself, taken from the real
car it stands for (port choice `~Steering Per Car`). No file of the game states them. One file per HDV, in the format of
a modder's `steering.ini` (`docs/MODDING_STEERING.md`), at the HDV's path under `GameData\Vehicles`, its extension
`.steering.ini`.

The port reads a file of this pack only for a car of the game itself (its HDV a file of the game's folder, never a mod
archive's at the same path), after the player's own setting and a modder's file beside the car, and before the HDV's
comment and the game's rule (`Steering Wheel Range`). A player's setting is never overwritten by an update.

## How each value was chosen

- **Identification** (the car's files and its shape in the showroom): *sure* (the game names the real car), *likely*
  (its shape and its figures), *uncertain* (only its category; the pack then names no real car).
- **Rotation**: the steering wheel's travel for the game's full lock. Where the game's lock is the real car's, the real
  car's turns lock to lock. Where the game's lock is a racing setup's, far inside the real car's mechanical lock, twice
  the game's lock times the real car's steering ratio, so that the front wheels turn per degree of steering wheel as in
  reality (rFactor 1's lock setting is the steering's ratio).
- **Power steering**: whether the real car has one. None of them is known to be speed-dependent (`PowerSteeringSpeed`
  0).
- **Its share** (`PowerSteeringAssist`): the driver of the real car holds a known effort at the limit; the share is
  1 - effort / reference, the reference being the torque the port computes for the game's car at the pack's rotation
  (both front wheels at their peak lateral force; the log's `ffb: the port's model: reference` line), rounded to 0.05.
  The efforts, from [Fanatec's comparison of real and simulated wheel torques][nm]: performance road cars 5 to 7 N m
  (6 taken), GT race cars 6 to 8 (7), race cars 8 to 15 (11 for the stock cars), Le Mans prototypes about 11. Where the
  game's car is already that light or lighter (the Formula cars, the prototypes, the small cars), the share is 0: the
  real car is power steered, the port adds nothing.
- **Confidence** of a value: *car* (documented for that real car), *close* (for a very close one), *category* (deduced
  from its category, the nearest documented one; no figure found for the car).

## The cars

| Car of the game (HDV under `GameData\Vehicles`) | Real car | Identified | Rotation | Confidence | Power steering | Assistance |
|---|---|---|---|---|---|---|
| `FBMW07\BMW_F1.07` | BMW Sauber F1.07 (2007) | sure | 270° | close | hydraulic (car) | 0 |
| `FormulaIS\Season_2006\Form06` | a Formula 1 car of 2006 | sure | 270° | close | hydraulic (close) | 0 |
| `Hammer\Hammer` | Ford Mustang (2005, S197), race version | likely | 470° | close | hydraulic (close) | 45 % |
| `PaceCar\Hammer_PC\Hammer_PC` | Ford Mustang (2005), pace car | likely | 470° | car | hydraulic (car) | 50 % |
| `Howston\HW` | front-engine V8 GT coupé (like the Aston Martin V8 Vantage) | uncertain | 540° | category | yes (category) | 5 % |
| `ZR\ZR` | rear-drive sports coupé (from behind, a Honda Integra) | uncertain | 540° | category | yes (assumed) | 5 % |
| `NationalStockCar\...\NSC06_Centennial`, `NSC06_Edgar`, `NSC06_Titan` | NASCAR Cup Series car (2006, Gen 4) | likely | 290° | category | hydraulic (category) | 35 % |
| `Panoz\Esperante`, `PaceCar\Panoz_PC\Panoz_PC` | Panoz Esperante road car | sure | 900° | car | hydraulic (car) | 75 % |
| `Panoz\EsperanteGT`, `EsperanteGTLM` | Panoz Esperante GT, GTLM road cars | sure | 900° | car | hydraulic (car) | 80 % |
| `Panoz\EsperanteJRD` | Panoz Esperante JRD | sure | 900° | close | hydraulic (close) | 80 % |
| `Panoz\EsperanteALMS2006`, `ALMS2007_Pirelli`, `ALMS2007_Yokohama` | Panoz Esperante GT-LM (GT2) | sure | 600° | car | yes (car) | 20 % |
| `Panoz\EsperanteGTS` | Panoz GTS spec racer | sure | 600° | close | yes (close) | 70 % |
| `Panoz\EsperanteGTR1`, `GTR1_1997_GoodYear`, `GTR1_1997_Michelin`, `GTR1_1998_Michelin` | Panoz Esperante GTR-1 (1997, 1998) | sure | 540° | category | yes (car) | 0 |
| `Panoz\EsperanteGTR1Hybrid_1998_Michelin` | Panoz Q9 Hybrid (1998) | sure | 540° | category | yes (close) | 0 |
| `Panoz\EsperanteGTR1_2003_Michelin`, `GTR1_2004_Michelin` | Panoz GTP (2003, 2004) | sure | 540° | category | yes (close) | 0 |
| `rF3\rF3` | Dallara F305 (Formula 3) | likely | 440° | close | none (category) | |
| `rTrainer\Trainer` | an entry-level single-seater of a racing school | uncertain | 360° | category | none (category) | |
| `Rayzor\RC` | an all-wheel-drive rallycross hatchback | uncertain | 540° | category | yes (category) | 0 |
| `Venom\DC` | a front-drive rallycross hatchback (like a Fiat Punto) | uncertain | 540° | category | yes (category) | 0 |
| `Rhez\2006Rhez\Rhez06` | a front-drive hill-climb hatchback (like an Audi A3) | uncertain | 540° | category | yes (category) | 0 |
| `Rhez\2005Rhez\Rhez` | a small one-make cup hatchback (like a Fiat Seicento) | uncertain | 540° | category | yes (assumed) | 0 |

`Panoz\EsperanteGTR1.hdv` is a file of the game that none of its cars uses; it gets the GTR-1's values, for a car that
would name it. The names in the files are rFactor 1's own fictional makes (Ronin, Kodi, Vayline, RaceWorks...): the real
cars named here are the port's reading of them, not the game's.

## Sources

Read on 29 November 2026; those marked (summary) only through a web search's summary of them (not opened).

- Panoz Esperante (power-assisted rack and pinion, 2.5 turns, 15:1): <https://en.wikipedia.org/wiki/Panoz_Esperante>
- Panoz Esperante GT-LM (power-assisted, 15:1): <http://tech-racingcars.wikidot.com/panoz-esperante-gt-lm>,
  <https://www.supercars.net/blog/2004-panoz-esperante-gtlm-gt2/>
- Panoz Esperante GTR-1 (power-assisted rack and pinion): <https://www.ultimatecarpage.com/spec/6394/Panoz-Esperante-GTR-1-Le-Mans.html>;
  the GTP of 2003 and 2004 and the Q9 hybrid: <https://en.wikipedia.org/wiki/Panoz_Esperante_GTR-1>
- Panoz GTS (15:1 on Panoz's Esperante GTS track car; power steering on a GTS racer's sale notice):
  <https://panoz.com/?p=3626>, <https://www.race-cars.com/Advert/Details/129258/2000-panoz-gts-scca-gt-2-ready-to-race>
  (summary)
- Formula 1 (three quarters of a turn; 14 degrees at the front wheels; hydraulic power steering; BMW Sauber's of 2007):
  <https://www.formula1-dictionary.net/steering_wheel.html>,
  <https://www.formula1.com/en/latest/article/ferrari-sf15-t-monaco-steering-modifications.2VI1MigPJ4tIvcrdtRNiiw>,
  <https://rtrsports.com/en/do-f1s-have-power-steering/>,
  <https://www.autosport.com/f1/news/59045/bmw-to-debut-power-steering-system>
- Dallara F308 (steering ratio 12.5:1): <https://monoposto.co.uk/wp-content/uploads/2022/10/dallara-f308-owners-manual.pdf>
  (summary), <https://www.manualslib.com/manual/1177468/Dallara-F308.html> (its 12.5 legible, the label not); no power
  steering in Formula 3:
  <https://feederseries.net/2022/07/29/correa-f3-car-physicality-could-be-more-of-a-disadvantage-for-women/>
- NASCAR Cup steering ratios and power steering: <https://www.espn.com/racing/nascar/icons/news/story?id=3540552>
- Ford Mustang of 2005 (15.7:1; hydraulic pump): <https://www.velocityjournal.com/models/2941/configuration/26159>,
  <https://www.cjponyparts.com/motorcraft-power-steering-pump-mustang/p/PSP64/> (summary)
- Aston Martin V8 Vantage (power-assisted ZF rack, 3 turns): <https://astonmartins.com/?p=912>
- World Rally Cars (hydraulic power steering): <https://www.crash.net/wrc/news/112152/1/qa-michel-nandan-chief-engineer-peugeot>
- Rotation by category (formula about 360°, GT3 450 to 800°, World Rally Cars about 540°):
  <https://www.fanatec.com/us/en/explorer/products/steering-wheel/adjusting-steering-sensitivity-for-different-racing-disciplines/>
- Wheel torque by category: [Fanatec, how realistic is its torque compared to a real car][nm]

[nm]: https://www.fanatec.com/us/en/explorer/products/racing-wheels-wheel-bases/how-realistic-is-fanatec-torque-compared-to-a-real-car/

## Correcting a value

A better source (a manual, a team's figures) is welcome: change the car's file and this table, keep the confidence
honest, and say where the figure comes from. A player changes any car in the launcher's "Steering per car" page; a modder
puts a `steering.ini` beside his car (`docs/MODDING_STEERING.md`).
