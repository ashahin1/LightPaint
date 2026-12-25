#include "tools.hpp"

namespace ColorConv {
    ColorHsva BgraToHsva(uint32_t bgra) {
        float r = Pixel::R(bgra) / 255.0f;
        float g = Pixel::G(bgra) / 255.0f;
        float b = Pixel::B(bgra) / 255.0f;
        float a = Pixel::A(bgra) / 255.0f;

        float mx = std::max({ r, g, b });
        float mn = std::min({ r, g, b });
        float d = mx - mn;

        ColorHsva out;
        out.v = mx;
        out.s = (mx > 1e-6f) ? (d / mx) : 0.0f;
        out.a = a;

        if (d <= 1e-6f) {
            out.h = 0.0f;
        } else if (mx == r) {
            out.h = 60.0f * std::fmod(((g - b) / d) + 6.0f, 6.0f);
        } else if (mx == g) {
            out.h = 60.0f * (((b - r) / d) + 2.0f);
        } else {
            out.h = 60.0f * (((r - g) / d) + 4.0f);
        }
        return out;
    }

    uint32_t HsvaToBgra(const ColorHsva& hsva) {
        float h = std::fmod(std::fmod(hsva.h, 360.0f) + 360.0f, 360.0f);
        float s = std::clamp(hsva.s, 0.0f, 1.0f);
        float v = std::clamp(hsva.v, 0.0f, 1.0f);
        float a = std::clamp(hsva.a, 0.0f, 1.0f);

        float c = v * s;
        float x = c * (1.0f - std::fabs(std::fmod(h / 60.0f, 2.0f) - 1.0f));
        float m = v - c;
        float r = 0, g = 0, b = 0;

        if (h < 60.0f)      { r = c; g = x; b = 0; }
        else if (h < 120.0f){ r = x; g = c; b = 0; }
        else if (h < 180.0f){ r = 0; g = c; b = x; }
        else if (h < 240.0f){ r = 0; g = x; b = c; }
        else if (h < 300.0f){ r = x; g = 0; b = c; }
        else                { r = c; g = 0; b = x; }

        return Pixel::MakeBgra(
            static_cast<uint8_t>(std::clamp((r + m) * 255.0f + 0.5f, 0.0f, 255.0f)),
            static_cast<uint8_t>(std::clamp((g + m) * 255.0f + 0.5f, 0.0f, 255.0f)),
            static_cast<uint8_t>(std::clamp((b + m) * 255.0f + 0.5f, 0.0f, 255.0f)),
            static_cast<uint8_t>(std::clamp(a * 255.0f + 0.5f, 0.0f, 255.0f)));
    }

    std::wstring BgraToHex(uint32_t bgra, bool includeAlpha) {
        wchar_t buf[16] = {};
        if (includeAlpha) {
            wsprintfW(buf, L"#%02X%02X%02X%02X", Pixel::R(bgra), Pixel::G(bgra), Pixel::B(bgra), Pixel::A(bgra));
        } else {
            wsprintfW(buf, L"#%02X%02X%02X", Pixel::R(bgra), Pixel::G(bgra), Pixel::B(bgra));
        }
        return buf;
    }

    bool HexToBgra(const std::wstring& hex, uint32_t& outBgra) {
        std::wstring s;
        for (wchar_t ch : hex) {
            if (ch == L'#' || ch == L' ' || ch == L'\t') continue;
            if ((ch >= L'0' && ch <= L'9') || (ch >= L'a' && ch <= L'f') || (ch >= L'A' && ch <= L'F')) {
                s.push_back(ch);
            } else {
                return false;
            }
        }
        if (s.size() == 6) s += L"FF";
        if (s.size() != 8) return false;
        unsigned int r = 0, g = 0, b = 0, a = 255;
        if (swscanf_s(s.c_str(), L"%02x%02x%02x%02x", &r, &g, &b, &a) != 4) return false;
        outBgra = Pixel::MakeBgra(static_cast<uint8_t>(r), static_cast<uint8_t>(g), static_cast<uint8_t>(b), static_cast<uint8_t>(a));
        return true;
    }
}

