"""Wallet Plus for the Switch 2 and Lichii: the bigger wallets as IPS32 patches of the game's code.

On a Switch 2 and in Lichii a mod can't run code of its own yet (no plugins, no overlays), so this part of Wallet Plus is
a patch of the game's code that loaders apply as it starts: Lichii's mods, ns2jb-modloader and kaiHEN on a Switch 2, and
Triforce's code mods. It has the bigger wallets only; the gifts need the menu, which needs the PC version.

How it works. The game reads the wallet's size (GameData's Capacity.Rupee) in four places, each through the same lookup,
GET_INT. The patch points those four calls at a small wrapper instead: it calls GET_INT, then turns a size of 1,000 (the
Giant's Wallet) into 9,999 and a size of 500 (the Adult's Wallet) into 1,000. The size the game saves is never changed,
so a save goes back to the normal sizes when the patch is taken away, and a wallet the player gets later is still given
the way the game gives it (the code that gives a wallet reads the size through another call, which is left alone, so it
still sees the saved size and raises it). The three variants differ in one instruction each, and all write the same bytes:
when two are installed, one of them wins whole.

The wrapper lives in two 7-word gaps of padding between functions (udf #0 after a function's end), that no branch, pointer,
relocation or symbol reaches, and that Triforce never translated: inside .text, as Triforce's code mods require (no code
caves) and where a loader that patches the NSO file instead of its image writes the same bytes.

    python make_ips.py <out folder> [<the game's exefs/main, to check it is the build this is for>]

writes each variant where each loader looks for it, under <out folder>:

    Lichii/<variant>/exefs/<build id>.ips                                   (also Triforce's mods/<variant>/exefs)
    Switch 2 (kaiHEN)/kaihen/exefs_patches/<variant>/<build id>.ips
    Switch 2 (ns2jb-modloader)/ns2jb-modloader/exefs_patches/<variant>/<build id>.ips
"""
import os
import struct
import sys

BUILD_ID = "E0F3CCFAF50065AE4EA01EB5AEB13B1A45DA3348"   # main of game update 2.0.0
BASE = 0x80020000           # main's address in the game's memory (its image starts here)
NSO_HEADER = 0x100          # IPS offsets count the NSO's header before the image
TEXT_END = 0x3c461d0        # main's .text: [BASE, BASE + TEXT_END)
GET_INT = 0x805b60b0        # GameData: int member of a struct (mgr, int *out, struct ref, member hash) -> found
SITES = (0x805b58f0,        # is the wallet full
         0x80a87744,        # the wallet's size (8 callers: the counter, the menus)
         0x8112e14c,        # adding rupees: what doesn't fit
         0x833e328c)        # (another reader of the size)
GAP1, GAP2 = 0x805a7b84, 0x805c5724
VARIANTS = (                # (folder name, what 1,000 becomes, what 500 becomes)
    ("Wallet Plus (both wallets)", 9999, 1000),
    ("Wallet Plus (Adult's Wallet only)", 1000, 1000),
    ("Wallet Plus (Giant's Wallet only)", 9999, 500),
)


def branch(op, pc, target):
    off = (target - pc) >> 2
    assert -(1 << 25) <= off < (1 << 25) and (target - pc) % 4 == 0
    return op | (off & 0x3ffffff)


def bl(pc, target): return branch(0x94000000, pc, target)
def b(pc, target): return branch(0x14000000, pc, target)


def movz_w(rd, imm):
    assert 0 <= imm < 0x10000
    return 0x52800000 | imm << 5 | rd


def cmp_w(rn, imm):
    assert 0 <= imm < 0x1000
    return 0x7100001f | imm << 10 | rn << 5


STP_X1_X30_PRE = 0xa9bf7be1     # stp x1, x30, [sp, #-16]!
LDP_X1_X30_POST = 0xa8c17be1    # ldp x1, x30, [sp], #16
LDR_W9_X1 = 0xb9400029          # ldr w9, [x1]
STR_W9_X1 = 0xb9000029          # str w9, [x1]
CSEL_W9_W10_W9_EQ = 0x1a890149  # csel w9, w10, w9, eq
RET = 0xd65f03c0


