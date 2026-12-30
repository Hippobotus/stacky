#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <commctrl.h>

#include <algorithm>
#include <cerrno>
#include <climits>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <cwctype>
#include <map>
#include <string>
#include <vector>

#include "resource.h"

typedef std::wstring String;
typedef std::vector<String> StringList;

static const wchar_t* WINDOW_CLASS = L"StackyMenuWindow";
static const DWORD CACHE_MAGIC = 0x594B5453;
static const DWORD CACHE_VERSION = 2;
static const int ICON_SOURCE_SIZE = 32;
static const int MAX_SCAN_DEPTH = 32;
static const UINT ID_OPEN_ROOT = 1;
static const UINT ID_OPEN_HERE = 2;
#ifdef _MSC_VER
#pragma comment(lib, "Comctl32.lib")
#pragma comment(lib, "Gdi32.lib")
#pragma comment(lib, "Msimg32.lib")
#pragma comment(lib, "Ole32.lib")
#pragma comment(lib, "Shell32.lib")
#pragma comment(lib, "Shlwapi.lib")
#endif

static const UINT ID_FIRST_ITEM = 100;

static String Trim(const String& value) {
    const size_t first = value.find_first_not_of(L" \t\r\n");
    if (first == String::npos) return L"";
    const size_t last = value.find_last_not_of(L" \t\r\n");
    return value.substr(first, last - first + 1);
}

static String Lower(const String& value) {
    String result(value);
    std::transform(result.begin(), result.end(), result.begin(), towlower);
    return result;
}

static bool EqualNoCase(const String& left, const String& right) {
    return _wcsicmp(left.c_str(), right.c_str()) == 0;
}

static bool StartsWithNoCase(const String& value, const String& prefix) {
    return value.size() >= prefix.size() &&
        _wcsnicmp(value.c_str(), prefix.c_str(), prefix.size()) == 0;
}

static String FileName(const String& path) {
    const size_t separator = path.find_last_of(L"\\/");
    return separator == String::npos ? path : path.substr(separator + 1);
}

static String Extension(const String& path) {
    const String name = FileName(path);
    const size_t dot = name.find_last_of(L'.');
    return dot == String::npos ? L"" : name.substr(dot);
}

static String StripSubmenuSuffix(const String& name) {
    const String suffix = L".submenu";
    if (name.size() >= suffix.size() &&
        EqualNoCase(name.substr(name.size() - suffix.size()), suffix)) {
        return name.substr(0, name.size() - suffix.size());
    }
    return name;
}

static String StripExtension(const String& name, const StringList& extensions) {
    const String ext = Lower(Extension(name));
    for (size_t i = 0; i < extensions.size(); ++i) {
        if (ext == L"." + Lower(extensions[i])) {
            return name.substr(0, name.size() - ext.size());
        }
    }
    return name;
}

static bool ParseBool(const String& value, bool& result) {
    const String normalized = Lower(Trim(value));
    if (normalized == L"1" || normalized == L"true" || normalized == L"yes" || normalized == L"on") {
        result = true;
        return true;
    }
    if (normalized == L"0" || normalized == L"false" || normalized == L"no" || normalized == L"off") {
        result = false;
        return true;
    }
    return false;
}

static bool ParseInteger(const String& value, int& result) {
    wchar_t* end = NULL;
    errno = 0;
    const long parsed = wcstol(value.c_str(), &end, 10);
    if (end == value.c_str() || *end != L'\0' || errno == ERANGE ||
        parsed < INT_MIN || parsed > INT_MAX) return false;
    result = static_cast<int>(parsed);
    return true;
}

static bool ParseColor(const String& value, COLORREF& result) {
    wchar_t* end = NULL;
    errno = 0;
    const unsigned long parsed = wcstoul(value.c_str(), &end, 0);
    if (end == value.c_str() || *end != L'\0' || errno == ERANGE || parsed > 0xFFFFFFUL) return false;
    result = RGB((parsed >> 16) & 0xFF, (parsed >> 8) & 0xFF, parsed & 0xFF);
    return true;
}

static StringList SplitList(const String& value) {
    StringList result;
    String current;
    wchar_t quote = 0;
    for (size_t i = 0; i < value.size(); ++i) {
        const wchar_t c = value[i];
        if ((c == L'\'' || c == L'"') && (!quote || quote == c)) {
            quote = quote ? 0 : c;
        } else if (c == L',' && !quote) {
            const String part = Trim(current);
            if (!part.empty()) result.push_back(part);
            current.clear();
        } else {
            current += c;
        }
    }
    const String part = Trim(current);
    if (!part.empty()) result.push_back(part);
    return result;
}

static StringList NormalizeExtensions(const StringList& values) {
    StringList result;
    for (size_t i = 0; i < values.size(); ++i) {
        String extension = Trim(values[i]);
        while (!extension.empty() && extension[0] == L'.') extension.erase(0, 1);
        if (!extension.empty()) result.push_back(extension);
    }
    return result;
}

struct Config {
    int offsetX;
    int offsetY;
    bool showAtMousePosition;
    int iconSize;
    bool onlyFiles;
    bool onlyFolders;
    int sortValue;
    bool sortFoldersFirst;
    int menuTextMargin;
    bool darkMode;
    bool showOpenCurrentFolder;
    bool hasMenuBGColor;
    bool hasMenuTextColor;
    bool hasSelectedBGColor;
    bool hasSelectedTextColor;
    COLORREF menuBGColor;
    COLORREF menuTextColor;
    COLORREF selectedBGColor;
    COLORREF selectedTextColor;
    StringList fontNames;
    int fontSize;
    int fontWeight;
    bool fontItalic;
    bool fontStrike;
    bool fontUnderline;
    StringList showOnly;
    StringList hideExt;
    StringList blockFolders;
    StringList blockFiles;
    StringList blockExt;
    StringList breakBefore;
    StringList breakAfter;

    Config() : offsetX(0), offsetY(0), showAtMousePosition(true), iconSize(32),
        onlyFiles(false), onlyFolders(false), sortValue(1), sortFoldersFirst(true),
        menuTextMargin(-1), darkMode(false), showOpenCurrentFolder(false),
        hasMenuBGColor(false), hasMenuTextColor(false), hasSelectedBGColor(false),
        hasSelectedTextColor(false), menuBGColor(0), menuTextColor(0),
        selectedBGColor(0), selectedTextColor(0), fontSize(11), fontWeight(400),
        fontItalic(false), fontStrike(false), fontUnderline(false) {
        hideExt.push_back(L"pif");
        hideExt.push_back(L"url");
        hideExt.push_back(L"lnk");
        fontNames.push_back(L"Cascadia Code");
        fontNames.push_back(L"Arial");
    }

