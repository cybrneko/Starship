#include "Fichina.h"

#include <libultraship.h>
#include <resource/ResourceManager.h>
#include <resource/type/Texture.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <optional>

namespace {
constexpr int TitleWidth = 168;
constexpr int TitleHeight = 28;
constexpr int NameHeight = 13;
using TitleTexture = std::array<uint8_t, TitleWidth * TitleHeight>;

std::shared_ptr<Fast::Texture> LoadOriginalCard(const char* path, int width, int height) {
    auto resource = Ship::Context::GetInstance()->GetResourceManager()->LoadResourceProcess(path, true);
    auto texture = std::dynamic_pointer_cast<Fast::Texture>(resource);
    if (!texture || texture->Type != Fast::TextureType::GrayscaleAlpha8bpp ||
        texture->Width != width || texture->Height != height ||
        texture->GetPointerSize() != size_t(width * height) || !texture->GetPointer()) {
        std::fprintf(stderr, "Starship: could not compose Fichina title from %s; using the original title\n", path);
        return nullptr;
    }
    return texture;
}

std::optional<TitleTexture> ComposeTitle() {
    // These original IA8 title cards contain the same mixed-case typeface.
    // Read the player's own game archive; no glyph or replacement texture
    // data is distributed in the fork.
    const auto fortuna = LoadOriginalCard("ast_map/D_MAP_6009AD0", TitleWidth, TitleHeight);
    const auto katina = LoadOriginalCard("ast_map/D_MAP_600B9B0", 168, 28);
    const auto sectorY = LoadOriginalCard("ast_map/D_MAP_60131A0", 176, 12);
    const auto macbeth = LoadOriginalCard("ast_map/D_MAP_600E210", 160, 28);
    if (!fortuna || !katina || !sectorY || !macbeth) return std::nullopt;

    struct Glyph {
        const Fast::Texture& card;
        int x;
        int width;
    };
    const std::array<Glyph, 7> glyphs = {{
        { *fortuna, 51, 10 }, // F
        { *katina, 84, 3 },   // i
        { *sectorY, 19, 8 },  // c
        { *macbeth, 100, 8 }, // h
        { *katina, 84, 3 },   // i
        { *katina, 88, 8 },   // n
        { *katina, 97, 8 },   // a
    }};

    // Preserve the original Former Defense Post subtitle, including its
    // antialiasing and placement. The replacement only covers the name row.
    TitleTexture result;
    std::memcpy(result.data(), fortuna->GetPointer(), result.size());
    std::fill_n(result.data(), TitleWidth * NameHeight, uint8_t{0});

    constexpr int spacing = 1;
    int nameWidth = -spacing;
    for (const auto& glyph : glyphs) nameWidth += glyph.width + spacing;
    // Preserve the optical center of the original name (columns 51..110).
    int x = (51 + 111 - nameWidth) / 2;
    for (const auto& glyph : glyphs) {
        const int height = std::min(NameHeight, int(glyph.card.Height));
        const auto* pixels = glyph.card.ImageData;
        for (int y = 0; y < height; y++) {
            std::memcpy(result.data() + y * TitleWidth + x,
                        pixels + y * glyph.card.Width + glyph.x, glyph.width);
        }
        x += glyph.width + spacing;
    }
    return result;
}
} // namespace

extern "C" char* Fichina_Abbreviation(char* original, bool isFortuna) {
    static char abbreviation[] = "FI";
    return isFortuna && CVarGetInteger(CVAR_RENAME_FORTUNA, 0) ? abbreviation : original;
}

extern "C" uint8_t* Fichina_TitleCard(uint8_t* original, bool isFortuna) {
    if (!isFortuna || !CVarGetInteger(CVAR_RENAME_FORTUNA, 0)) return original;
    static auto title = ComposeTitle();
    return title ? title->data() : original;
}
