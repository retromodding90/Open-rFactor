/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The session's weather handed to the physics: what weather.c computes (the air and the track's temperatures, the rain,
   the wetness on and off the path and its lateral table) given to the physics' laws through phys_set_weather. Written
   once for the race (race_weather.c, race_session.c, race_net.c call it after each change of the weather) and for the
   physics harness (tools/simtest/sim.c), which runs weather.c and the physics without the race. */
#pragma once

#include "physics.h"
#include "weather.h"

#include <string.h>

static inline void weather_push(void) {
    WeatherState w;
    PhysWeather p;
    weather_state(&w);
    p.air = w.air;
    p.track = w.track;
    p.rain = w.rain;
    p.wet_on = w.wet_on;
    p.wet_off = w.wet_off;
    memcpy(p.lat, w.lat, sizeof(p.lat));
    phys_set_weather(&p);
}
