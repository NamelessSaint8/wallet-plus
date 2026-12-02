/* Wallet Plus: an HSML mod for The Legend of Zelda: Ocarina of Time (Switch 2) 2.0.0 on its PC recomps (Triforce,
   Longshot). The Adult's Wallet can hold 1,000 and the Giant's Wallet 9,999 (each on or off), and a one-time rupee gift
   is chosen in a small menu over the game: F6, or hold L + R + Minus for a second on any controller the game takes.

   The game's side runs on a game thread, after the actors' movement update f_82c415e0 (Link's among them), the update
   Triforce does its own GameData writes in: four times a second it reads which wallet Link owns, sets the rupee capacity
   it should have through the game's own SetInt (f_80183b70: the live value and the save's copy) and pays a waiting
   gift. Nothing runs before a save is in play, as no actor moves then.

   The menu reads the controller where the game does, after its controller update f_834893d0 (nn::hid GetNpadStates
   into the update's own buffers), so every pad and key binding the port gives the game works in it; while the menu is
   open the game is given an idle controller. The
   menu is a window over the game that never takes the focus (the port keeps reading input); its keys are read the same
   way. There is a gift with each wallet (the first, the Adult's, the Giant's): the menu offers the one of the wallet
   Link carries, and which were used is kept with each save (see "each save's gifts"). Settings and those records are
   kept in WalletPlus.ini in the mod's folder. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>
#include "wallet_logic.h"

#define MOD "Wallet Plus"
#define GUEST_UPDATE  0x82c415e0ULL   /* actors' movement update */
#define GUEST_SET_INT 0x80183b70ULL   /* GameDataMgr SetInt(mgr, value, hash) */
#define GUEST_PADS    0x834893d0ULL   /* the controller update: each slot's states at this + 0x58 + slot * 0xec0 */
#define PAD_SLOTS 9                   /* (the update's slots: the npads it reads, and 8 for handheld) */
#define SLOT_SIZE 0xec0
#define STATES 16                     /* (it asks for 16, the latest first) */
#define STATE_SIZE 0x28               /* (nn::hid's: the buttons at +8, the sticks at +0x10) */
#define CTX_SAVE 0x358                /* the register context up to its interrupt flag, which is not ours to put back */

/* HSML's API (hsml.dll 1.3.0, version 2) as far as this mod uses it */
typedef struct HsmlApi {
    uint32_t version, size;
    uint64_t mem_base, main_base;
    const char *game_dir;
    void *(*host_of)(uint64_t guest);
    void *(*hook)(const char *mod, uint64_t guest, void *detour);
    void (*log)(const char *mod, const char *msg);
} HsmlApi;
typedef uint64_t (*GuestFn)(void *ctx);

static const HsmlApi *api;
static GuestFn orig_update, set_int_fn, orig_pads;
static WpMem mem;
static char ini[MAX_PATH];
static HMODULE self_module;
static DWORD WINAPI menu_thread(void *module);

/* shared by the menu's thread and the game's. checked: 1 the game's build is the one this was made for, -1 not */
static volatile LONG adult_on = 1, giant_on = 1, pending, delivered = -1, delivered_tier, shown_cur = -1, shown_cap = -1,
                     shown_tier = -1, checked;
static volatile LONG menu_open, held_over, pad_now, in_game;   /* held_over: buttons held when the menu closed, kept from the game until let go */
static volatile LONG64 pad_at;                                 /* (when the game last read its controller, GetTickCount64) */
static volatile LONG64 last_tick;                              /* (when the actors last moved: none for a while is a pause) */

static void logf_(const char *fmt, ...) {
    char text[256];
    va_list a;
    va_start(a, fmt);
    vsnprintf(text, sizeof text, fmt, a);
    va_end(a);
    api->log(MOD, text);
}

/* guest memory, read without ever faulting: a stale pointer reads as nothing */
static int read_guest(void *user, uint64_t a, void *out, unsigned n) {
    SIZE_T got = 0;
    (void)user;
    return a < (1ULL << 44) && ReadProcessMemory(GetCurrentProcess(), (void *)(uintptr_t)(api->mem_base + a), out, n, &got) &&
           got == n;
}

