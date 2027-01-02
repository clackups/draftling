/* git_sync.cpp -- Draftling's Git synchronisation front-end.
 *
 * This file wires the native Git client (git_core.h / git_*.c) to the
 * editor. Every project folder on the SD card (/sdcard/<project>) is
 * synced on its own: it keeps a real commit history under
 * <project>/.git, and on every sync it
 *
 *   1. commits the current working tree ("*.md", "*.fountain" and
 *      "*.txt" files) locally,
 *   2. fetches the remote branch over the smart Git HTTP protocol,
 *   3. fast-forwards or rebases the local commits onto the remote tip,
 *      running a diff3 line merge and committing any conflicts as-is
 *      with <<<<<<< / ======= / >>>>>>> markers,
 *   4. checks the merged tree back out onto the SD card (the editor UI
 *      then reloads the open buffer), and
 *   5. pushes the result back to the remote.
 *
 * Configuration lives in <project>/git.cfg:
 *
 *   repo_url=https://github.com/user/repo
 *   branch=main
 *   token=ghp_xxx                 (HTTP Basic password)
 *   username=x-access-token       (optional; HTTP Basic user)
 *   path=notes/                   (optional remote sub-directory)
 *   author_name=Jane Doe          (optional)
 *   author_email=jane@example.com (optional)
 */
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <ctime>
#include <algorithm>
#include <string>
#include <strings.h>
#include <unistd.h>

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <esp_heap_caps.h>
#include <esp_netif_sntp.h>
#include <esp_wifi.h>
#include <mbedtls/base64.h>

#include "git_sync.h"
#include "git_core.h"
#include "draftbox.h"
#include "sd_card.h"
#include "wifi_manager.h"

static const char *TAG = "GitSync";

/* ---- configuration ------------------------------------------------- */

typedef struct {
    char repo_url[300];
    char branch[64];
    char token[160];
    char username[64];
    char remote_path[128];     /* remote sub-directory, no leading '/', trailing '/' */
    char author_name[64];
    char author_email[96];
    char local_path[160];      /* project folder, e.g. "/sdcard/MyDrafts" */
    bool configured;
    bool full_tree;            /* every file of the folder tree is synced */
    bool bad_branch;           /* branch= is not a valid branch name */
    bool too_long;             /* repo_url= or path= does not fit */
} git_cfg_t;

/* Configuration of the project being synced. Written only by
 * git_sync_start() while no sync runs; the sync task reads it. Other
 * calls load their own copy (load_config()). */
static git_cfg_t s_cfg;

static git_sync_state_t    s_state    = GIT_SYNC_IDLE;
static git_sync_full_tree_cb_t s_full_tree_cb = NULL;
static git_sync_callback_t s_callback = NULL;
static char s_last_error[128] = "";

static bool s_time_synced = false;

/* ---- sync task stack (SPIRAM) ------------------------------------- */

#define GIT_SYNC_STACK_SIZE (24 * 1024)
/* The worker's stack is in PSRAM, except with the documents in internal
 * flash (CONFIG_DRAFTLING_STORAGE_FLASH): every flash read or write
 * turns the cache off, and with it the PSRAM, so a task doing file I/O
 * there must run on an internal-RAM stack (ESP-IDF asserts
 * esp_task_stack_is_sane_cache_disabled() otherwise). */
#if defined(CONFIG_DRAFTLING_STORAGE_FLASH)
#define GIT_SYNC_STACK_CAPS (MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)
#else
#define GIT_SYNC_STACK_CAPS MALLOC_CAP_SPIRAM
#endif
static StackType_t *s_stack_buf = NULL;
static StaticTask_t s_task_tcb;
/* One long-lived worker runs every sync: its static stack and TCB are
 * never handed to a second task while the first is still winding
 * down (a self-deleted static task stays on FreeRTOS' termination list
 * until the idle task gets to it). */
static TaskHandle_t s_worker = NULL;
static volatile git_sync_direction_t s_req_dir = GIT_SYNC_BOTH;

/* ---- helpers ----------------------------------------------------- */

static void set_error(const char *msg)
{
    snprintf(s_last_error, sizeof(s_last_error), "%.*s", (int)sizeof(s_last_error) - 1, msg);
    s_state = GIT_SYNC_ERROR;
    if (s_callback) s_callback(GIT_SYNC_ERROR, msg);
}

static void notify(git_sync_state_t st, const char *msg)
{
    s_state = st;
    if (s_callback) s_callback(st, msg);
}

/* Counting messages of the long steps, at most one every 2 s (an e-paper
 * screen takes its time). */
static void notify_count(const char *what, int done, int total)
{
    static int64_t last = 0;
    int64_t now = esp_timer_get_time();
    if (done == 0) last = now;
    if (now - last < 2000000) return;
    last = now;
    char msg[80];
    snprintf(msg, sizeof(msg), "%s %d/%d", what, done, total);
    notify(GIT_SYNC_IN_PROGRESS, msg);
}

static void commit_progress(int done, int total)
{
    notify_count("Committing local changes...", done, total);
}

static void pack_progress(int done, int total)
{
    notify_count("Preparing the upload...", done, total);
}

static void unpack_progress(int done, int total)
{
    notify_count("Unpacking the download...", done, total);
}

static void checkout_progress(int done, int total)
{
    notify_count("Updating working files...", done, total);
}

/* Status messages name the server by its host name ("Pushing to
 * github.com..."): copy the host part of repo_url (no scheme, user
 * info, port or path) into out, or "server" if there is none. */
static void remote_host_of(const char *url, char *out, size_t osz)
{
    const char *p = url;
    const char *sch = strstr(p, "://");
    if (sch) p = sch + 3;
    size_t n = strcspn(p, "/?#");
    const char *at = (const char *)memchr(p, '@', n);
    if (at) { n -= (size_t)(at + 1 - p); p = at + 1; }
    if (n && p[0] == '[') {
        /* IPv6 literal: keep the brackets, drop a port after them */
        const char *rb = (const char *)memchr(p, ']', n);
        if (rb) n = (size_t)(rb + 1 - p);
    } else {
        const char *colon = (const char *)memchr(p, ':', n);
        if (colon) n = (size_t)(colon - p);
    }
    if (n == 0) { snprintf(out, osz, "%s", "server"); return; }
    if (n >= osz) n = osz - 1;
    memcpy(out, p, n);
    out[n] = '\0';
}

/* Repository name: the URL path after the host, without the leading
 * '/', a query or fragment, trailing '/' and ".git". */
static void repo_name_of(const char *url, char *out, size_t osz)
{
    const char *p = url;
    const char *sch = strstr(p, "://");
    if (sch) p = sch + 3;
    p += strcspn(p, "/?#");
    while (*p == '/') p++;
    size_t n = strcspn(p, "?#");
    while (n && p[n - 1] == '/') n--;
    if (n >= 4 && strncmp(p + n - 4, ".git", 4) == 0) n -= 4;
    if (n == 0) { snprintf(out, osz, "%s", "(server root)"); return; }
    if (n >= osz) n = osz - 1;
    memcpy(out, p, n);
    out[n] = '\0';
}

static void remote_host(char *out, size_t osz)
{
    remote_host_of(s_cfg.repo_url, out, osz);
}

/* ---- best-effort wall-clock ------------------------------------- */

static void ensure_time(void)
{
    if (s_time_synced) return;
    /* Only ever attempt this once per boot -- set the flag up front,
     * regardless of whether the sync below actually succeeds, so an
     * unreachable NTP server costs one bounded wait per boot rather
     * than one on every single git sync.
     *
     * There used to be a "skip entirely if time(NULL) already reads a
     * plausible post-2025 date" shortcut here. That is not the same
     * thing as "the clock is trustworthy": ESP-IDF's system clock is
     * backed by the RTC timer domain, which keeps ticking through
     * deep sleep, so on every wake it already reads whatever the RTC
     * tracked across the nap -- using the internal RC oscillator on
     * boards with no external 32kHz crystal, which can drift by
     * minutes over a long sleep. That drifted value still looks
     * "plausible" (> 2025-01-01), so the shortcut skipped the actual
     * correction on every wake, meaning a real SNTP sync effectively
     * only ever ran once, on the device's very first-ever boot, and
     * every commit since then used a clock that only ever drifts
     * further. Attempting SNTP unconditionally on every boot corrects
     * that drift each time instead of trusting a carried-over guess. */
    s_time_synced = true;

    esp_sntp_config_t cfg = ESP_NETIF_SNTP_DEFAULT_CONFIG("2.pool.ntp.org");
    if (esp_netif_sntp_init(&cfg) == ESP_OK) {
        if (esp_netif_sntp_sync_wait(pdMS_TO_TICKS(6000)) == ESP_OK) {
            ESP_LOGI(TAG, "SNTP time acquired");
        } else {
            ESP_LOGW(TAG, "SNTP sync timed out, using RTC-tracked time");
        }
        esp_netif_sntp_deinit();
    }
}

static void make_ident(char *out, size_t outsz)
{
    time_t now = time(NULL);
    if (now < 1735689600) now = 1735689600;   /* floor at 2025-01-01 */
    const char *name  = s_cfg.author_name[0]  ? s_cfg.author_name  : "Draftling";
    const char *email = s_cfg.author_email[0] ? s_cfg.author_email : "draftling@localhost";
    snprintf(out, outsz, "%s <%s> %ld +0000", name, email, (long)now);
}

static void iso_now(char *out, size_t outsz)
{
    time_t now = time(NULL);
    struct tm tm;
    gmtime_r(&now, &tm);
    strftime(out, outsz, "%Y-%m-%dT%H:%M:%SZ", &tm);
}

/* ---- working tree <-> flat tree -------------------------------- */

/* A working-tree document: Markdown ("*.md"), a Fountain screenplay
 * ("*.fountain") or plain text ("*.txt"). Hidden files (the editor's ".<name>.meta" sidecars)
 * are never synced. */