    bool Read(const String& path, String& error) {
        FILE* file = _wfopen(path.c_str(), L"rb");
        if (!file) {
            error = L"Unable to open configuration file:\n" + path;
            return false;
        }
        if (fseek(file, 0, SEEK_END) != 0) {
            fclose(file);
            error = L"Unable to read configuration file:\n" + path;
            return false;
        }
        const long length = ftell(file);
        if (length < 0 || length > 4 * 1024 * 1024 || fseek(file, 0, SEEK_SET) != 0) {
            fclose(file);
            error = L"Configuration file is too large or unreadable:\n" + path;
            return false;
        }
        std::vector<char> bytes(static_cast<size_t>(length));
        if (length && fread(&bytes[0], 1, bytes.size(), file) != bytes.size()) {
            fclose(file);
            error = L"Unable to read configuration file:\n" + path;
            return false;
        }
        fclose(file);

        String text;
        if (bytes.size() >= 2 && static_cast<unsigned char>(bytes[0]) == 0xFF &&
            static_cast<unsigned char>(bytes[1]) == 0xFE) {
            const size_t chars = (bytes.size() - 2) / sizeof(wchar_t);
            text.assign(reinterpret_cast<const wchar_t*>(&bytes[2]), chars);
        } else {
            size_t offset = bytes.size() >= 3 &&
                static_cast<unsigned char>(bytes[0]) == 0xEF &&
                static_cast<unsigned char>(bytes[1]) == 0xBB &&
                static_cast<unsigned char>(bytes[2]) == 0xBF ? 3 : 0;
            if (bytes.size() > offset) {
                int chars = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
                    &bytes[offset], static_cast<int>(bytes.size() - offset), NULL, 0);
                UINT codePage = CP_UTF8;
                if (!chars) {
                    codePage = CP_ACP;
                    chars = MultiByteToWideChar(codePage, 0, &bytes[offset],
                        static_cast<int>(bytes.size() - offset), NULL, 0);
                }
                if (chars) {
                    text.resize(chars);
                    MultiByteToWideChar(codePage, 0, &bytes[offset],
                        static_cast<int>(bytes.size() - offset), &text[0], chars);
                }
            }
        }

        bool inSection = false;
        size_t start = 0;
        while (start <= text.size()) {
            const size_t end = text.find_first_of(L"\r\n", start);
            String line = Trim(text.substr(start, end == String::npos ? String::npos : end - start));
            start = end == String::npos ? text.size() + 1 : end + 1;
            if (start < text.size() && start > 0 && text[start - 1] == L'\r' && text[start] == L'\n') ++start;
            if (line.empty()) continue;

            wchar_t quote = 0;
            size_t comment = String::npos;
            for (size_t i = 0; i < line.size(); ++i) {
                if ((line[i] == L'\'' || line[i] == L'"') && (!quote || quote == line[i]))
                    quote = quote ? 0 : line[i];
                else if (line[i] == L';' && !quote) {
                    comment = i;
                    break;
                }
            }
            if (comment != String::npos) line = Trim(line.substr(0, comment));
            if (line.empty()) continue;

            if (line[0] == L'[' && line[line.size() - 1] == L']') {
                inSection = EqualNoCase(Trim(line.substr(1, line.size() - 2)), L"stacker");
                continue;
            }
            if (!inSection) continue;

            size_t delimiter = line.find(L'=');
            size_t keyEnd = delimiter;
            if (delimiter == String::npos) {
                keyEnd = line.find_first_of(L" \t");
                if (keyEnd == String::npos) continue;
            }
            const String key = Lower(Trim(line.substr(0, keyEnd)));
            const String value = Trim(line.substr(delimiter == String::npos ? keyEnd + 1 : delimiter + 1));
            if (!Apply(key, value)) {
                error = L"Invalid value for '" + key + L"' in:\n" + path;
                return false;
            }
        }
        return true;
    }

private:
    bool Apply(const String& key, const String& value) {
        int number = 0;
        bool boolean = false;
        if (key == L"offsetx" || key == L"offsety" || key == L"iconsize" ||
            key == L"sortvalue" || key == L"menutextmargin" ||
            key == L"fontsize" || key == L"fontweight") {
            if (!ParseInteger(value, number)) return false;
            if (key == L"offsetx") offsetX = number;
            else if (key == L"offsety") offsetY = number;
            else if (key == L"iconsize") {
                const int valid[] = { 8, 16, 24, 32, 48, 64 };
                bool found = false;
                for (size_t i = 0; i < sizeof(valid) / sizeof(valid[0]); ++i)
                    if (number == valid[i]) found = true;
                if (!found) return false;
                iconSize = number;
            } else if (key == L"sortvalue") {
                if (number < 0 || number > 5) return false;
                sortValue = number;
            } else if (key == L"menutextmargin") {
                if (number < 0 || number > 10000) return false;
                menuTextMargin = number;
            } else if (key == L"fontsize") {
                if (number < 1 || number > 200) return false;
                fontSize = number;
            } else {
                if (number < 0 || number > 1000) return false;
                fontWeight = number;
            }
        } else if (key == L"showatmouseposition" || key == L"onlyfiles" ||
            key == L"onlyfolders" || key == L"sortfoldersfirst" || key == L"darkmode" ||
            key == L"showopencurrentfolder" || key == L"fontitalic" ||
            key == L"fontstrike" || key == L"fontunderline") {
            if (!ParseBool(value, boolean)) return false;
            if (key == L"showatmouseposition") showAtMousePosition = boolean;
            else if (key == L"onlyfiles") onlyFiles = boolean;
            else if (key == L"onlyfolders") onlyFolders = boolean;
            else if (key == L"sortfoldersfirst") sortFoldersFirst = boolean;
            else if (key == L"darkmode") darkMode = boolean;
            else if (key == L"showopencurrentfolder") showOpenCurrentFolder = boolean;
            else if (key == L"fontitalic") fontItalic = boolean;
            else if (key == L"fontstrike") fontStrike = boolean;
            else fontUnderline = boolean;
        }
        else if (key == L"menubgcolor") {
            if (!ParseColor(value, menuBGColor)) return false;
            hasMenuBGColor = true;
        } else if (key == L"menutextcolor") {
            if (!ParseColor(value, menuTextColor)) return false;
            hasMenuTextColor = true;
        } else if (key == L"menuselectedbgcolor") {
            if (!ParseColor(value, selectedBGColor)) return false;
            hasSelectedBGColor = true;
        } else if (key == L"menuselectedtextcolor") {
            if (!ParseColor(value, selectedTextColor)) return false;
            hasSelectedTextColor = true;
        } else if (key == L"fontname") {
            const StringList names = SplitList(value);
            if (names.empty() || names.size() > 5) return false;
            fontNames = names;
        } else if (key == L"showonly") showOnly = NormalizeExtensions(SplitList(value));
        else if (key == L"hideext") {
            const StringList list = NormalizeExtensions(SplitList(value));
            for (size_t i = 0; i < list.size(); ++i) hideExt.push_back(list[i]);
        } else if (key == L"blockfolders") blockFolders = SplitList(value);
        else if (key == L"blockfiles") blockFiles = SplitList(value);
        else if (key == L"blockext") blockExt = NormalizeExtensions(SplitList(value));
        else if (key == L"barbreakbefore") breakBefore.push_back(Trim(value));
        else if (key == L"barbreakafter") breakAfter.push_back(Trim(value));
        return true;
    }
};

