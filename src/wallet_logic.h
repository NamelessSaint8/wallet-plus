/* Wallet Plus: the rules and the GameData reads, apart from the game and from Windows (src/test_logic.c checks them).

   GameData layout as the game reads it (and as Triforce's host/hos_main.c has it), for Ocarina of Time (Switch 2) 2.0.0,
   main build E0F3CCFAF50065AE4EA01EB5AEB13B1A45DA3348. A table is open addressing over (u32 hash, u32 index) pairs,
   starting at hash % size; an empty key ends the search. */
#ifndef WALLET_LOGIC_H
#define WALLET_LOGIC_H
#include <stdint.h>
#include <string.h>

enum { WP_CHILD = 200, WP_ADULT = 500, WP_GIANT = 1000, WP_ADULT_PLUS = 1000, WP_GIANT_PLUS = 9999, WP_GIFT_MAX = 9999 };

#define WP_GAMEDATA_SLOT 0x84c9e180ULL   /* holder of the GameDataMgr singleton */
#define WP_CAPACITY      0xf80f8077u     /* the capacity struct */
#define WP_RUPEE_MEMBER  0x3b58ca14u     /* its "Rupee" member (MurmurHash3 of "Rupee") */
#define WP_CUR_RUPEE     0xa77921d7u     /* Int PlayerStatus.CurrentRupee */
#define WP_POUCH         0x3da094e3u     /* struct: item name hash -> the item's struct */
#define WP_STOCK         0x22344481u     /* an item struct's Stock member */
#define WP_GOT_ONCE      0xade0ef78u     /* struct: item name hash -> Bool "got it once" */

/* MurmurHash3 x86_32, seed 0: how GameData hashes names */
static inline uint32_t wp_murmur3(const char *s) {
    const size_t n = strlen(s);
    uint32_t h = 0, k;
    size_t i = 0;
    for (; i + 4 <= n; i += 4) {
        memcpy(&k, s + i, 4);
        k *= 0xcc9e2d51u, k = k << 15 | k >> 17, k *= 0x1b873593u;
        h ^= k, h = h << 13 | h >> 19, h = h * 5 + 0xe6546b64u;
    }
    k = 0;
    switch (n & 3) {
    case 3: k ^= (uint32_t)(uint8_t)s[i + 2] << 16; /* fall through */
    case 2: k ^= (uint32_t)(uint8_t)s[i + 1] << 8;  /* fall through */
    case 1: k ^= (uint8_t)s[i], k *= 0xcc9e2d51u, k = k << 15 | k >> 17, k *= 0x1b873593u, h ^= k;
    }
    h ^= (uint32_t)n;
    h ^= h >> 16, h *= 0x85ebca6bu, h ^= h >> 13, h *= 0xc2b2ae35u, h ^= h >> 16;
    return h;
}

/* The capacity wanted. giant / adult: 1 the wallet is owned, 0 not, -1 the save data has no such item (not owned, as
   Triforce reads it too). A capacity this mod never sets (another mod's) is left alone, and so is the child's wallet. */
static inline int wp_target_cap(int cap, int giant, int adult, int adult_on, int giant_on) {
    if (cap != WP_CHILD && cap != WP_ADULT && cap != WP_GIANT && cap != WP_GIANT_PLUS) return cap;
    if (giant > 0) return giant_on ? WP_GIANT_PLUS : WP_GIANT;
    if (adult > 0) return adult_on ? WP_ADULT_PLUS : WP_ADULT;
    return cap;
}

/* The wallet Link carries, whose gift the menu offers (one gift with each wallet): the largest he owns */
enum { WP_TIER_FIRST, WP_TIER_ADULT, WP_TIER_GIANT, WP_TIERS };
static inline int wp_wallet_tier(int giant, int adult) { return giant > 0 ? WP_TIER_GIANT : adult > 0 ? WP_TIER_ADULT : WP_TIER_FIRST; }

/* What a gift adds: all of it, or what still fits in the wallet */
static inline int wp_gift_fits(int cur, int cap, int gift) {
    const int room = cap > cur ? cap - cur : 0;
    if (gift < 0) gift = 0;
    return gift < room ? gift : room;
}