static bool has_suffix(const char *name, size_t l, const char *sfx)
{
    size_t n = strlen(sfx);
    return l > n && strcmp(name + l - n, sfx) == 0;
}

static bool is_doc(const char *name)
{
    size_t l = strlen(name);
    return name[0] != '.' &&
           (has_suffix(name, l, ".md") || has_suffix(name, l, ".fountain") ||
            has_suffix(name, l, ".txt"));
}

/* A name the SD card's FAT file system can store: none of
 * \ / : * ? " < > |, no control character, no trailing dot or space. */
static bool fat_name_ok(const char *name)
{
    size_t l = strlen(name);
    if (l == 0 || name[l - 1] == '.' || name[l - 1] == ' ') return false;
    for (const char *p = name; *p; p++) {
        unsigned char c = (unsigned char)*p;
        if (c < 0x20 || strchr("\\/:*?\"<>|", c)) return false;
    }
    return true;
}

/* A tree entry the sync keeps in step with the card: a plain file
 * (not a folder, symlink or submodule) that is a document and whose
 * name the card can store. Every other entry stays in Git untouched:
 * never written to the card, never removed from the tree. */
static bool synced_entry(const git_tree_entry *e)
{
    uint32_t type = e->mode & 0170000;
    return type == 0100000 && is_doc(e->name) && fat_name_ok(e->name);
}

/* "<dir>/<name>"; empty when it does not fit, so that no file of a
 * shortened name is touched. */
static void joinp(char *out, size_t osz, const char *dir, const char *name)
{
    if (snprintf(out, osz, "%s/%s", dir, name) >= (int)osz) {
        ESP_LOGE(TAG, "path too long: %s/%s", dir, name);
        out[0] = '\0';
    }
}

/* Whether the working dir holds any document. */
static esp_err_t worktree_has_docs(bool *out)
{
    *out = false;
    sd_card_file_entry_t *entries = NULL;
    int count = 0;
    esp_err_t ret = sd_card_list_dir(s_cfg.local_path, &entries, &count);
    if (ret != ESP_OK) return ret;
    for (int i = 0; i < count && !*out; i++)
        if (!entries[i].is_dir && is_doc(entries[i].name)) *out = true;
    sd_card_free_list(entries);
    return ESP_OK;
}

/* Build the synced sub-tree from the document files in the working
 * dir. Only documents are synced, so everything else in base (the
 * current sub-tree: folders, images, README files...) is kept as it
 * is; its documents are replaced by the ones on the card. Returns the
 * tree oid (zero-cleared when the tree ends up empty). */
static esp_err_t build_worktree_subtree(const git_oid *base, git_oid *out, int *out_nfiles)
{
    git_oid_clear(out);
    *out_nfiles = 0;

    git_tree t = {};
    esp_err_t ret = git_tree_load(base, &t);    /* zero oid = empty tree */
    if (ret != ESP_OK) return ret;

    sd_card_file_entry_t *entries = NULL;
    int count = 0;
    esp_err_t lr = sd_card_list_dir(s_cfg.local_path, &entries, &count);
    if (lr != ESP_OK) { git_tree_free(&t); return lr; }
    int ndocs = 0, n = 0;
    for (int i = 0; i < count; i++)
        if (!entries[i].is_dir && is_doc(entries[i].name)) ndocs++;
    for (int i = 0; i < count; i++) {
        if (entries[i].is_dir || !is_doc(entries[i].name)) continue;
        commit_progress(n++, ndocs);

        char path[400];
        joinp(path, sizeof(path), s_cfg.local_path, entries[i].name);
        git_oid blob;
        ret = git_odb_write_file(GIT_OBJ_BLOB, path, &blob);
        if (ret == ESP_ERR_NOT_FOUND) { ret = ESP_OK; continue; }
        if (ret != ESP_OK) break;

        /* A document keeps the mode it has in the tree (e.g. 100755):
         * the card has no file modes to take a change from. */
        const git_tree_entry *old = git_tree_get(&t, entries[i].name);
        uint32_t mode = (old && synced_entry(old)) ? old->mode : 0100644;
        if (!git_tree_set(&t, mode, entries[i].name, &blob)) { ret = ESP_ERR_NO_MEM; break; }
        (*out_nfiles)++;
    }
    /* Synced documents of base that are no longer on the card were
     * deleted there. */
    for (int i = t.count - 1; ret == ESP_OK && i >= 0; i--) {
        const git_tree_entry *e = &t.entries[i];
        if (!synced_entry(e)) continue;
        bool on_card = false;
        for (int k = 0; k < count && !on_card; k++)
            on_card = !entries[k].is_dir && strcmp(entries[k].name, e->name) == 0;
        if (!on_card) git_tree_set(&t, e->mode, e->name, NULL);   /* remove */
    }
    sd_card_free_list(entries);

    if (ret == ESP_OK && t.count > 0)
        ret = git_tree_write(&t, out);
    git_tree_free(&t);
    return ret;
}

/* Materialise a flat tree's documents into the working dir; delete
 * local document files not present in the tree. Every file is tried;
 * the result is an error if any of them could not be written or
 * deleted, since the working dir then does not match the tree.
 * Entries synced_entry() refuses (a name FAT cannot store, a symlink
 * or submodule named like a document) are counted in *out_skipped,
 * not treated as errors: they could never be written, and failing on
 * them would block the project's sync for good. */
static esp_err_t checkout_subtree(const git_oid *tree_oid, int *out_written,
                                  int *out_skipped)
{
    if (out_written) *out_written = 0;
    if (out_skipped) *out_skipped = 0;

    git_tree t = {};
    esp_err_t ret = git_tree_load(tree_oid, &t);
    if (ret != ESP_OK) return ret;

    for (int i = 0; i < t.count; i++) {
        checkout_progress(i, t.count);
        const git_tree_entry *e = &t.entries[i];
        if ((e->mode & 040000) == 040000) continue;    /* skip sub-dirs */
        /* Only documents are synced. Anything else in the repository
         * (images, README files, a git.cfg) stays in Git: writing it
         * into the project folder could overwrite the device's own
         * git.cfg or files the sync never commits back. */
        if (!is_doc(e->name)) continue;
        if (!synced_entry(e)) {
            ESP_LOGW(TAG, "checkout: skipping %s (not a plain file, or a name "
                          "the SD card cannot store)", e->name);
            if (out_skipped) (*out_skipped)++;
            continue;
        }

        char path[400];
        joinp(path, sizeof(path), s_cfg.local_path, e->name);

        /* Skip the write if the on-disk content already matches. */
        git_oid cur;
        if (git_odb_hash_file(GIT_OBJ_BLOB, path, &cur) == ESP_OK &&
            git_oid_eq(&cur, &e->oid))
            continue;
        git_obj_type ot;
        if (git_odb_read_type(&e->oid, &ot, NULL) != ESP_OK || ot != GIT_OBJ_BLOB ||
            git_odb_read_to_file(&e->oid, NULL, path) != ESP_OK) {
            ESP_LOGE(TAG, "checkout: cannot write %s", path);
            ret = ESP_FAIL;
            continue;
        }
        if (out_written) (*out_written)++;
    }

    /* Delete local document files that are gone from the tree. */
    sd_card_file_entry_t *entries = NULL;
    int count = 0;
    esp_err_t lr = sd_card_list_dir(s_cfg.local_path, &entries, &count);
    if (lr == ESP_OK) {
        for (int i = 0; i < count; i++) {
            if (entries[i].is_dir || !is_doc(entries[i].name)) continue;
            if (git_tree_get(&t, entries[i].name)) continue;
            char path[400];
            joinp(path, sizeof(path), s_cfg.local_path, entries[i].name);
            if (sd_card_delete_file(path) != ESP_OK) {
                ESP_LOGE(TAG, "checkout: cannot delete %s", path);
                ret = ESP_FAIL;
            }
        }
        sd_card_free_list(entries);
    } else {
        ret = lr;
    }

    git_tree_free(&t);
    return ret;
}

/* ---- projects whose whole folder tree is synced ------------------
 *
 * A full-tree project (git_sync_set_full_tree_cb()) syncs every file in
 * its folder and the folders below it, whatever its name, except the
 * project's own git.cfg (at the top) and hidden files and folders (a
 * name starting with '.': .git, the editor's sidecars). Entries the
 * sync leaves alone (hidden ones, a git.cfg at the top, names the card
 * cannot store, symlinks, submodules) stay in Git as they are. Paths
 * are relative to the project folder, '/'-separated. */

#define FULL_TREE_DEPTH 16

/* Whether every component of a relative path is one the sync writes:
 * not hidden, storable on FAT. */
static bool full_path_name_ok(const char *path)
{
    char comp[GIT_PATH_MAX];
    const char *p = path;
    while (*p) {
        const char *sl = strchr(p, '/');
        size_t n = sl ? (size_t)(sl - p) : strlen(p);
        if (n == 0 || n >= sizeof(comp)) return false;
        memcpy(comp, p, n);
        comp[n] = '\0';
        if (comp[0] == '.' || !fat_name_ok(comp)) return false;
        p = sl ? sl + 1 : p + n;
    }
    return true;
}

static bool full_path_ignored(const char *path)
{
    /* the device's own repository settings, and anything hidden */
    if (strcmp(path, "git.cfg") == 0) return true;
    if (path[0] == '.' || strstr(path, "/.")) return true;
    return false;
}

/* A path list entry the sync keeps in step with the card. */
static bool full_synced(const git_path_entry *e)
{
    return (e->mode & 0170000) == 0100000 && !full_path_ignored(e->path) &&
           full_path_name_ok(e->path);
}

/* The files of the working folder (full-tree rules), sorted, with zero
 * oids. Hidden entries are not listed by sd_card_list_dir(). */