/* the build this mod was made for: the first instructions of the functions it calls into or hooks */
static int right_build(void) {
    static const struct { uint64_t at; uint8_t b[16]; } code[] = {
        {GUEST_UPDATE, {0x7f,0x23,0x03,0xd5,0xea,0x0f,0x18,0xfc,0xe9,0x23,0x01,0x6d,0xfd,0x7b,0x02,0xa9}},
        {GUEST_SET_INT, {0x7f,0x23,0x03,0xd5,0xff,0xc3,0x00,0xd1,0xfd,0x7b,0x01,0xa9,0xf3,0x13,0x00,0xf9}},
        {GUEST_PADS, {0x7f,0x23,0x03,0xd5,0xff,0x83,0x02,0xd1,0xfd,0x7b,0x04,0xa9,0xfc,0x6f,0x05,0xa9}},
    };
    for (unsigned i = 0; i < sizeof code / sizeof code[0]; i++) {
        uint8_t b[16];
        if (!read_guest(0, code[i].at, b, 16) || memcmp(b, code[i].b, 16)) return 0;
    }
    return 1;
}

/* the game's own SetInt, on this game thread, below its stack, every register put back after */
static void set_int(void *ctx, uint64_t mgr, uint32_t hash, int value) {
    uint64_t *x = (uint64_t *)ctx;
    uint8_t saved[CTX_SAVE];
    memcpy(saved, ctx, CTX_SAVE);
    x[31] = (x[31] - 0x100) & ~0xfULL;
    x[0] = mgr, x[1] = (uint32_t)value, x[2] = hash;
    set_int_fn(ctx);
    memcpy(ctx, saved, CTX_SAVE);
}

static void tick(void *ctx) {
    const uint64_t mgr = wp_r64(&mem, wp_r64(&mem, WP_GAMEDATA_SLOT));
    if (!mgr) return;
    const uint32_t cap_hash = wp_member(&mem, wp_struct_entry(&mem, mgr, WP_CAPACITY), WP_RUPEE_MEMBER);
    const int cap = wp_int(&mem, mgr, cap_hash), cur = wp_int(&mem, mgr, WP_CUR_RUPEE);
    if (cap < 0 || cur < 0) return;
    const int giant = wp_owned(&mem, mgr, "Item_Wallet_Large"), adult = wp_owned(&mem, mgr, "Item_Wallet_Medium");
    const int want = wp_target_cap(cap, giant, adult, adult_on, giant_on), tier = wp_wallet_tier(giant, adult);
    InterlockedExchange(&shown_tier, tier);
    if (want != cap) {
        set_int(ctx, mgr, cap_hash, want);
        logf_("rupee capacity %d -> %d", cap, want);
    }
    InterlockedExchange(&shown_cur, cur);
    InterlockedExchange(&shown_cap, want);
    const LONG gift = InterlockedExchange(&pending, 0);
    if (gift > 0) {
        const int add = wp_gift_fits(cur, want, gift);
        if (add > 0) set_int(ctx, mgr, WP_CUR_RUPEE, cur + add);
        InterlockedExchange(&shown_cur, cur + add);
        InterlockedExchange(&delivered_tier, tier);
        InterlockedExchange(&delivered, add);
        logf_("gift: %d of %d rupees paid (%d -> %d, wallet %d)", add, (int)gift, cur, cur + add, want);
    }
}

static uint64_t on_update(void *ctx) {
    static volatile LONG busy;
    static ULONGLONG next;
    const uint64_t r = orig_update(ctx);
    if (!in_game && !InterlockedCompareExchange(&in_game, 1, 0))   /* (the game runs here: its menu too, not in a helper process) */
        CloseHandle(CreateThread(NULL, 0, menu_thread, self_module, 0, NULL));
    const ULONGLONG now = GetTickCount64();
    last_tick = (LONG64)now;
    if (now < next || InterlockedCompareExchange(&busy, 1, 0)) return r;   /* (actors update on several threads) */
    next = now + 250;
    if (!checked) {
        InterlockedExchange(&checked, right_build() ? 1 : -1);
        if (checked < 0) logf_("this is not the game build Wallet Plus was made for (2.0.0): it stays off");
    }
    if (checked > 0) tick(ctx);
    InterlockedExchange(&busy, 0);
    return r;
}

/* the controller update, done: what the game read is the menu's; while the menu is open the game's is idle, and a button
   held when it closed stays the menu's until it is let go */
