# Stacky

Stacky displays a directory as a clickable Windows menu. It can be pinned to the taskbar to group shortcuts, files, and folders.

## Usage

Run `stacky.exe <folder-path> [-config <filename.ini>]`. Quote paths containing spaces. The optional INI path is relative to the executable directory unless it is absolute.

Example shortcut target:

```text
"D:\Stacky\stacky.exe" "D:\Stacks\Network" -config "network.ini"
```

Stacky caches scanned icons and metadata in a `cache` directory beside `stacky.exe`; a stack named `Network` uses `cache\Network.cache`. The cache is refreshed when stack contents change. Directories open as nested menus; middle-clicking any menu entry opens its target directly. Menus are positioned within the work area of the monitor containing the pointer.

## INI configuration

Put settings in the `[stacker]` section. Repeated `barbreakbefore` and `barbreakafter` keys are supported. Comma-separated lists may quote names containing commas.

```ini
[stacker]
offsetX=0
offsetY=0
ShowAtMousePosition=1
iconSize=32
onlyfiles=0
onlyfolders=0
SortValue=1
SortFoldersFirst=1
menuTextMargin=85
darkmode=1
menuBGColor=0x231f20
menuTextColor=0xfff7e1
menuSelectedBGColor=0x583068
menuSelectedTextColor=0xfbfe82
ShowOpenCurrentFolder=0
fontName=Cascadia Code,Arial
fontSize=11
fontWeight=400
fontItalic=0
fontStrike=0
fontUnderline=0
showonly=m3u,mp3
hideext=exe,cmd,bat,ttf
blockfolders='folder1','folder2'
blockfiles=desktop.ini
blockext=ini,bak,cfg
barbreakbefore 'Quick Compiler.lnk'
barbreakafter 'JadualSifirDarab.pdf'
```

- `offsetX` and `offsetY` position the menu relative to the pointer. `ShowAtMousePosition=1` anchors the menu at the pointer; the configured offsets are applied in either mode.
- `iconSize` accepts 8, 16, 24, 32, 48, or 64 pixels. `menuTextMargin` sets the minimum text-column width; if omitted, the menu width follows its longest item.
- `SortValue` is `0` creation date, `1` last access date, `2` case-insensitive name, `3` case-sensitive name, `4` case-insensitive extension, or `5` case-sensitive extension. `SortFoldersFirst=1` keeps folders before files for every sort mode.
- `darkmode` enables dark colors. When disabled, custom `menuBGColor`, `menuTextColor`, `menuSelectedBGColor`, and `menuSelectedTextColor` still apply; colors use `0xRRGGBB`.
- `fontName` accepts up to five comma-separated font choices. `fontSize`, `fontWeight`, `fontItalic`, `fontStrike`, and `fontUnderline` configure menu text.
- `onlyfiles` and `onlyfolders` restrict the menu to that item type. `showonly` includes only listed file extensions. `hideext` adds extensions to the defaults `pif,url,lnk`.
- `blockfolders`, `blockfiles`, and `blockext` filter matching entries recursively. All folders are expanded as submenus, including nested folders.
- `ShowOpenCurrentFolder` adds an `Open here...` item at the bottom of the root menu. A bar-break value matches an item's name or relative path.

## Build

Build the solution in `vsproj\stacky.sln` with Visual Studio, or compile `src\stacky.cpp` and its resource script with a Windows-targeting C++ toolchain. The resource includes the Common Controls v6 manifest.

The standalone INI/cache regression test can be built with the MSYS2 UCRT64 compiler and the same Windows system libraries:

```text
C:\msys64\ucrt64\bin\g++.exe -std=c++11 -DUNICODE -D_UNICODE tests\config_parser_test.cpp -o config-parser-test.exe -lcomctl32 -lgdi32 -lmsimg32 -lole32 -lshell32 -lshlwapi -luser32
```
