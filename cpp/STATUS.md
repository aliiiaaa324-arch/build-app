# NEON LEGACY: honest feature status

The game engine is **C++** (OpenGL ES 3 / GL 3.3 with Bullet physics), built for iPhone. The owner chose it over Godot.
The `web/` edition (Three.js) has more gameplay systems. Those systems are being ported into C++.

Legend:
- **Done**: works and has been tested in game, with screenshots.
- **Partial**: exists but is limited.
- **Missing**: not started.
- **Web only**: exists in the web edition and is not yet ported to C++.

## 1. Characters (Ethan and Sofia)

| Feature | C++ |
|---|---|
| Two heroes with fixed looks | Done: `Look::hero` |
| Switching heroes | Done: key C. The other hero walks the city on their own (crowd resident). |
| Face shape | Done: 8 face blend shapes |
| Expressions | Done: smile, frown, brow raise, blink, mouth open, sad, squint |
| Eye tracking | Done: eye bones, saccades |
| Skin | Done: baked skin atlas, pores, wrinkle maps, subsurface-scattering-style shading |
| Rigged models | Done: Ethan (suit, re-dyeable) and Sofia (long hair, 6 make-up looks from the beauty store) are generated GLB models with their own skeletons and clips (idle, walk, run, sit). There is no seated pose in cars yet: rigged characters are hidden while seated. |
| Hair | Partial: alpha-tested hair cards; edges are hard (no alpha blending). |
| Clothing | Partial: painted onto the body mesh. There are no separate cloth meshes. |
| Wardrobes, personalities, relationships, routines, sleep, injuries | Missing |

## 2. Animation

| Feature | C++ |
|---|---|
| Walk, run, sprint | Done: procedural gait |
| Foot IK on terrain | Done |
| Ragdoll on lethal hits | Done |
| Jump | Partial |
| Climb, crouch, sneak, sit, lean, doors, carry, vehicle entry/exit animation | Missing. The character currently teleports into the seat. |
| Lip sync | Missing |

There is no motion-capture data. Animation is procedural. Free CC0 mocap would be a large improvement.

## 3. Population

| Feature | C++ |
|---|---|
| Crowd on the navigation graph, zones by area, avoidance, panic and flee | Done |
| Body types: very thin, slim, average, athletic, heavy, very heavy, tall-lanky, short-stocky | Done |
| Heights 1.50 to 2.00 m, faces, ages, greying hair | Done |
| Unique generated people | Done: 30 rigged people made with Ara 3D Gen (MIT code, CC0 MakeHuman data), every one different (age, ancestry, build, hair, facial hair, make-up, jewellery). 14 in everyday clothes (streets and parks), 8 in business wear (downtown sidewalks), 8 in beachwear (beach). The same person is never spawned twice at once; when all are out, a morphable person fills in. Source files: `tools/ara3d/people/*.json`, rebuilt with `npx ara3d export --params`. |
| Swimwear on the beach | Done |
| Clothing variety (morphable people) | Done: plain, stripes, gingham, tropical print, pinstripe, camo, polka dots, tartan, florals, sports band, tie-dye; contrast sleeves; patterned trousers; short or long sleeves; shorts or trousers. Clothes are painted onto the body mesh (no loose cloth simulation, no dresses or jackets). |
| Accessories | Done: caps, sun hats, beanies, bucket hats, sunglasses, gold chains, watches, earrings, backpacks and shoulder bags |
| Birds | Done: pigeon and gull flocks that peck, scatter from the player or gunfire and fly as a flock. No other animals yet. |
| City contacts and friendships | Partial: 8 contacts in the phone with friendship levels and branching conversations. They are not yet people you meet in the 3D world. |
| Personalities, voices, jobs, schedules, memory | Missing |

## 3b. Shops and secrets

| Feature | C++ |
|---|---|
| Clothes stores | Done: 18 tops (plain and printed); Ethan's suit is re-dyed instead. Saved. |
| Beauty stores (VELVET BEAUTY) | Done: Sofia's six make-up looks, saved. |
| Hidden relics | Done: 40 statuettes off the walkways, no map markers, visible only within 35 m; $500 each plus milestone rewards; saved. |

## 4. World