static uint64_t on_pads(void *ctx) {
    const uint64_t self = ((uint64_t *)ctx)[0];
    const uint64_t r = orig_pads(ctx);
    if (checked <= 0 || !self || self >= (1ULL << 44)) return r;
    uint8_t *slots = (uint8_t *)(uintptr_t)(api->mem_base + self + 0x58);   /* (the game's own object: its update just wrote it) */
    uint64_t buttons = 0;
    int32_t lx = 0, ly = 0;
    for (int i = 0; i < PAD_SLOTS; i++) {   /* (the latest state of each slot) */
        uint64_t b;
        int32_t st[2];
        memcpy(&b, slots + i * SLOT_SIZE + 8, 8), memcpy(st, slots + i * SLOT_SIZE + 0x10, 8);
        buttons |= b;
        if (abs(st[0]) > abs(lx)) lx = st[0];
        if (abs(st[1]) > abs(ly)) ly = st[1];
    }
    InterlockedExchange(&pad_now, (LONG)wp_menu_buttons(buttons, lx, ly));
    InterlockedExchange64(&pad_at, (LONG64)GetTickCount64());
    const int open = menu_open;
    const uint64_t keep = open ? 0 : ~(uint64_t)(uint32_t)(held_over &= (LONG)buttons);
    if (keep != ~0ULL)
        for (int i = 0; i < PAD_SLOTS * STATES; i++) {
            uint8_t *state = slots + (i / STATES) * SLOT_SIZE + (i % STATES) * STATE_SIZE;
            uint64_t b;
            memcpy(&b, state + 8, 8);
            b &= keep;
            memcpy(state + 8, &b, 8);
            if (open) memset(state + 0x10, 0, 16);   /* (the sticks too) */
        }
    return r;
}

/* ---- the menu ---- */
static int dpi = 96;   /* (sizes below are at 96 dpi) */
#define S(v) MulDiv((v), dpi, 96)
#define W S(700)
#define H S(380)
#define LINE S(30)
static HWND win;
static HFONT font;
static WpMenu menu;
static char status[160];
static const char *const tier_name[WP_TIERS] = {"First wallet", "Adult's Wallet", "Giant's Wallet"};
static int tier_now(void) { return shown_tier >= 0 ? (int)shown_tier : WP_TIER_FIRST; }
static uint32_t pad_ignore;   /* (buttons held when the menu opened, L + R + Minus among them: not the menu's until let go) */

static void put_int(const char *section, const char *k, long v) {
    char t[16];
    snprintf(t, sizeof t, "%ld", v);
    WritePrivateProfileStringA(section, k, t, ini);
}

/* ---- each save's gifts ----
   The game keeps no id of a save, so its loads and saves are told by the files the port opens for it, through Windows'
   CreateFile, which the port's exe imports (its import table entry here is ours, and calls Windows' own): a slot's
   progress.sav opened to read alone is that save loaded, and its gifts are the ones its record has; opened to write, the
   game saving into it, and its record is this game state's gifts. So a gift counts once the game saves, as the rupees it
   gave do. A new game opens no save: after a pause in the actors' updates (the title, a loading screen) with no save
   loaded, most of the game's Ints changed means a new game, no gift used. The records: [Saves] in WalletPlus.ini, by the
   slot's folder as the port opens it. Nothing of the game's is written. */
enum { EVENTS = 64 };
typedef struct SaveEvent { int kind; char slot[MAX_PATH * 3]; } SaveEvent;
static SaveEvent events[EVENTS];
static int ev_head, ev_tail;
static CRITICAL_SECTION ev_lock;
static int save_hook;                /* the port's CreateFile is ours: gifts are kept with each save */
static unsigned gifts;               /* bit t: this game state's gift of wallet t is used */
static uint32_t (*pre)[2];           /* the Ints before the last pause, sorted */
static int pre_n;
static HANDLE(WINAPI *real_create)(LPCWSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);

