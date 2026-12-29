/* Only link with the test build of vault.c. The release uses the OS clock. */
#include "vault.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#ifdef _WIN32
#include <winsqlite/winsqlite3.h>
#else
#include <sqlite3.h>
#endif

static sqlite3_int64 now = 1800000000;
sqlite3_int64 vault_now(void) { return now; }
static const char *master = "test only / master passphrase";
static const char *first = "test only / initial secret";

int main(int argc, char **argv) {
    assert(argc == 2);
    const char *path = argv[1];
    PulseVault *v = pulse_vault_open(path);
    assert(v && pulse_vault_new(v));
    assert(pulse_vault_unlock(v, "short", "short") == VAULT_MASTER);
    assert(pulse_vault_unlock(v, master, "different") == VAULT_MISMATCH);
    assert(pulse_vault_unlock(v, master, master) == VAULT_OK);
    assert(pulse_vault_refresh(v) == 0);
    assert(pulse_vault_save(v, -1, "example.org", "Neža", first) == VAULT_OK);
    assert(pulse_vault_refresh(v) == 1 && pulse_vault_days(v, 0) == 90);
    assert(pulse_vault_save(v, -1, "example.org", "Neža", first) == VAULT_DUPLICATE);
    pulse_vault_close(v);
    v = pulse_vault_open(path);
    assert(v && !pulse_vault_new(v));
    assert(pulse_vault_unlock(v, "incorrect master", "") == VAULT_DENIED);
    assert(pulse_vault_refresh(v) == -1 && !pulse_vault_reveal(v, 0));
    assert(pulse_vault_unlock(v, master, "") == VAULT_OK);
    assert(pulse_vault_refresh(v) == 1 && !strcmp(pulse_vault_user(v, 0), "Neža"));
    now += 83*86400-1;
    assert(pulse_vault_pending(path) == 0);
    now++;
    assert(pulse_vault_pending(path) == 1 && pulse_vault_days(v, 0) == 7);
    assert(pulse_vault_save(v, 0, "example.org", "Neža", first) == VAULT_SAME);
    assert(pulse_vault_save(v, -1, "other.test", "tester", "other password") == VAULT_OK);
    now += 7*86400-1;
    assert(!strcmp(pulse_vault_reveal(v, 0), first));
    pulse_vault_hide(v);
    now++;
    assert(!pulse_vault_reveal(v, 0));
    assert(pulse_vault_pending(path) == 2);
    assert(pulse_vault_refresh(v) == 2 && pulse_vault_days(v, 0) == 0);
    assert(!strcmp(pulse_vault_reveal(v, 1), "other password"));
    assert(pulse_vault_save(v, 0, "example.org", "Neža", "rotated secret") == VAULT_OK);
    assert(pulse_vault_pending(path) == 0);
    assert(pulse_vault_refresh(v) == 2 && pulse_vault_days(v, 1) == 90);
    assert(pulse_vault_remove(v, 0) == VAULT_OK);
    pulse_vault_close(v);
    sqlite3 *db = NULL;
    assert(sqlite3_open(path, &db) == SQLITE_OK);
    assert(sqlite3_exec(db, "UPDATE entries SET password=zeroblob(length(password))", NULL,NULL,NULL) == SQLITE_OK);
    v = pulse_vault_open(path);
    assert(v && pulse_vault_unlock(v, master, "") == VAULT_OK);
    assert(pulse_vault_refresh(v) == 1 && !pulse_vault_reveal(v, 0));
    pulse_vault_close(v);
    now += 90*86400;
    assert(pulse_vault_pending(path) == 2);
    sqlite3_stmt *s = NULL;
    assert(sqlite3_prepare_v2(db, "SELECT password IS NULL FROM entries", -1, &s, NULL) == SQLITE_OK);
    assert(sqlite3_step(s) == SQLITE_ROW && sqlite3_column_int(s, 0));
    sqlite3_finalize(s);
    sqlite3_close(db);
    puts("PASS vault lock, authentication, tamper rejection, reminders, expiration, rotation and removal");
    return 0;
}
