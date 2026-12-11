# everyday Miami people as ara-character files: every one different, ordinary clothes
import json, random, os, sys
out = sys.argv[1]; N = int(sys.argv[2]); first = int(sys.argv[3]) if len(sys.argv) > 3 else 1
role = sys.argv[4] if len(sys.argv) > 4 else "casual"
R = random.Random(2026 + first)
os.makedirs(out, exist_ok=True)
def hexc(c): return "#%02x%02x%02x" % tuple(int(max(0, min(255, v))) for v in c)
HAIR_TINT = ["#2a1d15", "#1a1410", "#3b2a1e", "#5a4030", "#141210", "#8a6a48", "#b89a70", "#7a7570"]
for i in range(first - 1, first - 1 + N):
    male = i % 2 == 0
    p = {"name": "p%02d" % (i + 1), "seed": R.randint(1, 10**8), "gender": 1.0 if male else 0.0,
         "ageYears": R.choice([R.randint(19, 30), R.randint(25, 45), R.randint(40, 68)]),
         "weight": round(R.choice([R.uniform(0.25, 0.5), R.uniform(0.4, 0.62), R.uniform(0.55, 0.8)]), 2),
         "muscle": round(R.uniform(0.3, 0.7), 2), "height": round(R.uniform(0.3, 0.7), 2),
         "proportions": 0.55, "rig": "game", "faceBones": False, "restPose": "A", "detail": "medium"}
    her = R.random()
    if her < 0.3: a, s, c = R.uniform(0.75, 1), R.uniform(0, 0.1), R.uniform(0, 0.25)          # Black
    elif her < 0.62: a, s, c = R.uniform(0.1, 0.3), R.uniform(0.05, 0.2), R.uniform(0.6, 0.9)  # Latino
    elif her < 0.88: a, s, c = 0.0, R.uniform(0, 0.05), 1.0                                      # white
    else: a, s, c = 0.0, R.uniform(0.75, 1), R.uniform(0, 0.2)                                    # Asian
    p.update({"african": round(a, 2), "asian": round(s, 2), "caucasian": round(c, 2)})
    p["eyes"] = R.choice(["brown", "darkbrown", "blackbrown", "brownlight"] if a + s > 0.5 or R.random() < 0.6 else ["blue", "green", "grey", "bluegreen", "lightblue"])
    black = a > 0.6
    if male:
        p["hair"] = R.choice(["buzz", "short04", "cornrows", "afro01", "short02"] if black else ["short01", "short02", "short03", "short04", "buzz", "short02", "none" if p["ageYears"] > 45 else "short03"])
        p["facialHair"] = R.choice(["none", "none", "stubble", "stubble", "stubble", "mustache_stubble", "mustache_stubble"])
        look = R.random()
        if look < 0.3: p["outfit"] = R.choice(["male_casualsuit01", "male_casualsuit02", "male_casualsuit03", "male_casualsuit04", "male_casualsuit05", "male_casualsuit06"])
        elif look < 0.42: p["outfit"] = "set_street_tee_jeans"
        elif look < 0.47: p["outfit"] = R.choice(["male_worksuit01", "male_elegantsuit01"])
        else:
            p["outfit"] = "none"
            p["top"] = R.choice(["camp_shirt", "tropical_short_shirt", "oversized_tee", "tank_top", "racer_casual_shirt", "camp_shirt", "oversized_tee"])
            p["bottom"] = R.choice(["baggy_jeans", "cargo_shorts", "resort_shorts", "trousers", "cargo_pants", "baggy_jeans"])
        p["shoes"] = R.choice(["sneakers", "sneakers", "shoes01", "shoes02", "loafers", "slides", "shoes05"])
    else:
        p["hair"] = R.choice(["afro01", "box_braids", "braid01", "toigo_blunt_bob", "ponytail01", "culturalibre_hair_02"] if black else
                             ["long01", "ponytail01", "bob01", "bob02", "toigo_inverted_bob", "toigo_curled_under_bob_with_bangs", "rehmanpolanski_hair_bun_brown", "elvs_french_braid_variation", "long01"])
        p["makeup"] = round(R.choice([0, 0.25, 0.4, 0.6]), 2)
        p["lipstick"] = R.choice(["auto", "nude", "pink", "coral", "red", "berry"])
        p["eyeMakeup"] = R.choice(["soft", "soft", "smoky", "winged"])
        p["earrings"] = R.choice(["none", "studs", "small_hoops", "big_hoops", "pearl_drops"])
        p["earringMetal"] = R.choice(["gold", "silver"])
        look = R.random()
        if look < 0.25: p["outfit"] = R.choice(["female_casualsuit01", "female_casualsuit02", "female_sportsuit01"])
        elif look < 0.4: p["outfit"] = R.choice(["toigo_halter_dress_midi", "toigo_dress_with_tiered_skirt", "toigo_halter_dress_with_fluted_skirt"])
        elif look < 0.5: p["outfit"] = "set_street_tee_jeans"
        else:
            p["outfit"] = "none"
            p["top"] = R.choice(["tank_top", "silk_blouse", "oversized_tee", "peplum_top", "camp_shirt", "lace_top"])
            p["bottom"] = R.choice(["baggy_jeans", "pencil_skirt_midi", "fitted_mini_skirt", "resort_shorts", "trousers", "baggy_jeans"])
        p["shoes"] = R.choice(["sneakers", "sneakers", "heels", "sandals", "flipflops", "shoes03", "loafers"])
    if role == "business":
        for k in ("top", "bottom"): p.pop(k, None)
        p["outfit"] = R.choice(["male_elegantsuit01", "set_suit_tie", "toigo_male_double-breasted_suit", "male_worksuit01", "male_casualsuit03"] if male else
                               ["female_elegantsuit01", "set_pantsuit", "toigo_female_suit", "toigo_female_double-breasted_suit"])
        p["shoes"] = R.choice(["oxfords", "loafers", "shoes02"] if male else ["heels", "loafers", "heels"])
        p["ageYears"] = R.randint(26, 60)
        p["carry"] = R.choice(["briefcase", "phone", "none", "handbag" if not male else "briefcase"])
    elif role == "beach":
        p["outfit"] = "none"
        if male:
            p["top"] = R.choice(["none", "tank_top", "tropical_short_shirt", "none", "singlet"])
            p["bottom"] = R.choice(["resort_shorts", "cargo_shorts", "resort_shorts"])
        else:
            if R.random() < 0.6: p["top"], p["bottom"] = "bikini_top", "bikini_bottom"
            else: p["top"], p["bottom"] = R.choice(["tank_top", "camp_shirt"]), "resort_shorts"
        p["shoes"] = R.choice(["flipflops", "slides", "sandals", "flipflops"])
        p["ageYears"] = R.randint(19, 45)
        p["carry"] = R.choice(["none", "none", "phone"] + (["straw_tote"] if not male else []))
        p.setdefault("accessories", [])
        if R.random() < 0.6: p["accessories"] = [a for a in p["accessories"] if "sunglass" not in a and a != "aviators" and a != "belt"] + [R.choice(["sunglasses", "aviators", "sunglasses_sleek"])]
        p["accessories"] = [a for a in p["accessories"] if a != "belt"]
    if p.get("carry") == "none": p.pop("carry")
    if p["ageYears"] > 50 and R.random() < 0.6: p["hairTint"] = "#9a9590"
    else: p["hairTint"] = R.choice(HAIR_TINT if not black else HAIR_TINT[:2] + ["#141210"])
    p["hairColor"] = p["hairTint"]; p["beardColor"] = p["hairTint"]
    if p.get("outfit", "none").startswith(("male_casual", "female_casual", "male_work", "female_sport", "toigo")):
        p["outfitTint"] = R.choice(["#ffffff", "#ffffff", hexc([R.randint(40, 230) for _ in range(3)])])
    acc = []
    if R.random() < 0.3: acc.append(R.choice(["watch", "watch_silver", "watch_gold"]))
    if R.random() < 0.25: acc.append(R.choice(["sunglasses", "sunglasses_sleek", "aviators"]))
    if male and R.random() < 0.15: acc.append(R.choice(["gold_chains", "silver_cross", "cuban_chain"]))
    if not male and R.random() < 0.3: acc.append(R.choice(["fine_pendant", "gold_necklace", "bangles", "pearl_necklace"]))
    if p.get("bottom") in ("baggy_jeans", "trousers", "cargo_pants") and R.random() < 0.5: acc.append("belt")
    if role == "beach" and R.random() < 0.6 and not any("sung" in a or a == "aviators" for a in acc): acc.append(R.choice(["sunglasses", "aviators", "sunglasses_sleek"]))
    if acc: p["accessories"] = acc
    elif "accessories" in p: p.pop("accessories")
    if role == "casual" and R.random() < 0.12: p["hat"] = "baseball_cap"
    if role == "casual" and R.random() < 0.2: p["carry"] = R.choice(["handbag", "backpack", "phone"] if not male else ["backpack", "phone", "briefcase"])
    json.dump({"kind": "ara-character", "version": 1, "params": p}, open(os.path.join(out, "p%02d.json" % (i + 1)), "w"), indent=1)
