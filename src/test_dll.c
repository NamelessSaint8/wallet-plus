/* Loads the built WalletPlus.dll as HSML would, with a stand-in game: guest memory holding a GameDataMgr (the Adult's
   Wallet owned, a hundred other Ints), a stand-in SetInt that records its calls, a stand-in controller update, and a
   game folder with two save slots. test_dll.exe <WalletPlus.dll> (build.cmd runs it). */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>
#include "wallet_logic.h"

typedef struct HsmlApi {
    uint32_t version, size;
    uint64_t mem_base, main_base;
    const char *game_dir;
    void *(*host_of)(uint64_t guest);
    void *(*hook)(const char *mod, uint64_t guest, void *detour);
    void (*log)(const char *mod, const char *msg);
    void *pad[5];
} HsmlApi;
typedef uint64_t (*GuestFn)(void *ctx);

static uint8_t *guest;   /* guest 0x80000000.. 0x85000000 */
static uint8_t *G(uint64_t a) { return guest + (a - 0x80000000ULL); }
static void put32(uint64_t a, uint32_t v) { memcpy(G(a), &v, 4); }
static void put64(uint64_t a, uint64_t v) { memcpy(G(a), &v, 8); }
static void table_add(uint64_t t, uint32_t size, uint32_t hash, uint32_t index) {
    uint32_t s = hash % size;
    while (*(uint32_t *)G(t + s * 8ULL)) s = (s + 1) % size;
    put32(t + s * 8ULL, hash), put32(t + s * 8ULL + 4, index);
}

/* the game's Ints: 0 capacity, 1 rupees, 2 the Adult's Wallet's Stock, 3 the Giant's (not got), 4.. others */
enum { FILLERS = 100, INTS = 4 + FILLERS };
static const uint64_t ints = 0x84d20000, itab = 0x84d30000;
static const uint32_t cap_hash = 0x11112222u, medium_stock = 0x55556666u, large_stock = 0x9999aaaau;
static uint32_t int_hash[INTS];
static void set_int_at(int i, uint32_t v) { put32(ints + (uint64_t)i * 0x28 + 0x1c, v); }
static uint32_t int_at(int i) { uint32_t v; memcpy(&v, G(ints + (uint64_t)i * 0x28 + 0x1c), 4); return v; }

static GuestFn detour, pads_detour;
static int hooks, calls;
static uint64_t seen[8][3];
static uint64_t orig(void *ctx) { (void)ctx; return 0x1234; }
static uint64_t pads_orig(void *ctx) {   /* the controller update: slot 0's two latest states, A held, the stick up */
    uint64_t *x = ctx;
    for (int i = 0; i < 2; i++) {
        put64(x[0] + 0x58 + i * 0x28 + 8, WP_NPAD_A), put32(x[0] + 0x58 + i * 0x28 + 0x10, 0), put32(x[0] + 0x58 + i * 0x28 + 0x14, 30000);
    }
    return 0x5678;
}
static uint64_t fake_set_int(void *ctx) {   /* SetInt(mgr, value, hash): the value written where the game keeps it */
    uint64_t *x = ctx;
    assert(x[31] < 0x7000 && (x[31] & 0xf) == 0);   /* below the caller's stack, aligned */
    if (calls < 8) seen[calls][0] = x[0], seen[calls][1] = x[1], seen[calls][2] = x[2];
    calls++;
    set_int_at(x[2] == cap_hash ? 0 : 1, (uint32_t)x[1]);
    x[0] = x[1] = x[2] = 0xbad, x[19] = 0xbad;   /* (clobbers registers: the mod puts them back) */
    return 0;
}
static void *host_of(uint64_t g) { return g == 0x80183b70ULL ? (void *)fake_set_int : NULL; }
static void *hook(const char *mod, uint64_t g, void *d) {
    (void)mod;
    hooks++;
    if (g == 0x82c415e0ULL) { detour = (GuestFn)d; return (void *)orig; }
    assert(g == 0x834893d0ULL);   /* the controller update */
    pads_detour = (GuestFn)d;
    return (void *)pads_orig;
}
static char logged[64][300];
static int nlogged;
static void log_(const char *mod, const char *msg) {
    printf("  [%s] %s\n", mod, msg);
    if (nlogged < 64) snprintf(logged[nlogged++], sizeof logged[0], "%s", msg);
}
static int said(const char *part) {   /* (a line logged since the last ask that holds part) */
    int found = 0;
    for (int i = 0; i < nlogged; i++) found |= strstr(logged[i], part) != NULL;
    nlogged = 0;
    return found;
}

/* the game folder, as Triforce lays it out: the save mount (save-tx\<uid>\work) and its commit's staging folder */
static char dir[MAX_PATH];
static wchar_t wdir[MAX_PATH];
/* the port opening a file as Triforce's nn::fs does, through the exe's own import of CreateFileW */
static void port_open(const wchar_t *rel, DWORD access, DWORD share, DWORD how) {
    wchar_t path[MAX_PATH * 2];
    swprintf(path, MAX_PATH * 2, L"\\\\?\\%ls\\%ls", wdir, rel);
    HANDLE h = CreateFileW(path, access, share, NULL, how, FILE_ATTRIBUTE_NORMAL, NULL);
    assert(h != INVALID_HANDLE_VALUE);
    CloseHandle(h);
}
static char key0[MAX_PATH * 2], key1[MAX_PATH * 2];   /* (the records' keys: the slots' folders, lower case) */