static HANDLE WINAPI on_create(LPCWSTR path, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES sa, DWORD how, DWORD flags, HANDLE tmpl) {
    const HANDLE h = real_create(path, access, share, sa, how, flags, tmpl);
    size_t dir;
    const size_t n = h != INVALID_HANDLE_VALUE && path ? wcslen(path) : 0;
    const int kind = n ? wp_save_open((const uint16_t *)path, n, access, share, how, &dir) : WP_OPEN_OTHER;
    if (kind == WP_OPEN_OTHER) return h;
    SaveEvent e = {kind, ""};
    const wchar_t *from = !wcsncmp(path, L"\\\\?\\", 4) ? path + 4 : path;   /* (the long-path prefix: not part of the name) */
    const int len = WideCharToMultiByte(CP_UTF8, 0, from, (int)(dir - (size_t)(from - path)), e.slot, (int)sizeof e.slot - 1, NULL, NULL);
    e.slot[len > 0 ? len : 0] = 0;
    CharLowerA(e.slot);
    EnterCriticalSection(&ev_lock);
    if ((ev_head + 1) % EVENTS != ev_tail) events[ev_head] = e, ev_head = (ev_head + 1) % EVENTS;
    LeaveCriticalSection(&ev_lock);
    return h;
}

/* the exe's import of kernel32's CreateFileW pointed at on_create: 1 done */
static int hook_create_file(void) {
    uint8_t *base = (uint8_t *)GetModuleHandleW(NULL);
    const IMAGE_NT_HEADERS *nt = (const IMAGE_NT_HEADERS *)(base + ((const IMAGE_DOS_HEADER *)base)->e_lfanew);
    const IMAGE_DATA_DIRECTORY dirs = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!dirs.VirtualAddress) return 0;
    for (const IMAGE_IMPORT_DESCRIPTOR *d = (const IMAGE_IMPORT_DESCRIPTOR *)(base + dirs.VirtualAddress); d->Name; d++) {
        if (_stricmp((const char *)base + d->Name, "kernel32.dll") || !d->OriginalFirstThunk) continue;
        const IMAGE_THUNK_DATA *names = (const IMAGE_THUNK_DATA *)(base + d->OriginalFirstThunk);
        IMAGE_THUNK_DATA *slots = (IMAGE_THUNK_DATA *)(base + d->FirstThunk);
        for (; names->u1.AddressOfData; names++, slots++) {
            if (IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal)) continue;
            if (strcmp((const char *)((const IMAGE_IMPORT_BY_NAME *)(base + names->u1.AddressOfData))->Name, "CreateFileW")) continue;
            DWORD was;
            if (!VirtualProtect(&slots->u1.Function, sizeof slots->u1.Function, PAGE_READWRITE, &was)) return 0;
            real_create = (HANDLE(WINAPI *)(LPCWSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE))(uintptr_t)slots->u1.Function;
            slots->u1.Function = (ULONG_PTR)(uintptr_t)on_create;
            VirtualProtect(&slots->u1.Function, sizeof slots->u1.Function, was, &was);
            return 1;
        }
    }
    return 0;
}

static int pair_order(const void *a, const void *b) {
    const uint32_t x = ((const uint32_t *)a)[0], y = ((const uint32_t *)b)[0];
    return x < y ? -1 : x > y;
}

/* the game's Ints now, (hash, value) sorted by hash: 0 when there are none to read */
static int snapshot(uint32_t (**out)[2]) {
    const uint64_t mgr = wp_r64(&mem, wp_r64(&mem, WP_GAMEDATA_SLOT));
    const uint64_t table = mgr ? wp_r64(&mem, mgr + 0xe0) : 0, entries = mgr ? wp_r64(&mem, mgr + 0xd8) : 0;
    const uint32_t size = mgr ? wp_r32(&mem, mgr + 0xec) : 0, count = mgr ? wp_r32(&mem, mgr + 0xd0) : 0;
    if (!table || !entries || !size || size > 65536 || !count || count > 65536) return 0;
    uint32_t *t = malloc((size_t)size * 8), (*p)[2] = malloc(sizeof *p * size);
    uint8_t *e = malloc((size_t)count * 0x28);
    int n = 0;
    if (t && p && e && read_guest(0, table, t, size * 8) && read_guest(0, entries, e, count * 0x28))
        for (uint32_t i = 0; i < size; i++)
            if (t[2 * i] && t[2 * i + 1] < count) p[n][0] = t[2 * i], memcpy(&p[n][1], e + (size_t)t[2 * i + 1] * 0x28 + 0x1c, 4), n++;
    free(t), free(e);
    if (!n) { free(p); return 0; }
    qsort(p, (size_t)n, sizeof *p, pair_order);
    *out = p;
    return n;
}