struct CacheItem {
    String relativePath;
    DWORD attributes;
    FILETIME creationTime;
    FILETIME accessTime;
    FILETIME writeTime;
    HBITMAP bitmap;
    std::vector<BYTE> pixels;

    CacheItem() : attributes(0), bitmap(NULL) {
        memset(&creationTime, 0, sizeof(creationTime));
        memset(&accessTime, 0, sizeof(accessTime));
        memset(&writeTime, 0, sizeof(writeTime));
    }
    ~CacheItem() {
        if (bitmap) DeleteObject(bitmap);
    }
};

struct CachedIcon {
    DWORD attributes;
    FILETIME writeTime;
    std::vector<BYTE> pixels;
};

static HBITMAP CreateBitmapFromPixels(const std::vector<BYTE>& pixels) {
    BITMAPINFO info = {};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = ICON_SOURCE_SIZE;
    info.bmiHeader.biHeight = -ICON_SOURCE_SIZE;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    void* bits = NULL;
    HBITMAP bitmap = CreateDIBSection(NULL, &info, DIB_RGB_COLORS, &bits, NULL, 0);
    if (bitmap && bits && pixels.size() == ICON_SOURCE_SIZE * ICON_SOURCE_SIZE * 4)
        memcpy(bits, &pixels[0], pixels.size());
    return bitmap;
}

