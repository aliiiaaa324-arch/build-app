// Body and lifestyle simulation for the playable character: weight gain from food, fat loss and stamina from
// running / swimming / cycling, muscle from workouts (and slow loss without them), hunger, hair and beard growth
// measured in in-game time. The numbers feed real morph targets on the character mesh (heavy / thin / muscle) and
// gameplay: run speed, sprint stamina, jump height and melee strength. Adults do not grow taller: height is fixed.
import { clamp } from './util.js';

export const MENUS = {
  fastfood: [['Double burger + fries', 9, 1250], ['Chicken wrap', 7, 620], ['Garden salad', 6, 280]],
  pizza: [['Large pepperoni pizza', 14, 2200], ['Two slices', 6, 700], ['Caprese salad', 8, 320]],
  cafe: [['Croissant + latte', 7, 520], ['Protein smoothie', 8, 340], ['Black coffee', 3, 5]],
  restaurant: [['Steak dinner', 48, 1100], ['Grilled fish', 42, 620], ['Tasting menu', 120, 1500]],
  streetfood: [['Three tacos', 6, 750], ['Hot dog', 4, 480], ['Fruit cup', 3, 120]],
  supermarket: [['Groceries (home-cooked)', 18, 500]], convenience: [['Energy bar', 2, 230], ['Chips + soda', 4, 650]],
};

export class Body {
  constructor(base = {}) {
    this.fat = base.fat ?? 0.12;          // 0 lean .. 1 obese (relative to the character's modelled build)
    this.muscle = base.muscle ?? 0;       // -1 .. +1 relative to the modelled build
    this.stamina = base.stamina ?? 0.5;   // fitness: how long you can sprint
    this.hunger = base.hunger ?? 0.2;     // 0 full .. 1 starving
    this.hair = base.hair ?? 1;           // hair length multiplier
    this.beard = base.beard ?? 0.35;      // stubble
    this.wind = 1;                        // current breath (sprint meter) 0..1
    this.kcalToday = 0;
    this.dirty = true;
  }
  toJSON() { const { fat, muscle, stamina, hunger, hair, beard } = this; return { fat, muscle, stamina, hunger, hair, beard }; }

  /** realDt in seconds; hours = in-game hours elapsed; act = { speed (m/s), sprint, swim, cycle, driving } */
  update(realDt, hours, act) {
    const days = hours / 24;
    // growth over in-game time: hair ~ +0.12 length per day, stubble fills in ~3 days
    this.hair = clamp(this.hair + days * 0.12, 0.2, 1.8);
    this.beard = clamp(this.beard + days * 0.33, 0, 1);
    // hunger rises over the day, faster when exercising
    const work = act.swim ? 2.2 : act.sprint ? 2.5 : act.speed > 4 ? 1.6 : act.cycle ? 1.4 : act.speed > 1 ? 0.6 : act.driving ? 0.1 : 0;
    this.hunger = clamp(this.hunger + days * 0.9 + work * realDt * 0.0004, 0, 1);
    // calories: exercise burns fat (tuned so ~10 real minutes of running visibly trims a heavy character)
    this.fat = clamp(this.fat - work * realDt * 0.00012, 0, 1);
    // starving burns fat and muscle
    if (this.hunger > 0.85) { this.fat = clamp(this.fat - realDt * 0.00008, 0, 1); this.muscle = clamp(this.muscle - realDt * 0.00004, -1, 1); }
    // cardio builds stamina; muscle slowly fades back without training (over in-game days)
    this.stamina = clamp(this.stamina + (act.sprint || act.swim || act.cycle ? realDt * 0.00025 : 0) - days * 0.01, 0, 1);
    this.muscle = clamp(this.muscle - days * 0.015 * Math.sign(this.muscle), -1, 1);
    // breath: sprinting drains it, heavier bodies tire faster, fitter ones recover quicker
    if (act.sprint) this.wind = clamp(this.wind - realDt * (0.11 + this.fat * 0.12) / (0.6 + this.stamina), 0, 1);
    else this.wind = clamp(this.wind + realDt * (0.06 + this.stamina * 0.08), 0, 1);
    this.dirty = true;
  }
  /** eat a meal; returns a short description of how it affects the body */
  eat(kcal) {
    this.hunger = clamp(this.hunger - kcal / 1600, 0, 1);
    // surplus when already full turns into fat
    const surplus = Math.max(0, kcal - 450) / 1000;
    this.fat = clamp(this.fat + surplus * 0.035, 0, 1);
    this.kcalToday += kcal; this.dirty = true;
    return kcal > 1000 ? 'Heavy meal: weight gain' : kcal > 500 ? 'Filling meal' : 'Light meal';
  }
  workout(kind) {
    if (this.hunger > 0.9) return 'Too hungry to train';
    if (this.wind < 0.2) return 'Out of breath: rest first';
    this.wind = clamp(this.wind - 0.25, 0, 1);
    if (kind === 'weights') { this.muscle = clamp(this.muscle + 0.04, -1, 1); this.fat = clamp(this.fat - 0.006, 0, 1); }
    else { this.stamina = clamp(this.stamina + 0.03, 0, 1); this.fat = clamp(this.fat - 0.015, 0, 1); }
    this.hunger = clamp(this.hunger + 0.04, 0, 1);
    this.dirty = true;
    return kind === 'weights' ? 'Strength +' : 'Stamina +';
  }
  haircut(style) { if (style === 'shave') this.beard = 0; else if (style === 'buzz') this.hair = 0.3; else if (style === 'trim') this.hair = Math.min(this.hair, 0.8); else if (style === 'beardtrim') this.beard = Math.min(this.beard, 0.4); this.dirty = true; }

  // ---- gameplay effects
  get runSpeed() { return 6.2 * (1 - this.fat * 0.28 + this.muscle * 0.04) * (this.hunger > 0.9 ? 0.85 : 1); }
  get sprintSpeed() { return this.runSpeed * (1.22 + this.stamina * 0.1); }
  get jump() { return 4.6 * (1 - this.fat * 0.3 + this.muscle * 0.05); }
  get strength() { return 0.8 + Math.max(0, this.muscle + 0.3) * 0.6; }
  apply(h) { if (!this.dirty) return; h.setBody(this); this.dirty = false; }
  label() {
    const f = this.fat < 0.1 ? 'Lean' : this.fat < 0.3 ? 'Fit' : this.fat < 0.55 ? 'Chubby' : 'Overweight';
    const m = this.muscle > 0.4 ? ', muscular' : this.muscle < -0.4 ? ', weak' : '';
    return f + m;
  }
}
