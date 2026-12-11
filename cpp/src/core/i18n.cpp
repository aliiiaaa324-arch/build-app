#include "i18n.h"
#include <cstdlib>
#include <fstream>
#include <sys/stat.h>

namespace nl {

Lang& language() { static Lang l = Lang::EN; return l; }
bool& subtitles() { static bool s = true; return s; }
int& savedQuality() { static int q = -1; return q; }
int& driveControls() { static int d = 0; return d; }

std::string userDir() {
    const char* home = std::getenv("HOME");
    if (!home) home = std::getenv("USERPROFILE");   // Windows
    std::string base = home ? home : ".";
    struct stat st;
    if (stat((base + "/Documents").c_str(), &st) == 0 && S_ISDIR(st.st_mode)) base += "/Documents";
    return base;
}

void loadLanguage() {
    std::ifstream f(userDir() + "/neon_legacy_settings.txt");
    std::string k, v;
    while (f >> k >> v)
        {
        if (k == "language") language() = v == "ar" ? Lang::AR : Lang::EN;
        if (k == "subtitles") subtitles() = v != "off";
        if (k == "quality") savedQuality() = std::atoi(v.c_str());
        if (k == "drive") driveControls() = std::atoi(v.c_str()) % 3;
    }
}

void saveLanguage() {
    std::ofstream f(userDir() + "/neon_legacy_settings.txt");
    f << "language " << (arabic() ? "ar" : "en") << "\n";
    f << "subtitles " << (subtitles() ? "on" : "off") << "\n";
    if (savedQuality() >= 0) f << "quality " << savedQuality() << "\n";
    f << "drive " << driveControls() << "\n";
}

}  // namespace nl