void ToolState::AddRecentColor(uint32_t bgra) {
    const auto& def = GetDefaultPalette();
    for (uint32_t c : def) {
        if (c == bgra) return;
    }
    recentColors.erase(std::remove(recentColors.begin(), recentColors.end(), bgra), recentColors.end());
    recentColors.insert(recentColors.begin(), bgra);
    if (recentColors.size() > 6) recentColors.resize(6);
}

const std::array<uint32_t, 20>& ToolState::GetDefaultPalette() {
    static const std::array<uint32_t, 20> kPalette = {
        Pixel::MakeBgra(0,   0,   0,   255), // Black
        Pixel::MakeBgra(100, 116, 139, 255), // Slate Gray
        Pixel::MakeBgra(153, 27,  27,  255), // Dark Red
        Pixel::MakeBgra(239, 68,  68,  255), // Red
        Pixel::MakeBgra(249, 115, 22,  255), // Orange
        Pixel::MakeBgra(250, 204, 21,  255), // Yellow
        Pixel::MakeBgra(22,  163, 74,  255), // Green
        Pixel::MakeBgra(6,   182, 212, 255), // Cyan
        Pixel::MakeBgra(37,  99,  235, 255), // Blue
        Pixel::MakeBgra(124, 58,  237, 255), // Purple

        Pixel::MakeBgra(255, 255, 255, 255), // White
        Pixel::MakeBgra(203, 213, 225, 255), // Light Gray
        Pixel::MakeBgra(120, 53,  15,  255), // Brown
        Pixel::MakeBgra(244, 114, 182, 255), // Pink
        Pixel::MakeBgra(251, 191, 36,  255), // Gold
        Pixel::MakeBgra(254, 249, 195, 255), // Cream
        Pixel::MakeBgra(134, 239, 172, 255), // Lime
        Pixel::MakeBgra(165, 243, 252, 255), // Sky
        Pixel::MakeBgra(147, 197, 253, 255), // Periwinkle
        Pixel::MakeBgra(0,   0,   0,   0),   // Transparent!
    };
    return kPalette;
}

const wchar_t* ToolState::GetToolName(ToolType t) {
    switch (t) {
        case ToolType::Pencil:      return L"Pencil";
        case ToolType::Brush:       return L"Brush";
        case ToolType::Eraser:      return L"Eraser";
        case ToolType::Fill:        return L"Fill";
        case ToolType::Eyedropper:  return L"Picker";
        case ToolType::Select:      return L"Select";
        case ToolType::Text:        return L"Text";
        case ToolType::Line:        return L"Line";
        case ToolType::Rect:        return L"Rect";
        case ToolType::RoundedRect: return L"RoundRect";
        case ToolType::Ellipse:     return L"Ellipse";
        case ToolType::Triangle:    return L"Triangle";
        case ToolType::Arrow:       return L"Arrow";
        case ToolType::Curve:       return L"Curve";
        case ToolType::Polygon:     return L"Polygon";
        case ToolType::Zoom:        return L"Zoom";
        default:                    return L"Tool";
    }
}

const std::vector<std::wstring>& ToolState::GetFontFamilies() {
    static const std::vector<std::wstring> kFonts = {
        L"Segoe UI",
        L"Arial",
        L"Consolas",
        L"Georgia",
        L"Times New Roman",
        L"Impact"
    };
    return kFonts;
}

namespace {
    bool IsBlockedSymbolFont(const std::wstring& name) {
        static const wchar_t* const kBlocked[] = {
            L"Segoe Fluent Icons",
            L"Segoe MDL2 Assets",
            L"HoloLens MDL2 Assets",
            L"Marlett",
            L"MT Extra",
            L"Symbol",
            L"Webdings",
            L"Wingdings",
            L"Wingdings 2",
            L"Wingdings 3"
        };
        for (const wchar_t* b : kBlocked) {
            if (_wcsicmp(name.c_str(), b) == 0) return true;
        }
        return false;
    }
}

