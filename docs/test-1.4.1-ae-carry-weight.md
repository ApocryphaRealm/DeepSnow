# Deep Snow - carry-weight drop, reproduction on AE 1.6.1170

Reports (all on 1.6.1170, Deep Snow 1.4.0): carry weight falls hard (one to -130) on touching snow, or after loading a
save made in snow. bRefreshSpeed=0 stops it. Runs dc66 and 3024 did not reproduce it, but they ran SE 1.5.97, a level-1
character, and the diagnostic nudge rather than 1.4.0 itself at load time.

Hypothesis: 1.4.0's speed refresh loses carry weight on 1.6.1170 when it runs on the first tick after a load, or on a
character whose carry weight is raised by something else.
This is falsified if 1.4.0 (Part A) keeps the same carry weight in all four character states, on touching snow and after
a save/load in snow. Rivals: another mod that rewrites carry weight when it changes (Carryweight on Level Up is in this
profile - Part A runs with it off first, then on); the loss needs a mod we do not have.

Read carry weight with `player.getavinfo carryweight` every time (write down Current, Computed Base, Temp, Perm, Damage).

## Set-up
- Instance `D:\modlists\AE 1.6.1170 Test`, profile Default. uLogLevel=1 in DeepSnow.ini. Start with bRefreshSpeed=1.
- Character: new game through Alternate Perspective. Bare ground and snow: use the exterior at cell
  WindhelmAttackStart01 and walk onto bare road and into deep snow (deepsnow.state shows the band; 0 = bare).

## Part A - Deep Snow 1.4.0 (already installed), Carryweight on Level Up OFF
For each state below: read on bare ground, walk into snow (band 4 or 5), read, save in snow, load that save, wait 5 s,
read, walk back to bare ground, read.
- A1 plain level-1 character. EXPECTED if the hypothesis holds: a drop in at least one state; otherwise no change.
- A2 levelled: `player.setlevel 10` and three real level-ups choosing Stamina. EXPECTED: as A1.
- A3 permanent modifier: `player.modav carryweight 100`. EXPECTED: as A1.
- A4 worn enchantment: a Fortify Carry Weight item equipped. EXPECTED: as A1.

## Part B - the same with Carryweight on Level Up 1.1.0 ON
Repeat A1 and A2. EXPECTED: a drop only here means the two mods together are the cause.

## Part C - Deep Snow 1.4.1 in place of 1.4.0
Repeat every state that dropped (or A2 and A4 when none did). EXPECTED: carry weight identical at every reading,
deepsnow.state op=carryweight baseMovedDuringNudge 0, slowdown applied at once on entering snow.

## Send back
The readings per state as a table, which state dropped first, DeepSnow.log of each launch.