static uint64_t ctx[0x360 / 8], before[0x360 / 8];
static void play(int ms) {   /* the game running: the actors' update every frame or so */
    for (int t = 0; t < ms; t += 20) {
        assert(detour(ctx) == 0x1234 && !memcmp(ctx, before, 0x358));   /* every register as it was */
        Sleep(20);
    }
}

int main(int argc, char **argv) {
    assert(argc == 2);
    setvbuf(stdout, NULL, _IONBF, 0);
    guest = VirtualAlloc(NULL, 0x5000000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    assert(guest);
    static const uint8_t update[16] = {0x7f,0x23,0x03,0xd5,0xea,0x0f,0x18,0xfc,0xe9,0x23,0x01,0x6d,0xfd,0x7b,0x02,0xa9};
    static const uint8_t set_int[16] = {0x7f,0x23,0x03,0xd5,0xff,0xc3,0x00,0xd1,0xfd,0x7b,0x01,0xa9,0xf3,0x13,0x00,0xf9};
    static const uint8_t pads[16] = {0x7f,0x23,0x03,0xd5,0xff,0x83,0x02,0xd1,0xfd,0x7b,0x04,0xa9,0xfc,0x6f,0x05,0xa9};
    memcpy(G(0x82c415e0ULL), update, 16), memcpy(G(0x80183b70ULL), set_int, 16), memcpy(G(0x834893d0ULL), pads, 16);

    /* GameData: its Ints (capacity 500, 321 rupees, the Adult's Wallet), the capacity struct, the pouch and its items */
    const uint64_t holder = 0x84d00000, mgr = 0x84d00100, structs = 0x84d02000, stab = 0x84d03000;
    const uint32_t medium_item = 0x33334444u, large_item = 0x77778888u;
    put64(WP_GAMEDATA_SLOT, holder), put64(holder, mgr);
    put64(mgr + 0xe0, itab), put32(mgr + 0xec, 257), put64(mgr + 0xd8, ints), put32(mgr + 0xd0, INTS);
    put64(mgr + 0xc20, stab), put32(mgr + 0xc2c, 5), put64(mgr + 0xc18, structs), put32(mgr + 0xc10, 4);
    int_hash[0] = cap_hash, int_hash[1] = WP_CUR_RUPEE, int_hash[2] = medium_stock, int_hash[3] = large_stock;
    for (int i = 4; i < INTS; i++) int_hash[i] = 0x01000000u + (uint32_t)i * 7919u;
    for (int i = 0; i < INTS; i++)
        if (i != 3) table_add(itab, 257, int_hash[i], (uint32_t)i);   /* (no Giant's Wallet yet) */
    set_int_at(0, 500), set_int_at(1, 321), set_int_at(2, 1);
    for (int i = 4; i < INTS; i++) set_int_at(i, (uint32_t)i);
    const uint32_t sh[4] = {WP_CAPACITY, WP_POUCH, medium_item, large_item},
                   key[4] = {WP_RUPEE_MEMBER, wp_murmur3("Item_Wallet_Medium"), WP_STOCK, WP_STOCK},
                   val[4] = {cap_hash, medium_item, medium_stock, large_stock};
    for (uint32_t i = 0; i < 4; i++) {
        const uint64_t pairs = 0x84d05000 + i * 0x40;
        table_add(stab, 5, sh[i], i);
        put64(structs + i * 0x20 + 8, pairs), put32(structs + i * 0x20 + 0x14, i == 1 ? 2 : 1);
        put32(pairs, key[i]), put32(pairs + 4, val[i]);
    }
    put32(0x84d05000 + 0x40 + 8, wp_murmur3("Item_Wallet_Large")), put32(0x84d05000 + 0x40 + 12, large_item);

    /* the game folder: two saves, slot 0 with its Adult's Wallet gift used (its record), slot 1 none */
    char ini[MAX_PATH + 32], cmd[MAX_PATH * 3];
    GetTempPathA(sizeof dir, dir);
    strcat(dir, "wallet_plus_test");
    MultiByteToWideChar(CP_ACP, 0, dir, -1, wdir, MAX_PATH);
    snprintf(cmd, sizeof cmd, "rmdir /s /q \"%s\" 2>nul", dir), system(cmd);
    snprintf(cmd, sizeof cmd, "mkdir \"%s\\user\\save-tx\\0123\\work\\slot_00\" \"%s\\user\\save-tx\\0123\\work\\slot_01\" "
             "\"%s\\user\\save-tx\\0123\\new\\slot_00\"", dir, dir, dir), system(cmd);
    port_open(L"user\\save-tx\\0123\\work\\slot_00\\progress.sav", GENERIC_WRITE, 0, CREATE_NEW);   /* (before the mod: unseen) */
    port_open(L"user\\save-tx\\0123\\work\\slot_01\\progress.sav", GENERIC_WRITE, 0, CREATE_NEW);
    snprintf(key0, sizeof key0, "%s\\user\\save-tx\\0123\\work\\slot_00", dir), CharLowerA(key0);
    snprintf(key1, sizeof key1, "%s\\user\\save-tx\\0123\\work\\slot_01", dir), CharLowerA(key1);
    snprintf(ini, sizeof ini, "%s\\WalletPlus.ini", dir);
    WritePrivateProfileStringA("Saves", key0, "2", ini);

    HMODULE dll = LoadLibraryA(argv[1]);
    assert(dll);
    int (*init)(const HsmlApi *, const char *) = (int (*)(const HsmlApi *, const char *))(void *)GetProcAddress(dll, "HsmlInit");
    assert(init);
    HsmlApi bad = {2, sizeof(HsmlApi), (uint64_t)(uintptr_t)guest - 0x80000000ULL, 0x80000000ULL, dir, host_of, hook, log_, {0}};
    assert(!init(&bad, dir) && !hooks);   /* another memory layout: refused, nothing hooked */
    static HsmlApi api;
    api = bad, api.main_base = 0x80020000ULL;
    assert(init(&api, dir) == 1 && hooks == 2 && detour && pads_detour);
    ctx[31] = 0x7000, ctx[19] = 0x1919;
    memcpy(before, ctx, sizeof ctx);

    /* the first updates (the title): the Adult's Wallet 500 -> 1000 */
    play(1500);
    assert(calls == 1 && seen[0][0] == mgr && seen[0][1] == 1000 && seen[0][2] == cap_hash);
    assert(said("gifts: kept with each save"));

    /* slot 0 loaded: its record, its gift used */
    port_open(L"user\\save-tx\\0123\\work\\slot_00\\progress.sav", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, OPEN_EXISTING);
    play(1200);
    assert(said("work\\slot_00 (used: Adult's Wallet)"));
    WritePrivateProfileStringA("Gift", "request", "600", ini);   /* refused: this save used it */
    play(1200);
    assert(GetPrivateProfileIntA("Gift", "request", -1, ini) == 0 && calls == 1);
    assert(said("this save used the Adult's Wallet's gift"));

    /* slot 1 loaded: its gift is there, and paid */
    port_open(L"user\\save-tx\\0123\\work\\slot_01\\progress.sav", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, OPEN_EXISTING);
    play(600);
    assert(said("work\\slot_01 (used: none)"));
    WritePrivateProfileStringA("Gift", "request", "50", ini);
    play(1500);
    assert(calls == 2 && seen[1][2] == WP_CUR_RUPEE && int_at(1) == 371);   /* 321 + 50 */

    /* the game saves into slot 1, then Triforce's commit copies every slot (read with delete sharing, written into new):
       the gift is kept with slot 1 alone */
    WritePrivateProfileStringA("Saves", key0, "0", ini);   /* (say slot 0 had no gift used) */
    port_open(L"user\\save-tx\\0123\\work\\slot_01\\progress.sav", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, OPEN_EXISTING);
    port_open(L"user\\save-tx\\0123\\work\\slot_00\\progress.sav", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, OPEN_EXISTING);
    port_open(L"user\\save-tx\\0123\\new\\slot_00\\progress.sav", GENERIC_WRITE, 0, CREATE_ALWAYS);
    port_open(L"user\\save-tx\\0123\\work\\slot_00\\progress.sav", GENERIC_WRITE, 0, CREATE_ALWAYS);   /* (the next start's working copy) */
    play(600);
    assert(GetPrivateProfileIntA("Saves", key1, 9, ini) == 2 && GetPrivateProfileIntA("Saves", key0, 9, ini) == 0);
    assert(!said("the save in"));   /* (the commit's copies are no loads) */

    /* a new game (a pause, then most Ints new, no save loaded): no gift used */
    Sleep(1500);
    set_int_at(0, 200), set_int_at(1, 0), set_int_at(2, 0);
    for (int i = 4; i < INTS; i++) set_int_at(i, 0);
    play(1500);
    assert(said("a new game (used: none)"));

    /* the controller update, the menu closed: what the game read stays as it was */
    const uint64_t pad_obj = 0x84d10000;
    uint64_t pctx[0x360 / 8] = {0};
    pctx[0] = pad_obj;
    assert(pads_detour(pctx) == 0x5678);
    uint64_t b0, b1;
    memcpy(&b0, G(pad_obj + 0x58 + 8), 8), memcpy(&b1, G(pad_obj + 0x58 + 0x28 + 8), 8);
    assert(b0 == WP_NPAD_A && b1 == WP_NPAD_A && *(int32_t *)G(pad_obj + 0x58 + 0x14) == 30000);
    puts("WalletPlus.dll: all checks passed");
    return 0;
}
