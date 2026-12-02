/* Checks of src/wallet_logic.h without the game: build and run with build.cmd (it stops on the first failure). */
#include <assert.h>
#include <stdio.h>
#include <wchar.h>
#include "wallet_logic.h"

/* a stand-in for guest memory: 64 KiB at address 0x1000 */
static uint8_t ram[0x10000];
#define BASE 0x1000ULL
static int fake_read(void *u, uint64_t a, void *out, unsigned n) {
    (void)u;
    if (a < BASE || a + n > BASE + sizeof ram) return 0;
    memcpy(out, ram + (a - BASE), n);
    return 1;
}
static void put32(uint64_t a, uint32_t v) { memcpy(ram + (a - BASE), &v, 4); }
static void put64(uint64_t a, uint64_t v) { memcpy(ram + (a - BASE), &v, 8); }

/* a (hash, index) table of size slots at t, with hash placed as the game does (hash % size, then the next free slot) */
static void table_add(uint64_t t, uint32_t size, uint32_t hash, uint32_t index) {
    uint32_t s = hash % size;
    while (*(uint32_t *)(ram + (t + s * 8ULL - BASE))) s = (s + 1) % size;
    put32(t + s * 8ULL, hash), put32(t + s * 8ULL + 4, index);
}

int main(void) {
    /* the hashes the game and Triforce use */
    assert(wp_murmur3("Rupee") == WP_RUPEE_MEMBER);
    assert(wp_murmur3("PlayerStatus.CurrentRupee") == WP_CUR_RUPEE);
    assert(wp_murmur3("HrlField_HasEnteredFirstTime_Adult") == 0x8592aa82u);

    /* capacities: owned wallet x switches, and what is not ours left alone */
    assert(wp_target_cap(500, 0, 1, 1, 1) == 1000 && wp_target_cap(1000, 0, 1, 1, 1) == 1000);   /* raised Adult's stays */
    assert(wp_target_cap(1000, 0, 1, 0, 1) == 500);                                                 /* switched off: back */
    assert(wp_target_cap(1000, 1, 1, 1, 1) == 9999 && wp_target_cap(1000, 1, 1, 1, 0) == 1000);
    assert(wp_target_cap(9999, 1, 1, 0, 0) == 1000 && wp_target_cap(500, 1, 1, 0, 1) == 9999);
    assert(wp_target_cap(200, 0, 0, 1, 1) == 200);    /* child's wallet */
    assert(wp_target_cap(500, -1, 1, 1, 1) == 1000);  /* no Giant's Wallet in the save data: not owned */
    assert(wp_target_cap(500, -1, -1, 1, 1) == 500);  /* neither readable: untouched */
    assert(wp_target_cap(2000, 1, 1, 1, 1) == 2000);  /* another mod's capacity */

    /* the wallet whose gift is offered: the largest owned (not in the save data: not owned) */
    assert(wp_wallet_tier(0, 0) == WP_TIER_FIRST && wp_wallet_tier(-1, -1) == WP_TIER_FIRST);
    assert(wp_wallet_tier(-1, 1) == WP_TIER_ADULT && wp_wallet_tier(1, 1) == WP_TIER_GIANT && wp_wallet_tier(1, 0) == WP_TIER_GIANT);

    /* gifts and the amount's editing */
    assert(wp_gift_fits(100, 1000, 500) == 500 && wp_gift_fits(800, 1000, 500) == 200 && wp_gift_fits(1200, 1000, 5) == 0);
    assert(wp_gift_fits(0, 200, -3) == 0);
    assert(wp_amount_digit(999, 9) == 9999 && wp_amount_digit(9999, 1) == 9999 && wp_amount_digit(0, 7) == 7);
    assert(wp_amount_step(5, -10) == 0 && wp_amount_step(9950, 100) == 9999 && wp_amount_step(120, 100) == 220);

    /* the menu: rows wrap, switches flip on a new press only, the amount is edited on its row, a gift once */
    WpMenu mn = {WP_ROW_AMOUNT, 0, 1, 1, 0};
    assert(wp_menu(&mn, WP_OK, 1) == WP_NO_AMOUNT);
    assert(wp_menu(&mn, WP_DIGIT + 7, 1) == WP_NOTHING && wp_menu(&mn, WP_DIGIT + 5, 1) == WP_NOTHING && mn.amount == 75);
    assert(wp_menu(&mn, WP_MORE, 0) == WP_NOTHING && mn.amount == 175 && wp_menu(&mn, WP_LEFT, 0) == WP_NOTHING && mn.amount == 174);
    assert(wp_menu(&mn, WP_BACKSPACE, 1) == WP_NOTHING && mn.amount == 17);
    assert(wp_menu(&mn, WP_UP, 1) == WP_NOTHING && mn.row == WP_ROW_GIANT);
    assert(wp_menu(&mn, WP_RIGHT, 0) == WP_NOTHING && mn.giant_on == 1);   /* held, repeating: no flip */
    assert(wp_menu(&mn, WP_RIGHT, 1) == WP_SWITCHED && mn.giant_on == 0 && mn.amount == 17);
    assert(wp_menu(&mn, WP_UP, 1) == WP_NOTHING && wp_menu(&mn, WP_UP, 1) == WP_NOTHING && mn.row == WP_ROW_DEPOSIT);   /* wraps */
    assert(wp_menu(&mn, WP_LEFT, 1) == WP_NOTHING && mn.amount == 17);   /* not the amount's row */
    assert(wp_menu(&mn, WP_MORE, 1) == WP_NOTHING && mn.amount == 117 && mn.row == WP_ROW_AMOUNT);   /* L / R: from any row */
    assert(wp_menu(&mn, WP_LESS, 1) == WP_NOTHING && mn.amount == 17);
    mn.row = WP_ROW_DEPOSIT;
    assert(wp_menu(&mn, WP_OK, 1) == WP_GIFT && mn.amount == 17);
    mn.used = 1;
    assert(wp_menu(&mn, WP_OK, 1) == WP_USED_ALREADY && wp_menu(&mn, WP_DIGIT + 3, 1) == WP_NOTHING && mn.amount == 17);
    assert(wp_menu(&mn, WP_CLOSE, 1) == WP_CLOSED);
    assert(wp_menu_buttons(WP_NPAD_A | (1ULL << 40), 0, 0) == WP_NPAD_A);                  /* the menu's buttons only */
    assert(wp_menu_buttons(0, 0, 30000) == WP_NPAD_UP && wp_menu_buttons(0, -30000, 0) == WP_NPAD_LEFT);
    assert(wp_menu_buttons(0, 9000, -9000) == 0);                                          /* a stick barely moved */

    /* saves: the port's file opens, told apart (Triforce's flags: the game's reads share read and write, its commit's
       copies add delete sharing and write into new, ready-N, old) */
    {
        enum { R = 0x80000000u, W = 0x40000000u, SR = 1, SW = 2, SD = 4, NEW = 1, ALWAYS = 2, EXISTING = 3 };
        const wchar_t *work = L"\\\\?\\E:\\Games\\OoT\\user\\save-tx\\5a3c\\work\\slot_03\\progress.sav";
        const size_t n = wcslen(work);
        size_t dir = 0;
        assert(wp_save_open((const uint16_t *)work, n, R, SR | SW, EXISTING, &dir) == WP_OPEN_LOAD && dir == n - 13);
        assert(wp_save_open((const uint16_t *)work, n, R | W, SR | SW, EXISTING, &dir) == WP_OPEN_SAVE);   /* OpenFile, write */
        assert(wp_save_open((const uint16_t *)work, n, W, 0, NEW, &dir) == WP_OPEN_SAVE);                 /* CreateFile */
        assert(wp_save_open((const uint16_t *)work, n, R, SR | SW | SD, EXISTING, &dir) == WP_OPEN_OTHER); /* the commit's copy */
        assert(wp_save_open((const uint16_t *)work, n, W, 0, ALWAYS, &dir) == WP_OPEN_OTHER);   /* the start's working copy */
        assert(wp_save_open((const uint16_t *)work, n, R | W, 0, 4, &dir) == WP_OPEN_OTHER);   /* (a flush) */
        static const wchar_t *const not_saves[] = {
            L"E:\\OoT\\user\\save-tx\\5a3c\\new\\slot_03\\progress.sav", L"E:\\OoT\\user\\save-tx\\5a3c\\ready-2\\slot_03\\progress.sav",
            L"E:\\OoT\\user\\save-tx\\5a3c\\old\\slot_03\\progress.sav", L"E:\\OoT\\user\\save-backup\\5a3c\\x\\slot_03\\progress.sav",
            L"E:\\OoT\\user\\save\\5a3c\\slot_03\\caption.sav", L"E:\\OoT\\user\\save\\5a3c\\option.sav", L"E:\\OoT\\romfs\\progress.sav",
            L"progress.sav"};
        for (unsigned i = 0; i < sizeof not_saves / sizeof not_saves[0]; i++)
            assert(wp_save_open((const uint16_t *)not_saves[i], wcslen(not_saves[i]), W, 0, ALWAYS, &dir) == WP_OPEN_OTHER);
        const wchar_t *plain = L"C:/Games/Longshot/user/save/5a3c/SLOT_00/Progress.SAV";   /* (another port, slashes, case) */
        assert(wp_save_open((const uint16_t *)plain, wcslen(plain), R, SR, EXISTING, &dir) == WP_OPEN_LOAD);
    }
    /* the Ints two snapshots have in common that differ */
    {
        static const uint32_t a_pairs[4][2] = {{10, 1}, {20, 2}, {30, 3}, {40, 4}}, b_pairs[4][2] = {{10, 1}, {20, 5}, {30, 3}, {50, 4}};
        const WpInts a = {a_pairs, 4}, b = {b_pairs, 4};
        uint32_t v;
        assert(wp_ints_find(&a, 30, &v) && v == 3 && !wp_ints_find(&a, 25, &v));
        assert(wp_ints_changed(&a, &b) > 0.33 && wp_ints_changed(&a, &b) < 0.34 && wp_ints_changed(&a, &a) == 0.0);
    }

    /* a GameDataMgr with the three tables, the capacity struct, a pouch with the Giant's Wallet and a Bool-only item */
    const uint64_t mgr = 0x2000, ints = 0x3000, itab = 0x3800, bools = 0x4000, btab = 0x4400, structs = 0x5000, stab = 0x5400;
    const uint32_t cap_hash = 0x11112222u, large_item = 0x33334444u, large_stock = 0x55556666u;
    put64(mgr + 0xe0, itab), put32(mgr + 0xec, 7), put64(mgr + 0xd8, ints), put32(mgr + 0xd0, 3);
    put64(mgr + 0x20, btab), put32(mgr + 0x2c, 5), put64(mgr + 0x18, bools), put32(mgr + 0x10, 1);
    put64(mgr + 0xc20, stab), put32(mgr + 0xc2c, 5), put64(mgr + 0xc18, structs), put32(mgr + 0xc10, 4);
    table_add(itab, 7, cap_hash, 0), put32(ints + 0 * 0x28 + 0x1c, 1000);
    table_add(itab, 7, WP_CUR_RUPEE, 1), put32(ints + 1 * 0x28 + 0x1c, 321);
    table_add(itab, 7, large_stock, 2), put32(ints + 2 * 0x28 + 0x1c, 1);
    /* structs: 0 capacity, 1 pouch, 2 the Giant's Wallet's item struct, 3 got-once; member pairs at 0x6000 on */
    const struct { uint32_t hash; uint32_t key, value; } s[4] = {
        {WP_CAPACITY, WP_RUPEE_MEMBER, cap_hash},
        {WP_POUCH, wp_murmur3("Item_Wallet_Large"), large_item},
        {large_item, WP_STOCK, large_stock},
        {WP_GOT_ONCE, wp_murmur3("Item_Wallet_Medium"), 0x77778888u}};
    for (uint32_t i = 0; i < 4; i++) {
        const uint64_t pairs = 0x6000 + i * 0x40;
        table_add(stab, 5, s[i].hash, i);
        put64(structs + i * 0x20 + 8, pairs), put32(structs + i * 0x20 + 0x14, 2);
        put32(pairs, 0xdead0000u + i), put32(pairs + 8, s[i].key), put32(pairs + 12, s[i].value);   /* (the wanted pair second) */
    }
    table_add(btab, 5, 0x77778888u, 0), ram[bools - BASE + 22] = 1;

    const WpMem m = {fake_read, 0};
    const uint32_t found = wp_member(&m, wp_struct_entry(&m, mgr, WP_CAPACITY), WP_RUPEE_MEMBER);
    assert(found == cap_hash);
    assert(wp_int(&m, mgr, found) == 1000 && wp_int(&m, mgr, WP_CUR_RUPEE) == 321 && wp_int(&m, mgr, 0x9999u) == -1);
    assert(wp_owned(&m, mgr, "Item_Wallet_Large") == 1);    /* through its Stock */
    assert(wp_owned(&m, mgr, "Item_Wallet_Medium") == 1);   /* through its got-once Bool */
    assert(wp_owned(&m, mgr, "Item_Wallet_Small") == -1);   /* the save data says nothing */
    assert(wp_r64(&m, 0x90000) == 0);                        /* memory that is not there reads as nothing */
    puts("wallet_logic: all checks passed");
    return 0;
}
