#pragma once
#include <stddef.h>
#include "game-covers.h"
#include "pulse-version.h"

/* Each JPEG in games/ is embedded at build time as cover_<filename>. */
typedef struct {
    const char *title, *url;
    const unsigned char *cover;
    size_t bytes;
} PulseGame;

#define GAME(title, url, image) {title, url, cover_##image, sizeof(cover_##image)}
static const PulseGame pulse_games[] = {
    GAME("Grand šverc avto LJ", "https://grandsverc.com/", grandsverc),
};
#undef GAME
enum { pulse_game_count = sizeof(pulse_games) / sizeof(pulse_games[0]) };
#define PULSE_VERSION_LABEL PULSE_VERSION "  ·  Blood " PULSE_BLOOD_VERSION
