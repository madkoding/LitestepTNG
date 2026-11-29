// See WallpaperPalette.h.
#include "WallpaperPalette.h"
#include "PaletteLogic.h"
#include "settingsmanager.h"

#include <windows.h>
#include <wincodec.h>
#include <strsafe.h>
#include <vector>


namespace {
    const wchar_t kRegKey[] = L"Software\\LiteStepTNG\\Palette";
    const wchar_t kRegWallpaper[] = L"Wallpaper"; // the key (see CurrentKey) of the cached palette
    const wchar_t kRegColours[] = L"Colours";     // seven RRGGBB values and 0/1, ';' between them
    const UINT kSide = 64;                        // the picture is reduced to kSide x kSide

    std::wstring gLoadedKey; // the wallpaper the variables were made from

    // CLSID_WICImagingFactory1 and GUID_WICPixelFormat32bppBGRA. Written out: this
    // project does not link the library that holds them, and they never change.
    const GUID kWicFactory =
        { 0xcacaf262, 0x9370, 0x4615, { 0xa1, 0x3b, 0x9f, 0x55, 0x39, 0xda, 0x4c, 0x0a } };
    const GUID kBgra32 =
        { 0x6fddc324, 0x4e03, 0x4bfe, { 0xb1, 0x85, 0x3d, 0x77, 0x76, 0x8d, 0xc9, 0x0f } };

    // What identifies the wallpaper as it is now: "<path>|<size>|<last write>", or
    // "colour|<RRGGBB>" when the desktop is a plain colour. A slideshow or Spotlight keeps
    // the path and rewrites the file, hence size and time.
    std::wstring CurrentKey(std::wstring* path) {
        wchar_t wzPath[MAX_PATH] = { 0 };
        SystemParametersInfoW(SPI_GETDESKWALLPAPER, _countof(wzPath), wzPath, 0);
        WIN32_FILE_ATTRIBUTE_DATA data = { 0 };
        if (wzPath[0] && GetFileAttributesExW(wzPath, GetFileExInfoStandard, &data)) {
            if (path) {
                *path = wzPath;
            }
            wchar_t wzKey[MAX_PATH + 80];
            StringCchPrintfW(wzKey, _countof(wzKey), L"%s|%lu%lu|%lu%lu", wzPath,
                data.nFileSizeHigh, data.nFileSizeLow,
                data.ftLastWriteTime.dwHighDateTime, data.ftLastWriteTime.dwLowDateTime);
            return wzKey;
        }
        if (path) {
            path->clear();
        }
        COLORREF colour = GetSysColor(COLOR_DESKTOP);
        wchar_t wzKey[32];
        StringCchPrintfW(wzKey, _countof(wzKey), L"colour|%02X%02X%02X",
            GetRValue(colour), GetGValue(colour), GetBValue(colour));
        return wzKey;
    }

    // The picture reduced to kSide x kSide pixels. Empty when it cannot be read.
    std::vector<PaletteLogic::Rgb> ReadPixels(const std::wstring& path) {
        std::vector<PaletteLogic::Rgb> pixels;
        // This runs before litestep initialises COM on its main thread, and again on
        // every recycle after it: both are fine, each success is paired below.
        HRESULT hrInit = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

        IWICImagingFactory* factory = nullptr;
        IWICBitmapDecoder* decoder = nullptr;
        IWICBitmapFrameDecode* frame = nullptr;
        IWICBitmapScaler* scaler = nullptr;
        IWICFormatConverter* converter = nullptr;

        HRESULT hr = CoCreateInstance(kWicFactory, nullptr, CLSCTX_INPROC_SERVER,
            IID_PPV_ARGS(&factory));
        if (SUCCEEDED(hr)) {
            hr = factory->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ,
                WICDecodeMetadataCacheOnDemand, &decoder);
        }
        if (SUCCEEDED(hr)) hr = decoder->GetFrame(0, &frame);
        if (SUCCEEDED(hr)) hr = factory->CreateBitmapScaler(&scaler);
        if (SUCCEEDED(hr)) hr = scaler->Initialize(frame, kSide, kSide, WICBitmapInterpolationModeFant);
        if (SUCCEEDED(hr)) hr = factory->CreateFormatConverter(&converter);
        if (SUCCEEDED(hr)) {
            hr = converter->Initialize(scaler, kBgra32,
                WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom);
        }
        if (SUCCEEDED(hr)) {
            std::vector<BYTE> bgra(kSide * kSide * 4);
            hr = converter->CopyPixels(nullptr, kSide * 4, UINT(bgra.size()), bgra.data());
            if (SUCCEEDED(hr)) {
                pixels.reserve(kSide * kSide);
                for (size_t i = 0; i < bgra.size(); i += 4) {
                    PaletteLogic::Rgb px = { bgra[i + 2], bgra[i + 1], bgra[i] };
                    pixels.push_back(px);
                }
            }
        }