static void gifts_said(const char *what) {
    char used[64] = "";
    for (int t = 0; t < WP_TIERS; t++)
        if (gifts >> t & 1) snprintf(used + strlen(used), sizeof used - strlen(used), "%s%s", *used ? ", " : "", tier_name[t]);
    logf_("gifts: %s (used: %s)", what, *used ? used : "none");
}

static const char *slot_name(const char *slot) {   /* (its last three folders, for the log) */
    const char *s = slot + strlen(slot);
    for (int sep = 0; s > slot && sep < 3; s--) sep += s[-1] == '\\' || s[-1] == '/';
    return s > slot ? s + 1 : s;
}

/* each UI tick: the saves loaded and written since; twice a second: a new game after a pause */
static int loaded_in_pause;
static void save_events(void) {
    for (;;) {
        SaveEvent e;
        EnterCriticalSection(&ev_lock);
        const int have = ev_tail != ev_head;
        if (have) e = events[ev_tail], ev_tail = (ev_tail + 1) % EVENTS;
        LeaveCriticalSection(&ev_lock);
        if (!have) return;
        if (e.kind == WP_OPEN_SAVE) { put_int("Saves", e.slot, (long)gifts); continue; }
        static char last[sizeof e.slot];
        static unsigned last_gifts = 99;
        char what[MAX_PATH * 3 + 16];
        gifts = (unsigned)GetPrivateProfileIntA("Saves", e.slot, 0, ini) & 7, loaded_in_pause = 1;
        if (!strcmp(last, e.slot) && last_gifts == gifts) continue;   /* (a load opens its save more than once) */
        snprintf(last, sizeof last, "%s", e.slot), last_gifts = gifts;
        snprintf(what, sizeof what, "the save in %s", slot_name(e.slot));
        gifts_said(what);
    }
}

static void saves_tick(void) {
    static int paused = 1;
    static ULONGLONG next_pre;
    const ULONGLONG now = GetTickCount64();
    if (now - (ULONGLONG)last_tick > 1000) { paused = 1; return; }   /* (no actor moves: the title, a loading screen, a menu) */
    uint32_t (*live)[2] = NULL;
    if (paused || now >= next_pre) {
        const int n = snapshot(&live);
        if (!n) return;
        const WpInts was = {(const uint32_t (*)[2])pre, pre_n}, is = {(const uint32_t (*)[2])live, n};
        if (paused && !loaded_in_pause && pre_n && wp_ints_changed(&is, &was) >= 0.2) gifts = 0, gifts_said("a new game");
        paused = 0, loaded_in_pause = 0, next_pre = now + 2000;
        free(pre), pre = live, pre_n = n;
    }
}

/* the gift of the wallet Link carries now: whether this save used it */
static void sync_gift(void) {
    const int t = tier_now();
    menu.used = (int)(gifts >> t & 1);
    if (!menu.used) return;
    if (t < WP_TIER_GIANT) snprintf(status, sizeof status, "Used in this save. The next gift comes with the %s.", tier_name[t + 1]);
    else snprintf(status, sizeof status, "Used in this save. That was the last wallet's gift.");
}

static HWND game_window(void) {   /* the window in front, when it is this process's (the game's) and a save is in play */
    DWORD pid = 0;
    HWND w = GetForegroundWindow();
    GetWindowThreadProcessId(w, &pid);
    return w && pid == GetCurrentProcessId() && in_game && checked > 0 ? w : NULL;
}

