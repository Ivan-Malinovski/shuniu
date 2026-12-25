// Inspect only record counts and lengths; never export Bluetooth settings.
#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/settings/settings.h>
static atomic_t records, malformed, loaded, store_rc, load_rc, probe_rc;
static atomic_t legacy_len;
static int count_record(const char *name, size_t len, settings_read_cb cb,
                        void *arg, void *ctx) {
  atomic_inc(&records);
  if (!name || strlen(name) != 13)
    { atomic_inc(&malformed); atomic_set(&legacy_len,name?strlen(name):0); }
  return 0;
}
static void count_loaded(const struct bt_bond_info *info, void *ctx) {
  atomic_inc(&loaded);
}
void verify_receiver_bonds(void);
void storage_check(void) {
  verify_receiver_bonds();
  atomic_set(&load_rc,
             settings_load_subtree_direct("bt/keys", count_record, NULL));
  bt_foreach_bond(BT_ID_DEFAULT, count_loaded, NULL);
  static const char marker[] = "dashboard-v2";
  atomic_set(&probe_rc, settings_get_val_len("panel/check"));
  if (atomic_get(&probe_rc) == 0)
    atomic_set(&store_rc,
               settings_save_one("panel/check", marker, sizeof(marker)));
}

// Zephyr 4.3 host helpers. Keep the opaque bond entirely inside the BT stack.
struct bt_keys;
extern struct bt_keys *bt_keys_find_addr(uint8_t, const bt_addr_le_t *);
extern int bt_keys_store(struct bt_keys *);
extern void bt_settings_encode_key(char *, size_t, const char *,
                                   const bt_addr_le_t *, const char *);
static atomic_t persisted, retry_rc, saves_retried;
static void check_saved(const struct bt_bond_info *info, void *ctx) {
  char path[40] = {0};
  bt_settings_encode_key(path, sizeof(path), "keys", &info->addr, NULL);
  ssize_t length = settings_get_val_len(path);
  if (length == 0 && bt_le_bond_exists(BT_ID_DEFAULT, &info->addr)) {
    struct bt_keys *bond = bt_keys_find_addr(BT_ID_DEFAULT, &info->addr);
    if (!bond)
      return;
    atomic_inc(&saves_retried);
    int rc = bt_keys_store(bond);
    if (rc)
      atomic_set(&retry_rc, rc);
    length = settings_get_val_len(path);
  }
  if (length > 0)
    (*(int *)ctx)++;
  else
    atomic_set(&retry_rc, length < 0 ? length : -ENOENT);
}
static void verify_saved(struct k_work *w) {
  int count = 0;
  atomic_set(&retry_rc, 0);
  bt_foreach_bond(BT_ID_DEFAULT, check_saved, &count);
  atomic_set(&persisted, count);
}
static K_WORK_DELAYABLE_DEFINE(verify_work, verify_saved);
void verify_receiver_bonds(void) {
  k_work_reschedule(&verify_work, K_SECONDS(3));
}
