#include "state.h"
#include <string.h>
#ifdef _WIN32
#include <winsqlite/winsqlite3.h>
#else
#include <sqlite3.h>
#endif

static int run(PulseState *db, const char *sql) {
    return db && sqlite3_exec(db, sql, NULL, NULL, NULL) == SQLITE_OK;
}

static sqlite3_stmt *prepare(PulseState *db, const char *sql) {
    sqlite3_stmt *s = NULL;
    return db && sqlite3_prepare_v2(db, sql, -1, &s, NULL) == SQLITE_OK ? s : NULL;
}

static const char *field(sqlite3_stmt *s, int i, size_t max) {
    const char *value = (const char *)sqlite3_column_text(s, i);
    size_t n = (size_t)sqlite3_column_bytes(s, i);
    return value && n <= max && strlen(value) == n ? value : "";
}

static int bind_text(sqlite3_stmt *s, int i, const char *value) {
    return sqlite3_bind_text(s, i, value, -1, SQLITE_TRANSIENT) == SQLITE_OK;
}

PulseState *pulse_state_open(const char *path, int private_window, PulsePrefs *prefs) {
    PulseState *db = NULL;
    memset(prefs, 0, sizeof(*prefs));
    prefs->restore = 1;
    prefs->game_performance = 1;
    int flags = private_window ? SQLITE_OPEN_READONLY : SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE;
    if (sqlite3_open_v2(path, &db, flags, NULL) != SQLITE_OK) goto fail;
    sqlite3_busy_timeout(db, 1000);
    if (!private_window && !run(db,
        "CREATE TABLE IF NOT EXISTS bookmarks(url TEXT PRIMARY KEY, title TEXT NOT NULL);"
        "CREATE TABLE IF NOT EXISTS tabs(url TEXT NOT NULL, selected INTEGER NOT NULL);"
        "CREATE TABLE IF NOT EXISTS prefs(id INTEGER PRIMARY KEY, engine INTEGER, "
        "restore INTEGER, home TEXT, folder TEXT, tabs_left INTEGER NOT NULL DEFAULT 0,"
        "game_performance INTEGER NOT NULL DEFAULT 1);")) goto fail;
    // Private windows can read older profiles but must never migrate them.
    int has_layout = sqlite3_table_column_metadata(db, NULL, "prefs", "tabs_left",
                                                   NULL, NULL, NULL, NULL, NULL) == SQLITE_OK;
    if (!has_layout && !private_window) {
        if (!run(db, "ALTER TABLE prefs ADD COLUMN tabs_left INTEGER NOT NULL DEFAULT 0")) goto fail;
        has_layout = 1;
    }
    int has_game = sqlite3_table_column_metadata(db, NULL, "prefs", "game_performance",
                                                NULL, NULL, NULL, NULL, NULL) == SQLITE_OK;
    if (!has_game && !private_window) {
        if (!run(db, "ALTER TABLE prefs ADD COLUMN game_performance INTEGER NOT NULL DEFAULT 1")) goto fail;
        has_game = 1;
    }
    sqlite3_stmt *s = prepare(db, !has_layout ?
        "SELECT engine,restore,home,folder,0,1 FROM prefs WHERE id=1" : !has_game ?
        "SELECT engine,restore,home,folder,tabs_left,1 FROM prefs WHERE id=1" :
        "SELECT engine,restore,home,folder,tabs_left,game_performance FROM prefs WHERE id=1");
    if (!s) goto fail;
    if (sqlite3_step(s) == SQLITE_ROW) {
        int engine = sqlite3_column_int(s, 0);
        prefs->engine = engine >= 0 && engine <= 2 ? engine : 0;
        prefs->restore = sqlite3_column_int(s, 1) != 0;
        prefs->tabs_left = sqlite3_column_int(s, 4) == 1;
        prefs->game_performance = sqlite3_column_int(s, 5) == 1;
        const char *home = field(s, 2, sizeof(prefs->home)-1);
        const char *folder = field(s, 3, sizeof(prefs->folder)-1);
        if (pulse_valid_url(home)) memcpy(prefs->home, home, strlen(home)+1);
        memcpy(prefs->folder, folder, strlen(folder)+1);
    }
    sqlite3_finalize(s);
    if (private_window) {
        prefs->restore = 0;
        prefs->home[0] = 0;
    }
    return db;
fail:
    sqlite3_close(db);
    return NULL;
}

