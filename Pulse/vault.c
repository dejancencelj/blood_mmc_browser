/* Local vault shared by Win32 and GTK. SQLite only receives ciphertext,
 * record IDs, timestamps and the public parameters for unlocking. */
#include "vault.h"
#include <sodium.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#include <winsqlite/winsqlite3.h>
#else
#include <sqlite3.h>
#endif

typedef unsigned char Byte;
enum {
    DAY = 86400, LIFETIME = 90 * DAY, WARNING = 7 * DAY,
    NONCE = crypto_aead_xchacha20poly1305_ietf_NPUBBYTES,
    EXTRA = NONCE + crypto_aead_xchacha20poly1305_ietf_ABYTES,
    KEY = crypto_aead_xchacha20poly1305_ietf_KEYBYTES
};
typedef struct { char site[PULSE_FIELD], user[PULSE_FIELD]; } Account;
typedef struct {
    Byte id[16];
    sqlite3_int64 created;
    Account account;
    Byte version[sizeof(Account) + EXTRA];
    int expired;
} Row;
struct PulseVault {
    sqlite3 *db;
    Byte key[KEY];
    char revealed[PULSE_SECRET];
    int unlocked, count, fresh;
    Row *rows;
};

#ifdef PULSE_VAULT_TEST
extern sqlite3_int64 vault_now(void);
#else
static sqlite3_int64 vault_now(void) { return (sqlite3_int64)time(NULL); }
#endif

static int run(sqlite3 *db, const char *sql) {
    return sqlite3_exec(db, sql, NULL, NULL, NULL) == SQLITE_OK;
}
static sqlite3_stmt *prepare(sqlite3 *db, const char *sql) {
    sqlite3_stmt *s = NULL;
    return sqlite3_prepare_v2(db, sql, -1, &s, NULL) == SQLITE_OK ? s : NULL;
}
static int bind_bytes(sqlite3_stmt *s, int i, const void *buf, int n) {
    return sqlite3_bind_blob(s, i, buf, n, SQLITE_TRANSIENT) == SQLITE_OK;
}
static const void *bytes(sqlite3_stmt *s, int i, int n) {
    if (sqlite3_column_type(s, i) != SQLITE_BLOB || sqlite3_column_bytes(s, i) != n) return NULL;
    return sqlite3_column_blob(s, i);
}

/* A different nonce for every field. Bind the ciphertext to its purpose,
 * immutable random ID and original UTC timestamp, including after a restart. */
static void context(Byte ad[25], Byte kind, const Row *row) {
    memset(ad, 0, 25);
    ad[0] = kind;
    if (row) {
        memcpy(ad + 1, row->id, 16);
        for (int i = 0; i < 8; ++i) ad[17+i] = (Byte)((uint64_t)row->created >> (8*i));
    }
}
static int seal(PulseVault *v, Byte kind, const Row *row, Byte *out, const void *in, size_t len) {
    Byte ad[25];
    context(ad, kind, row);
    randombytes_buf(out, NONCE);
    return crypto_aead_xchacha20poly1305_ietf_encrypt(out+NONCE, NULL, in, len,
              ad, sizeof ad, NULL, out, v->key) == 0;
}
static int unseal(PulseVault *v, Byte kind, const Row *row, void *out, const Byte *in, size_t len) {
    Byte ad[25];
    if (!in) return 0;
    context(ad, kind, row);
    return crypto_aead_xchacha20poly1305_ietf_decrypt(out, NULL, NULL,
              in+NONCE, len+EXTRA-NONCE, ad, sizeof ad, in, v->key) == 0;
}

static sqlite3 *connect_db(const char *path, int create) {
    sqlite3 *db = NULL;
    int flags = SQLITE_OPEN_READWRITE | (create ? SQLITE_OPEN_CREATE : 0);
    if (!path || !*path) return NULL;
    if (sqlite3_open_v2(path, &db, flags, NULL) != SQLITE_OK) goto fail;
    sqlite3_busy_timeout(db, 1000);
    if (!run(db, "PRAGMA trusted_schema=OFF; PRAGMA secure_delete=ON; PRAGMA temp_store=MEMORY;")) goto fail;
    if (create && !run(db,
        "CREATE TABLE IF NOT EXISTS vault_v1(singleton INTEGER PRIMARY KEY CHECK(singleton=1),salt BLOB NOT NULL,proof BLOB NOT NULL);"
        "CREATE TABLE IF NOT EXISTS entries(id BLOB PRIMARY KEY NOT NULL,created INTEGER NOT NULL,account BLOB NOT NULL,password BLOB);"))
        goto fail;
    return db;
fail:
    sqlite3_close(db);
    return NULL;
}