static void open_menu(HWND game) {
    RECT r;
    GetWindowRect(game, &r);
    menu.adult_on = adult_on, menu.giant_on = giant_on, menu.row = WP_ROW_AMOUNT;
    status[0] = 0;
    sync_gift();
    pad_ignore = (uint32_t)pad_now;
    SetWindowPos(win, HWND_TOPMOST, (r.left + r.right - W) / 2, (r.top + r.bottom - H) / 2, W, H, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    InterlockedExchange(&menu_open, 1);
}

static void close_menu(void) {
    InterlockedExchange(&held_over, pad_now);   /* (what closed it is not the game's press) */
    InterlockedExchange(&menu_open, 0);
    ShowWindow(win, SW_HIDE);
}

static void act(int in, int fresh) {
    const int r = wp_menu(&menu, in, fresh);
    if (r == WP_SWITCHED) {
        InterlockedExchange(&adult_on, menu.adult_on), InterlockedExchange(&giant_on, menu.giant_on);
        put_int("Wallet", "adult_1000", menu.adult_on), put_int("Wallet", "giant_9999", menu.giant_on);
    } else if (r == WP_GIFT) {
        InterlockedExchange(&pending, menu.amount);
        snprintf(status, sizeof status, "%d rupees on the way.", menu.amount);
        close_menu();
    } else if (r == WP_USED_ALREADY) sync_gift();
    else if (r == WP_NO_AMOUNT) snprintf(status, sizeof status, "Type or dial an amount first.");
    else if (r == WP_CLOSED) close_menu();
}

/* the keys the menu takes (none of them the port's own: Esc opens its menu), read while the game is in front */
static void keys_tick(int *any_down) {
    static uint8_t was[256];
    static ULONGLONG next_repeat;
    static const struct { int vk, in; } map[] = {
        {VK_UP, WP_UP}, {VK_DOWN, WP_DOWN}, {VK_LEFT, WP_LEFT}, {VK_RIGHT, WP_RIGHT}, {VK_NEXT, WP_LESS}, {VK_PRIOR, WP_MORE},
        {VK_RETURN, WP_OK}, {VK_F6, WP_CLOSE}, {VK_BACK, WP_BACKSPACE}};
    const ULONGLONG now = GetTickCount64();
    const int front = game_window() != NULL;   /* (keys typed into another program are not the menu's) */
    *any_down = 0;
    for (int vk = 8; vk < 256; vk++) {   /* (any key down: a d-pad press now is the keyboard's, bound to 1 2 3 4) */
        const int down = (GetAsyncKeyState(vk) & 0x8000) != 0;
        if (down && vk != VK_F6) *any_down = 1;
        const int fresh = down && !was[vk];
        was[vk] = (uint8_t)down;
        if (!menu_open || !down || !front) continue;
        const int repeat = !fresh && now >= next_repeat;
        if (!fresh && !repeat) continue;
        int in = -1;
        for (unsigned i = 0; i < sizeof map / sizeof map[0]; i++)
            if (map[i].vk == vk) in = map[i].in;
        if (vk >= '0' && vk <= '9') in = WP_DIGIT + vk - '0';
        if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) in = WP_DIGIT + vk - VK_NUMPAD0;
        if (in < 0 || (repeat && in != WP_LEFT && in != WP_RIGHT && in != WP_UP && in != WP_DOWN && in != WP_LESS && in != WP_MORE)) continue;
        if (fresh) next_repeat = now + 400;
        else next_repeat = now + 70;
        act(in, fresh);
        if (!menu_open) return;
    }
}

static void pad_tick(int keyboard) {
    static uint32_t prev;
    static ULONGLONG combo_since, next_repeat;
    const ULONGLONG now = GetTickCount64();
    uint32_t b = now - (ULONGLONG)pad_at < 300 ? (uint32_t)pad_now : 0;   /* (not read lately: let go) */
    if (menu_open) pad_ignore &= b, b &= ~pad_ignore;
    const uint32_t fresh = b & ~prev;
    prev = b;
    if (!menu_open) {   /* L + R + Minus held a second opens it (the game sees them meanwhile: Minus opens its map) */
        HWND game = (b & WP_NPAD_OPEN) == WP_NPAD_OPEN ? game_window() : NULL;
        if (!game) combo_since = 0;
        else if (!combo_since) combo_since = now;
        else if (combo_since > 1 && now - combo_since >= 1000) combo_since = 1, open_menu(game);
        return;
    }
    if (keyboard) return;   /* (the keyboard's own keys are read as keys) */
    static const struct { uint32_t bit; int in; } map[] = {
        {WP_NPAD_UP, WP_UP}, {WP_NPAD_DOWN, WP_DOWN}, {WP_NPAD_LEFT, WP_LEFT}, {WP_NPAD_RIGHT, WP_RIGHT},
        {WP_NPAD_L, WP_LESS}, {WP_NPAD_R, WP_MORE}, {WP_NPAD_A, WP_OK}, {WP_NPAD_B, WP_CLOSE}};
    const uint32_t repeats = WP_NPAD_UP | WP_NPAD_DOWN | WP_NPAD_LEFT | WP_NPAD_RIGHT | WP_NPAD_L | WP_NPAD_R;
    uint32_t go = fresh;
    if (fresh) next_repeat = now + 400;
    else if (now >= next_repeat && (b & repeats)) go = b & repeats, next_repeat = now + 70;
    for (unsigned i = 0; i < sizeof map / sizeof map[0] && menu_open; i++)
        if (go & map[i].bit) act(map[i].in, (fresh & map[i].bit) != 0);
}