/* The gift amount, typed a digit at a time or stepped: always 0..WP_GIFT_MAX */
static inline int wp_amount_digit(int v, int d) { const int n = v * 10 + d; return n > WP_GIFT_MAX ? v : n; }
static inline int wp_amount_step(int v, int by) { v += by; return v < 0 ? 0 : v > WP_GIFT_MAX ? WP_GIFT_MAX : v; }

/* ---- the gift menu: its rows and what each input does there ---- */
enum { WP_ROW_ADULT, WP_ROW_GIANT, WP_ROW_AMOUNT, WP_ROW_DEPOSIT, WP_ROWS };
enum { WP_UP, WP_DOWN, WP_LEFT, WP_RIGHT, WP_LESS, WP_MORE, WP_OK, WP_CLOSE, WP_BACKSPACE, WP_DIGIT };   /* WP_DIGIT + 0..9 */
enum { WP_NOTHING, WP_SWITCHED, WP_GIFT, WP_CLOSED, WP_USED_ALREADY, WP_NO_AMOUNT };
typedef struct WpMenu { int row, amount, adult_on, giant_on, used; } WpMenu;

/* One input. fresh: a new press, not a held one repeating (a switch flips only on a new press). WP_GIFT: pay m->amount
   and close; WP_SWITCHED: a wallet switch changed (save it) */
static inline int wp_menu(WpMenu *m, int in, int fresh) {
    const int toggle_row = m->row == WP_ROW_ADULT || m->row == WP_ROW_GIANT;
    if (in == WP_UP) m->row = (m->row + WP_ROWS - 1) % WP_ROWS;
    else if (in == WP_DOWN) m->row = (m->row + 1) % WP_ROWS;
    else if (in == WP_CLOSE) return WP_CLOSED;
    else if ((in == WP_LEFT || in == WP_RIGHT || in == WP_OK) && toggle_row) {
        if (!fresh) return WP_NOTHING;
        if (m->row == WP_ROW_ADULT) m->adult_on = !m->adult_on;
        else m->giant_on = !m->giant_on;
        return WP_SWITCHED;
    } else if (in == WP_OK) {
        if (m->used) return WP_USED_ALREADY;
        return m->amount ? WP_GIFT : WP_NO_AMOUNT;
    } else if (m->used) return WP_NOTHING;   /* (the amount is used up: nothing to edit) */
    else if (in == WP_LESS || in == WP_MORE) {   /* (L / R: the amount's hundreds from any row) */
        m->row = WP_ROW_AMOUNT;
        m->amount = wp_amount_step(m->amount, in == WP_LESS ? -100 : 100);
    } else if (in == WP_LEFT || in == WP_RIGHT) {
        if (m->row != WP_ROW_AMOUNT) return WP_NOTHING;
        m->amount = wp_amount_step(m->amount, in == WP_LEFT ? -1 : 1);
    } else if (in == WP_BACKSPACE) m->row = WP_ROW_AMOUNT, m->amount /= 10;
    else if (in >= WP_DIGIT && in <= WP_DIGIT + 9) m->row = WP_ROW_AMOUNT, m->amount = wp_amount_digit(m->amount, in - WP_DIGIT);
    return WP_NOTHING;
}

/* ---- the controller, as the game reads it (nn::hid GetNpadStates: 0x28-byte states, the buttons at +8) ---- */
enum { WP_NPAD_A = 1 << 0, WP_NPAD_B = 1 << 1, WP_NPAD_L = 1 << 6, WP_NPAD_R = 1 << 7, WP_NPAD_MINUS = 1 << 11,
       WP_NPAD_LEFT = 1 << 12, WP_NPAD_UP = 1 << 13, WP_NPAD_RIGHT = 1 << 14, WP_NPAD_DOWN = 1 << 15,
       WP_NPAD_OPEN = WP_NPAD_L | WP_NPAD_R | WP_NPAD_MINUS };   /* (held a second: the menu opens) */

/* The buttons and the left stick as the menu reads them: the stick pushed past half way is the d-pad */
static inline uint32_t wp_menu_buttons(uint64_t buttons, int32_t lx, int32_t ly) {
    uint32_t b = (uint32_t)buttons & 0xffff;
    if (ly > 16384) b |= WP_NPAD_UP;
    if (ly < -16384) b |= WP_NPAD_DOWN;
    if (lx < -16384) b |= WP_NPAD_LEFT;
    if (lx > 16384) b |= WP_NPAD_RIGHT;
    return b;
}

