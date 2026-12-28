/*
 * main.cpp — Micro Theft ESP32 ported to Universal PAPP ABI
 * (ESP32-P4 7"/5", ESP32-S31 4.3", and PC Launcher).
 *
 * Original game: https://github.com/mtesp32/game (MIT License)
 * PAPP port: 400x240 widescreen Miami-neon cockpit, analog gamepad + D-Pad +
 * keyboard + multi-touch controls, SD preferences persistence, 40 FPS Free City.
 */
#include "papp/papp.h"
#include "Preferences.h"
#include "src/config.h"
#include "src/board.h"
#include "src/gfxutil.h"
#include "src/sprite.h"
#include "src/sprites.h"
#include "src/intro.h"
#include "src/game.h"
#include "src/loading.h"
#include "src/view3d.h"
#include "src/menu.h"
#include "src/mode.h"
#if HAS_WORLD
#include "src/world/world.h"
#include "src/world/settings.h"
#endif

extern "C" {
PAPP_MANIFEST(.id = "winter.micro_theft", .name = "Micro Theft", .version = PAPP_APP_VERSION, .main_stack = 16384);
}

// ---------- Screens ---------------------------------------------------------
static Mode mode = Mode::Intro;
static float modeT = 0;
static bool paused = false;
static Mode afterSiren = Mode::Wanted;
static Preferences prefs;
static const Ride FIRST_RIDE = HAS_WORLD ? FREE_CITY : ROAD_3D;
static int ride = FIRST_RIDE;
static Mode settingsFrom = Mode::Menu;
static bool howCity = false;
static bool mapFromQuick = false;

// ---------- The free city ----------------------------------------------------
#if HAS_WORLD
static bool inCity = false;
static const Sprite *onTop = nullptr;

static void fullFrame() {
    if (inCity) board::waitForDisplay();
    inCity = false;
    gfx = board::canvas;
}
static uint8_t *cityFrame() {
    inCity = true;
    onTop = nullptr;
    return board::smallFrame();
}
static void beginCity() { world::init(); }
static void drawCity(bool hud) { world::render(cityFrame(), hud); }
static void updateCity(float dt, int clicks) { world::update(dt, clicks); }
static void cruiseCity(float dt) {
    world::byItself = true;
    world::update(dt);
}
static void startCity() {
    world::reset();
    world::byItself = false;
}
static void leaveCity() { world::reset(); }
static void openCityMap() { world::openMap(); }
static void drawCityMap(float dt, int clicks) {
    world::zoomMap(clicks, dt);
    world::renderMap(cityFrame());
}
static void wakeCity() { world::startSky(); }
static void drawStart(float dt) {
    if (world::stillStart) {
        fullFrame();
        intro::renderScene(dt);
        return;
    }
    cruiseCity(dt);
    world::sunsetSky();
    drawCity(false);
    onTop = menu::LAYOUTS[screen::shape()].logo;
}
static void showCity() {
    static uint32_t next = 0;
    if (next == 0) next = micros();
    const int32_t step = 1000000 / WORLD_FPS;
    const int32_t left = (int32_t)(next - micros());
    if (left > 2000) delay((uint32_t)(left / 1000 - 1));
    while ((int32_t)(next - micros()) > 0) {}
    if ((int32_t)(micros() - next) > step) next = micros();
    next += (uint32_t)step;
    const menu::Layout &L = menu::LAYOUTS[screen::shape()];
    if (onTop) board::showSmall(world::rgb, onTop, screen::cx - onTop->w / 2 + L.logoX, screen::cy + L.logoY - onTop->h / 2);
    else board::showSmall(world::rgb, nullptr, 0, 0);
}
#endif

