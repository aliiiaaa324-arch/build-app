// The NEON LEGACY campaign: 93 main and 50 side missions, 6 chapters and 4 endings, read from the owner's campaign
// file (assets/campaign/neon_legacy_campaign.json). A native C++ port of the pack's campaign director (requirements,
// chapter progression, route flags, ending resolution) plus the in-world part the pack leaves to the game: every mission
// gets three places in its city (briefing, key objective, extraction / giver, challenge, reward) on real streets,
// chosen deterministically from the mission id, so the same mission is always in the same place.
#pragma once
#include "../core/math.h"
#include "../world/city.h"
#include <map>
#include <set>
#include <string>
#include <vector>

namespace nl {

struct SceneLine { std::string who, en, ar; };

struct Mission {
    std::string id, type, title, protagonist, city, summary, chapterTitle, activity, unlock;
    std::string titleAr, summaryAr, chapterTitleAr, contact;   // contact: RICKY / NUWAIR / KANE / VALE or empty
    std::vector<std::string> objectivesAr;
    std::vector<SceneLine> scene;                              // played as subtitles when the mission starts
    /// title / objective / summary in the current language
    std::string name() const;
    std::string objective(int k) const;
    std::string about() const;
    int chapter = 1, reward = 0, minutes = 0;
    bool main = true, repeatable = false;
    std::vector<std::string> objectives, requires;
    vec3 at[3];   // world places of the three objectives
};

struct Chapter { int number; std::string title, city, summary, titleAr, summaryAr; };
struct Ending { std::string id, title, route, description, epilogue; std::vector<std::string> requirements; std::string titleAr, descriptionAr; };

struct StoryCharacter { std::string name, nameAr, model; };

class Campaign {
public:
    std::map<std::string, StoryCharacter> cast;
    /// a speaker's display name in the current language
    std::string speaker(const std::string& who) const;
    bool load();
    /// place every mission's three objectives on the streets of its city
    void place(const City& city);

    std::vector<Mission> missions;
    std::vector<Chapter> chapters;
    std::vector<Ending> endings;
    std::set<std::string> done;
    std::map<std::string, std::string> routeFlags;
    int chapter = 1;          // current chapter (advances when all its main missions are done)
    int active = -1;          // mission in progress
    int stage = 0;            // objective in progress (0..2)
    int ending = -1;          // resolved ending once the last main mission is done

    bool requirementsMet(int i) const;
    /// can be started now: requirements met, in a chapter the story has reached, not done (or repeatable)
    bool available(int i) const;
    /// the protagonist the mission needs: 0 Ethan, 1 Sofia, -1 either
    int hero(int i) const;
    void start(int i);
    /// the current objective was reached; returns true when that finished the mission
    bool advance();
    void abandon() { active = -1; stage = 0; }
    int mainDone() const;
    int sideDone() const;
    /// the ending chosen by the route flag "final_route" (POWER / REDEMPTION / LOYALTY / BETRAYAL / SACRIFICE)
    int resolveEnding() const;

    bool save(const std::string& path) const;
    bool restore(const std::string& path);
    static std::string savePath();

private:
    int find(const std::string& id) const;
    void updateChapter();
};

/// an objective line in the current language (the pack is in English)
std::string objectiveText(const std::string& en);

}  // namespace nl
