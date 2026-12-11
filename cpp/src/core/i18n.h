// Language: the game is in English; Arabic is an optional translation (phone > Settings, or --lang=ar).
// Every player-facing string goes through L(english, arabic).
#pragma once
#include <string>

namespace nl {

enum class Lang { EN = 0, AR = 1 };
Lang& language();
/// subtitles of the story scenes (on by default; phone > Settings, settings.ini on PC)
bool& subtitles();
/// graphics preset the player picked in Settings (-1 = not chosen: the device default)
int& savedQuality();
/// phone driving controls: 0 analogue stick, 1 arrows + pedals, 2 steering wheel + pedals
int& driveControls();
inline bool arabic() { return language() == Lang::AR; }
inline const char* L(const char* en, const char* ar) { return arabic() ? ar : en; }
inline const std::string& L(const std::string& en, const std::string& ar) { return arabic() ? ar : en; }
/// folder for settings and saves (Documents on iOS, the home folder elsewhere)
std::string userDir();
void loadLanguage();
void saveLanguage();

}  // namespace nl