/* Can run while locked. Keep only the encrypted account as a reminder.
 * The read path separately enforces the deadline even if deletion fails. */
static int expire(sqlite3 *db, sqlite3_int64 now) {
    sqlite3_stmt *s = prepare(db, "UPDATE entries SET password=NULL WHERE password IS NOT NULL AND created<=?");
    int ok = s && now > 0 && sqlite3_bind_int64(s, 1, now-LIFETIME) == SQLITE_OK && sqlite3_step(s) == SQLITE_DONE;
    sqlite3_finalize(s);
    return ok;
}
int pulse_vault_pending(const char *path) {
    sqlite3 *db = connect_db(path, 0);
    if (!db) return -1;
    sqlite3_int64 now = vault_now();
    int state = -1;
    if (expire(db, now)) {
        sqlite3_stmt *s = prepare(db, "SELECT max(CASE WHEN password IS NULL THEN 2 WHEN created<=? OR created>? THEN 1 ELSE 0 END) FROM entries");
        if (s && sqlite3_bind_int64(s, 1, now-LIFETIME+WARNING) == SQLITE_OK &&
            sqlite3_bind_int64(s, 2, now) == SQLITE_OK && sqlite3_step(s) == SQLITE_ROW)
            state = sqlite3_column_int(s, 0);
        sqlite3_finalize(s);
    }
    sqlite3_close(db);
    return state;
}

PulseVault *pulse_vault_open(const char *path) {
    if (sodium_init() < 0) return NULL;
    PulseVault *v = sodium_malloc(sizeof *v);
    if (!v) return NULL;
    memset(v, 0, sizeof *v);
    v->db = connect_db(path, 1);
    if (!v->db || !expire(v->db, vault_now())) goto fail;
    sqlite3_stmt *s = prepare(v->db, "SELECT (SELECT count(*) FROM vault_v1), EXISTS(SELECT 1 FROM entries)");
    if (!s || sqlite3_step(s) != SQLITE_ROW) { sqlite3_finalize(s); goto fail; }
    v->fresh = sqlite3_column_int(s, 0) == 0;
    int invalid = v->fresh && sqlite3_column_int(s, 1);
    sqlite3_finalize(s);
    if (!invalid) return v;
fail:
    pulse_vault_close(v);
    return NULL;
}
int pulse_vault_new(PulseVault *v) { return v->fresh; }

int pulse_vault_unlock(PulseVault *v, const char *master, const char *confirmation) {
    if (v->unlocked || !master || strlen(master) >= PULSE_SECRET) return VAULT_INVALID;
    Byte salt[crypto_pwhash_SALTBYTES], proof[EXTRA+1], marker = 1;
    int result = VAULT_ERROR;
    if (v->fresh) {
        int characters = 0, nonspace = 0;
        for (const Byte *p = (const Byte *)master; *p; ++p) {
            if ((*p & 0xc0) != 0x80) ++characters;
            if (*p > 32) nonspace = 1;
        }
        if (characters < 15 || !nonspace) return VAULT_MASTER;
        if (!confirmation || strcmp(master, confirmation)) return VAULT_MISMATCH;
        randombytes_buf(salt, sizeof salt);
    } else {
        sqlite3_stmt *s = prepare(v->db, "SELECT salt,proof FROM vault_v1 WHERE singleton=1");
        if (!s || sqlite3_step(s) != SQLITE_ROW || !bytes(s, 0, sizeof salt) || !bytes(s, 1, sizeof proof)) {
            sqlite3_finalize(s);
            return VAULT_ERROR;
        }
        memcpy(salt, sqlite3_column_blob(s, 0), sizeof salt);
        memcpy(proof, sqlite3_column_blob(s, 1), sizeof proof);
        sqlite3_finalize(s);
    }
    /* V1 fixes Argon2id parameters so newer library defaults cannot change the key. */
    if (crypto_pwhash(v->key, KEY, master, strlen(master), salt, 3, 256U*1024U*1024U,
                      crypto_pwhash_ALG_ARGON2ID13) != 0) goto done;
    if (v->fresh) {
        if (!seal(v, 0, NULL, proof, &marker, 1)) goto done;
        sqlite3_stmt *s = prepare(v->db, "INSERT INTO vault_v1 VALUES(1,?,?)");
        int ok = s && bind_bytes(s, 1, salt, sizeof salt) && bind_bytes(s, 2, proof, sizeof proof)
            && sqlite3_step(s) == SQLITE_DONE;
        sqlite3_finalize(s);
        if (!ok) goto done;
        v->fresh = 0;
    } else if (!unseal(v, 0, NULL, &marker, proof, 1) || marker != 1) {
        result = VAULT_DENIED;
        goto done;
    }
    v->unlocked = 1;
    result = VAULT_OK;
done:
    if (!v->unlocked) sodium_memzero(v->key, KEY);
    return result;
}