static esp_err_t full_list_rec(const char *dir, char *rel, size_t rlen, int depth,
                               git_path_list *out)
{
    if (depth > FULL_TREE_DEPTH) {
        ESP_LOGE(TAG, "worktree: folders nested too deep at %s", rel);
        return ESP_ERR_INVALID_SIZE;
    }
    sd_card_file_entry_t *entries = NULL;
    int count = 0;
    esp_err_t ret = sd_card_list_dir(dir, &entries, &count);
    if (ret != ESP_OK) return ret;
    static const git_oid zero = {};
    for (int i = 0; i < count && ret == ESP_OK; i++) {
        size_t nl = strlen(entries[i].name);
        if (rlen + nl + 2 > GIT_PATH_MAX) {
            ESP_LOGE(TAG, "worktree: path too long: %s%s", rel, entries[i].name);
            ret = ESP_ERR_INVALID_SIZE;
            break;
        }
        memcpy(rel + rlen, entries[i].name, nl + 1);
        if (full_path_ignored(rel)) { rel[rlen] = '\0'; continue; }
        char path[400];
        joinp(path, sizeof(path), dir, entries[i].name);
        if (!path[0]) { ret = ESP_ERR_INVALID_SIZE; break; }
        if (entries[i].is_dir) {
            rel[rlen + nl] = '/';
            rel[rlen + nl + 1] = '\0';
            ret = full_list_rec(path, rel, rlen + nl + 1, depth + 1, out);
        } else if (!git_path_list_add(out, rel, 0100644, &zero)) {
            ret = ESP_ERR_NO_MEM;
        }
        rel[rlen] = '\0';
    }
    sd_card_free_list(entries);
    return ret;
}

static esp_err_t full_list_worktree(const char *root, git_path_list *out)
{
    memset(out, 0, sizeof(*out));
    char rel[GIT_PATH_MAX];
    rel[0] = '\0';
    esp_err_t ret = full_list_rec(root, rel, 0, 0, out);
    if (ret != ESP_OK) { git_path_list_free(out); return ret; }
    git_path_list_sort(out);
    return ESP_OK;
}

/* "<root>/<rel>"; empty when it does not fit. */
static void full_abs(char *out, size_t osz, const char *root, const char *rel)
{
    joinp(out, osz, root, rel);
}

static esp_err_t full_has_files(bool *out)
{
    git_path_list l;
    esp_err_t ret = full_list_worktree(s_cfg.local_path, &l);
    *out = ret == ESP_OK && l.n > 0;
    git_path_list_free(&l);
    return ret;
}

/* The synced sub-tree from the working folder: files on the card
 * replace or join the tree's, synced files of base that are gone from
 * the card are removed, everything else in base is kept. */
static esp_err_t full_build_worktree(const git_oid *base, git_oid *out, int *out_nfiles)
{
    git_oid_clear(out);
    *out_nfiles = 0;
    git_path_list t, local;
    esp_err_t ret = git_tree_flatten(base, &t);
    if (ret != ESP_OK) return ret;
    ret = full_list_worktree(s_cfg.local_path, &local);
    if (ret != ESP_OK) { git_path_list_free(&t); return ret; }

    /* deleted on the card */
    for (int i = t.n - 1; i >= 0; i--) {
        if (full_synced(&t.v[i]) && !git_path_list_find(&local, t.v[i].path))
            git_path_list_remove(&t, &t.v[i]);
    }
    int known = t.n;    /* t.v[0 .. known) stays sorted for the lookups below */
    for (int i = 0; i < local.n && ret == ESP_OK; i++) {
        commit_progress(i, local.n);
        char path[400];
        full_abs(path, sizeof(path), s_cfg.local_path, local.v[i].path);
        if (!path[0]) { ret = ESP_ERR_INVALID_SIZE; break; }
        git_oid blob;
        ret = git_odb_write_file(GIT_OBJ_BLOB, path, &blob);
        if (ret == ESP_ERR_NOT_FOUND) { ret = ESP_OK; continue; }   /* vanished */
        if (ret != ESP_OK) break;
        /* a file keeps its mode in the tree (the card has none) */
        git_path_list head = { t.v, known, known };
        const git_path_entry *old = git_path_list_find(&head, local.v[i].path);
        uint32_t mode = (old && full_synced(old)) ? old->mode : 0100644;
        if (!git_path_list_add(&t, local.v[i].path, mode, &blob)) ret = ESP_ERR_NO_MEM;
        else (*out_nfiles)++;
    }
    git_path_list_free(&local);
    if (ret == ESP_OK) {
        git_path_list_sort(&t);      /* the card's copy wins over base's */
        ret = git_tree_from_paths(&t, out);
    }
    git_path_list_free(&t);
    return ret;
}

/* Remove the now empty folders above a deleted file, up to the root
 * (a folder that still holds anything stays). */
static void full_prune_parents(const char *root, const char *rel)
{
    char r[GIT_PATH_MAX];
    snprintf(r, sizeof(r), "%s", rel);
    for (char *sl = strrchr(r, '/'); sl; sl = strrchr(r, '/')) {
        *sl = '\0';
        char path[400];
        full_abs(path, sizeof(path), root, r);
        if (!path[0] || rmdir(path) != 0) break;
    }
}

/* Make the folders of a relative file path; false when one cannot be
 * made (a file of that name is in the way). */
static bool full_make_parents(const char *root, const char *rel)
{
    char r[GIT_PATH_MAX];
    snprintf(r, sizeof(r), "%s", rel);
    char *sl = strrchr(r, '/');
    if (!sl) return true;
    *sl = '\0';
    char path[400];
    full_abs(path, sizeof(path), root, r);
    if (!path[0]) return false;
    if (sd_card_is_dir(path)) return true;
    return sd_card_mkdir(path) == ESP_OK && sd_card_is_dir(path);
}

/* Write the synced files of a tree into the working folder, delete
 * synced files that are not in it. Every file is tried; the result is
 * an error if any of them failed. */
static esp_err_t full_checkout(const git_oid *tree_oid, int *out_written, int *out_skipped)
{
    if (out_written) *out_written = 0;
    if (out_skipped) *out_skipped = 0;
    git_path_list t;
    esp_err_t ret = git_tree_flatten(tree_oid, &t);
    if (ret != ESP_OK) return ret;
    for (int i = 0; i < t.n; i++) {
        checkout_progress(i, t.n);
        const git_path_entry *e = &t.v[i];
        if (full_path_ignored(e->path)) continue;
        if (!full_synced(e)) {
            ESP_LOGW(TAG, "checkout: skipping %s (not a plain file, or a name "
                          "the SD card cannot store)", e->path);
            if (out_skipped) (*out_skipped)++;
            continue;
        }
        char path[400];
        full_abs(path, sizeof(path), s_cfg.local_path, e->path);
        if (!path[0]) { ret = ESP_FAIL; continue; }
        git_oid cur;
        if (git_odb_hash_file(GIT_OBJ_BLOB, path, &cur) == ESP_OK && git_oid_eq(&cur, &e->oid))
            continue;
        git_obj_type ot;
        if (!full_make_parents(s_cfg.local_path, e->path) ||
            git_odb_read_type(&e->oid, &ot, NULL) != ESP_OK || ot != GIT_OBJ_BLOB ||
            git_odb_read_to_file(&e->oid, NULL, path) != ESP_OK) {
            ESP_LOGE(TAG, "checkout: cannot write %s", path);
            ret = ESP_FAIL;
            continue;
        }
        if (out_written) (*out_written)++;
    }

    git_path_list local;
    esp_err_t lr = full_list_worktree(s_cfg.local_path, &local);
    if (lr == ESP_OK) {
        for (int i = 0; i < local.n; i++) {
            if (git_path_list_find(&t, local.v[i].path)) continue;
            char path[400];
            full_abs(path, sizeof(path), s_cfg.local_path, local.v[i].path);
            if (!path[0] || sd_card_delete_file(path) != ESP_OK) {
                ESP_LOGE(TAG, "checkout: cannot delete %s", path);
                ret = ESP_FAIL;
                continue;
            }
            full_prune_parents(s_cfg.local_path, local.v[i].path);
        }
        git_path_list_free(&local);
    } else {
        ret = lr;
    }
    git_path_list_free(&t);
    return ret;
}

/* What went wrong with a folder tree, for the status bar. */
static const char *tree_error(esp_err_t ret, const char *other)
{
    if (ret == ESP_ERR_INVALID_SIZE) return "A file path is too long or nested too deep";
    if (ret == ESP_ERR_INVALID_STATE) return "A name is both a file and a folder";
    if (ret == ESP_ERR_NO_MEM) return "Out of memory";
    return other;
}

/* Three-way merge of two synced sub-trees. A file changed on both
 * sides is not merged line by line (conflict markers would break the
 * JSON and HTML these projects hold): ours keeps the path, theirs is
 * kept next to it as "<stem>.draftling-conflict.<ext>". */
#define FULL_TREE_COPY_TAG "draftling-conflict"

static esp_err_t full_merge(const git_oid *base, const git_oid *ours, const git_oid *theirs,
                            git_oid *out, int *nconf)
{
    *nconf = 0;
    git_path_list b = {}, o = {}, t = {}, m = {};
    esp_err_t ret = git_tree_flatten(base, &b);
    if (ret == ESP_OK) ret = git_tree_flatten(ours, &o);
    if (ret == ESP_OK) ret = git_tree_flatten(theirs, &t);
    if (ret == ESP_OK)
        ret = git_merge_path_lists(&b, &o, &t, "ours (remote)", "theirs (local)",
                                   FULL_TREE_COPY_TAG, &m, nconf);
    if (ret == ESP_OK) ret = git_tree_from_paths(&m, out);
    git_path_list_free(&b);
    git_path_list_free(&o);
    git_path_list_free(&t);
    git_path_list_free(&m);
    return ret;
}

