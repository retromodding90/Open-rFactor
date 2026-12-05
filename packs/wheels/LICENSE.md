# The wheels pack: licence

`wheels/` holds what the steering wheels' makers publish about their wheel bases (a port feature, not the game's:
`docs/PORTING_PC.md`, "The wheels' makers"): one small text file per maker, and `README.md`, which gives the rule, each
value's source and its confidence. `Open-rFactor.exe` (the calibration, the card "Force feedback") and `rfpc` (its log,
the firmware's particularities) read it beside `rfpc.exe`, in `wheels\` (copied there by its build, and put into a copy
by `Open-rFactor.exe`'s installation and updates).

## Author and licence

The files were written for Open-rFactor by its contributors and are distributed under the **GNU General Public License,
version 3 or (at your option) any later version (GPL-3.0-or-later)**, like the rest of the repository (`LICENSE` at its
root). They hold no file of rFactor or of any other game, no code of any driver and nothing copied from one: only
figures the makers publish (torques, rotations, drives) and USB identities (numbers), cited from the pages listed in
`README.md` (facts, in the project's own words). The makers' names and trade marks belong to their owners; they only say
which product a line stands for.