static void clear_rows(PulseVault *v) {
    if (v->rows) {
        sodium_memzero(v->rows, (size_t)v->count * sizeof(Row));
        free(v->rows);
    }
    v->rows = NULL;
    v->count = 0;
}
void pulse_vault_close(PulseVault *v) {
    if (!v) return;
    sqlite3_close(v->db);
    clear_rows(v);
    sodium_free(v);
}
int pulse_vault_refresh(PulseVault *v) {
    pulse_vault_hide(v);
    clear_rows(v);
    if (!v->unlocked || !expire(v->db, vault_now()) || !run(v->db, "BEGIN")) return -1;
    sqlite3_stmt *s = prepare(v->db, "SELECT count(*) FROM entries");
    int count = s && sqlite3_step(s) == SQLITE_ROW ? sqlite3_column_int(s, 0) : -1;
    sqlite3_finalize(s);
    s = NULL;
    if (count < 0 || count > 10000) goto fail;
    if (count) {
        v->rows = calloc((size_t)count, sizeof(Row));
        if (!v->rows) goto fail;
    }
    s = prepare(v->db, "SELECT id,created,account,password IS NULL FROM entries ORDER BY created,id");
    if (!s) goto fail;
    while (v->count < count) {
        Row *r = v->rows + v->count++;
        if (sqlite3_step(s) != SQLITE_ROW || !bytes(s, 0, 16) || !bytes(s, 2, sizeof r->version)) goto fail;
        memcpy(r->id, sqlite3_column_blob(s, 0), 16);
        r->created = sqlite3_column_int64(s, 1);
        r->expired = sqlite3_column_int(s, 3);
        memcpy(r->version, sqlite3_column_blob(s, 2), sizeof r->version);
        if (r->created <= 0 || !unseal(v, 1, r, &r->account, r->version, sizeof(Account)) ||
            r->account.site[PULSE_FIELD-1] || r->account.user[PULSE_FIELD-1]) goto fail;
    }
    sqlite3_finalize(s);
    s = NULL;
    if (run(v->db, "COMMIT")) return count;
fail:
    sqlite3_finalize(s);
    run(v->db, "ROLLBACK");
    clear_rows(v);
    return -1;
}

