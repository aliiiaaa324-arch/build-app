// Platform-neutral game interface implemented by src/game/game.cpp and driven by each platform layer.
#pragma once
#include "../core/math.h"

namespace nl {

/// one finger on the screen (pixels, origin top-left); ids stay the same while the finger is down
struct TouchPoint { int id = 0; vec2 p; };

struct Input {
    // iPhone: the platform layer fills the fingers and sets touchControls; the game turns them into the fields below
    // through its on-screen joystick and buttons
    bool touchControls = false;
    int touchCount = 0;
    TouchPoint touches[8];
    vec2 move;          // -1..1, x right, y forward
    vec2 look;          // camera drag delta in pixels this frame
    bool sprint = false;
    bool jump = false;
    bool action = false;
    bool enter = false;     // get in / out of a vehicle
    bool switchHero = false;   // swap between the two heroes (Ethan / Sofia)
    bool travel = false;
    bool use = false;          // interact: rob, sleep, shower, sell a car... (E)
    bool phone = false;        // open / close the phone (Tab)
    bool pause = false;        // the settings menu (Esc / Start / the menu button)
    bool camera = false;       // change view (driver's seat / chase camera)       // fly to the other city (Miami <-> New York)
};

/// start-up choices shared by the platform layer and the game (city, hero); kept across a city change
struct GameOptions {
    const char* city = "Miami";   // "Miami" or "NewYork"
    int hero = 0;                 // 0 Ethan, 1 Sofia
};
GameOptions& options();

struct App {
    virtual ~App() = default;
    virtual bool init(int w, int h) = 0;
    virtual void resize(int w, int h) = 0;
    virtual void frame(float dt, const Input& in, unsigned fbo) = 0;
    /// screenshot / test mode: position the camera for a named shot, returns false if unknown
    virtual bool setShot(const char* name) { (void)name; return false; }
    /// true once the game asked to be rebuilt (travel to the other city): the platform deletes and recreates it
    virtual bool wantsRestart() const { return false; }
};

App* createApp();

}  // namespace nl