        if (converter) converter->Release();
        if (scaler) scaler->Release();
        if (frame) frame->Release();
        if (decoder) decoder->Release();
        if (factory) factory->Release();
        if (SUCCEEDED(hrInit)) {
            CoUninitialize();
        }
        return pixels;
    }

    std::wstring Hex(PaletteLogic::Rgb c) {
        return PaletteLogic::ToRc(c).substr(3); // without "#FF"
    }

    bool ParseHex(const std::wstring& text, PaletteLogic::Rgb* out) {
        if (text.size() != 6) {
            return false;
        }
        wchar_t* end = nullptr;
        unsigned long value = wcstoul(text.c_str(), &end, 16);
        if (*end != L'\0') {
            return false;
        }
        out->r = uint8_t(value >> 16);
        out->g = uint8_t(value >> 8);
        out->b = uint8_t(value);
        return true;
    }

    std::wstring Serialise(const PaletteLogic::Palette& p) {
        return Hex(p.accent) + L";" + Hex(p.accentLight) + L";" + Hex(p.accentDark) + L";" +
            Hex(p.dark) + L";" + Hex(p.light) + L";" + Hex(p.onAccent) + L";" + Hex(p.average) +
            L";" + (p.isDark ? L"1" : L"0");
    }

    bool Deserialise(const std::wstring& text, PaletteLogic::Palette* p) {
        std::vector<std::wstring> parts;
        size_t start = 0;
        for (;;) {
            size_t end = text.find(L';', start);
            parts.push_back(text.substr(start, end == std::wstring::npos ? end : end - start));
            if (end == std::wstring::npos) {
                break;
            }
            start = end + 1;
        }
        if (parts.size() != 8 || (parts[7] != L"0" && parts[7] != L"1")) {
            return false;
        }
        p->isDark = parts[7] == L"1";
        return ParseHex(parts[0], &p->accent) && ParseHex(parts[1], &p->accentLight) &&
            ParseHex(parts[2], &p->accentDark) && ParseHex(parts[3], &p->dark) &&
            ParseHex(parts[4], &p->light) && ParseHex(parts[5], &p->onAccent) &&
            ParseHex(parts[6], &p->average);
    }

    std::wstring ReadReg(HKEY key, const wchar_t* name) {
        wchar_t buffer[MAX_PATH + 128];
        DWORD size = sizeof(buffer);
        if (RegGetValueW(key, nullptr, name, RRF_RT_REG_SZ, nullptr, buffer, &size) == ERROR_SUCCESS) {
            return buffer;
        }
        return std::wstring();
    }

    bool ReadCache(const std::wstring& wallpaperKey, PaletteLogic::Palette* palette) {
        HKEY key = nullptr;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, kRegKey, 0, KEY_READ, &key) != ERROR_SUCCESS) {
            return false;
        }
        bool ok = ReadReg(key, kRegWallpaper) == wallpaperKey &&
            Deserialise(ReadReg(key, kRegColours), palette);
        RegCloseKey(key);
        return ok;
    }

    void WriteCache(const std::wstring& wallpaperKey, const PaletteLogic::Palette& palette) {
        HKEY key = nullptr;
        if (RegCreateKeyExW(HKEY_CURRENT_USER, kRegKey, 0, nullptr, 0, KEY_WRITE, nullptr, &key,
                nullptr) != ERROR_SUCCESS) {
            return;
        }
        std::wstring colours = Serialise(palette);
        RegSetValueExW(key, kRegWallpaper, 0, REG_SZ, reinterpret_cast<const BYTE*>(wallpaperKey.c_str()),
            DWORD((wallpaperKey.size() + 1) * sizeof(wchar_t)));
        RegSetValueExW(key, kRegColours, 0, REG_SZ, reinterpret_cast<const BYTE*>(colours.c_str()),
            DWORD((colours.size() + 1) * sizeof(wchar_t)));
        RegCloseKey(key);
    }
}

namespace WallpaperPalette {
    void SetVariables(SettingsManager* pSM) {
        std::wstring path;
        std::wstring wallpaperKey = CurrentKey(&path);

        PaletteLogic::Palette palette;
        if (!ReadCache(wallpaperKey, &palette)) {
            std::vector<PaletteLogic::Rgb> pixels;
            if (!path.empty()) {
                pixels = ReadPixels(path);
            }
            if (pixels.empty()) {
                // No picture, or one Windows' codecs cannot read: the desktop colour.
                COLORREF colour = GetSysColor(COLOR_DESKTOP);
                PaletteLogic::Rgb px = { GetRValue(colour), GetGValue(colour), GetBValue(colour) };
                pixels.push_back(px);
            }
            palette = PaletteLogic::Compute(pixels);
            WriteCache(wallpaperKey, palette);
        }
        gLoadedKey = wallpaperKey;

        pSM->SetVariable(L"WallpaperAccent", PaletteLogic::ToRc(palette.accent).c_str());
        pSM->SetVariable(L"WallpaperAccentLight", PaletteLogic::ToRc(palette.accentLight).c_str());
        pSM->SetVariable(L"WallpaperAccentDark", PaletteLogic::ToRc(palette.accentDark).c_str());
        pSM->SetVariable(L"WallpaperDark", PaletteLogic::ToRc(palette.dark).c_str());
        pSM->SetVariable(L"WallpaperLight", PaletteLogic::ToRc(palette.light).c_str());
        pSM->SetVariable(L"WallpaperOnAccent", PaletteLogic::ToRc(palette.onAccent).c_str());
        pSM->SetVariable(L"WallpaperAverage", PaletteLogic::ToRc(palette.average).c_str());
        pSM->SetVariable(L"WallpaperIsDark", palette.isDark ? L"true" : L"false");
    }

    bool IsStale() {
        return !gLoadedKey.empty() && CurrentKey(nullptr) != gLoadedKey;
    }
}