/* ---- which save the game state came from: the game's Ints (hash, value), sorted by hash ---- */
typedef struct WpInts { const uint32_t (*pair)[2]; int n; } WpInts;

static inline int wp_ints_find(const WpInts *s, uint32_t h, uint32_t *v) {
    int lo = 0, hi = s->n - 1;
    while (lo <= hi) {
        const int mid = (lo + hi) / 2;
        if (s->pair[mid][0] == h) { *v = s->pair[mid][1]; return 1; }
        if (s->pair[mid][0] < h) lo = mid + 1;
        else hi = mid - 1;
    }
    return 0;
}

/* An open of a save file, as the port asks Windows for it: a slot's progress.sav (...\slot_NN\progress.sav). Read alone:
   the game loading that save; for writing: the game saving into it. The port's own copies of the save are neither:
   Triforce's commit reads with delete sharing and writes into new, ready-N and old folders, its start copies the save
   over the working copy whole, and backups. *dir: the length
   of the slot's folder in path */
enum { WP_OPEN_OTHER, WP_OPEN_LOAD, WP_OPEN_SAVE };
static inline int wp_lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static inline int wp_ends(const uint16_t *s, size_t n, const char *tail) {
    const size_t m = strlen(tail);
    if (n < m) return 0;
    for (size_t i = 0; i < m; i++)
        if (wp_lower(s[n - m + i]) != tail[i]) return 0;
    return 1;
}
static inline int wp_save_open(const uint16_t *path, size_t n, uint32_t access, uint32_t share, uint32_t how, size_t *dir) {
    enum { WP_READ = 0x80000000u, WP_WRITE = 0x40000000u, WP_SHARE_DELETE = 4, WP_CREATE_NEW = 1, WP_CREATE_ALWAYS = 2 };   /* (Windows' values) */
    if (!wp_ends(path, n, "\\progress.sav") && !wp_ends(path, n, "/progress.sav")) return WP_OPEN_OTHER;
    const size_t d = n - 13;   /* (the slot's folder) */
    size_t name = d, parent;
    while (name && path[name - 1] != '\\' && path[name - 1] != '/') name--;
    if (d - name < 6 || !wp_ends(path + name, 5, "slot_")) return WP_OPEN_OTHER;
    parent = name ? name - 1 : 0;
    size_t from = parent;
    while (from && path[from - 1] != '\\' && path[from - 1] != '/') from--;
    if (wp_ends(path + from, parent - from, "new") && parent - from == 3) return WP_OPEN_OTHER;
    if (wp_ends(path + from, parent - from, "old") && parent - from == 3) return WP_OPEN_OTHER;
    if (parent - from > 6 && wp_ends(path + from, 6, "ready-")) return WP_OPEN_OTHER;
    for (size_t i = 0; i + 6 <= n; i++)
        if (wp_ends(path + i, 6, "backup")) return WP_OPEN_OTHER;
    *dir = d;
    /* (the game's own writes: nn::fs OpenFile to write, sharing read and write, or CreateFile, a new file. The port's copies
       of the save, written whole over what was there (Triforce's working copy made at each start), are not the game's) */
    if (how == WP_CREATE_NEW || ((access & WP_WRITE) && (share & 3) == 3 && how != WP_CREATE_ALWAYS)) return WP_OPEN_SAVE;
    if (access & WP_WRITE) return WP_OPEN_OTHER;
    return access == WP_READ && !(share & WP_SHARE_DELETE) ? WP_OPEN_LOAD : WP_OPEN_OTHER;
}

/* The share of the Ints two snapshots have in common that differ, 0..1 (a new game: most of them) */
static inline double wp_ints_changed(const WpInts *a, const WpInts *b) {
    int i = 0, j = 0, common = 0, changed = 0;
    while (i < a->n && j < b->n) {
        if (a->pair[i][0] < b->pair[j][0]) i++;
        else if (a->pair[i][0] > b->pair[j][0]) j++;
        else common++, changed += a->pair[i][1] != b->pair[j][1], i++, j++;
    }
    return common ? (double)changed / common : 1.0;
}