const std::vector<SystemFontEntry>& ToolState::GetSystemFontEntries(IDWriteFactory* dwrite) {
    static std::vector<SystemFontEntry> s_entries;
    static std::vector<SystemFontEntry> s_fallback;
    static bool s_loaded = false;

    if (s_fallback.empty()) {
        for (const auto& f : GetFontFamilies()) {
            s_fallback.push_back(SystemFontEntry{ f, true });
        }
    }
    if (!dwrite) return s_fallback;
    if (s_loaded) return s_entries.empty() ? s_fallback : s_entries;
    s_loaded = true;

    ComPtr<IDWriteFontCollection> coll;
    if (SUCCEEDED(dwrite->GetSystemFontCollection(&coll, FALSE)) && coll) {
        UINT32 count = coll->GetFontFamilyCount();
        s_entries.reserve(count);
        for (UINT32 i = 0; i < count; ++i) {
            ComPtr<IDWriteFontFamily> fam;
            if (FAILED(coll->GetFontFamily(i, &fam)) || !fam) continue;
            ComPtr<IDWriteLocalizedStrings> names;
            if (FAILED(fam->GetFamilyNames(&names)) || !names || names->GetCount() == 0) continue;
            UINT32 idx = 0;
            BOOL exists = FALSE;
            if (FAILED(names->FindLocaleName(L"en-us", &idx, &exists)) || !exists) idx = 0;
            UINT32 len = 0;
            if (FAILED(names->GetStringLength(idx, &len)) || len == 0) continue;
            std::wstring name(len + 1, L'\0');
            if (SUCCEEDED(names->GetString(idx, name.data(), len + 1))) {
                name.resize(len);
                if (name.empty() || name[0] == L'@' || IsBlockedSymbolFont(name)) continue;

                bool hasLatin = true;
                ComPtr<IDWriteFont> font;
                if (SUCCEEDED(fam->GetFirstMatchingFont(DWRITE_FONT_WEIGHT_NORMAL,
                                                        DWRITE_FONT_STRETCH_NORMAL,
                                                        DWRITE_FONT_STYLE_NORMAL, &font)) && font) {
                    if (font->IsSymbolFont()) continue;
                    BOOL hasA = FALSE, hasa = FALSE;
                    font->HasCharacter(L'A', &hasA);
                    font->HasCharacter(L'a', &hasa);
                    hasLatin = (hasA != FALSE && hasa != FALSE);
                }

                s_entries.push_back(SystemFontEntry{ std::move(name), hasLatin });
            }
        }
        std::sort(s_entries.begin(), s_entries.end(), [](const SystemFontEntry& a, const SystemFontEntry& b) {
            return _wcsicmp(a.name.c_str(), b.name.c_str()) < 0;
        });
        s_entries.erase(std::unique(s_entries.begin(), s_entries.end(), [](const SystemFontEntry& a, const SystemFontEntry& b) {
            return _wcsicmp(a.name.c_str(), b.name.c_str()) == 0;
        }), s_entries.end());
    }
    return s_entries.empty() ? s_fallback : s_entries;
}

const std::vector<std::wstring>& ToolState::GetSystemFontFamilies(IDWriteFactory* dwrite) {
    if (!dwrite) return GetFontFamilies();
    static std::vector<std::wstring> s_sysFonts;
    static bool s_loaded = false;
    if (s_loaded) return s_sysFonts.empty() ? GetFontFamilies() : s_sysFonts;
    s_loaded = true;

    const auto& entries = GetSystemFontEntries(dwrite);
    s_sysFonts.reserve(entries.size());
    for (const auto& e : entries) {
        s_sysFonts.push_back(e.name);
    }
    return s_sysFonts.empty() ? GetFontFamilies() : s_sysFonts;
}
