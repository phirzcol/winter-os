#pragma once
// Screens of the game, in the order they appear.
// Play to Wanted are the driving game, the ones after that the free city.
enum class Mode { Intro, Menu, HowTo, Settings, View, Loading, Play, Siren, Caught, Wanted, City, CityPaused, CityMap };

// The ways to play, in the order the view screen offers them.
enum Ride : unsigned char { FREE_CITY, ROAD_3D, ROAD_2D, RIDES };