// ---------- The road -----------------------------------------------------------
static void drawGame(uint32_t ms, bool hud) {
    fullFrame();
    if (game::view3d) view3d::render(ms, hud);
    else game::render(ms, hud);
}
static void pickRide(int r) {
    ride = r;
    game::setView3d(ride != ROAD_2D);
}
static void drawRide(float dt, uint32_t ms) {
    if (ride == FREE_CITY) {
        cruiseCity(dt);
        drawCity(false);
    } else {
        game::cruise(dt);
        drawGame(ms, false);
    }
}
static const Sprite &rideName() {
    if (ride == FREE_CITY) return SPR_FREE_CITY;
    if (HAS_WORLD) return ride == ROAD_3D ? SPR_DRIVE_3D : SPR_DRIVE_2D;
    return ride == ROAD_3D ? SPR_MODE_3D : SPR_MODE_2D;
}
static const Sprite &rideHint() {
    if (HAS_WORLD) return SPR_TURN_CHANGE;
    return ride == ROAD_3D ? SPR_TURN_2D : SPR_TURN_3D;
}

static void keep(const char *key, bool value) {
    if (!prefs.isKey(key) || prefs.getBool(key) != value) prefs.putBool(key, value);
}
static void keepRide() {
    if (HAS_WORLD) keep("free", ride == FREE_CITY);
    if (ride != FREE_CITY) keep("view3d", ride == ROAD_3D);
}
static int keptRide() {
    if (HAS_WORLD && prefs.getBool("free", WORLD_DEFAULT)) return FREE_CITY;
    return prefs.getBool("view3d", VIEW_3D_DEFAULT) ? ROAD_3D : ROAD_2D;
}

// ---------- Changing the screen -------------------------------------------------
static void setMode(Mode m) {
    mode = m;
    modeT = 0;
    paused = false;
    game::endChoice = 0;
    if (m == Mode::Intro) intro::reset();
    if (m == Mode::View || (m == Mode::Settings && settingsFrom == Mode::Menu)) wakeCity();
    if (m == Mode::HowTo) howCity = HAS_WORLD;
    if (m == Mode::Loading) loading::next();
    if (m == Mode::Play || m == Mode::View || m == Mode::Settings) game::reset();
}
static void startRide() {
    if (ride == FREE_CITY) startCity();
    setMode(ride == FREE_CITY ? Mode::City : Mode::Play);
}

// ---------- Pause menus ---------------------------------------------------------
static const Sprite *const ROAD_PAUSE[] = {&SPR_PAUSE_RESUME, &SPR_PAUSE_RESTART, &SPR_PAUSE_EXIT};
enum { ROAD_RESUME, ROAD_RESTART, ROAD_EXIT, ROAD_CHOICES };
static const Sprite *const CITY_PAUSE[] = {&SPR_PAUSE_RESUME, &SPR_PAUSE_MAP, &SPR_PAUSE_SETTINGS, &SPR_PAUSE_EXIT};
enum { CITY_RESUME, CITY_MAP, CITY_SETTINGS, CITY_EXIT, CITY_CHOICES };

// ---------- Settings --------------------------------------------------------------
static void openSettings(Mode from) {
    settingsFrom = from;
    if (from == Mode::Menu) menu::openSettings(world::SETTINGS);
    else menu::openSettings(world::PAUSE_SETTINGS);
    setMode(Mode::Settings);
}
static void loadSettings() {
    uint8_t stored[world::KEPT_COUNT];
    world::loadSettings(stored, prefs.getBytes("city", stored, sizeof stored));
}
static void applySettings() {
    world::applySettings();
    uint8_t stored[world::KEPT_COUNT];
    world::storeSettings(stored);
    prefs.putBytes("city", stored, sizeof stored);
}
static void drawCitySettings(float dt) {
    const bool waiting = settingsFrom == Mode::CityPaused;
    if (!waiting) cruiseCity(dt);
    drawCity(waiting || world::showClock);
}
static void drawSettings(float dt, uint32_t ms) {
    if (HAS_WORLD && menu::lines[menu::setting].value != &city::place) {
        drawCitySettings(dt);
    } else {
        fullFrame();
        game::cruise(dt);
        view3d::render(ms, false);
    }
    menu::renderSettings();
}