static void paint(HDC out) {
    RECT rc;
    char text[9][128];
    GetClientRect(win, &rc);
    HDC dc = CreateCompatibleDC(out);   /* (drawn off screen, then copied: no flicker) */
    HBITMAP bmp = CreateCompatibleBitmap(out, rc.right, rc.bottom);
    HGDIOBJ old_bmp = SelectObject(dc, bmp);
    HBRUSH bg = CreateSolidBrush(RGB(24, 28, 36));
    FillRect(dc, &rc, bg);
    DeleteObject(bg);
    SetBkMode(dc, TRANSPARENT);
    HGDIOBJ old_font = SelectObject(dc, font);
    const int cur = shown_cur, cap = shown_cap, room = cap > cur ? cap - cur : 0;
    snprintf(text[0], 128, "Wallet Plus");
    snprintf(text[1], 128, "Adult's Wallet holds 1,000:   %s", menu.adult_on ? "On" : "Off");
    snprintf(text[2], 128, "Giant's Wallet holds 9,999:   %s", menu.giant_on ? "On" : "Off");
    const char *gift = tier_name[tier_now()];
    if (menu.used) snprintf(text[3], 128, "%s gift:   used", gift);
    else if (cur >= 0 && menu.amount > room) snprintf(text[3], 128, "%s gift:   %d   (only %d fit now)", gift, menu.amount, room);
    else snprintf(text[3], 128, "%s gift:   %d", gift, menu.amount);
    snprintf(text[4], 128, "[ Deposit gift ]");
    if (cur >= 0 && cap > 0) snprintf(text[5], 128, "Wallet now: %d / %d   (room for %d)", cur, cap, room);
    else snprintf(text[5], 128, "Wallet: shown once you are playing a save");
    snprintf(text[6], 128, "%s", status);
    snprintf(text[7], 128, "D-pad: choose, change   L/R: 100s   Confirm: OK   Back: close");
    snprintf(text[8], 128, "Keys: arrows, 0-9, Backspace, Enter, F6 to close");
    for (int i = 0; i < 9; i++) {
        const int item = i >= 1 && i <= 4, selected = item && i - 1 == menu.row;
        SetTextColor(dc, i == 0 ? RGB(120, 220, 120) : selected ? RGB(255, 210, 80) : i >= 6 ? RGB(160, 170, 185) : RGB(235, 235, 235));
        RECT line = {S(24), S(14) + i * LINE + (i >= 5) * S(12), W - S(12), S(14) + (i + 1) * LINE + (i >= 5) * S(12)};
        char shown[136];
        snprintf(shown, sizeof shown, "%s%s", selected ? "> " : item ? "   " : "", text[i]);
        DrawTextA(dc, shown, -1, &line, DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
    }
    BitBlt(out, 0, 0, rc.right, rc.bottom, dc, 0, 0, SRCCOPY);
    SelectObject(dc, old_font), SelectObject(dc, old_bmp);
    DeleteObject(bmp), DeleteDC(dc);
}

static void ui_tick(void) {
    static int f6_was;
    int keyboard;
    const int f6 = (GetAsyncKeyState(VK_F6) & 0x8000) != 0, f6_press = f6 && !f6_was, was_open = menu_open;
    f6_was = f6;
    keys_tick(&keyboard);   /* (F6 closes an open menu there) */
    HWND game = f6_press && !was_open ? game_window() : NULL;
    if (game) open_menu(game);
    pad_tick(keyboard);
    if (save_hook) save_events();
    const LONG got = InterlockedExchange(&delivered, -1);
    if (got >= 0) {   /* (a gift paid: the wallet's it was paid in is used) */
        gifts |= 1u << (int)delivered_tier, menu.amount = 0;   /* (kept with the save the game writes next) */
        if (!save_hook) put_int("Saves", "(game folder)", (long)gifts);
    }
    if (!menu.used && (gifts >> tier_now() & 1)) sync_gift();   /* (a new wallet, or another save loaded: its own gift) */
    else if (menu.used && !(gifts >> tier_now() & 1)) menu.used = 0, status[0] = 0;
    if (menu_open) InvalidateRect(win, NULL, FALSE);   /* (the wallet line follows the game) */
}

/* a gift asked for in WalletPlus.ini ([Gift] request=N), taken only by the process that runs the game: the port's
   helper processes load HSML too (Triforce's --crash-watch) */
static void ini_gift(void) {
    const int asked = wp_amount_step(GetPrivateProfileIntA("Gift", "request", 0, ini), 0);
    if (asked <= 0 || !in_game) return;
    put_int("Gift", "request", 0);
    if (gifts >> tier_now() & 1) logf_("a gift was asked for, but this save used the %s's gift", tier_name[tier_now()]);
    else InterlockedExchange(&pending, asked), logf_("gift of %d rupees asked for in WalletPlus.ini", asked);
}

static LRESULT CALLBACK wndproc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    static int every;
    if (msg == WM_TIMER) {
        ui_tick();
        if (++every % 16 == 0) {   /* (twice a second) */
            if (save_hook) saves_tick();
            ini_gift();
        }
        return 0;
    }
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        paint(dc);
        EndPaint(h, &ps);
        return 0;
    }
    if (msg == WM_ERASEBKGND) return 1;
    if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    return DefWindowProcA(h, msg, wp, lp);
}

