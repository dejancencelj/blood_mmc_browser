#pragma once

#ifdef __cplusplus
extern "C" {
#endif

typedef struct sqlite3 PulseState;
typedef void (*PulseRow)(void *target, const char *url, const char *title, int active);
typedef struct {
    int engine, restore, tabs_left, game_performance;
    char home[8193], folder[32768];
} PulsePrefs;

/* UTF-8. Never store drafts, credentials, or private window activity here. */
PulseState *pulse_state_open(const char *path, int private_window, PulsePrefs *prefs);
void pulse_state_close(PulseState *db);
int pulse_set_prefs(PulseState *db, const PulsePrefs *prefs);
int pulse_toggle_bookmark(PulseState *db, const char *url, const char *title);
int pulse_bookmarks(PulseState *db, PulseRow row, void *target);
int pulse_restore(PulseState *db, PulseRow row, void *target);
int pulse_save_tabs(PulseState *db, const char **urls, int count, int selected);
int pulse_valid_url(const char *url);

#ifdef __cplusplus
}
#endif
