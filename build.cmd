@echo off
rem Builds Wallet Plus with llvm-mingw (Triforce's tools ship one), after its checks pass, into:
rem   dist\Wallet Plus                         the mod's folder (what goes into the game's mods folder)
rem   dist\WalletPlus-%VERSION%-Triforce.zip   the GameBanana download for Triforce: extracted into the folder with Triforce.exe
rem   dist\WalletPlus-%VERSION%-Longshot.zip   the one for Longshot: extracted into its game root (the folder with bin and romfs)
rem   dist\WalletPlus-%VERSION%-Switch2-Lichii.zip   the one for the Switch 2 (kaiHEN, ns2jb-modloader) and Lichii: code patches
rem   dist\WalletPlus-%VERSION%-source.zip     the source
rem   build.cmd [llvm-mingw\bin folder]
setlocal
set "VERSION=1.1.0"
set "BIN=%~1"
if "%BIN%"=="" set "BIN=%USERPROFILE%\Downloads\Programs\tools\llvm-mingw\bin"
set "CC=%BIN%\x86_64-w64-mingw32-clang.exe"
set "ROOT=%~dp0"
set "SRC=%ROOT%src"
set "DIST=%ROOT%dist"
set "TAR=%SystemRoot%\System32\tar.exe"
rem (Windows' own tar writes zips; another one first on the PATH, as Git's, may not)
set "MOD=%DIST%\Wallet Plus"
if not exist "%CC%" (echo No compiler at "%CC%": give the llvm-mingw bin folder. & exit /b 1)
if exist "%DIST%" rmdir /s /q "%DIST%"
mkdir "%MOD%\hsml" "%MOD%\romfs" "%DIST%\tests" || exit /b 1

"%CC%" -O2 -Wall -Wextra -Werror -o "%DIST%\tests\test_logic.exe" "%SRC%\test_logic.c" || exit /b 1
"%DIST%\tests\test_logic.exe" || exit /b 1
"%CC%" -O2 -Wall -Wextra -Werror -shared -s -o "%MOD%\hsml\WalletPlus.dll" "%SRC%\wallet_plus.c" -luser32 -lgdi32 || exit /b 1
"%CC%" -O2 -Wall -Wextra -Werror -o "%DIST%\tests\test_dll.exe" "%SRC%\test_dll.c" || exit /b 1
"%DIST%\tests\test_dll.exe" "%MOD%\hsml\WalletPlus.dll" || exit /b 1
rmdir /s /q "%DIST%\tests"
copy /y "%ROOT%README.md" "%MOD%\README.md" >nul
copy /y "%ROOT%LICENSE" "%MOD%\LICENSE.txt" >nul
copy /y "%ROOT%package\romfs-placeholder.txt" "%MOD%\romfs\WalletPlus.txt" >nul

rem the downloads, each extracted into the port's game folder: HSML's mfplat.dll beside the port's exe (Triforce: the
rem folder itself; Longshot: its bin folder), HSML's core in hsml\, the mod in mods\
call :pack Triforce . || exit /b 1
call :pack Longshot bin || exit /b 1
rem the Switch 2 and Lichii download: the bigger wallets as patches of the game's code (switch\make_ips.py; PY: Python 3)
if not defined PY set "PY=python"
set "PKG=%DIST%\package-Switch2"
"%PY%" "%ROOT%switch\make_ips.py" "%PKG%" || exit /b 1
copy /y "%ROOT%package\install-Switch2.txt" "%PKG%\Wallet Plus - install.txt" >nul || exit /b 1
copy /y "%ROOT%LICENSE" "%PKG%\LICENSE.txt" >nul || exit /b 1
"%TAR%" -a -c -f "%DIST%\WalletPlus-%VERSION%-Switch2-Lichii.zip" -C "%PKG%" * || exit /b 1
rmdir /s /q "%PKG%"
"%TAR%" -a -c -f "%DIST%\WalletPlus-%VERSION%-source.zip" -C "%ROOT%." src switch package third_party build.cmd README.md LICENSE || exit /b 1
echo Built "%MOD%" and the zips in "%DIST%"
exit /b 0

:pack
set "PKG=%DIST%\package-%1"
mkdir "%PKG%\hsml" "%PKG%\mods" || exit /b 1
if not exist "%PKG%\%2" mkdir "%PKG%\%2"
copy /y "%ROOT%third_party\hsml-1.3.0\mfplat.dll" "%PKG%\%2\mfplat.dll" >nul || exit /b 1
copy /y "%ROOT%third_party\hsml-1.3.0\hsml\hsml.dll" "%PKG%\hsml\hsml.dll" >nul || exit /b 1
copy /y "%ROOT%third_party\hsml-1.3.0\LICENSE.txt" "%PKG%\hsml\LICENSE.txt" >nul || exit /b 1
copy /y "%ROOT%package\install-%1.txt" "%PKG%\Wallet Plus - install.txt" >nul || exit /b 1
xcopy /e /i /q "%MOD%" "%PKG%\mods\Wallet Plus" >nul || exit /b 1
"%TAR%" -a -c -f "%DIST%\WalletPlus-%VERSION%-%1.zip" -C "%PKG%" * || exit /b 1
rmdir /s /q "%PKG%"
exit /b 0
