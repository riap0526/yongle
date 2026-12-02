// [video] colorblind_mode in Emperor (preview_colors.h). The colors, the setting and the drawing are the core's; here are
// Emperor's addresses. Evidence: Emperor.exe 1.0.1.0, SHA-256 6373328b...3c0e, read from the disassembly (every ret of each
// function and its callers).
//
// The tint mask 0xa9828c (a word): the preview functions set it before they draw a building and clear it after. The four
// drawing functions below read it; at 0x1fe3 and 0x7e0 (green) each first replaces it with build_preview_tint's result
// (0x1fe3, or 0xff63 when the feng shui is poor; e.g. 0x5cd8af..0x5cd8d9). The marked tiles go through the tint-only
// function, whose mask is an argument (0x1fe3, 0xf863).
#include "games/emperor/preview_colors.h"

#include "core/diag/guard.h"
#include "core/display/preview_colors.h"

namespace emperor::preview_colors {
namespace {

namespace pc = core::display::preview_colors;

// Both __cdecl, no arguments, called only by city_render (0x46a2c8, 0x46a2be). The second one marks the tiles of the
// editor's area tools.
const Site kPreview{"build_preview_draw", 0x46cb40, {0xa1, 0xf0, 0xd0, 0x01, 0x01, 0x83, 0xec, 0x18}};
const Site kMarkers{"city_render_markers", 0x46a810, {0xa1, 0x04, 0x58, 0xc0, 0x00, 0x83, 0xec, 0x08}};
// The city's ground and buildings, drawn before those two: __cdecl, 1 argument, ret (called at 0x46a2b9 and 0x46a36e).
const Site kGround{"city_render_tiles", 0x46ff60, {0x83, 0xec, 0x40, 0xa1, 0x38, 0xf7, 0x15, 0x01}};
// All on the image manager 0x1c42130 in ecx (__thiscall); the arguments start with (image, x, y).
// image_draw_core: 6 arguments, ret 0x18 (called by image_draw 0x413960 only, which resolution hooks).
const Site kDraw{"image_draw_core", 0x5cd8a0, {0x81, 0xec, 0x10, 0x01, 0x00, 0x00, 0x66, 0xa1}};
// The upper part of a building, as it is and mirrored; a whole picture mirrored: 3 arguments, ret 0xc.
const Site kDrawTop{"image_draw_top", 0x5ce800, {0x56, 0x8b, 0x74, 0x24, 0x08, 0x8b, 0xc6, 0x57}};
const Site kDrawTopMirrored{"image_draw_top_mirrored", 0x5ceae0, {0x56, 0x8b, 0x74, 0x24, 0x08, 0x8b, 0xc6, 0x57}};
const Site kDrawMirrored{"image_draw_mirrored", 0x5cf350, {0x81, 0xec, 0x0c, 0x01, 0x00, 0x00, 0x8b, 0x84}};
// image_tint_only_core: 4 arguments (the last one the mask), ret 0x10.
const Site kTint{"image_tint_only_core", 0x5cedc0, {0x56, 0x8b, 0x74, 0x24, 0x08, 0x8b, 0xc6, 0x57}};

// image_get_size: __thiscall on the image manager, (image, int *w, int *h), ret 0xc (called, not hooked).
const Site kImageSize{"image_get_size", 0x5cd800, {0x53, 0x55, 0x56, 0x8b, 0x74, 0x24, 0x10, 0x8b}};
// build_preview_tint: __cdecl, 1 argument (the building tool), the mask in ax, ret (called, not hooked).
const Site kPreviewTint{"build_preview_tint", 0x42b520, {0xa1, 0xf4, 0xd0, 0x01, 0x01, 0x8b, 0x0d, 0xf8}};
constexpr DWORD kImageManager = 0x1c42130;
const Var<int> kBuildTool{0x88ebdc};

using PreviewTint_fn = int(__cdecl *)(int);

core::diag::Feature g_feature{"colorblind mode (games/emperor/preview_colors)"};

const pc::Layout kLayout{"emperor",
                         &g_feature,
                         kPreview,
                         kMarkers,
                         kGround,
                         kDraw,
                         kDrawTop,
                         kDrawTopMirrored,
                         kDrawMirrored,
                         kTint,
                         kImageSize,
                         kImageManager,
                         Var<WORD>{0xa9828c},    // image_tint_mask
                         Var<BYTE *>{0x1156df8}, // draw_buffer
                         Var<int>{0x10de000},    // screen_pitch
                         Var<int>{0x10c7324},    // screen_clip_rect: left, top, right, bottom
                         Var<int>{0x10c731c},
                         Var<int>{0x10c7320},
                         Var<int>{0x10c7318},
                         Var<short>{0x10c7386}, // the picture drawn last (written at 0x5cd9d3 and alike)
                         Var<short>{0x10c7384},
                         &kPreviewTint,
                         [](WORD) { return static_cast<WORD>(Function<PreviewTint_fn>(kPreviewTint)(*kBuildTool)); }};

} // namespace

void RegisterSettings()
{
    pc::RegisterSettings("Colors that are easier to tell apart with color blindness, for the building preview while you "
                         "place a building. off: green, you can build here; yellow, you can build here, but the feng shui is "
                         "poor; red, you can't build here. on: blue, you can build here; orange with stripes, you can build "
                         "here, but the feng shui is poor; dark gray, you can't build here.");
}

void Attach()
{
    pc::Attach(kLayout);
}

} // namespace emperor::preview_colors