static void updateFps() {
    static uint32_t t0 = 0;
    static uint32_t logT0 = 0;
    static int frames = 0;
    if (t0 == 0) { t0 = millis(); logT0 = t0; }
    frames++;
    uint32_t now = millis();
    if (now - t0 >= 500) {
        int fps = (int)(frames * 1000 / (now - t0));
        board::setDisplayFps(fps);
        frames = 0;
        t0 = now;
        if (now - logT0 >= 2500) {
            logT0 = now;
            papp_log("mtesp32: Q=%s (%dx%d) %d fps", world::QUALITY_NAMES[world::quality], world::W, world::H, fps);
        }
    }
}

extern "C" int main(void) {
    board::begin();

    prefs.begin("mtesp32", false);
    city::place = min<int>(prefs.getUChar("place", PLACE_DEFAULT), city::PLACES - 1);
    world::quality = board::defaultQuality();
    loadSettings();
    intro::init();
    view3d::init();
    beginCity();
    world::applyQualityTier();
    pickRide(keptRide());
    setMode(HAS_WORLD ? Mode::Menu : Mode::Intro);

    uint32_t last = micros();

    while (!board::exitWanted()) {
        uint32_t now = micros();
        float dt = min(0.05f, (now - last) / 1e6f);
        if (dt <= 0.0f) dt = 0.001f;
        last = now;
        modeT += dt;

        board::setDriveMode(mode == Mode::City, mode == Mode::Play && !paused);

        bool mayTurn = mode == Mode::Intro || mode == Mode::Menu || mode == Mode::HowTo ||
                       mode == Mode::Settings || mode == Mode::View;
        if (board::update(mayTurn)) {
            intro::layout();
            view3d::layout();
        }
        int  clicks = board::takeClicks();
        bool press  = board::takePress();
        bool back   = board::takeBack();
        bool mapKey = board::takeMapKey();
        int  tapX = -1, tapY = -1;
        bool tapped = board::takeMenuTap(tapX, tapY);
        uint32_t ms = millis();

        switch (mode) {
            case Mode::Intro:
                intro::render(dt);
                if (press || back || tapped) { menu::reset(); setMode(Mode::Menu); }
                break;

            case Mode::Menu: {
                drawStart(dt);
                menu::render(board::batteryPercent(), !inCity);
                menu::Choice mc = tapped ? menu::tapMain(tapX, tapY) : menu::update(clicks, press);
                switch (mc) {
                    case menu::START: setMode(Mode::View); break;
                    case menu::SHOW_HOW_TO: setMode(Mode::HowTo); break;
                    case menu::SHOW_SETTINGS: openSettings(Mode::Menu); break;
                    default: break;
                }
                break;
            }

            case Mode::HowTo:
                fullFrame();
                if (HAS_WORLD && (clicks % 2)) howCity = !howCity;
                menu::renderHowTo(howCity);
                if (press || back || tapped) setMode(Mode::Menu);
                break;

            case Mode::Settings: {
                if (back) { setMode(settingsFrom); break; }
                menu::Change change = tapped ? menu::tapSettings(tapX, tapY) : menu::updateSettings(clicks, press);
                if (change == menu::DONE) { setMode(settingsFrom); break; }
                if (change == menu::CHANGED) {
                    applySettings();
                    prefs.putUChar("place", city::place);
                    view3d::layout();
                }
                drawSettings(dt, ms);
                break;
            }

            case Mode::View:
                if (back) { setMode(Mode::Menu); break; }
                if (tapped) {
                    /* Tap top panel switches ride; tap bottom half starts! */
                    if (tapY < 115) clicks += (tapX < screen::cx) ? -1 : 1;
                    else press = true;
                }
                if (clicks) pickRide(FIRST_RIDE + wrapIndex(ride - FIRST_RIDE + clicks, RIDES - FIRST_RIDE));
                drawRide(dt, ms);
                menu::renderView(rideName(), rideHint(), modeT);
                if (press) {
                    keepRide();
                    setMode(Mode::Loading);
                }
                break;

            case Mode::Loading:
                fullFrame();
                loading::render(modeT);
                if (press || back || tapped || modeT > LOADING_SECONDS) startRide();
                break;

            case Mode::Play:
                if (paused) {
                    if (tapped && menu::tapPause(tapX, tapY, ROAD_CHOICES) >= 0) press = true;
                    if (back) { paused = false; clicks = 0; }
                    else {
                        menu::choice = wrapIndex(menu::choice + clicks, ROAD_CHOICES);
                        if (press && menu::choice == ROAD_EXIT) { menu::reset(); setMode(Mode::Menu); break; }
                        if (press && menu::choice == ROAD_RESTART) setMode(Mode::Play);
                        else if (press) paused = false;
                    }
                    if (paused) { drawGame(ms, true); menu::renderPause(ROAD_PAUSE, ROAD_CHOICES); break; }
                    clicks = 0;
                } else if (press) {
                    paused = true;
                    menu::choice = ROAD_RESUME;
                    drawGame(ms, true);
                    menu::renderPause(ROAD_PAUSE, ROAD_CHOICES);
                    break;
                }
                switch (game::update(dt, clicks)) {
                    case game::CAUGHT: afterSiren = Mode::Caught; setMode(Mode::Siren); break;
                    case game::WANTED: afterSiren = Mode::Wanted; setMode(Mode::Siren); break;
                    default: break;
                }
                drawGame(ms, true);
                break;

            case Mode::Siren:
                drawGame(ms, true);
                game::drawSirenRing(ms);
                if (modeT > (afterSiren == Mode::Caught ? CAUGHT_SECONDS : SIREN_SECONDS)) setMode(afterSiren);
                break;

            case Mode::Caught:
            case Mode::Wanted:
                game::endChoice = wrapIndex(game::endChoice + clicks, 2);
                if (mode == Mode::Caught) game::renderCaught(modeT);
                else game::renderWanted(modeT);
                if (back && modeT > 0.4f) { menu::reset(); setMode(Mode::Menu); }
                else if ((press || tapped) && modeT > 0.6f) {
                    if (game::endChoice == 0) setMode(Mode::Play);
                    else { menu::reset(); setMode(Mode::Menu); }
                }
                break;

            case Mode::City:
                if (mapKey) {
                    mapFromQuick = true;
                    openCityMap();
                    setMode(Mode::CityMap);
                    break;
                }
                if (press) {
                    menu::choice = CITY_RESUME;
                    setMode(Mode::CityPaused);
                    clicks = 0;
                }
                updateCity(dt, clicks);
                drawCity(true);
                break;

            case Mode::CityPaused:
                if (back) { setMode(Mode::City); break; }
                if (tapped && menu::tapPause(tapX, tapY, CITY_CHOICES) >= 0) press = true;
                menu::choice = wrapIndex(menu::choice + clicks, CITY_CHOICES);
                drawCity(true);
                menu::renderPause(CITY_PAUSE, CITY_CHOICES);
                if (!press) break;
                switch (menu::choice) {
                    case CITY_RESUME: setMode(Mode::City); break;
                    case CITY_MAP: mapFromQuick = false; openCityMap(); setMode(Mode::CityMap); break;
                    case CITY_SETTINGS: openSettings(Mode::CityPaused); break;
                    case CITY_EXIT: leaveCity(); menu::reset(); setMode(Mode::Menu); break;
                }
                break;

            case Mode::CityMap:
                drawCityMap(dt, clicks);
                if (press || back || mapKey || tapped) setMode(mapFromQuick ? Mode::City : Mode::CityPaused);
                break;
        }

        updateFps();
        if (inCity) showCity();
        else board::show();
    }

    board::shutdown();
    return 0;
}