static Row *get_row(PulseVault *v, int i) {
    return v->unlocked && i >= 0 && i < v->count ? &v->rows[i] : NULL;
}
const char *pulse_vault_site(PulseVault *v, int i) {
    Row *r = get_row(v, i);
    return r ? r->account.site : "";
}
const char *pulse_vault_user(PulseVault *v, int i) {
    Row *r = get_row(v, i);
    return r ? r->account.user : "";
}
int pulse_vault_days(PulseVault *v, int i) {
    Row *r = get_row(v, i);
    if (!r || r->expired) return 0;
    sqlite3_int64 age = vault_now() - r->created;
    return age < 0 || age >= LIFETIME ? 0 : 90 - (int)(age / DAY);
}
void pulse_vault_hide(PulseVault *v) { sodium_memzero(v->revealed, sizeof v->revealed); }
const char *pulse_vault_reveal(PulseVault *v, int i) {
    pulse_vault_hide(v);
    Row *r = get_row(v, i);
    if (!r || !expire(v->db, vault_now()) || !pulse_vault_days(v, i)) return NULL;
    sqlite3_stmt *s = prepare(v->db, "SELECT password FROM entries WHERE id=? AND account=? AND created=?");
    int ok = s && bind_bytes(s, 1, r->id, 16) && bind_bytes(s, 2, r->version, sizeof r->version)
        && sqlite3_bind_int64(s, 3, r->created) == SQLITE_OK && sqlite3_step(s) == SQLITE_ROW
        && unseal(v, 2, r, v->revealed, bytes(s, 0, PULSE_SECRET+EXTRA), PULSE_SECRET)
        && v->revealed[PULSE_SECRET-1] == 0 && pulse_vault_days(v, i);
    sqlite3_finalize(s);
    if (!ok) pulse_vault_hide(v);
    return ok ? v->revealed : NULL;
}

int pulse_vault_save(PulseVault *v, int i, const char *site, const char *user, const char *password) {
    Row *old = get_row(v, i);
    if (!v->unlocked || (i != -1 && !old) || !site || !user || !password ||
        !*site || !*user || !*password || strlen(site) >= PULSE_FIELD || strlen(user) >= PULSE_FIELD ||
        strlen(password) >= PULSE_SECRET || strpbrk(site, "\r\n\t") || strpbrk(user, "\r\n\t")) return VAULT_INVALID;
    if (!old && v->count >= 10000) return VAULT_ERROR;
    for (int j = 0; j < v->count; ++j)
        if (j != i && !strcmp(v->rows[j].account.site, site) && !strcmp(v->rows[j].account.user, user))
            return VAULT_DUPLICATE;
    if (old && pulse_vault_days(v, i)) {
        const char *prior = pulse_vault_reveal(v, i);
        if (!prior) return VAULT_ERROR;
        int same = !strcmp(prior, password);
        pulse_vault_hide(v);
        if (same) return VAULT_SAME;
    }
    Row row = {0};
    Byte secret[PULSE_SECRET+EXTRA];
    if (old) memcpy(row.id, old->id, 16);
    else randombytes_buf(row.id, 16);
    row.created = vault_now();
    if (row.created <= 0) return VAULT_ERROR;
    memcpy(row.account.site, site, strlen(site));
    memcpy(row.account.user, user, strlen(user));
    pulse_vault_hide(v);
    memcpy(v->revealed, password, strlen(password));
    int ok = seal(v, 1, &row, row.version, &row.account, sizeof row.account)
          && seal(v, 2, &row, secret, v->revealed, PULSE_SECRET);
    pulse_vault_hide(v);
    sodium_memzero(&row.account, sizeof row.account);
    if (!ok) return VAULT_ERROR;
    sqlite3_stmt *s = prepare(v->db, old ?
        "UPDATE entries SET created=?,account=?,password=? WHERE id=? AND account=?" :
        "INSERT INTO entries(created,account,password,id) VALUES(?,?,?,?)");
    ok = s && sqlite3_bind_int64(s, 1, row.created) == SQLITE_OK &&
        bind_bytes(s, 2, row.version, sizeof row.version) && bind_bytes(s, 3, secret, sizeof secret) &&
        bind_bytes(s, 4, row.id, 16) && (!old || bind_bytes(s, 5, old->version, sizeof old->version)) &&
        sqlite3_step(s) == SQLITE_DONE && sqlite3_changes(v->db) == 1;
    sqlite3_finalize(s);
    return ok ? VAULT_OK : VAULT_ERROR;
}
int pulse_vault_remove(PulseVault *v, int i) {
    pulse_vault_hide(v);
    Row *r = get_row(v, i);
    if (!r) return VAULT_INVALID;
    sqlite3_stmt *s = prepare(v->db, "DELETE FROM entries WHERE id=? AND account=?");
    int ok = s && bind_bytes(s, 1, r->id, 16) && bind_bytes(s, 2, r->version, sizeof r->version)
        && sqlite3_step(s) == SQLITE_DONE && sqlite3_changes(v->db) == 1;
    sqlite3_finalize(s);
    return ok ? VAULT_OK : VAULT_ERROR;
}