| Feature | C++ |
|---|---|
| Miami and New York from data | Done: 3209 buildings in New York |
| Travelling between the cities | Done: one continuous world. New York lies north of Miami, joined by Interstate 95 (about 1.6 km, 4 lanes, guard rails, lamps, traffic at 65 mph). You drive it; there is no teleport. |
| Day and night cycle | Done |
| Weather: clear, cloudy, rain, storm, wet roads, puddles, lightning | Done |
| Buildings | Done: facade shading, rooms behind windows (interior mapping), shopfronts, glass reflection, weathering |
| Building variety | Done: Miami has Art Deco (eyebrow shades, fins, stepped crowns), balcony blocks, terracotta hip roofs, condo towers and glass towers. New York has brick walk-ups with fire escapes and water towers, and office towers. They are procedural shapes, not hand-modelled buildings. |
| Minimap | Done: streets, sea, beaches, parks, mission pins, police search area |
| Shops and fuel stations | Done: enterable-looking glass storefronts with lit shelves, fuel pumps with canopy lights, buying food, fuel, clothes, weapons. Shelf goods are simple shapes. |
| Home | Done: an apartment you enter, with bed, shower, wardrobe, workout corner, kitchen and desk. Upgrades for walls, floor and furniture. It is a separate room (not inside a city building). |
| Ocean | Partial: shader waves. Gerstner waves and swimming exist in web only. |
| Statue of Liberty | Done: modelled in code from the public-domain 1886 monument's proportions. It stands on Liberty Island in a harbour west of New York: star fort, granite pedestal, copper figure, torch lit at night. Low detail up close (no face sculpt or fine robe folds). |
| Harbour water | Partial: water surface only. You can still drive on it (no swimming or boats in C++ yet). |
| Enterable interiors, metro, airports, ports, bridges, tunnels | Missing |

## 5. Vehicles

| Feature | C++ |
|---|---|
| Real CC0 models (mint.gg) | Done |
| Raycast suspension, drivetrain, damage dents, lights, brake lights | Done |
| Paint system with clear coat | Done |
| Model quality | Partial. The models are AI-generated: lumpy surfaces and baked lighting. Licensed hand-made models are needed for AAA quality. |
| Interiors and cockpit camera | Partial |
| Car theft | Done: locked cars (break the window, alarm), alarms, trackers, witnesses report the car |
| Chop shop | Done: sell a stolen car (45% of value), strip parts, remove the tracker |
| Fuel | Partial |
| Customisation, garage, ownership | Web only |
| Boats, helicopters, aircraft | Web only |
| Real brand names (Land Cruiser, Caprice, Patrol, Lumina) | Not allowed without a licence. Original look-alikes are used instead, with no logos. |

## 6. Police, crime, combat, phone, economy

| Feature | C++ |
|---|---|
| Wanted levels and evidence-based police | Done: witnesses give your top colour and car; police search an area around where you were last seen; change clothes or ditch the car to lose them; police cars with lights spawn and chase; busted fine. The police driving is simple steering, not GTA-level pursuit AI. |
| Store robberies | Done: shops, diners and fuel stations; one robbery per store per game day |
| Criminal reputation | Done: raises fear (people step away), changes conversation lines, posts in the news feed |
| Heists | Web only |
| Weapons | Partial: shoot and ragdoll in C++. Full weapons in web only (`weapons.js`). |
| Races, salvage, workshop | Web only |
| Save | Done: campaign, life (needs, body, friendships, home, wardrobe) |
| Campaign | Done: 100 missions in 10 chapters with 5 endings; your conversation choices steer the ending |
| Phone | Done: messages with branching conversations, social feed, contacts, partner help, status, settings (language) |
| Daily needs and body | Done: hunger, energy, hygiene; sleeping, showering, eating; workouts build muscle and burn fat and change the body shape |
| Ethan and Sofia relationship | Done: affinity from your choices; above 70 the partner helps and gives a mission bonus |
| Diving, water skiing | Missing. Boats and jet skis exist. |
| Banking | Missing |

## 7. Audio

Web only (WebAudio). Not yet ported to C++.

## 8. Graphics and iPhone

| Feature | C++ |
|---|---|
| Language | Done: English by default, Arabic optional (phone settings or `--lang=ar`) |
| Colour grading | Done: vivid grade (saturation and contrast), clear blue haze, turquoise water |
| PBR, HDR, shadow maps, SSAO, SSR, sky IBL, fog, LOD, frustum culling, instancing | Done |
| Global illumination | Partial: sky IBL only. No real-time GI. |
| NVIDIA DLSS | Not possible on iPhone. Never claimed. |
| Upscaling | Possible later through MetalFX, or a temporal upscale in our own shader |
| iOS build (IPA / TestFlight) | Blocked. GitHub Actions billing is failing on the owner's account. |

## Stage plan (C++)

1. Sofia's face-framing hair and finer female brows. Streaming / LOD for the merged world (1.7M triangles).
2. Better police pursuit driving, roadblocks, helicopters. Heists.
3. Car interiors and cockpit camera. Audio.
4. Walk-in shop interiors with detailed goods. City contacts as people you meet. Banking.
5. Diving and water skiing. More animals.
6. iOS shell, performance presets, TestFlight (once billing is fixed).

Honest note: this is a small team-of-one project. It does not match GTA 6 in art, animation, content or scale, and it will not. The systems above work, but at indie quality.
