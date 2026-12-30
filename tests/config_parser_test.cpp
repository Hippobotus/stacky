#include "..\\src\\stacky.cpp"

#include <cassert>

static String WriteTemporaryIni(const char* contents) {
    wchar_t directory[MAX_PATH] = {};
    wchar_t path[MAX_PATH] = {};
    assert(GetTempPathW(MAX_PATH, directory));
    assert(GetTempFileNameW(directory, L"stk", 0, path));
    FILE* file = _wfopen(path, L"wb");
    assert(file);
    const size_t length = strlen(contents);
    assert(fwrite(contents, 1, length, file) == length);
    assert(fclose(file) == 0);
    return path;
}

static void WriteTextFile(const String& path) {
    FILE* file = _wfopen(path.c_str(), L"wb");
    assert(file);
    assert(fputs("stacky test\n", file) >= 0);
    assert(fclose(file) == 0);
}

int main() {
    const String validPath = WriteTemporaryIni(
        "[other]\n"
        "iconSize=8\n"
        "[stacker]\n"
        "offsetX=-4 ; signed offsets\n"
        "offsetY=7\n"
        "ShowAtMousePosition=0\n"
        "iconSize=48\n"
        "onlyfiles=0\n"
        "onlyfolders=1\n"
        "SortValue=5\n"
        "SortFoldersFirst=0\n"
        "darkmode=1\n"
        "menuTextMargin=85\n"
        "menuBGColor=0x231f20\n"
        "menuTextColor=0xfff7e1\n"
        "menuSelectedBGColor=0x583068\n"
        "menuSelectedTextColor=0xfbfe82\n"
        "ShowOpenCurrentFolder=1\n"
        "fontName='Cascadia, Mono',Arial\n"
        "fontSize=11\n"
        "fontWeight=400\n"
        "fontItalic=1\n"
        "fontStrike=1\n"
        "fontUnderline=1\n"
        "showonly=.m3u,mp3\n"
        "hideext=exe\n"
        "blockfolders='Foo, Bar','Temp'\n"
        "blockfiles=desktop.ini\n"
        "blockext=.ini,bak,cfg\n"
        "barbreakbefore 'Quick Compiler.lnk'\n"
        "barbreakbefore=Second.pdf\n"
        "barbreakafter 'Song, Live.mp3'\n");

    Config config;
    String error;
    assert(config.Read(validPath, error));
    assert(config.offsetX == -4);
    assert(config.offsetY == 7);
    assert(!config.showAtMousePosition);
    assert(config.iconSize == 48);
    assert(!config.onlyFiles && config.onlyFolders);
    assert(config.sortValue == 5);
    assert(!config.sortFoldersFirst);
    assert(config.darkMode);
    assert(config.menuTextMargin == 85);
    assert(config.menuBGColor == RGB(0x23, 0x1f, 0x20));
    assert(config.menuTextColor == RGB(0xff, 0xf7, 0xe1));
    assert(config.selectedBGColor == RGB(0x58, 0x30, 0x68));
    assert(config.selectedTextColor == RGB(0xfb, 0xfe, 0x82));
    assert(config.showOpenCurrentFolder);
    assert(config.fontNames.size() == 2 && config.fontNames[0] == L"Cascadia, Mono");
    assert(config.fontSize == 11 && config.fontWeight == 400);
    assert(config.fontItalic && config.fontStrike && config.fontUnderline);
    assert(config.showOnly.size() == 2 && config.showOnly[0] == L"m3u");
    assert(config.hideExt.size() == 4 && config.hideExt[3] == L"exe");
    assert(config.blockFolders.size() == 2 && config.blockFolders[0] == L"Foo, Bar");
    assert(config.blockFiles.size() == 1 && config.blockFiles[0] == L"desktop.ini");
    assert(config.blockExt.size() == 3 && config.blockExt[0] == L"ini");
    assert(config.breakBefore.size() == 2);
    assert(config.breakAfter.size() == 1 && config.breakAfter[0] == L"'Song, Live.mp3'");
    DeleteFileW(validPath.c_str());

    const String invalidPath = WriteTemporaryIni("[stacker]\niconSize=12\n");
    Config invalid;
    assert(!invalid.Read(invalidPath, error));
    assert(error.find(L"Invalid value") != String::npos);
    DeleteFileW(invalidPath.c_str());

    wchar_t temporaryName[MAX_PATH] = {};
    wchar_t temporaryRoot[MAX_PATH] = {};
    assert(GetTempPathW(MAX_PATH, temporaryRoot));
    assert(GetTempFileNameW(temporaryRoot, L"stk", 0, temporaryName));
    DeleteFileW(temporaryName);
    assert(CreateDirectoryW(temporaryName, NULL));
    const String root = String(temporaryName) + L"\\Network";
    const String executableDirectory = String(temporaryName) + L"\\program";
    const String nested = root + L"\\Nested";
    assert(CreateDirectoryW(root.c_str(), NULL));
    assert(CreateDirectoryW(nested.c_str(), NULL));
    assert(CreateDirectoryW(executableDirectory.c_str(), NULL));
    WriteTextFile(root + L"\\readme.txt");
    WriteTextFile(nested + L"\\deep.txt");
    const String expectedCache = executableDirectory + L"\\cache\\Network.cache";
    {
        Cache cache(root, executableDirectory);
        assert(cache.Scan());
        assert(cache.cachePath == expectedCache);
        assert(cache.items.size() == 3);
        assert(GetFileAttributesW(expectedCache.c_str()) != INVALID_FILE_ATTRIBUTES);
    }
    {
        Cache cache(root, executableDirectory);
        assert(cache.Scan());
        assert(cache.items.size() == 3);
    }
    DeleteFileW(expectedCache.c_str());
    RemoveDirectoryW((executableDirectory + L"\\cache").c_str());
    DeleteFileW((nested + L"\\deep.txt").c_str());
    RemoveDirectoryW(nested.c_str());
    DeleteFileW((root + L"\\readme.txt").c_str());
    RemoveDirectoryW(root.c_str());
    RemoveDirectoryW(executableDirectory.c_str());
    RemoveDirectoryW(temporaryName);
    return 0;
}
