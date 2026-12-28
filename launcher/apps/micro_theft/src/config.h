#pragma once
// All tuning values live here. Pins are in the board file (see src/board.h).

// ---------- Display extras --------------------------------------------------
#define SHOW_FPS  0            // 1 = frame counter at the bottom of the screen
#define DEBUG_LOG 0            // 1 = print lane changes, hits and police to the serial port

// ---------- Intro -----------------------------------------------------------
#define INTRO_SPEED      1.3f  // grid and palm speed
#define LOADING_SECONDS  3.0f  // all pictures of the loading screen together

// ---------- Game ------------------------------------------------------------
#define ROAD_SPEED_START 100.0f   // px per second
#define ROAD_SPEED_MAX   280.0f
#define ROAD_SPEED_RAMP  4.0f     // px per second, added every second
#define TRAFFIC_SPEED_MIN 40.0f   // traffic drives at a random speed between these two,
#define TRAFFIC_SPEED_MAX 68.0f   // so the road speed minus this is how fast you close in
#define SPAWN_START      1.8f     // seconds between cars at the start
#define SPAWN_MIN        0.45f
#define SPAWN_RAMP       0.024f   // seconds removed from the gap every second
#define TAXI_PERCENT     20       // share of taxis in normal traffic
#define FIRST_POLICE_MIN 1.5f     // first police warning comes at a random second in this range;
#define FIRST_POLICE_MAX 4.5f     // the car shows up ~1 s later (MAX 0 = off)
#define POLICE_AFTER     8.0f     // no random police before this many seconds
#define POLICE_CHANCE    0.12f    // chance per spawn
#define POLICE_PER_STAR  0.06f    // extra chance per wanted star
#define POLICE_WARNING   1.0f     // siren lights shown before police arrive
#define POLICE_SPEED_START 35.0f  // how fast police catch up at the start (px per second)
#define POLICE_SPEED_MAX   80.0f
#define POLICE_SPEED_RAMP  0.6f   // added every second
#define POLICE_GAP       40.0f    // police keep this distance behind a blocking car
#define YIELD_SPEED      70.0f    // how fast cars move out of the police lane
#define LANE_SLIDE       12.0f    // how fast your car slides to the next lane
#define MAX_STARS        5        // this many crashes ends the run (wanted)
#define SIREN_SECONDS    1.4f     // flashing lights before the wanted screen
#define CAUGHT_SECONDS   1.0f     // the catch stays on screen this long before the caught screen

// ---------- Coins -----------------------------------------------------------
#define COIN_GAP_MIN     2.0f     // seconds between coin rows, picked at random
#define COIN_GAP_MAX     4.5f     // between these two
#define COIN_ROW         3        // coins in a row
#define COIN_SPACING     36.0f    // px between coins in a row

// ---------- Stars on the road -----------------------------------------------
// A white star takes one wanted star away, a blue super star takes all of them.
// They only appear while you have wanted stars.
#define STAR_GAP_MIN     9.0f     // seconds between road stars, picked at random
#define STAR_GAP_MAX     16.0f    // between these two
#define SUPER_STAR_PERCENT 20     // share of road stars that are blue super stars

// ---------- 3D view ---------------------------------------------------------
#define VIEW_3D_DEFAULT  1        // view on the first start: 1 = chase camera (3D), 0 = top-down (2D)
#define PLACE_DEFAULT    1        // where the 3D road runs: 0 = highway, 1 = beach, 2 = city
#define TIME_DEFAULT     1        // time of day there: 0 = day, 1 = sunset, 2 = night
#define SPEED_3D         2.0f     // the 3D road is this much faster and longer than the 2D one
#define AHEAD_3D         600.0f   // how far ahead cars and coins appear in 3D (game px)
#define CURVE_MAX        0.0016f  // how hard the 3D road bends (0 = straight)

// ---------- Free city -------------------------------------------------------
// Distances are in streets: 1 = the width of a street, from house to house.
#define WORLD_FPS        40       // pictures per second (silky 40 FPS on P4/S31/PC)
#define WORLD_DEFAULT    1        // 1 = the free city is the first choice after Play, on boards that have it
#define WORLD_SPEED      0.58f    // your car, per second
#define WORLD_SPEED_TURN 0.4f     // the same in a turn
#define WORLD_TRAFFIC    40       // max cars capacity (active count scales 16..40 with Quality)
#define WORLD_PEOPLE     17       // max unique pedestrians (18 unique sprites; scales 10..17 with Quality)
#define WORLD_STAR_SECONDS   15.0f   // until one wanted star goes away
#define WORLD_COP_EVERY      2.5f    // seconds between two new police cars
#define WORLD_HOLD_SECONDS   1.4f    // standing next to a police car for this long = caught
#define WORLD_HITS           3       // the police hit you this often = caught
#define WORLD_CAUGHT_SECONDS 3.0f    // the message stays this long
#define WORLD_DAY_SECONDS    288.0f  // a whole day at normal speed
