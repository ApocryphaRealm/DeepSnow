Deep Snow
Version 1.1.0

SKSE plugin with a small light plugin (DeepSnow.esp). Deep snow slows you down and costs a little stamina; packed
trails and roads stay easy going.

HOW IT WORKS
  - With Snow Deformation (a Community Shaders feature) installed and on, Deep Snow reads the real snow depth under
    your feet from it, already deepened by its snowfall, and uses that for the depth bands. Roads, ice, roofs and
    packed trails work as always. Settings page: Depth source (Auto, Deep Snow's own model, Snow Deformation,
    Dynamic Terrain Deformation).
  - With Dynamic Terrain Deformation 1.3 or later and Behavior Data Injector, Deep Snow reads DTD's height of the
    untouched snow under each person and creature near you (DTD's SnowRaiseHeight is a full blanket). Packed trails
    still make walking easier; roads, ice and roofs stay exempt. Anyone beyond DTD's range around you uses Deep Snow's
    own model. Auto picks it when Snow Deformation is not on.
  - Otherwise Deep Snow keeps its own model of how deep the snow is where someone stands: 100 % is a full, untouched
    blanket. Snow textures count as full snow, snowy path textures as a trench, roads, rocks and bridges as no snow, and there is no snow under a roof. Every footstep -
    yours, an NPC's or a creature's - packs the snow down, and packed snow fills back in over a game day.
  - Five depth bands, each with a depth, a speed and a small stamina cost per second while you move. The speed change
    is a magic effect (an ability from DeepSnow.esp) added while you stand in the band and removed when you leave, so it
    adds to whatever Inertia, Dynamic Sprint, Survival Mode or any other mod does to your speed.
  - Roads are never slowed and never cost stamina, whatever the snow. A road is any ground or object with "road" in
    its texture or name, so road mods need no patch. Some road mods name their roads "path" (Northern Roads' winter
    roads use a snowy path texture): switch on "Paths and footpaths count as roads" if their roads still slow you.
  - Ice is left to Ice is Slick: no slowdown and no stamina cost on the ground it treats as ice (its ice list, taken
    from Ice is Slick 1.0.3.2).
  - A landscape texture whose material is snow (what seasons mods set on their winter ground so the footsteps match)
    counts as snow when no list names it, so the snow follows the season. Switch: "Ground made of snow counts as snow"
    (on by default). Idea and approach by nesslowland.
  - Optional: faster travel on roads, snowfall that deepens the snow, other people and creatures slowed too (two
    switches), and a stamina regen penalty per band (100 % = no change; other people and creatures get it only within
    a set distance of you) - all off by default.

SETTINGS
  The Deep Snow page in the Apocrypha Menu Framework (or SKSE Menu Framework) - changes apply at once, Save keeps them.
  The same settings are in SKSE\Plugins\DeepSnow.ini. If another mod's snow or path texture is not recognised, stand
  on it and press "This is snow" (or trail, road, ice) on the page.

REQUIREMENTS
  SKSE64, Address Library for SKSE Plugins. Optional: Apocrypha Menu Framework for the page, Community Shaders with
  Snow Deformation (the real snow depth), Dynamic Terrain Deformation (its snow height is read for the units shown),
  DevBench (tools deepsnow.state and deepsnow.control).
  Enable DeepSnow.esp in the load order.

Runs on Skyrim SE 1.5.97 and AE 1.6.1170 (CommonLibSSE-NG 3.7). The .pdb ships beside the DLL for Crash Logger.

LICENCE

GPL-3.0-or-later: LICENSE and NOTICE.md. Components under other licences, with their notices: THIRD_PARTY_NOTICES.md.