/* Turn merge results into a stored flat tree. */
static esp_err_t results_to_tree(const git_merge_path_result *res, int n, git_oid *out)
{
    git_tree t = {};
    for (int i = 0; i < n; i++) {
        if (git_oid_is_zero(&res[i].oid)) continue;      /* deleted */
        if (!git_tree_set(&t, res[i].mode, res[i].name, &res[i].oid)) {
            git_tree_free(&t);
            return ESP_ERR_NO_MEM;
        }
    }
    esp_err_t ret;
    if (t.count > 0) ret = git_tree_write(&t, out);
    else { git_oid_clear(out); ret = ESP_OK; }
    git_tree_free(&t);
    return ret;
}

static esp_err_t commit_tree_oid(const git_oid *commit_oid, git_oid *out_tree)
{
    if (!commit_oid || git_oid_is_zero(commit_oid)) { git_oid_clear(out_tree); return ESP_OK; }
    git_commit c;
    esp_err_t ret = git_commit_load(commit_oid, &c);
    if (ret != ESP_OK) return ret;
    *out_tree = c.tree;
    git_commit_free(&c);
    return ESP_OK;
}

/* Subtree oid for a remote path within a commit's tree. */
static esp_err_t subtree_for_commit_at(const char *remote_path,
                                       const git_oid *commit_oid, git_oid *out)
{
    git_oid root;
    esp_err_t ret = commit_tree_oid(commit_oid, &root);
    if (ret != ESP_OK) return ret;
    if (git_oid_is_zero(&root)) { git_oid_clear(out); return ESP_OK; }
    ret = git_tree_subtree_oid(&root, remote_path, out);
    if (ret == ESP_ERR_NOT_FOUND) { git_oid_clear(out); return ESP_OK; }
    return ret;
}

/* Subtree oid for the syncing project's remote path. */
static esp_err_t subtree_for_commit(const git_oid *commit_oid, git_oid *out)
{
    return subtree_for_commit_at(s_cfg.remote_path, commit_oid, out);
}

/* ---- the sync itself ------------------------------------------- */

/* Update a ref; on failure report it (set_error()) and
 * return false. The refs are what the next sync starts from, so a lost
 * update must not pass silently. */
static bool ref_write(const char *ref, const git_oid *oid)
{
    if (git_ref_write(ref, oid) == ESP_OK) return true;
    ESP_LOGE(TAG, "cannot write ref %s", ref);
    set_error("Cannot write to the SD card");
    return false;
}

struct sync_stats {
    bool committed_local;
    bool fast_forwarded;
    bool rebased;
    bool pushed;
    int  nconflicts;
    int  files_out;
    int  files_skipped;
};

