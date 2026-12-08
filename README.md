# Wallet Plus

For The Legend of Zelda: Ocarina of Time (Switch 2), update 2.0.0, on PC through Triforce or Longshot. A smaller version, the bigger wallets without the menu and gifts, runs on a Switch 2 and in Lichii (see [Switch 2 and Lichii](#switch-2-and-lichii)).

- **Adult's Wallet holds 1,000** rupees (normally 500). You can switch this on or off.
- **Giant's Wallet holds 9,999** rupees (normally 1,000). You can switch this on or off.
- **A rupee gift with each wallet:** choose an amount and it goes straight into your wallet. You get one gift with your first wallet, another when you get the Adult's Wallet, and another when you get the Giant's Wallet.

Everything is done from a small menu over the game, with a controller or the keyboard. Settings take effect while you play; no rebuild is needed. Switching a wallet option off returns that wallet to its normal size.

## Install

1. Close the game.
2. Extract the download for your port into the game folder. If Windows asks, merge the folders.
   - **Triforce:** the folder that holds `Triforce.exe`.
   - **Longshot:** the game root, the folder that holds `bin` and `romfs` (with the portable launcher, the version's folder, for example `stable\v3.1.1`).

   This adds the **HSML loader**, which loads code mods like this one (`mfplat.dll` beside the game's exe, and the `hsml` folder), and the mod itself, `mods\Wallet Plus`. If you already have HSML 1.3.0 or newer from another mod, you can skip the loader's files.
3. Start the game. `hsml.log` (next to `Triforce.exe`, or in Longshot's game root) should show `[Wallet Plus] running`.

**Installed with Triforce's Mods menu?** The menu puts the mod into `mods`, but it never installs the HSML loader. Copy `mfplat.dll` and the `hsml` folder from the download next to `Triforce.exe` once. You can then switch Wallet Plus off and on in Triforce's Mods page like any other mod. (The `romfs` folder in the mod only holds a note; it is there so the Mods menu recognises the mod.)

Don't combine this with another mod that changes the wallet size.

## Use

While you play a save, open the menu:

- **Controller: hold L + R + Minus for about one second.** On an Xbox-style pad that is LB + RB + View. It has to be held, not tapped. Minus also opens the game's map, which pauses the game while you choose.
- **Keyboard: press F6.**

The menu appears over the game. While it is open, the game ignores your controller and keys.

| | Controller | Keyboard |
|---|---|---|
| Choose a row | D-pad or left stick up / down | Up / Down |
| Switch a wallet on or off | D-pad left / right, or Confirm | Left / Right, or Enter |
| Change the gift amount | D-pad left / right (1), L / R (100); hold to repeat | type digits, Backspace, Left / Right (1), Page Up / Page Down (100) |
| Deposit the gift | Confirm | Enter |
| Close | Back | F6 |

Confirm and Back are the buttons the game's own menus use for confirming and going back. Any controller the game accepts works, because the menu reads the controller where the game does.

**The gifts**
- There is one gift for each wallet: the first wallet, the Adult's Wallet and the Giant's Wallet. The menu offers the gift of the wallet you carry now ("Adult's Wallet gift"). When you get a bigger wallet, its gift becomes available. If you install the mod after getting a wallet, you start with that wallet's gift.
- Amounts go from 1 to 9,999.
- The gift arrives as soon as you're back in the game.
- It only fills the wallet up to its limit. The menu shows how much still fits, so deposit after raising your wallet if you want the whole amount.

**Gifts are kept with each save**, like the rupees they give:
- A gift counts once the game saves. If you quit without saving, the rupees and the gift are both still to come.
- Loading a save from before a gift offers that gift again. A New Game starts with every gift available.
- Each of your save files, including Triforce's File 1, 2 and 3, has its own gifts.

Wallet Plus does this by noticing when the game loads or writes a save file. It never changes your saves: its notes are kept in `WalletPlus.ini` in the mod's folder. If you move your saves to another folder or computer, their gifts start fresh there.

Your wallet choices are saved in `WalletPlus.ini` too.

## Uninstall

The larger wallet size is stored in your save. To go back to normal sizes:

1. Switch both wallet options **Off** in the menu.
2. Play for a moment, then save.
3. Close the game and delete `mods\Wallet Plus`. Keep the HSML loader if other mods use it; otherwise delete `mfplat.dll` and the `hsml` folder too.

If you delete the mod without doing this, a raised wallet stays at the larger size in that save.

## Compatibility

Tested on Triforce v0.9.0 with game update 2.0.0, with the keyboard and with a controller. Longshot loads the same game code through the same HSML loader, but it has not been tested. If something goes wrong, `hsml.log` says what the mod did, and the mod switches itself off on a game build it was not made for.

## Switch 2 and Lichii

On a Switch 2 (kaiHEN or ns2jb-modloader) and in the Lichii emulator, a mod can't run code of its own yet: no plugins, no overlays. The Switch 2 and Lichii download is a patch of the game's code instead. It has the bigger wallets only, with no menu and no gifts. You choose the wallets by installing one of its three folders: both wallets, the Adult's Wallet only, or the Giant's Wallet only. The steps for each are in its `Wallet Plus - install.txt`.

The patch doesn't change the size saved in your save. It changes what the game reads: a saved 1,000 (the Giant's Wallet) reads as 9,999, and a saved 500 (the Adult's Wallet) as 1,000. Take the patch away and the wallets are back to normal. Because the PC version does change the saved size, switch both sizes Off in its menu and save before moving a save from PC to a Switch 2 or Lichii.

On PC, use the Triforce or Longshot download, which has the menu and the gifts. Triforce can apply the patch too (its code mods), but never install both.

Tested with Triforce applying the patch (game update 2.0.0): the pause menu shows 1,000 and 9,999, and rupee counts above the normal sizes are kept. Picking up rupees was not tried in game; the game's add-rupees code checks the wallet's size through one of the patched reads. The patch has not been tried in Lichii or on a Switch 2 yet.

## Build from source

Run `build.cmd`. It uses the llvm-mingw compiler that comes with Triforce's tools (`%USERPROFILE%\Downloads\Programs\tools\llvm-mingw\bin`, or pass another folder). It runs the checks in `src\test_logic.c` and `src\test_dll.c` first, then writes `dist\Wallet Plus` and the downloads for Triforce and Longshot, plus the source zip. The HSML loader it bundles is in `third_party\hsml-1.3.0`.

The Switch 2 and Lichii download comes from `switch\make_ips.py` (Python 3; `build.cmd` runs it, or set `PY` to another Python). Its comment explains the patch: where the game reads the wallet's size, and where the few instructions it adds are placed.

How it works: `src\wallet_plus.c` hooks two of the game's functions. After the game's movement update, about four times a second, it reads from the game's data which wallet Link owns and sets the wallet's capacity through the game's own setter; gifts are paid the same way. After the game's controller update, it reads the controller for the menu and, while the menu is open, gives the game an idle controller. Nothing runs before a save is being played. To keep gifts per save, it also watches the save files the port opens for the game (through the exe's import of Windows' `CreateFileW`): reading a slot's `progress.sav` is that save being loaded, writing it is the game saving.

## Credits

- HSML loader by ClaudioSchmidt (MIT, `hsml\LICENSE.txt`).
- The game's data layout and function addresses were worked out with the help of Triforce's source.

## License

Wallet Plus is under the MIT license (the LICENSE file). Source: https://github.com/NamelessSaint8/wallet-plus