static bool ExtractIconPixels(const String& path, std::vector<BYTE>& pixels) {
    SHFILEINFOW fileInfo = {};
    if (!SHGetFileInfoW(path.c_str(), 0, &fileInfo, sizeof(fileInfo),
        SHGFI_ICON | SHGFI_LARGEICON)) return false;

    pixels.assign(ICON_SOURCE_SIZE * ICON_SOURCE_SIZE * 4, 0);
    BITMAPINFO info = {};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = ICON_SOURCE_SIZE;
    info.bmiHeader.biHeight = -ICON_SOURCE_SIZE;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    void* bits = NULL;
    HDC screen = GetDC(NULL);
    HBITMAP bitmap = CreateDIBSection(screen, &info, DIB_RGB_COLORS, &bits, NULL, 0);
    HDC dc = bitmap ? CreateCompatibleDC(screen) : NULL;
    if (bitmap && dc && bits) {
        HGDIOBJ old = SelectObject(dc, bitmap);
        RECT rect = { 0, 0, ICON_SOURCE_SIZE, ICON_SOURCE_SIZE };
        FillRect(dc, &rect, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
        DrawIconEx(dc, 0, 0, fileInfo.hIcon, ICON_SOURCE_SIZE, ICON_SOURCE_SIZE, 0, NULL, DI_NORMAL);
        memcpy(&pixels[0], bits, pixels.size());

        ICONINFO iconInfo = {};
        if (GetIconInfo(fileInfo.hIcon, &iconInfo)) {
            bool hasAlpha = false;
            for (size_t i = 3; i < pixels.size(); i += 4) {
                if (pixels[i] != 0) {
                    hasAlpha = true;
                    break;
                }
            }
            if (!hasAlpha && iconInfo.hbmMask) {
                BITMAP maskInfo = {};
                if (GetObject(iconInfo.hbmMask, sizeof(maskInfo), &maskInfo)) {
                    HDC maskDC = CreateCompatibleDC(screen);
                    HGDIOBJ oldMask = maskDC ? SelectObject(maskDC, iconInfo.hbmMask) : NULL;
                    for (int y = 0; y < ICON_SOURCE_SIZE; ++y) {
                        for (int x = 0; x < ICON_SOURCE_SIZE; ++x) {
                            const COLORREF mask = GetPixel(maskDC, x, y);
                            const size_t alpha = (static_cast<size_t>(y) * ICON_SOURCE_SIZE + x) * 4 + 3;
                            pixels[alpha] = mask == CLR_INVALID || mask == RGB(255, 255, 255) ? 0 : 255;
                        }
                    }
                    if (maskDC) {
                        SelectObject(maskDC, oldMask);
                        DeleteDC(maskDC);
                    }
                }
            }
            if (iconInfo.hbmColor) DeleteObject(iconInfo.hbmColor);
            if (iconInfo.hbmMask) DeleteObject(iconInfo.hbmMask);
        }
        SelectObject(dc, old);
    }
    if (dc) DeleteDC(dc);
    if (bitmap) DeleteObject(bitmap);
    ReleaseDC(NULL, screen);
    DestroyIcon(fileInfo.hIcon);
    return bitmap != NULL;
}

struct Cache {
    String baseDirectory;
    String cachePath;
    std::vector<CacheItem*> items;
    String error;

    Cache(const String& path, const String& executableDirectory) {
        baseDirectory = path;
        while (baseDirectory.size() > 3 &&
            (baseDirectory[baseDirectory.size() - 1] == L'\\' ||
             baseDirectory[baseDirectory.size() - 1] == L'/')) baseDirectory.erase(baseDirectory.size() - 1);
        if (baseDirectory.empty() || baseDirectory[baseDirectory.size() - 1] != L'\\')
            baseDirectory += L"\\";
        String folder = baseDirectory;
        while (!folder.empty() && folder[folder.size() - 1] == L'\\') folder.erase(folder.size() - 1);
        folder = FileName(folder);
        if (folder.size() == 2 && folder[1] == L':') folder.erase(1);
        if (folder.empty()) folder = L"root";
        String cacheDirectory = executableDirectory + L"\\cache";
        if (!CreateDirectoryW(cacheDirectory.c_str(), NULL) &&
            GetLastError() != ERROR_ALREADY_EXISTS) {
            error = L"Unable to create cache directory:\n" + cacheDirectory;
        }
        cachePath = cacheDirectory + L"\\" + folder + L".cache";
    }

    ~Cache() {
        for (size_t i = 0; i < items.size(); ++i) delete items[i];
    }

    String FullPath(const String& relative) const {
        return baseDirectory + relative;
    }

    bool Scan() {
        LoadPrevious(previousCache);
        if (!ScanDirectory(baseDirectory, L"", 0)) return false;
        if (!SaveCache()) error = L"Unable to write the cache file:\n" + cachePath;
        return true;
    }

private:
    bool LoadPrevious(std::map<String, CachedIcon>& previous) {
        FILE* file = _wfopen(cachePath.c_str(), L"rb");
        if (!file) return false;
        DWORD magic = 0, version = 0, rootChars = 0, count = 0;
        bool valid = fread(&magic, sizeof(magic), 1, file) == 1 &&
            fread(&version, sizeof(version), 1, file) == 1 &&
            fread(&rootChars, sizeof(rootChars), 1, file) == 1 &&
            magic == CACHE_MAGIC && version == CACHE_VERSION && rootChars <= 32767;
        String cachedRoot;
        if (valid) {
            cachedRoot.resize(rootChars);
            valid = (!rootChars || fread(&cachedRoot[0], sizeof(wchar_t), rootChars, file) == rootChars) &&
                EqualNoCase(cachedRoot, baseDirectory) &&
                fread(&count, sizeof(count), 1, file) == 1 && count <= 100000;
        }
        for (DWORD i = 0; valid && i < count; ++i) {
            DWORD chars = 0;
            CachedIcon record = {};
            valid = fread(&chars, sizeof(chars), 1, file) == 1 && chars <= 32767 &&
                fread(&record.attributes, sizeof(record.attributes), 1, file) == 1 &&
                fread(&record.writeTime, sizeof(record.writeTime), 1, file) == 1;
            if (!valid) break;
            String name(chars, L'\0');
            if (chars && fread(&name[0], sizeof(wchar_t), chars, file) != chars) {
                valid = false;
                break;
            }
            record.pixels.resize(ICON_SOURCE_SIZE * ICON_SOURCE_SIZE * 4);
            if (fread(&record.pixels[0], 1, record.pixels.size(), file) != record.pixels.size()) {
                valid = false;
                break;
            }
            previous[name] = record;
        }
        fclose(file);
        if (!valid) previous.clear();
        return valid;
    }

    bool ScanDirectory(const String& directory, const String& relative, int depth) {
        if (depth > MAX_SCAN_DEPTH) return true;
        WIN32_FIND_DATAW data = {};
        const String search = directory + L"*";
        HANDLE find = FindFirstFileW(search.c_str(), &data);
        if (find == INVALID_HANDLE_VALUE) return depth == 0 ? false : true;
        do {
            const String name = data.cFileName;
            if (name == L"." || name == L".." || name == L"desktop.ini" ||
                (data.dwFileAttributes & FILE_ATTRIBUTE_HIDDEN)) continue;
            const String itemRelative = relative.empty() ? name : relative + L"\\" + name;
            CacheItem* item = new CacheItem();
            item->relativePath = itemRelative;
            item->attributes = data.dwFileAttributes;
            item->creationTime = data.ftCreationTime;
            item->accessTime = data.ftLastAccessTime;
            item->writeTime = data.ftLastWriteTime;
            item->pixels.resize(ICON_SOURCE_SIZE * ICON_SOURCE_SIZE * 4);

            std::map<String, CachedIcon>::const_iterator old = previousCache.find(itemRelative);
            const bool reused = old != previousCache.end() &&
                old->second.attributes == item->attributes &&
                CompareFileTime(&old->second.writeTime, &item->writeTime) == 0;
            if (reused) {
                item->pixels = old->second.pixels;
            } else if (!ExtractIconPixels(FullPath(itemRelative), item->pixels)) {
                item->pixels.clear();
            }
            if (!item->pixels.empty()) item->bitmap = CreateBitmapFromPixels(item->pixels);
            items.push_back(item);

            if ((data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) &&
                !(data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
                ScanDirectory(directory + name + L"\\", itemRelative, depth + 1);
            }
        } while (FindNextFileW(find, &data));
        FindClose(find);
        return true;
    }

    bool SaveCache() {
        const String temporary = cachePath + L".tmp";
        FILE* file = _wfopen(temporary.c_str(), L"wb");
        if (!file) return false;
        const DWORD magic = CACHE_MAGIC, version = CACHE_VERSION;
        const DWORD count = static_cast<DWORD>(items.size());
        const DWORD rootChars = static_cast<DWORD>(baseDirectory.size());
        bool ok = fwrite(&magic, sizeof(magic), 1, file) == 1 &&
            fwrite(&version, sizeof(version), 1, file) == 1 &&
            fwrite(&rootChars, sizeof(rootChars), 1, file) == 1 &&
            (!rootChars || fwrite(baseDirectory.data(), sizeof(wchar_t), rootChars, file) == rootChars) &&
            fwrite(&count, sizeof(count), 1, file) == 1;
        for (size_t i = 0; ok && i < items.size(); ++i) {
            CacheItem* item = items[i];
            const DWORD chars = static_cast<DWORD>(item->relativePath.size());
            ok = fwrite(&chars, sizeof(chars), 1, file) == 1 &&
                fwrite(&item->attributes, sizeof(item->attributes), 1, file) == 1 &&
                fwrite(&item->writeTime, sizeof(item->writeTime), 1, file) == 1 &&
                (!chars || fwrite(item->relativePath.data(), sizeof(wchar_t), chars, file) == chars);
            if (ok) {
                std::vector<BYTE> blank(ICON_SOURCE_SIZE * ICON_SOURCE_SIZE * 4, 0);
                const std::vector<BYTE>& pixels = item->pixels.empty() ? blank : item->pixels;
                ok = fwrite(&pixels[0], 1, pixels.size(), file) == pixels.size();
            }
        }
        if (fclose(file) != 0) ok = false;
        if (!ok) {
            DeleteFileW(temporary.c_str());
            return false;
        }
        if (!MoveFileExW(temporary.c_str(), cachePath.c_str(),
            MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            DeleteFileW(temporary.c_str());
            return false;
        }
        SetFileAttributesW(cachePath.c_str(), FILE_ATTRIBUTE_HIDDEN);
        return true;
    }

    std::map<String, CachedIcon> previousCache;

};

struct MenuEntry {
    UINT id;
    String target;
    String text;
    HBITMAP bitmap;
};

class App {
public:
    App(Cache& cache, const Config& config) : cache_(cache), config_(config),
        window_(NULL), rootMenu_(NULL), font_(NULL), rootBitmap_(NULL), fontHeight_(0),
        nextId_(ID_FIRST_ITEM), hook_(NULL), registeredClass_(false) {}

    ~App() {
        if (hook_) UnhookWindowsHookEx(hook_);
        if (rootMenu_) DestroyMenu(rootMenu_);
        for (size_t i = 0; i < entries_.size(); ++i) delete entries_[i];
        if (rootBitmap_) DeleteObject(rootBitmap_);
        if (font_) DeleteObject(font_);
        if (window_) DestroyWindow(window_);
        if (registeredClass_) UnregisterClassW(WINDOW_CLASS, GetModuleHandleW(NULL));
    }

    bool Run() {
        if (!CreateWindowAndFont()) return false;
        rootMenu_ = CreatePopupMenu();
        if (!rootMenu_) return false;
        menus_.push_back(rootMenu_);

        AddEntry(rootMenu_, ID_OPEN_ROOT, cache_.baseDirectory, L"Open: " + RootLabel(),
            RootIcon());
        AddSeparator(rootMenu_);
        BuildMenu(rootMenu_, L"");
        if (config_.showOpenCurrentFolder) {
            AddSeparator(rootMenu_);
            AddEntry(rootMenu_, ID_OPEN_HERE, cache_.baseDirectory, L"Open here...", RootIcon());
        }

        POINT point = {};
        GetCursorPos(&point);
        HMONITOR monitor = MonitorFromPoint(point, MONITOR_DEFAULTTONEAREST);
        MONITORINFO monitorInfo = {};
        monitorInfo.cbSize = sizeof(monitorInfo);
        if (GetMonitorInfoW(monitor, &monitorInfo)) {
            point.x += config_.offsetX;
            point.y += config_.offsetY;
            point.x = std::max(monitorInfo.rcWork.left, std::min(point.x, monitorInfo.rcWork.right - 1));
            point.y = std::max(monitorInfo.rcWork.top, std::min(point.y, monitorInfo.rcWork.bottom - 1));
        } else {
            point.x += config_.offsetX;
            point.y += config_.offsetY;
        }

        hook_ = SetWindowsHookExW(WH_MSGFILTER, MenuMessageFilter, NULL, GetCurrentThreadId());
        if (!hook_)
            MessageBoxW(window_, L"Middle-click support could not be enabled for this menu.",
                L"Stacky", MB_OK | MB_ICONWARNING);
        SetForegroundWindow(window_);
        const UINT menuAlignment = config_.showAtMousePosition ? TPM_TOPALIGN : TPM_BOTTOMALIGN;
        const UINT command = TrackPopupMenuEx(rootMenu_,
            TPM_LEFTALIGN | menuAlignment | TPM_RETURNCMD | TPM_RIGHTBUTTON,
            point.x, point.y, window_, NULL);
        if (hook_) {
            UnhookWindowsHookEx(hook_);
            hook_ = NULL;
        }
        if (command) OpenCommand(command);
        return true;
    }

    static LRESULT CALLBACK MenuMessageFilter(int code, WPARAM wParam, LPARAM lParam) {
        if (code == MSGF_MENU && currentApp_) {
            MSG* message = reinterpret_cast<MSG*>(lParam);
            if (message && message->message == WM_MBUTTONUP) {
                POINT point = {};
                GetCursorPos(&point);
                if (currentApp_->OpenAtPoint(point)) {
                    EndMenu();
                    return 1;
                }
            }
        }
        return CallNextHookEx(currentApp_ ? currentApp_->hook_ : NULL, code, wParam, lParam);
    }

private:
    Cache& cache_;
    const Config& config_;
    HWND window_;
    HMENU rootMenu_;
    HFONT font_;
    HBITMAP rootBitmap_;
    int fontHeight_;
    UINT nextId_;
    HHOOK hook_;
    bool registeredClass_;
    std::vector<MenuEntry*> entries_;
    std::vector<HMENU> menus_;
    static App* currentApp_;

    bool CreateWindowAndFont() {
        WNDCLASSEXW wc = {};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = WindowProc;
        wc.hInstance = GetModuleHandleW(NULL);
        wc.lpszClassName = WINDOW_CLASS;
        wc.hCursor = LoadCursor(NULL, IDC_ARROW);
        if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return false;
        registeredClass_ = true;
        window_ = CreateWindowExW(WS_EX_TOOLWINDOW, WINDOW_CLASS, L"Stacky",
            WS_POPUP, 0, 0, 0, 0, NULL, NULL, wc.hInstance, this);
        if (!window_) return false;

        HDC dc = GetDC(window_);
        String selected = config_.fontNames.empty() ? L"Segoe UI" : config_.fontNames[0];
        for (size_t i = 0; i < config_.fontNames.size(); ++i) {
            LOGFONTW query = {};
            query.lfCharSet = DEFAULT_CHARSET;
            wcsncpy(query.lfFaceName, config_.fontNames[i].c_str(), LF_FACESIZE - 1);
            bool found = false;
            EnumFontFamiliesExW(dc, &query, FontFound, reinterpret_cast<LPARAM>(&found), 0);
            if (found) {
                selected = config_.fontNames[i];
                break;
            }
        }
        const int dpi = GetDeviceCaps(dc, LOGPIXELSY);
        fontHeight_ = -MulDiv(config_.fontSize, dpi ? dpi : 96, 72);
        font_ = CreateFontW(fontHeight_, 0, 0, 0, config_.fontWeight,
            config_.fontItalic, config_.fontUnderline, config_.fontStrike,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
            CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, selected.c_str());
        ReleaseDC(window_, dc);
        if (!font_) font_ = static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
        currentApp_ = this;
        return true;
    }

    static int CALLBACK FontFound(const LOGFONTW*, const TEXTMETRICW*, DWORD, LPARAM parameter) {
        *reinterpret_cast<bool*>(parameter) = true;
        return 0;
    }

    String RootLabel() const {
        String path = cache_.baseDirectory;
        while (path.size() > 3 && path[path.size() - 1] == L'\\') path.erase(path.size() - 1);
        return path;
    }

    HBITMAP RootIcon() {
        if (rootBitmap_) return rootBitmap_;
        std::vector<BYTE> pixels;
        if (!ExtractIconPixels(cache_.baseDirectory, pixels)) return NULL;
        rootBitmap_ = CreateBitmapFromPixels(pixels);
        return rootBitmap_;
    }

    bool MatchesAny(const String& candidate, const StringList& patterns) const {
        for (size_t i = 0; i < patterns.size(); ++i) {
            String pattern = Trim(patterns[i]);
            if (pattern.size() >= 2 &&
                ((pattern[0] == L'\'' && pattern[pattern.size() - 1] == L'\'') ||
                 (pattern[0] == L'"' && pattern[pattern.size() - 1] == L'"'))) {
                pattern = pattern.substr(1, pattern.size() - 2);
            }
            if (EqualNoCase(candidate, pattern)) return true;
        }
        return false;
    }

    bool IsFiltered(const CacheItem& item) const {
        const bool directory = (item.attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        const String name = FileName(item.relativePath);
        if (directory) {
            return config_.onlyFiles || MatchesAny(name, config_.blockFolders);
        }
        if (config_.onlyFolders || MatchesAny(name, config_.blockFiles)) return true;
        const String ext = Extension(name);
        if (MatchesAny(ext.size() ? ext.substr(1) : ext, config_.blockExt)) return true;
        if (!config_.showOnly.empty())
            return !MatchesAny(ext.size() ? ext.substr(1) : ext, config_.showOnly);
        return MatchesAny(ext.size() ? ext.substr(1) : ext, config_.hideExt);
    }

    std::vector<CacheItem*> Children(const String& parent) const {
        std::vector<CacheItem*> result;
        const String prefix = parent.empty() ? L"" : parent + L"\\";
        for (size_t i = 0; i < cache_.items.size(); ++i) {
            CacheItem* item = cache_.items[i];
            if (!StartsWithNoCase(item->relativePath, prefix)) continue;
            const String relative = item->relativePath.substr(prefix.size());
            if (relative.find(L'\\') != String::npos || IsFiltered(*item)) continue;
            result.push_back(item);
        }
        std::sort(result.begin(), result.end(), [this](CacheItem* left, CacheItem* right) {
            const bool leftFolder = (left->attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
            const bool rightFolder = (right->attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
            if (config_.sortFoldersFirst && leftFolder != rightFolder) return leftFolder;
            const String leftName = FileName(left->relativePath);
            const String rightName = FileName(right->relativePath);
            if (config_.sortValue == 0) {
                const int order = CompareFileTime(&left->creationTime, &right->creationTime);
                if (order) return order < 0;
            } else if (config_.sortValue == 1) {
                const int order = CompareFileTime(&left->accessTime, &right->accessTime);
                if (order) return order < 0;
            } else if (config_.sortValue == 4 || config_.sortValue == 5) {
                const String leftExt = Extension(leftName), rightExt = Extension(rightName);
                const int order = config_.sortValue == 4 ?
                    _wcsicmp(leftExt.c_str(), rightExt.c_str()) : wcscmp(leftExt.c_str(), rightExt.c_str());
                if (order) return order < 0;
            }
            const int order = (config_.sortValue == 3 || config_.sortValue == 5) ?
                wcscmp(leftName.c_str(), rightName.c_str()) : _wcsicmp(leftName.c_str(), rightName.c_str());
            if (order) return order < 0;
            return wcscmp(leftName.c_str(), rightName.c_str()) < 0;
        });
        return result;
    }

    bool HasVisibleChildren(const String& parent) const {
        return !Children(parent).empty();
    }

    bool IsBreakMatch(const CacheItem& item, const StringList& values) const {
        const String name = FileName(item.relativePath);
        return MatchesAny(name, values) || MatchesAny(item.relativePath, values);
    }

    void AddSeparator(HMENU menu) {
        const int count = GetMenuItemCount(menu);
        if (count > 0) {
            MENUITEMINFOW last = {};
            last.cbSize = sizeof(last);
            last.fMask = MIIM_FTYPE;
            if (GetMenuItemInfoW(menu, count - 1, TRUE, &last) && (last.fType & MFT_SEPARATOR)) return;
        }
        MENUITEMINFOW info = {};
        info.cbSize = sizeof(info);
        info.fMask = MIIM_FTYPE | MIIM_DATA;
        info.fType = MFT_OWNERDRAW;
        info.dwItemData = 0;
        InsertMenuItemW(menu, static_cast<UINT>(-1), TRUE, &info);
    }

    MenuEntry* AddEntry(HMENU menu, UINT id, const String& target, const String& text,
        HBITMAP bitmap) {
        MenuEntry* entry = new MenuEntry();
        entry->id = id;
        entry->target = target;
        entry->text = text;
        entry->bitmap = bitmap;
        entries_.push_back(entry);

        MENUITEMINFOW info = {};
        info.cbSize = sizeof(info);
        info.fMask = MIIM_FTYPE | MIIM_DATA | MIIM_STRING | MIIM_ID;
        info.fType = MFT_OWNERDRAW;
        info.dwItemData = reinterpret_cast<ULONG_PTR>(entry);
        info.dwTypeData = const_cast<LPWSTR>(entry->text.c_str());
        info.wID = id;
        InsertMenuItemW(menu, static_cast<UINT>(-1), TRUE, &info);
        return entry;
    }

    void BuildMenu(HMENU menu, const String& parent) {
        const std::vector<CacheItem*> children = Children(parent);
        for (size_t i = 0; i < children.size(); ++i) {
            CacheItem* item = children[i];
            const String name = FileName(item->relativePath);
            if (IsBreakMatch(*item, config_.breakBefore)) AddSeparator(menu);

            const bool folder = (item->attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
            const bool hasChildren = folder && HasVisibleChildren(item->relativePath);
            String text = folder ? StripSubmenuSuffix(name) : StripExtension(name, config_.hideExt);
            const String target = cache_.FullPath(item->relativePath);
            if (hasChildren) {
                HMENU submenu = CreatePopupMenu();
                if (submenu) {
                    menus_.push_back(submenu);
                    AddEntry(menu, 0, target, text, item->bitmap);
                    const int index = GetMenuItemCount(menu) - 1;
                    MENUITEMINFOW info = {};
                    info.cbSize = sizeof(info);
                    info.fMask = MIIM_SUBMENU;
                    info.hSubMenu = submenu;
                    SetMenuItemInfoW(menu, index, TRUE, &info);
                    BuildMenu(submenu, item->relativePath);
                }
            } else {
                AddEntry(menu, nextId_++, target, text, item->bitmap);
            }

            if (IsBreakMatch(*item, config_.breakAfter)) AddSeparator(menu);
        }
    }

    void OpenCommand(UINT command) {
        if (command == ID_OPEN_ROOT || command == ID_OPEN_HERE) {
            ShellExecuteW(NULL, L"open", cache_.baseDirectory.c_str(), NULL, NULL, SW_SHOWNORMAL);
            return;
        }
        for (size_t i = 0; i < entries_.size(); ++i) {
            if (entries_[i]->id == command) {
                ShellExecuteW(NULL, L"open", entries_[i]->target.c_str(), NULL, NULL, SW_SHOWNORMAL);
                return;
            }
        }
    }

    bool OpenAtPoint(POINT point) {
        for (size_t m = 0; m < menus_.size(); ++m) {
            const int count = GetMenuItemCount(menus_[m]);
            for (int i = 0; i < count; ++i) {
                RECT rect = {};
                if (!GetMenuItemRect(window_, menus_[m], i, &rect) ||
                    !PtInRect(&rect, point)) continue;
                MENUITEMINFOW info = {};
                info.cbSize = sizeof(info);
                info.fMask = MIIM_DATA | MIIM_ID | MIIM_FTYPE;
                if (!GetMenuItemInfoW(menus_[m], i, TRUE, &info) ||
                    (info.fType & MFT_SEPARATOR) || !info.dwItemData) return false;
                MenuEntry* entry = reinterpret_cast<MenuEntry*>(info.dwItemData);
                if (entry->id == ID_OPEN_ROOT || entry->id == ID_OPEN_HERE)
                    OpenCommand(entry->id);
                else
                    ShellExecuteW(NULL, L"open", entry->target.c_str(), NULL, NULL, SW_SHOWNORMAL);
                return true;
            }
        }
        return false;
    }

    COLORREF Background() const {
        if (config_.hasMenuBGColor) return config_.menuBGColor;
        return config_.darkMode ? RGB(35, 31, 32) : GetSysColor(COLOR_MENU);
    }

    COLORREF Foreground() const {
        if (config_.hasMenuTextColor) return config_.menuTextColor;
        return config_.darkMode ? RGB(255, 247, 225) : GetSysColor(COLOR_MENUTEXT);
    }

    COLORREF SelectedBackground() const {
        if (config_.hasSelectedBGColor) return config_.selectedBGColor;
        return config_.darkMode ? RGB(88, 48, 104) : GetSysColor(COLOR_HIGHLIGHT);
    }

    COLORREF SelectedForeground() const {
        if (config_.hasSelectedTextColor) return config_.selectedTextColor;
        return config_.darkMode ? RGB(251, 254, 130) : GetSysColor(COLOR_HIGHLIGHTTEXT);
    }

    void MeasureItem(MEASUREITEMSTRUCT* measure) {
        if (measure->CtlType != ODT_MENU) return;
        if (!measure->itemData) {
            measure->itemHeight = 7;
            measure->itemWidth = 24;
            return;
        }
        MenuEntry* entry = reinterpret_cast<MenuEntry*>(measure->itemData);
        HDC dc = GetDC(window_);
        HGDIOBJ old = SelectObject(dc, font_);
        SIZE extent = {};
        GetTextExtentPoint32W(dc, entry->text.c_str(), static_cast<int>(entry->text.size()), &extent);
        SelectObject(dc, old);
        ReleaseDC(window_, dc);

        const int workWidth = [&]() {
            POINT cursor = {};
            GetCursorPos(&cursor);
            MONITORINFO monitor = {};
            monitor.cbSize = sizeof(monitor);
            if (GetMonitorInfoW(MonitorFromPoint(cursor, MONITOR_DEFAULTTONEAREST), &monitor))
                return static_cast<int>(monitor.rcWork.right - monitor.rcWork.left);
            return static_cast<int>(GetSystemMetrics(SM_CXSCREEN));
        }();
        const int maxText = std::max(32, workWidth * 70 / 100 - config_.iconSize - 24);
        const int configuredWidth = config_.menuTextMargin < 0 ? 0 : config_.menuTextMargin;
        const int textWidth = std::min(maxText, std::max(static_cast<int>(extent.cx), configuredWidth));
        TEXTMETRICW metrics = {};
        dc = GetDC(window_);
        old = SelectObject(dc, font_);
        GetTextMetricsW(dc, &metrics);
        SelectObject(dc, old);
        ReleaseDC(window_, dc);
        measure->itemHeight = static_cast<UINT>(std::max(config_.iconSize + 8, static_cast<int>(metrics.tmHeight) + 8));
        measure->itemWidth = static_cast<UINT>(config_.iconSize + textWidth + 24);
    }

    void DrawItem(DRAWITEMSTRUCT* draw) {
        if (draw->CtlType != ODT_MENU) return;
        const bool selected = (draw->itemState & ODS_SELECTED) != 0;
        const bool disabled = (draw->itemState & (ODS_DISABLED | ODS_GRAYED)) != 0;
        const COLORREF background = selected ? SelectedBackground() : Background();
        HBRUSH brush = CreateSolidBrush(background);
        FillRect(draw->hDC, &draw->rcItem, brush);
        DeleteObject(brush);

        if (!draw->itemData) {
            HPEN pen = CreatePen(PS_SOLID, 1, config_.darkMode ? RGB(88, 82, 83) : GetSysColor(COLOR_3DSHADOW));
            HGDIOBJ oldPen = SelectObject(draw->hDC, pen);
            const int y = (draw->rcItem.top + draw->rcItem.bottom) / 2;
            MoveToEx(draw->hDC, draw->rcItem.left + 8, y, NULL);
            LineTo(draw->hDC, draw->rcItem.right - 8, y);
            SelectObject(draw->hDC, oldPen);
            DeleteObject(pen);
            return;
        }

        MenuEntry* entry = reinterpret_cast<MenuEntry*>(draw->itemData);
        const int iconX = draw->rcItem.left + 4;
        const int iconY = draw->rcItem.top + (draw->rcItem.bottom - draw->rcItem.top - config_.iconSize) / 2;
        if (entry->bitmap) {
            HDC memory = CreateCompatibleDC(draw->hDC);
            HGDIOBJ oldBitmap = SelectObject(memory, entry->bitmap);
            BLENDFUNCTION blend = { AC_SRC_OVER, 0, static_cast<BYTE>(disabled ? 150 : 255), AC_SRC_ALPHA };
            AlphaBlend(draw->hDC, iconX, iconY, config_.iconSize, config_.iconSize,
                memory, 0, 0, ICON_SOURCE_SIZE, ICON_SOURCE_SIZE, blend);
            SelectObject(memory, oldBitmap);
            DeleteDC(memory);
        }

        RECT text = draw->rcItem;
        text.left += config_.iconSize + 12;
        SetBkMode(draw->hDC, TRANSPARENT);
        SetTextColor(draw->hDC, disabled ? GetSysColor(COLOR_GRAYTEXT) :
            (selected ? SelectedForeground() : Foreground()));
        HGDIOBJ oldFont = SelectObject(draw->hDC, font_);
        DrawTextW(draw->hDC, entry->text.c_str(), -1, &text,
            DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
        SelectObject(draw->hDC, oldFont);
    }

    static LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
        App* app = reinterpret_cast<App*>(GetWindowLongPtrW(window, GWLP_USERDATA));
        if (message == WM_NCCREATE) {
            CREATESTRUCTW* create = reinterpret_cast<CREATESTRUCTW*>(lParam);
            app = reinterpret_cast<App*>(create->lpCreateParams);
            SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(app));
        }
        if (app && message == WM_MEASUREITEM) {
            app->MeasureItem(reinterpret_cast<MEASUREITEMSTRUCT*>(lParam));
            return TRUE;
        }
        if (app && message == WM_DRAWITEM) {
            app->DrawItem(reinterpret_cast<DRAWITEMSTRUCT*>(lParam));
            return TRUE;
        }
        return DefWindowProcW(window, message, wParam, lParam);
    }
};

App* App::currentApp_ = NULL;

static bool ParseArguments(String& stackPath, String& configPath, String& error) {
    int count = 0;
    LPWSTR* args = CommandLineToArgvW(GetCommandLineW(), &count);
    if (!args) {
        error = L"Unable to parse the command line.";
        return false;
    }
    bool havePath = false;
    bool ok = true;
    for (int i = 1; i < count; ++i) {
        const String arg = args[i];
        if (EqualNoCase(arg, L"-config")) {
            if (i + 1 >= count || !configPath.empty() || args[i + 1][0] == L'\0') {
                error = L"Use -config followed by one INI filename.";
                ok = false;
                break;
            }
            configPath = args[++i];
        } else if (!havePath && !arg.empty() && arg[0] != L'-') {
            stackPath = arg;
            havePath = true;
        } else {
            error = L"Unknown or misplaced command-line argument:\n" + arg;
            ok = false;
            break;
        }
    }
    LocalFree(args);
    if (ok && !havePath) {
        error = L"Pass the stack folder path first, then optional -config <filename.ini>.";
        return false;
    }
    if (ok) {
        wchar_t fullPath[MAX_PATH] = {};
        const DWORD fullPathLength = GetFullPathNameW(stackPath.c_str(), MAX_PATH, fullPath, NULL);
        if (!fullPathLength || fullPathLength >= MAX_PATH) {
            error = L"Unable to resolve stack folder path:\n" + stackPath;
            return false;
        }
        stackPath = fullPath;
        const DWORD attributes = GetFileAttributesW(stackPath.c_str());
        if (attributes == INVALID_FILE_ATTRIBUTES || !(attributes & FILE_ATTRIBUTE_DIRECTORY)) {
            error = L"Stack folder does not exist or is not a directory:\n" + stackPath;
            return false;
        }
    }
    return ok;
}

static String ExecutableDirectory() {
    wchar_t path[MAX_PATH] = {};
    GetModuleFileNameW(NULL, path, MAX_PATH);
    const wchar_t* slash = wcsrchr(path, L'\\');
    if (slash) path[slash - path] = L'\0';
    return path;
}

int WINAPI wWinMain(HINSTANCE, HINSTANCE, LPWSTR, int) {
    HRESULT comResult = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    String stackPath, configPath, error;
    if (!ParseArguments(stackPath, configPath, error)) {
        MessageBoxW(NULL, error.c_str(), L"Stacky", MB_OK | MB_ICONERROR);
        if (SUCCEEDED(comResult)) CoUninitialize();
        return 1;
    }

    Config config;
    if (!configPath.empty()) {
        if (PathIsRelativeW(configPath.c_str()))
            configPath = ExecutableDirectory() + L"\\" + configPath;
        if (!config.Read(configPath, error)) {
            MessageBoxW(NULL, error.c_str(), L"Stacky configuration error", MB_OK | MB_ICONERROR);
            if (SUCCEEDED(comResult)) CoUninitialize();
            return 1;
        }
    }

    Cache cache(stackPath, ExecutableDirectory());
    if (!cache.Scan()) {
        MessageBoxW(NULL, (L"Unable to read stack folder:\n" + stackPath).c_str(),
            L"Stacky", MB_OK | MB_ICONERROR);
        if (SUCCEEDED(comResult)) CoUninitialize();
        return 1;
    }
    if (!cache.error.empty())
        MessageBoxW(NULL, cache.error.c_str(), L"Stacky cache warning", MB_OK | MB_ICONWARNING);

    App app(cache, config);
    const bool success = app.Run();
    if (!success)
        MessageBoxW(NULL, L"Unable to initialize Stacky's menu.",
            L"Stacky", MB_OK | MB_ICONERROR);
    if (SUCCEEDED(comResult)) CoUninitialize();
    return success ? 0 : 1;
}