static esp_err_t do_sync(git_sync_direction_t dir, sync_stats *st)
{
    memset(st, 0, sizeof(*st));

    char localref[96];
    char remoteref[96];
    snprintf(localref, sizeof(localref), "refs/heads/%s", s_cfg.branch);
    snprintf(remoteref, sizeof(remoteref), "refs/remotes/origin/%s", s_cfg.branch);
    char server_ref[96];
    snprintf(server_ref, sizeof(server_ref), "refs/heads/%s", s_cfg.branch);

    /* remote descriptor */
    git_remote remote;
    memset(&remote, 0, sizeof(remote));
    {
        char url[400];
        snprintf(url, sizeof(url), "%s", s_cfg.repo_url);
        size_t n = strlen(url);
        while (n > 1 && url[n - 1] == '/') url[--n] = '\0';
        if (n < 4 || strcmp(url + n - 4, ".git") != 0)
            snprintf(url + n, sizeof(url) - n, ".git");
        if (snprintf(remote.base_url, sizeof(remote.base_url), "%s", url)
                >= (int)sizeof(remote.base_url)) {
            set_error("Repository URL too long");
            return ESP_FAIL;
        }

        if (s_cfg.token[0]) {
            const char *user = s_cfg.username[0] ? s_cfg.username : "x-access-token";
            char raw[240];
            int rl = snprintf(raw, sizeof(raw), "%s:%s", user, s_cfg.token);
            if (rl > (int)sizeof(raw) - 1) rl = sizeof(raw) - 1;
            unsigned char b64[340];
            size_t bl = 0;
            if (mbedtls_base64_encode(b64, sizeof(b64) - 1, &bl,
                                      (const unsigned char *)raw, (size_t)rl) == 0) {
                b64[bl] = '\0';
                memcpy(remote.auth_basic, "Basic ", 6);
                snprintf(remote.auth_basic + 6, sizeof(remote.auth_basic) - 6, "%s", (char *)b64);
            }
        }
    }

    if (git_repo_open(s_cfg.local_path) != ESP_OK) {
        set_error("Cannot create .git on SD card");
        return ESP_FAIL;
    }
    git_repo_clean_tmp();
    if (git_head_set_symbolic(localref) != ESP_OK) {
        set_error("Cannot write to the SD card");
        return ESP_FAIL;
    }

    char host[96];
    remote_host(host, sizeof(host));
    char msg[160];

    /* 1. advertise remote refs */
    snprintf(msg, sizeof(msg), "Contacting %s...", host);
    notify(GIT_SYNC_IN_PROGRESS, msg);
    git_oid remote_sha;
    git_oid_clear(&remote_sha);
    bool remote_has_branch = false;
    esp_err_t ret = git_http_find_ref(&remote, "git-upload-pack", server_ref,
                                      &remote_sha, &remote_has_branch);
    if (ret == ESP_ERR_INVALID_STATE) {
        snprintf(msg, sizeof(msg), "%s rejected the login (check token)", host);
        set_error(msg);
        return ret;
    }
    if (ret != ESP_OK) {
        snprintf(msg, sizeof(msg), "Cannot reach %s", host);
        set_error(msg);
        return ret;
    }

    /* git_ref_read() leaves *out untouched on failure (ref file does
     * not exist yet -- the very first sync of a repo), so local_head
     * must start zeroed: step 5 below reads it unconditionally
     * (subtree_for_commit(&local_head, ...)), regardless of whether
     * have_head is true, and an uninitialized oid there would compare
     * as some garbage non-zero SHA instead of "no commit". */
    git_oid local_head;
    git_oid_clear(&local_head);
    esp_err_t rr = git_ref_read(localref, &local_head);
    if (rr != ESP_OK && rr != ESP_ERR_NOT_FOUND) {
        /* Not "no commit yet": treating it so would start over as a
         * first sync. */
        set_error("Cannot read the local Git history");
        return rr;
    }
    bool have_head = rr == ESP_OK && !git_oid_is_zero(&local_head);

    /* 2. initial clone */
    if (!have_head && remote_has_branch) {
        snprintf(msg, sizeof(msg), "Cloning history from %s...", host);
        notify(GIT_SYNC_IN_PROGRESS, msg);
        char pack[160];
        snprintf(pack, sizeof(pack), "%s/tmp/fetch.pack", git_repo_gitdir());
        ret = git_http_fetch_pack(&remote, &remote_sha, 1, NULL, 0, pack);
        if (ret != ESP_OK) { set_error("Fetch failed"); return ret; }
        FILE *fp = fopen(pack, "rb");
        ret = fp ? git_pack_unpack_file(fp, unpack_progress) : ESP_FAIL;
        if (fp) fclose(fp);
        remove(pack);
        if (ret != ESP_OK) { set_error("Cannot unpack fetched history"); return ret; }

        if (!ref_write(remoteref, &remote_sha)) return ESP_FAIL;

        /* Documents already on the card were never committed: checking
         * the server's tree out over them would delete or overwrite
         * them. Then the local branch is left unborn, step 3 commits
         * the card's documents as a commit of their own, and step 4
         * merges that with the server's history like any other local
         * commit (files on one side are kept, a file on both sides is
         * merged with conflict markers). */
        bool have_local_docs = false;
        if ((s_cfg.full_tree ? full_has_files(&have_local_docs)
                             : worktree_has_docs(&have_local_docs)) != ESP_OK) {
            set_error("Cannot read working tree");
            return ESP_FAIL;
        }
        if (!have_local_docs) {
            /* The branch is created only once the files are on the
             * card; a failed checkout leaves it unborn, and the next
             * sync starts over as a first sync. */
            git_oid sub;
            ret = subtree_for_commit(&remote_sha, &sub);
            if (ret == ESP_OK)
                ret = s_cfg.full_tree ? full_checkout(&sub, NULL, &st->files_skipped)
                                      : checkout_subtree(&sub, NULL, &st->files_skipped);
            if (ret != ESP_OK) {
                set_error(tree_error(ret, "Cannot write files to the SD card"));
                return ret;
            }
            if (!ref_write(localref, &remote_sha)) return ESP_FAIL;
            local_head = remote_sha;
            have_head = true;
        }
    }

    /* 3. local commit from the working tree */
    notify(GIT_SYNC_IN_PROGRESS, "Committing local changes...");
    ensure_time();

    git_oid cur_sub;
    ret = subtree_for_commit(have_head ? &local_head : NULL, &cur_sub);
    if (ret != ESP_OK) { set_error("Cannot read current tree"); return ret; }

    git_oid ours_sub;
    int nfiles = 0;
    ret = s_cfg.full_tree ? full_build_worktree(&cur_sub, &ours_sub, &nfiles)
                          : build_worktree_subtree(&cur_sub, &ours_sub, &nfiles);
    if (ret != ESP_OK) { set_error(tree_error(ret, "Cannot read working tree")); return ret; }

    if (!git_oid_eq(&ours_sub, &cur_sub)) {
        git_oid base_root;
        ret = commit_tree_oid(have_head ? &local_head : NULL, &base_root);
        if (ret != ESP_OK) { set_error("Cannot read current tree"); return ret; }
        git_oid new_root;
        ret = git_tree_splice_subtree(git_oid_is_zero(&base_root) ? NULL : &base_root,
                                      s_cfg.remote_path, &ours_sub, &new_root);
        if (ret != ESP_OK) { set_error("Cannot build commit tree"); return ret; }

        char ident[224], iso[32], msg[128];
        make_ident(ident, sizeof(ident));
        iso_now(iso, sizeof(iso));
        snprintf(msg, sizeof(msg), "Draftling sync: %d file(s) at %s", nfiles, iso);

        git_oid parents[1];
        int np = 0;
        if (have_head) { parents[0] = local_head; np = 1; }

        git_oid newc;
        ret = git_commit_create(&new_root, parents, np, ident, msg, &newc);
        if (ret != ESP_OK) { set_error("Cannot create local commit"); return ret; }

        if (!ref_write(localref, &newc)) return ESP_FAIL;
        local_head = newc;
        have_head = true;
        st->committed_local = true;
        ESP_LOGI(TAG, "local commit %s", newc.hex);
    }

    /* The commit that matches the files on the card. Steps 4 and 5 move
     * the local branch past it only after the integrated tree has been
     * written to the card: if that fails, the branch still describes
     * the card and the next sync integrates again (instead of
     * committing the old files on top of the integrated history and
     * reverting the server's changes). */
    git_oid committed_head = local_head;

    /* 4. integrate remote */
    bool need_integrate = remote_has_branch &&
                          !git_oid_eq(&remote_sha, &local_head) &&
                          !git_is_ancestor(&remote_sha, &local_head);

    if (need_integrate) {
        if (!git_odb_exists(&remote_sha)) {
            snprintf(msg, sizeof(msg), "Fetching commits from %s...", host);
            notify(GIT_SYNC_IN_PROGRESS, msg);
            git_oid haves[16];
            int nh = 0;
            git_oid *chain = NULL;
            int nchain = 0;
            if (git_commit_list_linear(NULL, &local_head, 16, &chain, &nchain) == ESP_OK) {
                for (int i = nchain - 1; i >= 0 && nh < 16; i--) haves[nh++] = chain[i];
                free(chain);
            }
            char pack[160];
            snprintf(pack, sizeof(pack), "%s/tmp/fetch.pack", git_repo_gitdir());
            ret = git_http_fetch_pack(&remote, &remote_sha, 1, haves, nh, pack);
            if (ret != ESP_OK) { set_error("Fetch failed"); return ret; }
            FILE *fp = fopen(pack, "rb");
            ret = fp ? git_pack_unpack_file(fp, unpack_progress) : ESP_FAIL;
            if (fp) fclose(fp);
            remove(pack);
            if (ret != ESP_OK) {
                snprintf(msg, sizeof(msg), "Cannot unpack commits from %s", host);
                set_error(msg);
                return ret;
            }
        }

        git_oid mb;
        ret = git_merge_base(&local_head, &remote_sha, &mb);
        if (ret != ESP_OK) { set_error("Cannot compare with the server's history"); return ret; }

        if (git_oid_eq(&mb, &remote_sha)) {
            /* remote tip is already an ancestor -- we are ahead, nothing
             * to integrate; the push below fast-forwards the remote. */
            ESP_LOGI(TAG, "local ahead of remote, no integrate needed");
        } else if (git_oid_eq(&mb, &local_head)) {
            /* fast-forward */
            local_head = remote_sha;
            st->fast_forwarded = true;
            ESP_LOGI(TAG, "fast-forward to %s", remote_sha.hex);
        } else {
            notify(GIT_SYNC_IN_PROGRESS, "Rebasing local commits...");
            git_oid *commits = NULL;
            int ncommits = 0;
            const git_oid *mbp = git_oid_is_zero(&mb) ? NULL : &mb;
            ret = git_commit_list_linear(mbp, &local_head, 0, &commits, &ncommits);
            if (ret != ESP_OK) {
                set_error(ret == ESP_ERR_NO_MEM    ? "Out of memory listing local commits" :
                          ret == ESP_ERR_NOT_FOUND ? "History not linear -- cannot rebase"
                                                   : "Cannot read the local Git history");
                return ret;
            }

            git_oid newbase = remote_sha;
            char ident[224];
            make_ident(ident, sizeof(ident));

            for (int i = 0; i < ncommits; i++) {
                git_commit cc;
                if (git_commit_load(&commits[i], &cc) != ESP_OK) { ret = ESP_FAIL; break; }
                git_oid cparent = (cc.nparents > 0) ? cc.parents[0] : (git_oid){0};

                git_oid base_sub, ours_sub2, theirs_sub;
                ret = subtree_for_commit(git_oid_is_zero(&cparent) ? NULL : &cparent, &base_sub);
                if (ret == ESP_OK) ret = subtree_for_commit(&newbase, &ours_sub2);
                if (ret == ESP_OK) ret = subtree_for_commit(&commits[i], &theirs_sub);
                if (ret != ESP_OK) { git_commit_free(&cc); break; }

                int nconf = 0;
                git_oid merged_sub;
                if (s_cfg.full_tree) {
                    ret = full_merge(&base_sub, &ours_sub2, &theirs_sub, &merged_sub, &nconf);
                } else {
                    git_merge_path_result *res = NULL;
                    int nres = 0;
                    ret = git_merge_trees_flat(&base_sub, &ours_sub2, &theirs_sub,
                                               "ours (remote)", "theirs (local)",
                                               &res, &nres, &nconf);
                    if (ret == ESP_OK) ret = results_to_tree(res, nres, &merged_sub);
                    free(res);
                }
                if (ret != ESP_OK) { git_commit_free(&cc); break; }

                git_oid nb_root;
                ret = commit_tree_oid(&newbase, &nb_root);
                if (ret != ESP_OK) { git_commit_free(&cc); break; }
                git_oid new_root;
                ret = git_tree_splice_subtree(git_oid_is_zero(&nb_root) ? NULL : &nb_root,
                                              s_cfg.remote_path, &merged_sub, &new_root);
                if (ret != ESP_OK) { git_commit_free(&cc); break; }

                char msg[256];
                if (nconf)
                    snprintf(msg, sizeof(msg),
                             s_cfg.full_tree
                                 ? "%s\n\n[draftling] %d conflict(s), local copies kept as *." FULL_TREE_COPY_TAG ".*"
                                 : "%s\n\n[draftling] %d conflict(s) committed with markers",
                             cc.message ? cc.message : "Draftling sync", nconf);
                else
                    snprintf(msg, sizeof(msg), "%s", cc.message ? cc.message : "Draftling sync");
                git_commit_free(&cc);

                git_oid parents[1] = { newbase };
                git_oid newc;
                ret = git_commit_create(&new_root, parents, 1, ident, msg, &newc);
                if (ret != ESP_OK) break;
                newbase = newc;
                st->nconflicts += nconf;
            }
            free(commits);
            if (ret != ESP_OK) { set_error(tree_error(ret, "Rebase failed")); return ret; }

            local_head = newbase;
            st->rebased = true;
        }
    } else if (remote_has_branch && git_oid_eq(&remote_sha, &local_head)) {
        if (!ref_write(remoteref, &remote_sha)) return ESP_FAIL;
    }

    /* 5. checkout the integrated tree */
    {
        git_oid sub;
        ret = subtree_for_commit(&local_head, &sub);
        if (ret == ESP_OK) {
            notify(GIT_SYNC_IN_PROGRESS, "Updating working files...");
            ret = s_cfg.full_tree ? full_checkout(&sub, &st->files_out, &st->files_skipped)
                                  : checkout_subtree(&sub, &st->files_out, &st->files_skipped);
        }
        if (ret != ESP_OK) {
            set_error(tree_error(ret, "Cannot write files to the SD card"));
            return ret;
        }
        if (!git_oid_eq(&local_head, &committed_head) && !ref_write(localref, &local_head))
            return ESP_FAIL;
    }

    /* 6. push */
    bool want_push = (dir != GIT_SYNC_PULL);
    bool have_remote_target = (s_cfg.repo_url[0] != '\0');

    /* What the push would be layered on top of: the remote's current
     * tip, or the zero oid if the branch does not exist there yet (a
     * brand-new / empty remote repo) -- git's smart-HTTP protocol
     * represents "create this ref" with an all-zero old-oid. Comparing
     * against &local_head itself in that case (as this used to) is
     * trivially always "equal" and silently skips every push to an
     * empty remote, no matter what is committed locally. */
    git_oid remote_baseline;
    if (remote_has_branch) remote_baseline = remote_sha;
    else git_oid_clear(&remote_baseline);

    if (want_push && have_remote_target && !git_oid_eq(&local_head, &remote_baseline)) {

        if (remote_has_branch && !git_is_ancestor(&remote_sha, &local_head)) {
            snprintf(msg, sizeof(msg), "Push blocked: %s changed during sync -- retry", host);
            set_error(msg);
            return ESP_FAIL;
        }

        snprintf(msg, sizeof(msg), "Pushing to %s...", host);
        notify(GIT_SYNC_IN_PROGRESS, msg);
        git_oidset set = {};
        git_oid haves[1];
        int nh = 0;
        if (remote_has_branch) haves[nh++] = remote_sha;

        ret = git_reachable_objects(&local_head, 1, haves, nh, &set);
        if (ret != ESP_OK) { git_oidset_free(&set); set_error("Cannot enumerate objects"); return ret; }

        char pack[160];
        snprintf(pack, sizeof(pack), "%s/tmp/push.pack", git_repo_gitdir());
        ret = git_pack_write_file(pack, &set, pack_progress);
        git_oidset_free(&set);
        if (ret != ESP_OK) { remove(pack); set_error("Cannot build packfile"); return ret; }

        snprintf(msg, sizeof(msg), "Pushing to %s...", host);
        notify(GIT_SYNC_IN_PROGRESS, msg);

        /* A connection that breaks while sending (a weak WiFi signal)
         * is retried. If the server did apply a push whose answer was
         * lost, the retry is refused as stale and the next sync finds
         * the server up to date. */
        git_buf report = GIT_BUF_INIT;
        for (int attempt = 1;; attempt++) {
            ret = git_http_push(&remote, server_ref, &remote_baseline, &local_head, pack, &report);
            if (ret != ESP_ERR_TIMEOUT || attempt >= 3) break;
            ESP_LOGW(TAG, "push attempt %d lost the connection, retrying", attempt);
            snprintf(msg, sizeof(msg), "Connection lost, pushing to %s again...", host);
            notify(GIT_SYNC_IN_PROGRESS, msg);
            git_buf_free(&report);
            vTaskDelay(pdMS_TO_TICKS(2000));
        }
        remove(pack);
        if (ret != ESP_OK) {
            ESP_LOGE(TAG, "push report: %.*s", (int)report.len, (char *)report.data);
            git_buf_free(&report);
            if (ret == ESP_ERR_TIMEOUT)
                snprintf(msg, sizeof(msg), "Connection to %s lost while pushing", host);
            else
                snprintf(msg, sizeof(msg), "%s rejected the push", host);
            set_error(msg);
            return ret;
        }
        git_buf_free(&report);

        /* The push went through; without the record the files only look
         * not pushed (Del refuses them) until the next sync. */
        if (!ref_write(remoteref, &local_head)) return ESP_FAIL;
        st->pushed = true;
        ESP_LOGI(TAG, "pushed %s", local_head.hex);
    }

    return ESP_OK;
}

