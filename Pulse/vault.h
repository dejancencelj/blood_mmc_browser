#pragma once

#ifdef __cplusplus
extern "C" {
#endif

typedef struct PulseVault PulseVault;
/* UTF-8 byte limits, including NUL. Passwords never pass through Blood strings. */
enum { PULSE_FIELD = 256, PULSE_SECRET = 1024 };
enum { VAULT_ERROR = -1, VAULT_OK, VAULT_INVALID, VAULT_SAME, VAULT_DUPLICATE,
       VAULT_MASTER, VAULT_MISMATCH, VAULT_DENIED };
/* Returns 0 (nothing due), 1 (within a week), 2 (expired), or -1 on failure. */
int pulse_vault_pending(const char *path);
PulseVault *pulse_vault_open(const char *path);
int pulse_vault_new(PulseVault *v);
int pulse_vault_unlock(PulseVault *v, const char *master, const char *confirmation);
int pulse_vault_refresh(PulseVault *v);
const char *pulse_vault_site(PulseVault *v, int index);
const char *pulse_vault_user(PulseVault *v, int index);
int pulse_vault_days(PulseVault *v, int index);
int pulse_vault_save(PulseVault *v, int index, const char *site, const char *user, const char *password);
int pulse_vault_remove(PulseVault *v, int index);
const char *pulse_vault_reveal(PulseVault *v, int index);
void pulse_vault_hide(PulseVault *v);
void pulse_vault_close(PulseVault *v);

#ifdef __cplusplus
}
#endif