void pulse_state_close(PulseState *db) { sqlite3_close(db); }

static int finish(PulseState *db, int ok) {
    if (ok && run(db, "COMMIT")) return 1;
    run(db, "ROLLBACK");
    return 0;
}

int pulse_set_prefs(PulseState *db, const PulsePrefs *p) {
    if (p->engine < 0 || p->engine > 2 || (*p->home && !pulse_valid_url(p->home))) return 0;
    if (!run(db, "BEGIN IMMEDIATE")) return 0;
    sqlite3_stmt *s = prepare(db, "INSERT OR REPLACE INTO prefs "
        "(id,engine,restore,home,folder,tabs_left,game_performance) VALUES(1,?,?,?,?,?,?)");
    int ok = s && sqlite3_bind_int(s, 1, p->engine) == SQLITE_OK &&
        sqlite3_bind_int(s, 2, p->restore) == SQLITE_OK && bind_text(s, 3, p->home) &&
        bind_text(s, 4, p->folder) && sqlite3_bind_int(s, 5, p->tabs_left) == SQLITE_OK &&
        sqlite3_bind_int(s, 6, p->game_performance) == SQLITE_OK &&
        sqlite3_step(s) == SQLITE_DONE;
    sqlite3_finalize(s);
    return finish(db, ok && (p->restore || run(db, "DELETE FROM tabs")));
}

int pulse_toggle_bookmark(PulseState *db, const char *url, const char *title) {
    if (!pulse_valid_url(url) || !run(db, "BEGIN IMMEDIATE")) return 0;
    sqlite3_stmt *s = prepare(db, "DELETE FROM bookmarks WHERE url=?");
    int ok = s && bind_text(s, 1, url) && sqlite3_step(s) == SQLITE_DONE;
    sqlite3_finalize(s);
    if (ok && !sqlite3_changes(db)) {
        s = prepare(db, "INSERT INTO bookmarks VALUES(?,?)");
        ok = s && bind_text(s, 1, url) &&
            bind_text(s, 2, strlen(title) <= 1024 ? title : "") && sqlite3_step(s) == SQLITE_DONE;
        sqlite3_finalize(s);
    }
    return finish(db, ok);
}

static int each(PulseState *db, const char *sql, PulseRow row, void *target) {
    sqlite3_stmt *s = prepare(db, sql);
    if (!s) return 0;
    int rc;
    while ((rc = sqlite3_step(s)) == SQLITE_ROW) {
        const char *url = field(s, 0, 8192);
        if (pulse_valid_url(url)) row(target, url, field(s, 1, 1024), sqlite3_column_int(s, 2));
    }
    sqlite3_finalize(s);
    return rc == SQLITE_DONE;
}

int pulse_bookmarks(PulseState *db, PulseRow row, void *target) {
    return each(db, "SELECT url,title,0 FROM bookmarks ORDER BY rowid DESC", row, target);
}

int pulse_restore(PulseState *db, PulseRow row, void *target) {
    return each(db, "SELECT url,'',selected FROM tabs ORDER BY rowid", row, target);
}

int pulse_save_tabs(PulseState *db, const char **urls, int count, int selected) {
    if (!run(db, "BEGIN IMMEDIATE")) return 0;
    int ok = run(db, "DELETE FROM tabs");
    sqlite3_stmt *s = prepare(db, "INSERT INTO tabs VALUES(?,?)");
    for (int i = 0; ok && i < count; ++i) {
        if (!urls[i] || !pulse_valid_url(urls[i])) continue;
        ok = s && bind_text(s, 1, urls[i]) && sqlite3_bind_int(s, 2, i == selected) == SQLITE_OK &&
             sqlite3_step(s) == SQLITE_DONE;
        sqlite3_reset(s);
    }
    sqlite3_finalize(s);
    return finish(db, ok);
}