/* ---- task ------------------------------------------------------- */

static void run_sync(git_sync_direction_t dir)
{
    if (!wifi_manager_network_up()) {
        set_error("WiFi not connected");
        return;
    }

    /* Modem sleep makes a weak link drop more packets; keep the radio
     * awake for the duration of the sync. */
    wifi_ps_type_t old_ps = WIFI_PS_MIN_MODEM;
    bool ps_saved = esp_wifi_get_ps(&old_ps) == ESP_OK;
    if (ps_saved) esp_wifi_set_ps(WIFI_PS_NONE);

    sync_stats st;
    esp_err_t ret = do_sync(dir, &st);

    if (ps_saved) esp_wifi_set_ps(old_ps);

    git_repo_close();

    if (ret == ESP_OK) {
        char summary[128];
        size_t pos = 0;
        pos += snprintf(summary + pos, sizeof(summary) - pos,
                        st.nconflicts ? "Sync done, %d conflict(s)" : "Sync complete",
                        st.nconflicts);
        const char *parts[6];
        int np = 0;
        char b1[24], b2[24], b3[32];
        if (st.committed_local) parts[np++] = "committed";
        if (st.fast_forwarded)  parts[np++] = "fast-forward";
        if (st.rebased)         parts[np++] = "rebased";
        if (st.files_out) { snprintf(b1, sizeof(b1), "%d file(s) updated", st.files_out); parts[np++] = b1; }
        if (st.files_skipped) {
            snprintf(b3, sizeof(b3), "%d not copied to the card", st.files_skipped);
            parts[np++] = b3;
        }
        if (st.pushed) { snprintf(b2, sizeof(b2), "pushed"); parts[np++] = b2; }
        if (np) {
            pos += snprintf(summary + pos, sizeof(summary) - pos, " (");
            for (int i = 0; i < np && pos < sizeof(summary); i++)
                pos += snprintf(summary + pos, sizeof(summary) - pos, "%s%s",
                                i ? ", " : "", parts[i]);
            snprintf(summary + pos, sizeof(summary) - pos, ")");
        }
        notify(GIT_SYNC_SUCCESS, summary);
    } else if (s_state != GIT_SYNC_ERROR) {
        set_error("Sync failed");
    }
}

static void sync_worker(void *arg)
{
    (void)arg;
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        run_sync(s_req_dir);
    }
}

/* ---- config --------------------------------------------------- */

static void trim(char *s)
{
    size_t n = strlen(s);
    while (n && (s[n - 1] == '\r' || s[n - 1] == '\n' || s[n - 1] == ' ' || s[n - 1] == '\t'))
        s[--n] = '\0';
}

/* Copy a git.cfg value; false when it does not fit. A cut value (a
 * long token, for one) would fail later in a way that is hard to trace
 * back here, so say which key was cut -- never the value, which may be
 * a secret. */
static bool cfg_set(char *dst, size_t sz, const char *key, const char *val)
{
    if (snprintf(dst, sz, "%s", val) < (int)sz) return true;
    ESP_LOGW(TAG, "git.cfg: %s is too long (%u bytes, at most %u)",
             key, (unsigned)strlen(val), (unsigned)(sz - 1));
    return false;
}

static void parse_config(git_cfg_t *c, const char *data, const char *dir)
{
    memset(c, 0, sizeof(*c));
    snprintf(c->branch, sizeof(c->branch), "%s", "main");
    snprintf(c->local_path, sizeof(c->local_path), "%s", dir);
    /* A cut repository URL, branch or path names a different place on
     * the server: never sync with one. */
    const char *p = data;
    while (*p) {
        const char *nl = strchr(p, '\n');
        size_t linelen = nl ? (size_t)(nl - p) : strlen(p);
        char line[400];
        if (linelen >= sizeof(line)) {
            ESP_LOGW(TAG, "git.cfg: line of %u bytes truncated to %u",
                     (unsigned)linelen, (unsigned)(sizeof(line) - 1));
            linelen = sizeof(line) - 1;
        }
        memcpy(line, p, linelen);
        line[linelen] = '\0';
        p = nl ? nl + 1 : p + strlen(p);

        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = '\0';
        char *key = line;
        char *val = eq + 1;
        trim(key);
        trim(val);

#define CFG_SET(field) cfg_set(c->field, sizeof(c->field), key, val)
        if (!strcmp(key, "repo_url"))          c->too_long |= !CFG_SET(repo_url);
        else if (!strcmp(key, "branch"))       c->bad_branch |= !CFG_SET(branch);
        else if (!strcmp(key, "token"))        CFG_SET(token);
        else if (!strcmp(key, "username"))     CFG_SET(username);
        else if (!strcmp(key, "author_name"))  CFG_SET(author_name);
        else if (!strcmp(key, "author_email")) CFG_SET(author_email);
        else if (!strcmp(key, "path")) {
            c->too_long |= !CFG_SET(remote_path);
            /* normalise: no leading '/', exactly one trailing '/' */
            char *q = c->remote_path;
            while (*q == '/') memmove(q, q + 1, strlen(q));
            size_t n = strlen(c->remote_path);
            while (n && c->remote_path[n - 1] == '/') c->remote_path[--n] = '\0';
            if (n && n + 1 < sizeof(c->remote_path)) {
                c->remote_path[n] = '/';
                c->remote_path[n + 1] = '\0';
            }
        }
    }

#undef CFG_SET
    if (c->branch[0] == '\0') snprintf(c->branch, sizeof(c->branch), "%s", "main");
    /* The branch name becomes a path under .git/refs: refuse one that
     * is not a valid name (and would reach elsewhere). */
    if (!git_branch_name_ok(c->branch)) c->bad_branch = true;
    c->configured = (c->repo_url[0] != '\0') && !c->bad_branch && !c->too_long;
}

/* "<dir>/git.cfg" */
static void cfg_path(const char *dir, char *out, size_t osz)
{
    joinp(out, osz, dir, "git.cfg");
}

/* Load <dir>/git.cfg into *c. Returns c->configured; a missing file
 * leaves an unconfigured config for dir. */
static bool load_config(git_cfg_t *c, const char *dir)
{
    char path[200];
    cfg_path(dir, path, sizeof(path));
    char *data = NULL;
    size_t len = 0;
    if (sd_card_read_file(path, &data, &len) == ESP_OK && data) {
        parse_config(c, data, dir);
        free(data);
    } else {
        parse_config(c, "", dir);
    }
    c->full_tree = s_full_tree_cb && s_full_tree_cb(dir);
    return c->configured;
}

/* ---- public API --------------------------------------------- */

extern "C" esp_err_t git_sync_init(void)
{
    /* Nothing to load up front: each project folder carries its own
     * git.cfg, read when that project is synced or checked. */
    return ESP_OK;
}

/* ---- Draftbox --------------------------------------------- */

/* Set while git_sync_draftbox_connect() runs (on a worker task), so a
 * sync cannot start with a configuration that is being replaced. */
static volatile bool s_draftbox_busy = false;

/* Keys that describe the remote repository. Connecting to a Draftbox
 * repository replaces all of them with what the server returned:
 * repo_url, token, username and branch (when sent). path is dropped --
 * a sub-directory chosen for the previous repository would not exist
 * on the new one -- so the whole repository is synced. */
static bool is_repo_key(const char *line)
{
    static const char *const keys[] = { "repo_url", "token", "username", "branch", "path" };
    while (*line == ' ' || *line == '\t') line++;
    for (const char *k : keys) {
        size_t n = strlen(k);
        if (strncmp(line, k, n) != 0) continue;
        const char *p = line + n;
        while (*p == ' ' || *p == '\t') p++;
        if (*p == '=') return true;
    }
    return false;
}

/* Normalise the user's site entry into a bare "host[:port][/prefix]". */
static bool normalise_site(const char *in, char *out, size_t out_sz)
{
    while (*in == ' ' || *in == '\t') in++;
    if (!strncasecmp(in, "https://", 8)) in += 8;
    else if (!strncasecmp(in, "http://", 7)) in += 7;
    snprintf(out, out_sz, "%s", in);
    size_t n = strlen(out);
    while (n && (out[n - 1] == '/' || out[n - 1] == ' ' || out[n - 1] == '\t'))
        out[--n] = '\0';
    if (n == 0 || out[0] == '/') return false;
    for (const char *p = out; *p; p++) {
        unsigned char c = (unsigned char)*p;
        if (c <= 0x20 || c >= 0x7f || c == '"' || c == '\\' || c == '?' || c == '#' || c == '@')
            return false;
    }
    return true;
}

