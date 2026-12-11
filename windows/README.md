# NEON LEGACY — Windows (PC)

## التشغيل / How to run
1. من GitHub: **Code → Download ZIP** (يحمّل اللعبة كاملة مع ملفاتها).
2. فك الضغط، وافتح مجلد `windows` وشغّل `NeonLegacy.exe`.

The exe finds the game data in `../cpp/assets`, `../web/assets` and `../godot/assets`, so keep the repository layout.

## المتطلبات / Requirements
- Windows 10/11 64-bit, a GPU with OpenGL 3.3.

## الإعدادات / Settings (`settings.ini`, created on first run)
| key | values |
|---|---|
| quality | low, medium, high, ultra, max |
| upscaler | off, taau, dlss (DLSS needs Vulkan/DX12; on this OpenGL build it falls back to TAAU) |
| scale | auto, or 0.5 – 1.5 (above 1 = supersampling) |
| shadows / ssao / ssr / sunshafts | on, off |
| sharpen | 0 – 1 |
| fullscreen / vsync | on, off |
| width / height / language | e.g. 1920 / 1080 / ar |
| subtitles | on, off (story subtitles; also in the phone: Settings) |

## المودات / Mods
Make a folder `windows/mods/<name>/` and put files with the same paths as in `cpp/assets` (for example `vehicles/car.glb`). A mod's file replaces the game's.

## التحكم / Controls
Mouse + WASD, Space jump, E use, F enter car, Shift sprint, click to capture the mouse, Esc to release, F11 fullscreen.
Xbox controller: A jump, X use, Y enter, B/LT sprint, RT action, LB switch hero, right stick camera, Back phone.
