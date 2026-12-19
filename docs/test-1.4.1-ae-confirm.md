# Deep Snow 1.4.1 - the carry-weight fix on the save that shows the bug (AE 1.6.1170)

Reproduced 2026-12-19 with 1.4.0: loading a save made with a snow band on sets base carry weight to 0 (3 of 3 loads with
bRefreshSpeed=1, 0 of 1 with it 0). Evidence and the save: `.MD\logs\deepsnow-ae-repro-20261219\`.

Set-up: instance `D:\modlists\AE 1.6.1170 Test`, profile Default; tick `test Deep Snow 1.4.1`, untick `test Deep Snow
1.4.0`; uLogLevel=1, bRefreshSpeed=1; copy DSR_sv_snow.* from the evidence folder into the profile's saves.

1. Log head. EXPECTED: "Deep Snow 1.4.1.0 loading".
2. op=forceband band 5, load DSR_sv_snow, wait 5 s, getavinfo carryweight. EXPECTED: Computed Base 300, Perm -150,
   Current 150. This is the step 1.4.0 fails. Do it three times.
3. Forceband off (-1), coc WindhelmAttackStart01, walk into real snow, save there, load. EXPECTED: base 300.
4. op=carryweight. EXPECTED: baseMovedDuringNudge 0, nudges above 0.
5. Entering and leaving band 5 while walking. EXPECTED: the speed changes at once, as in 1.4.0.
6. Control in the same session: op=nudge mode=legacy right after a load may zero the base again; if it does, the old
   call is shown to be the cause on the same build. EXPECTED: either result is recorded, it does not decide the verdict.
7. Tick Carryweight on Level Up 1.1.0 and repeat step 2 once. EXPECTED: base 300 plus that mod's own bonus.