static esp_err_t draftbox_connect(const char *dir, const char *site, const char *otp,
                                  char *msg, size_t msg_len)
{
    char cfgfile[200];
    cfg_path(dir, cfgfile, sizeof(cfgfile));
    char host[128];
    if (!normalise_site(site ? site : "", host, sizeof(host))) {
        snprintf(msg, msg_len, "invalid site name");
        return ESP_ERR_INVALID_ARG;
    }
    char pw[9];
    size_t n = 0;
    for (const char *p = otp ? otp : ""; *p; p++) {
        if (*p == ' ' || *p == '-') continue;
        if (*p < '0' || *p > '9' || n >= 8) { n = 0; break; }
        pw[n++] = *p;
    }
    if (n != 8) {
        snprintf(msg, msg_len, "password must be 8 digits");
        return ESP_ERR_INVALID_ARG;
    }
    pw[8] = '\0';

    if (!wifi_manager_network_up()) {
        snprintf(msg, msg_len, "connect WiFi first");
        return ESP_ERR_INVALID_STATE;
    }
    /* The password works only once: make sure the result can be stored
     * before spending it. */
    if (!sd_card_is_ready()) {
        snprintf(msg, msg_len, "no SD card");
        return ESP_ERR_INVALID_STATE;
    }

    draftbox_result_t *res = (draftbox_result_t *)calloc(1, sizeof(*res));
    if (!res) {
        snprintf(msg, msg_len, "out of memory");
        return ESP_ERR_NO_MEM;
    }
    esp_err_t err = draftbox_token_exchange(host, pw, res);
    if (err != ESP_OK) {
        snprintf(msg, msg_len, "%s", res->error);
        free(res);
        return err;
    }

    /* Keep every line of the old git.cfg that does not describe the
     * remote repository (author_name, author_email, comments...). */
    std::string cfg;
    char *old = NULL;
    size_t old_len = 0;
    git_cfg_t *prev = (git_cfg_t *)calloc(1, sizeof(git_cfg_t));
    if (!prev) {
        memset(res->token, 0, sizeof(res->token));
        free(res);
        snprintf(msg, msg_len, "out of memory");
        return ESP_ERR_NO_MEM;
    }
    parse_config(prev, "", dir);
    if (sd_card_read_file(cfgfile, &old, &old_len) == ESP_OK && old) {
        parse_config(prev, old, dir);
        const char *p = old;
        const char *end = old + old_len;
        while (p < end) {
            const char *nl = (const char *)memchr(p, '\n', (size_t)(end - p));
            size_t len = nl ? (size_t)(nl - p) : (size_t)(end - p);
            std::string line(p, len);
            p += len + (nl ? 1 : 0);
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.empty() || is_repo_key(line.c_str())) continue;
            cfg += line;
            cfg += '\n';
        }
    }
    free(old);
    cfg += "repo_url=";
    cfg += res->clone_url;
    cfg += "\ntoken=";
    cfg += res->token;
    cfg += '\n';
    if (res->user[0]) {
        cfg += "username=";
        cfg += res->user;
        cfg += '\n';
    }
    if (res->branch[0]) {
        cfg += "branch=";
        cfg += res->branch;
        cfg += '\n';
    }

    err = sd_card_write_file(cfgfile, cfg.data(), cfg.size());
    if (err != ESP_OK) {
        snprintf(msg, msg_len, "cannot write git.cfg");
    } else {
        /* The remote-tracking ref describes what is on the *previous*
         * server; git_sync_file_status() must not take it as proof that
         * a file is stored on the new one. The next sync recreates it. */
        if (prev->repo_url[0] && !prev->bad_branch &&
            strcmp(prev->repo_url, res->clone_url) != 0) {
            char refpath[400];
            snprintf(refpath, sizeof(refpath), "%s/.git/refs/remotes/origin/%s",
                     dir, prev->branch);
            if (sd_card_file_exists(refpath)) sd_card_delete_file(refpath);
        }
        ESP_LOGI(TAG, "Draftbox: %s now points at %s", cfgfile, res->clone_url);
        snprintf(msg, msg_len, "connected to %.80s%s",
                 res->repository[0] ? res->repository : res->clone_url,
                 res->read_only ? " (read-only)" : "");
    }
    /* Do not leave the secret lying around in freed heap. */
    memset(prev, 0, sizeof(*prev));
    free(prev);
    memset(res->token, 0, sizeof(res->token));
    std::fill(cfg.begin(), cfg.end(), '\0');
    free(res);
    return err;
}

extern "C" esp_err_t git_sync_draftbox_connect(const char *project_dir,
                                               const char *site, const char *otp,
                                               char *msg, size_t msg_len)
{
    if (!project_dir || !project_dir[0]) {
        snprintf(msg, msg_len, "no project selected");
        return ESP_ERR_INVALID_ARG;
    }
    if (s_state == GIT_SYNC_IN_PROGRESS || s_draftbox_busy) {
        snprintf(msg, msg_len, "sync in progress, try later");
        return ESP_ERR_INVALID_STATE;
    }
    s_draftbox_busy = true;
    esp_err_t err = draftbox_connect(project_dir, site, otp, msg, msg_len);
    s_draftbox_busy = false;
    return err;
}

extern "C" esp_err_t git_sync_start(const char *project_dir, git_sync_direction_t direction)
{
    if (s_state == GIT_SYNC_IN_PROGRESS) { set_error("Sync already in progress"); return ESP_ERR_INVALID_STATE; }
    if (s_draftbox_busy) { set_error("Draftbox connection in progress"); return ESP_ERR_INVALID_STATE; }
    if (!project_dir || !project_dir[0]) { set_error("No project selected"); return ESP_ERR_INVALID_ARG; }
    if (!load_config(&s_cfg, project_dir)) {
        set_error(s_cfg.bad_branch ? "Invalid branch name in git.cfg"
                  : s_cfg.too_long ? "Repository URL or path in git.cfg too long"
                  : "Not configured");
        return ESP_ERR_INVALID_STATE;
    }
    ESP_LOGI(TAG, "Sync %s: %s branch=%s path=%s", project_dir, s_cfg.repo_url,
             s_cfg.branch, s_cfg.remote_path[0] ? s_cfg.remote_path : "(root)");

    s_state = GIT_SYNC_IN_PROGRESS;

    if (!s_worker) {
        if (!s_stack_buf) {
            s_stack_buf = (StackType_t *)heap_caps_malloc(GIT_SYNC_STACK_SIZE, GIT_SYNC_STACK_CAPS);
            if (!s_stack_buf) { set_error("Failed to alloc sync stack"); return ESP_ERR_NO_MEM; }
        }
        s_worker = xTaskCreateStaticPinnedToCore(
            sync_worker, "git_sync", GIT_SYNC_STACK_SIZE / sizeof(StackType_t),
            NULL, 3, s_stack_buf, &s_task_tcb, 0);
        if (!s_worker) { set_error("Failed to start sync task"); return ESP_FAIL; }
    }
    s_req_dir = direction;
    xTaskNotifyGive(s_worker);
    return ESP_OK;
}

static git_sync_file_status_t file_diff_cfg(git_cfg_t *c, const char *project_dir,
                                            const char *name,
                                            const char *data, size_t len,
                                            int *added, int *deleted);

/* Lines added / deleted from the server's blob to the new content (in
 * memory, or the file at path when data is NULL). Both are streamed:
 * only a hash per line is kept. */
static void line_counts(const git_oid *old_oid, const char *data, size_t len,
                        const char *path, int *added, int *deleted)
{
    git_odb_stream s;
    if (git_odb_stream_open(&s, old_oid) != ESP_OK) return;
    if (s.type == GIT_OBJ_BLOB) {
        git_reader ra, rb;
        git_reader_odb(&ra, &s);
        git_mem_src m;
        FILE *f = NULL;
        if (data) git_reader_mem(&rb, &m, data, len);
        else if ((f = fopen(path, "rb")) != NULL) git_reader_file(&rb, f);
        int a, d;
        if ((data || f) && git_diff_line_counts(&ra, &rb, &a, &d) == ESP_OK) {
            *added = a;
            *deleted = d;
        }
        if (f) fclose(f);
    }
    git_odb_stream_close(&s);
}

extern "C" git_sync_file_status_t git_sync_file_diff(const char *project_dir,
                                                    const char *name,
                                                    const char *data, size_t len,
                                                    int *added, int *deleted)
{
    if (added) *added = -1;
    if (deleted) *deleted = -1;
    if (!project_dir || !project_dir[0]) return GIT_SYNC_FILE_NOT_CONFIGURED;
    /* The sync task owns the repository while it runs, and it can
     * rewrite both the file and the refs. Both this check and
     * git_sync_start() run on the UI task, so the state cannot change
     * under us. */
    if (s_state == GIT_SYNC_IN_PROGRESS) return GIT_SYNC_FILE_BUSY;
    git_cfg_t *c = (git_cfg_t *)calloc(1, sizeof(git_cfg_t));
    if (!c) return GIT_SYNC_FILE_ERROR;
    git_sync_file_status_t result = file_diff_cfg(c, project_dir, name, data, len,
                                                  added, deleted);
    memset(c, 0, sizeof(*c));
    free(c);
    return result;
}

