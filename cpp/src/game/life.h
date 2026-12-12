// Life systems around the two heroes: daily needs (hunger, energy, hygiene), fitness (muscle / body fat that reshape the
// body), criminal reputation, an evidence-based police search (a description of you and your car, a search area around
// where you were last seen; change clothes or ditch the car and they lose you), relationships (Ethan and Sofia with each
// other, and the people of the city) with branching phone conversations whose choices steer the campaign's ending, and a
// social feed in the phone that reacts to what you do. Pure logic: game.cpp draws it and feeds it events.
#pragma once
#include "../core/math.h"
#include "../core/i18n.h"
#include <map>
#include <string>
#include <vector>

namespace nl {

/// a line in both languages; str() picks the current one
struct Text {
    std::string en, ar;
    const std::string& str() const { return L(en, ar.empty() ? en : ar); }
};

struct Contact {
    std::string id;
    Text name, role;
    float friendship = 10;        // 0..100
    bool met = false;
};

struct DialogueChoice {
    Text text;
    float friendship = 0, reputation = 0;
    std::string route;           // campaign ending route this choice leans to (POWER, REDEMPTION, LOYALTY, BETRAYAL, SACRIFICE)
    int next = -1;               // next node, -1 ends
};
struct DialogueNode {
    Text line;                        // what the contact says
    Text altLine;                     // said instead when the condition holds
    std::string cond;                 // "rep>50", "friend>60", "stars>0", "" = none
    std::vector<DialogueChoice> choices;
};
struct Conversation {
    std::string contact;
    Text title;
    float minFriendship = 0;
    std::vector<DialogueNode> nodes;
    bool done = false;
};

struct Post { Text author, text; int likes = 0; float age = 0; };

struct Heat {
    int stars = 0;
    vec3 lastSeen;
    float search = 0;          // search radius (m) around lastSeen
    float unseen = 0;          // seconds since the police last had eyes on you
    vec3 descTop;              // the description witnesses gave: top colour
    int descCar = -1;          // and the car (id) you were in, -1 on foot
    bool tracked = false;      // the car you drive has a working tracker: they always know where it is
};

class Life {
public:
    // needs 0..100, fitness 0..1
    float hunger = 80, energy = 85, hygiene = 90;
    float muscle = 0.25f, fat = 0.2f;
    float reputation = 0;         // criminal reputation 0..100
    // criminal record 0..100: grows with every violent act, fades while you live peacefully; it weighs on the ending
    float record = 0;
    float peaceful = 0;           // game hours since the last crime
    /// 0 clean, 1 minor, 2 known to the police, 3 dangerous, 4 most wanted
    int recordTier() const { return record < 15 ? 0 : record < 35 ? 1 : record < 60 ? 2 : record < 80 ? 3 : 4; }
    /// a kind act (helping someone, a calm job done): the record eases
    void kindness(float amount) { record = record - amount < 0 ? 0 : record - amount; }
    float affinity = 55;          // Ethan <-> Sofia
    int followers = 120;          // social account
    Heat heat;
    std::vector<Contact> contacts;
    std::vector<Conversation> talks;
    std::vector<Post> feed;
    std::map<std::string, int> routeVotes;
    // home: wall colour, floor, furniture level (customisation bought at the home menu)
    int homeWall = 0, homeFloor = 0, homeFurniture = 0;
    std::vector<int> wardrobe = {0};   // owned tops (indices into kTopColors)
    int wearing = 0;                   // the top worn now
    int makeup = 4;   // soft pink by default
    int hairEthan = 0, hairSofia = 0;   // haircuts from the barber (0: the hero's own, n: characters/hair/<hero>_hN.glb)
    int outfitsOwned = 0;            // casual sets bought so far (1..n owned)
    int outfit = 0;                  // Ethan's outfit: 0 the dark suit, 1.. casual sets (kOutfitCount)
    bool penthouse = false;            // owns the hotel penthouse suite
    std::string relics;                // hidden relics found ('1' per index)                    // Sofia's make-up look (store choice; one heroine model)

    void init();
    /// gameHours: in-game time passed; activity: 0 idle, 1 walking, 2 sprinting, 3 swimming / workout
    void update(float dt, float gameHours, int activity);

    // ---- events
    void eat(float amount);                 // amount of a meal 0..1
    void sleep(float hours);
    void shower();
    void workout(float minutes);
    /// a crime seen by `witnesses` people; severity 1..5 stars; top = your top colour; car = car id or -1
    void crime(int severity, vec3 where, int witnesses, vec3 top, int car, const Text& what);
    /// per frame: where you are, what you wear, which car (id or -1); returns true if the police spotted you this frame
    bool police(float dt, vec3 pos, vec3 top, int car, Rng& rng);
    void post(const Text& author, const Text& text, int likes);
    void friendship(const std::string& id, float d);
    Contact* contact(const std::string& id);
    /// the route the conversations leaned to most ("" if none)
    std::string leaningRoute() const;
    bool condition(const std::string& c) const;

    /// how much people fear you 0..1 (reputation and wanted stars)
    float fear() const;
    /// sprint allowed (energy / hunger)
    bool canSprint() const { return energy > 8 && hunger > 5; }

    std::string serialize() const;
    void deserialize(const std::string& s);

private:
    void loadTalks();
};

/// tops sold at the clothes shop / kept in the wardrobe: colour, second colour and print (sRGB; pattern codes as Look)
constexpr int kTopCount = 18;
constexpr int kOutfitCount = 7;
extern const char* kOutfitNames[kOutfitCount];
extern const char* kOutfitNamesAr[kOutfitCount];
/// make-up looks at the beauty store (Sofia): none, nude, red with winged liner, berry smoky, pink, coral
constexpr int kMakeupCount = 6;
extern const char* kMakeupNames[kMakeupCount];
extern const char* kMakeupNamesAr[kMakeupCount];
/// haircuts at the barber: 0 is the hero's own cut, the rest are hair-only rigs grafted onto the hero's skeleton
constexpr int kEthanHairCount = 9, kSofiaHairCount = 8;
extern const char* kEthanHairNames[kEthanHairCount];
extern const char* kEthanHairNamesAr[kEthanHairCount];
extern const char* kSofiaHairNames[kSofiaHairCount];
extern const char* kSofiaHairNamesAr[kSofiaHairCount];
extern const vec3 kTopColors[kTopCount];
extern const vec3 kTopColors2[kTopCount];
extern const int kTopPattern[kTopCount];
extern const char* kTopNames[kTopCount];     // English
extern const char* kTopNamesAr[kTopCount];

}  // namespace nl