static DWORD WINAPI menu_thread(void *module) {
    HDC screen = GetDC(NULL);
    dpi = GetDeviceCaps(screen, LOGPIXELSY);
    ReleaseDC(NULL, screen);
    font = CreateFontA(-S(22), 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, "Segoe UI");
    WNDCLASSA wc = {0};
    wc.lpfnWndProc = wndproc, wc.hInstance = (HINSTANCE)module, wc.lpszClassName = "WalletPlusMenu";
    RegisterClassA(&wc);
    win = CreateWindowExA(WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_TRANSPARENT, wc.lpszClassName, MOD,
                          WS_POPUP | WS_BORDER, 0, 0, W, H, NULL, NULL, (HINSTANCE)module, NULL);
    if (!win) return 1;
    SetTimer(win, 1, 30, NULL);
    MSG m;
    while (GetMessageA(&m, NULL, 0, 0) > 0) DispatchMessageA(&m);
    return 0;
}

__declspec(dllexport) int HsmlInit(const HsmlApi *a, const char *mod_dir) {
    if (!a || !a->version || a->size < sizeof(HsmlApi) || !a->mem_base || a->main_base != 0x80020000ULL || !a->host_of ||
        !a->hook || !a->log)
        return 0;
    api = a;
    mem.read = read_guest;
    set_int_fn = (GuestFn)a->host_of(GUEST_SET_INT);
    if (!set_int_fn) { logf_("the game's SetInt (f_80183b70) is not in this build: off"); return 0; }
    orig_update = (GuestFn)a->hook(MOD, GUEST_UPDATE, (void *)on_update);
    if (!orig_update) { logf_("could not hook the movement update (f_82c415e0): off"); return 0; }
    orig_pads = (GuestFn)a->hook(MOD, GUEST_PADS, (void *)on_pads);
    if (!orig_pads) logf_("could not hook the controller update (f_834893d0): F6 still opens the menu, the controller cannot");
    snprintf(ini, sizeof ini, "%s\\WalletPlus.ini", mod_dir);
    InitializeCriticalSection(&ev_lock);
    save_hook = hook_create_file();
    if (save_hook) logf_("gifts: kept with each save");
    else gifts = (unsigned)GetPrivateProfileIntA("Saves", "(game folder)", 0, ini) & 7,
         logf_("gifts: the port's file opens could not be followed: kept for the game folder");
    adult_on = GetPrivateProfileIntA("Wallet", "adult_1000", 1, ini) != 0;
    giant_on = GetPrivateProfileIntA("Wallet", "giant_9999", 1, ini) != 0;
    menu.row = WP_ROW_AMOUNT;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)(void *)HsmlInit,
                       &self_module);
    logf_("running (Adult's 1,000 %s, Giant's 9,999 %s): F6 or hold L + R + Minus opens its menu", adult_on ? "on" : "off",
          giant_on ? "on" : "off");
    return 1;
}