def writes(giant, adult):
    """[(address, words)]: the four calls pointed at the wrapper, and the wrapper"""
    gap1 = [STP_X1_X30_PRE,                 # keep the out pointer and the return address
            bl(GAP1 + 4, GET_INT),          # the game's lookup, as the call it replaces (its w0 is returned as is)
            LDP_X1_X30_POST,
            LDR_W9_X1,
            cmp_w(9, 1000),                 # the Giant's Wallet
            movz_w(10, giant),
            b(GAP1 + 24, GAP2)]
    gap2 = [CSEL_W9_W10_W9_EQ,
            cmp_w(9, 500),                  # the Adult's Wallet (after the Giant's, so a 1,000 made here stays)
            movz_w(10, adult),
            CSEL_W9_W10_W9_EQ,
            STR_W9_X1,
            RET]
    assert len(gap1) <= 7 and len(gap2) <= 7
    return [(site, [bl(site, GAP1)]) for site in SITES] + [(GAP1, gap1), (GAP2, gap2)]


def ips32(records):
    out = bytearray(b"IPS32")
    for address, words in records:
        offset = address - BASE + NSO_HEADER
        assert NSO_HEADER <= offset and address + 4 * len(words) <= BASE + TEXT_END
        out += struct.pack(">IH", offset, 4 * len(words)) + struct.pack("<%dI" % len(words), *words)
    return bytes(out + b"EEOF")


def check_main(path):
    """Refuse a main that isn't the build the addresses are for, or whose bytes there aren't what the patch replaces"""
    data = open(path, "rb").read()
    if data[:4] != b"NSO0" or data[0x40:0x54].hex().upper() != BUILD_ID:
        sys.exit("%s is not main of build %s" % (path, BUILD_ID))
    text_off, text_mem, text_size = struct.unpack_from("<III", data, 0x10)
    if (text_off, text_mem, text_size) != (NSO_HEADER, 0, TEXT_END):
        sys.exit("%s: .text is not where it should be" % path)
    word = lambda a: struct.unpack_from("<I", data, a - BASE + NSO_HEADER)[0]
    for site in SITES:
        if word(site) != bl(site, GET_INT):
            sys.exit("%#x is not the call this patch replaces" % site)
    for gap in (GAP1, GAP2):
        if any(word(gap + 4 * i) for i in range(7)) or word(gap - 4) not in (RET, 0xd65f0fff) and word(gap - 4) >> 26 != 0x05:
            sys.exit("%#x is not padding after a function's end" % gap)


def self_check():
    # encodings against the game's own: the four calls as they are, and instructions as the assembler writes them
    assert bl(0x805b58f0, 0x805b60b0) == 0x940001f0
    assert movz_w(10, 9999) == 0x5284e1ea and cmp_w(9, 1000) == 0x710fa13f and cmp_w(9, 500) == 0x7107d13f
    assert b(0x805a7b9c, 0x805c5724) == 0x140076e2
    p = ips32(writes(9999, 1000))
    assert p.startswith(b"IPS32") and p.endswith(b"EEOF") and len(p) == 5 + 4 * (6 + 4) + 6 * 2 + 4 * 13 + 4


def main():
    self_check()
    if len(sys.argv) not in (2, 3):
        sys.exit(__doc__.split("\n\n")[-1])
    if len(sys.argv) == 3:
        check_main(sys.argv[2])
    for name, giant, adult in VARIANTS:
        for folder in (os.path.join("Lichii", name, "exefs"),
                       os.path.join("Switch 2 (kaiHEN)", "kaihen", "exefs_patches", name),
                       os.path.join("Switch 2 (ns2jb-modloader)", "ns2jb-modloader", "exefs_patches", name)):
            folder = os.path.join(sys.argv[1], folder)
            os.makedirs(folder, exist_ok=True)
            with open(os.path.join(folder, BUILD_ID + ".ips"), "wb") as f:
                f.write(ips32(writes(giant, adult)))
    print("wrote %d patches for build %s into %s" % (len(VARIANTS), BUILD_ID, sys.argv[1]))


if __name__ == "__main__":
    main()