/* ---- GameData, through a reader that refuses memory that is not there (1 read, 0 not) ---- */
typedef struct WpMem { int (*read)(void *user, uint64_t addr, void *out, unsigned n); void *user; } WpMem;

static inline uint64_t wp_r64(const WpMem *m, uint64_t a) { uint64_t v = 0; return a && m->read(m->user, a, &v, 8) ? v : 0; }
static inline uint32_t wp_r32(const WpMem *m, uint64_t a) { uint32_t v = 0; return a && m->read(m->user, a, &v, 4) ? v : 0; }
static inline uint8_t wp_r8(const WpMem *m, uint64_t a) { uint8_t v = 0; return a && m->read(m->user, a, &v, 1) ? v : 0; }

static inline int64_t wp_lookup(const WpMem *m, uint64_t table, uint32_t size, uint32_t hash) {
    if (!table || !size || size > (1u << 22) || !hash) return -1;
    for (uint32_t probe = 0, slot = hash % size; probe < size; probe++, slot = slot + 1 == size ? 0 : slot + 1) {
        const uint32_t key = wp_r32(m, table + slot * 8ULL);
        if (!key) return -1;
        if (key == hash) return wp_r32(m, table + slot * 8ULL + 4);
    }
    return -1;
}

/* an entry of one of the manager's tables: its (hash, index) table, size, entries and count at these offsets */
static inline uint64_t wp_entry(const WpMem *m, uint64_t mgr, unsigned table, unsigned size, unsigned entries,
                                unsigned count, unsigned stride, uint32_t hash) {
    const int64_t i = wp_lookup(m, wp_r64(m, mgr + table), wp_r32(m, mgr + size), hash);
    const uint64_t base = wp_r64(m, mgr + entries);
    return i < 0 || !base || (uint64_t)i >= wp_r32(m, mgr + count) ? 0 : base + (uint64_t)i * stride;
}
static inline uint64_t wp_int_entry(const WpMem *m, uint64_t mgr, uint32_t h) { return wp_entry(m, mgr, 0xe0, 0xec, 0xd8, 0xd0, 0x28, h); }
static inline uint64_t wp_bool_entry(const WpMem *m, uint64_t mgr, uint32_t h) { return wp_entry(m, mgr, 0x20, 0x2c, 0x18, 0x10, 0x18, h); }
static inline uint64_t wp_struct_entry(const WpMem *m, uint64_t mgr, uint32_t h) { return wp_entry(m, mgr, 0xc20, 0xc2c, 0xc18, 0xc10, 0x20, h); }

/* a struct member's value hash, 0 none (a few dozen pairs: searched whole) */
static inline uint32_t wp_member(const WpMem *m, uint64_t entry, uint32_t member) {
    const uint64_t table = entry ? wp_r64(m, entry + 8) : 0;
    const uint32_t size = entry ? wp_r32(m, entry + 0x14) : 0;
    if (!table || size > 65536) return 0;
    for (uint32_t i = 0; i < size; i++)
        if (wp_r32(m, table + 8ULL * i) == member) return wp_r32(m, table + 8ULL * i + 4);
    return 0;
}

/* an Int's value through its entry, -1 when there is none */
static inline int wp_int(const WpMem *m, uint64_t mgr, uint32_t h) {
    const uint64_t e = h ? wp_int_entry(m, mgr, h) : 0;
    return e ? (int)(int32_t)wp_r32(m, e + 0x1c) : -1;
}

/* 1 Link has the item, 0 not, -1 the save data does not say: its Pouch Stock, else its "got it once" Bool */
static inline int wp_owned(const WpMem *m, uint64_t mgr, const char *name) {
    const uint32_t h = wp_murmur3(name);
    const uint32_t item = wp_member(m, wp_struct_entry(m, mgr, WP_POUCH), h);
    const int stock = wp_int(m, mgr, item ? wp_member(m, wp_struct_entry(m, mgr, item), WP_STOCK) : 0);
    if (stock >= 0) return stock > 0;
    const uint32_t first = wp_member(m, wp_struct_entry(m, mgr, WP_GOT_ONCE), h);
    const uint64_t e = first ? wp_bool_entry(m, mgr, first) : 0;
    return e ? wp_r8(m, e + 22) & 1 : -1;
}
#endif