static git_sync_file_status_t file_diff_cfg(git_cfg_t *c, const char *project_dir,
                                            const char *name,
                                            const char *data, size_t len,
                                            int *added, int *deleted)
{
    if (!load_config(c, project_dir)) return GIT_SYNC_FILE_NOT_CONFIGURED;
    if (!name || !*name) return GIT_SYNC_FILE_NOT_PUSHED;
    if (c->full_tree) {
        /* a path below the project folder */
        if (strlen(name) >= GIT_PATH_MAX || full_path_ignored(name) || !full_path_name_ok(name))
            return GIT_SYNC_FILE_NOT_PUSHED;
    } else if (strchr(name, '/') || !is_doc(name)) {
        return GIT_SYNC_FILE_NOT_PUSHED;
    }

    /* Look for the remote-tracking ref first: git_repo_open() would
     * create an empty repository on a card that was never synced. */
    char remoteref[96];
    snprintf(remoteref, sizeof(remoteref), "refs/remotes/origin/%s", c->branch);
    char refpath[400];
    snprintf(refpath, sizeof(refpath), "%s/.git/%s", c->local_path, remoteref);
    if (!sd_card_file_exists(refpath)) return GIT_SYNC_FILE_NOT_PUSHED;

    char path[400];
    joinp(path, sizeof(path), c->local_path, name);
    git_oid work_blob;
    if ((data ? git_odb_hash(GIT_OBJ_BLOB, data, len, &work_blob)
              : git_odb_hash_file(GIT_OBJ_BLOB, path, &work_blob)) != ESP_OK)
        return GIT_SYNC_FILE_ERROR;

    git_sync_file_status_t result = GIT_SYNC_FILE_ERROR;
    if (git_repo_open(c->local_path) != ESP_OK) return result;
    git_oid pushed, sub;
    if (git_ref_read(remoteref, &pushed) != ESP_OK) {
        result = GIT_SYNC_FILE_NOT_PUSHED;
    } else if (subtree_for_commit_at(c->remote_path, &pushed, &sub) == ESP_OK) {
        /* a path in a sub-folder: that folder's tree, then the name */
        const char *leaf = strrchr(name, '/');
        esp_err_t dr = ESP_OK;
        if (leaf && !git_oid_is_zero(&sub)) {
            char dir[GIT_PATH_MAX];
            snprintf(dir, sizeof(dir), "%.*s", (int)(leaf - name), name);
            dr = git_tree_subtree_oid(&sub, dir, &sub);
            if (dr == ESP_ERR_NOT_FOUND) { git_oid_clear(&sub); dr = ESP_OK; }
        }
        leaf = leaf ? leaf + 1 : name;
        if (dr != ESP_OK) {
            result = GIT_SYNC_FILE_ERROR;
        } else if (git_oid_is_zero(&sub)) {
            result = GIT_SYNC_FILE_NOT_PUSHED;
        } else {
            git_tree t = {};
            if (git_tree_load(&sub, &t) == ESP_OK) {
                const git_tree_entry *e = git_tree_get(&t, leaf);
                if (!e)                              result = GIT_SYNC_FILE_NOT_PUSHED;
                else if (git_oid_eq(&e->oid, &work_blob)) result = GIT_SYNC_FILE_PUSHED;
                else                                 result = GIT_SYNC_FILE_MODIFIED;
                if (result == GIT_SYNC_FILE_MODIFIED && added && deleted)
                    line_counts(&e->oid, data, len, path, added, deleted);
                git_tree_free(&t);
            }
        }
    }
    git_repo_close();
    ESP_LOGI(TAG, "file status %s: %d", name, (int)result);
    return result;
}

/* Paths are built in functions of their own, so that the buffers are off
 * the stack while progress() draws the screen. */
__attribute__((noinline))
static bool project_has_ref(const char *project_dir, const char *ref)
{
    char path[400];
    snprintf(path, sizeof(path), "%s/.git/%s", project_dir, ref);
    return sd_card_file_exists(path);
}

__attribute__((noinline))
static bool project_hash_file(const char *project_dir, const char *name, git_oid *blob)
{
    char path[400];
    joinp(path, sizeof(path), project_dir, name);
    return path[0] && git_odb_hash_file(GIT_OBJ_BLOB, path, blob) == ESP_OK;
}

/* project_status_cfg() of a full-tree project: every synced file,
 * however deep. */
static void project_status_full(git_cfg_t *c, const char *project_dir,
                                git_sync_project_status_t *st,
                               git_sync_progress_cb_t progress)
{
    git_path_list local;
    if (full_list_worktree(project_dir, &local) != ESP_OK) { st->error = true; return; }

    char remoteref[96];
    snprintf(remoteref, sizeof(remoteref), "refs/remotes/origin/%s", c->branch);

    git_path_list t = {};
    bool have_tree = false;
    if (project_has_ref(project_dir, remoteref) && git_repo_open(project_dir) == ESP_OK) {
        git_oid pushed, sub;
        if (git_ref_read(remoteref, &pushed) == ESP_OK &&
            subtree_for_commit_at(c->remote_path, &pushed, &sub) == ESP_OK &&
            git_tree_flatten(&sub, &t) == ESP_OK)
            have_tree = true;
        else
            st->error = true;
    }
    st->never_pushed = !have_tree && !st->error;

    int seen_on_server = 0;
    for (int i = 0; i < local.n; i++) {
        if (progress && !progress(i, local.n)) { st->cancelled = true; break; }
        st->files++;
        const git_path_entry *e = have_tree ? git_path_list_find(&t, local.v[i].path) : NULL;
        if (!e) { st->not_pushed++; continue; }
        seen_on_server++;
        git_oid blob;
        if (!project_hash_file(project_dir, local.v[i].path, &blob)) {
            st->error = true;
            continue;
        }
        if (git_oid_eq(&e->oid, &blob)) st->pushed++;
        else st->modified++;
    }
    if (have_tree) {
        int server_files = 0;
        for (int i = 0; i < t.n; i++)
            if (full_synced(&t.v[i])) server_files++;
        st->deleted_locally = server_files - seen_on_server;
        if (st->deleted_locally < 0) st->deleted_locally = 0;
    }
    git_path_list_free(&t);
    git_path_list_free(&local);
    git_repo_close();
}

static void project_status_cfg(git_cfg_t *c, const char *project_dir,
                               git_sync_project_status_t *st,
                               git_sync_progress_cb_t progress)
{
    if (!load_config(c, project_dir)) return;
    st->configured = true;
    if (c->full_tree) { project_status_full(c, project_dir, st, progress); return; }

    sd_card_file_entry_t *entries = NULL;
    int count = 0;
    if (sd_card_list_dir(project_dir, &entries, &count) != ESP_OK) { st->error = true; return; }

    char remoteref[96];
    snprintf(remoteref, sizeof(remoteref), "refs/remotes/origin/%s", c->branch);

    git_tree t = {};
    bool have_tree = false;
    if (project_has_ref(project_dir, remoteref) && git_repo_open(project_dir) == ESP_OK) {
        git_oid pushed, sub;
        if (git_ref_read(remoteref, &pushed) == ESP_OK &&
            subtree_for_commit_at(c->remote_path, &pushed, &sub) == ESP_OK) {
            if (git_oid_is_zero(&sub) || git_tree_load(&sub, &t) == ESP_OK)
                have_tree = true;
            else
                st->error = true;
        } else {
            st->error = true;
        }
    }
    st->never_pushed = !have_tree && !st->error;

    int seen_on_server = 0;
    for (int i = 0; i < count; i++) {
        if (entries[i].is_dir || !is_doc(entries[i].name)) continue;
        if (progress && !progress(i, count)) { st->cancelled = true; break; }
        st->files++;
        const git_tree_entry *e = have_tree ? git_tree_get(&t, entries[i].name) : NULL;
        if (!e) { st->not_pushed++; continue; }
        seen_on_server++;
        git_oid blob;
        if (!project_hash_file(project_dir, entries[i].name, &blob)) { st->error = true; continue; }
        if (git_oid_eq(&e->oid, &blob)) st->pushed++;
        else st->modified++;
    }
    if (have_tree) {
        int server_docs = 0;
        for (int i = 0; i < t.count; i++) {
            if ((t.entries[i].mode & 040000) != 040000 && is_doc(t.entries[i].name))
                server_docs++;
        }
        st->deleted_locally = server_docs - seen_on_server;
        if (st->deleted_locally < 0) st->deleted_locally = 0;
    }
    git_tree_free(&t);
    git_repo_close();
    sd_card_free_list(entries);
}

extern "C" void git_sync_project_status(const char *project_dir,
                                        git_sync_project_status_t *st,
                               git_sync_progress_cb_t progress)
{
    memset(st, 0, sizeof(*st));
    if (!project_dir || !project_dir[0]) return;
    if (s_state == GIT_SYNC_IN_PROGRESS) {
        st->busy = true;
        st->configured = git_sync_is_configured(project_dir);
        return;
    }
    git_cfg_t *c = (git_cfg_t *)calloc(1, sizeof(git_cfg_t));
    if (!c) { st->error = true; return; }
    project_status_cfg(c, project_dir, st, progress);
    memset(c, 0, sizeof(*c));
    free(c);
}

extern "C" git_sync_file_status_t git_sync_file_status(const char *project_dir,
                                                      const char *name)
{
    return git_sync_file_diff(project_dir, name, NULL, 0, NULL, NULL);
}

extern "C" void git_sync_set_full_tree_cb(git_sync_full_tree_cb_t cb) { s_full_tree_cb = cb; }
extern "C" git_sync_state_t git_sync_get_state(void) { return s_state; }
extern "C" void git_sync_set_callback(git_sync_callback_t cb) { s_callback = cb; }
extern "C" bool git_sync_is_configured(const char *project_dir)
{
    if (!project_dir || !project_dir[0]) return false;
    git_cfg_t *c = (git_cfg_t *)calloc(1, sizeof(git_cfg_t));
    if (!c) return false;
    bool ok = load_config(c, project_dir);
    memset(c, 0, sizeof(*c));
    free(c);
    return ok;
}

extern "C" bool git_sync_get_remote(const char *project_dir, char *host, size_t host_sz,
                                    char *repo, size_t repo_sz,
                                    char *branch, size_t branch_sz)
{
    if (host_sz) host[0] = '\0';
    if (repo_sz) repo[0] = '\0';
    if (branch_sz) branch[0] = '\0';
    if (!project_dir || !project_dir[0]) return false;
    git_cfg_t *c = (git_cfg_t *)calloc(1, sizeof(git_cfg_t));
    if (!c) return false;
    bool ok = load_config(c, project_dir);
    if (ok) {
        remote_host_of(c->repo_url, host, host_sz);
        repo_name_of(c->repo_url, repo, repo_sz);
        snprintf(branch, branch_sz, "%s", c->branch);
    }
    memset(c, 0, sizeof(*c));
    free(c);
    return ok;
}

extern "C" const char *git_sync_get_project_dir(void) { return s_cfg.local_path; }
extern "C" const char *git_sync_get_last_error(void) { return s_last_error; }
