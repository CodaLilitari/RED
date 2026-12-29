#pragma once

#include <cstdint>
#include <vector>

#include "sed/assets/mat_palette_check.hpp"
#include "sed/assets/mat_units.hpp"
#include "sed/assets/resource_locator.hpp"
#include "sed/assets/tpl.hpp"
#include "sed/color.hpp"
#include "sed/level.hpp"

namespace sed::assets
{

inline constexpr std::uint32_t kGlbContainerMagic = 0x46546C67u; // "glTF"
inline constexpr std::uint32_t kGlbContainerVersion = 2u;
inline constexpr std::uint32_t kGlbJsonChunkType = 0x4E4F534Au;  // "JSON"
inline constexpr std::uint32_t kGlbBinChunkType = 0x004E4942u;   // "BIN\0"

struct GlbLevelExportOptions
{
    /** Include visible placed 3DO Things as glTF node hierarchies. */
    bool includePlacedModels{ true };
    /** Skip Things carrying hidden/disabled flags (`thingflags & 0x80012`). */
    bool skipHiddenThings{ true };
    /** Include player spawn Things (false by default, matching in-game view). */
    bool includePlayerStarts{ false };
    /** Embed `overhead` (ortho) and `threequarter` (35mm) glTF cameras. */
    bool includeOverviewCameras{ true };
    /** Reference viewport aspect used for overview camera framing. */
    int cameraViewportWidth{ 1600 };
    int cameraViewportHeight{ 1200 };
    /** Optional explicit per-colormap hardware tints (slot 0 = master, untinted). */
    std::vector<ColorF> colormapTints{};
    /** Size of MATs over 256 pixels. IJIM and DroidWorks levels, 3DO 2.3 and smaller MATs look the same either way. */
    MatUnitRule matUnitRule{ MatUnitRule::perPixel };
    /** Export a DroidWorks level at the sizes of OpenJedaii's enhanced mode (OpenGL). Other levels ignore it. */
    bool droidWorksEnhanced{ false };
};

/**
 * Exports `level` to a self-contained binary glTF 2.0 (`.glb`) scene:
 * - Converts Sith Z-up `(x, y, z)` to glTF 2.0 right-handed Y-up `(x, z, -y)`,
 * - Embeds deduplicated PNG textures decoded from 8-bit CMP / 16-bit MATs
 *   (`"MASK"` for color-keyed MATs, `"BLEND"` at `90/255` alpha for `0x2` translucent faces),
 * - Writes hardware-matched baked vertex lighting into `COLOR_0`,
 * - Instantiates visible placed 3DO node hierarchies (`Rz(yaw)*Rx(pitch)*Ry(roll)` without
 *   double-applying `insertOffset`), and
 * - Embeds Wren `overhead` (orthographic) and `threequarter` (`35mm`) glTF `cameras`.
 */
[[nodiscard]] Result<std::vector<std::uint8_t>> exportLevelSceneToGlb(
    const Level& level,
    const Templates* templates = nullptr,
    const ResourceLocator* resources = nullptr,
    const GlbLevelExportOptions& options = {});

} // namespace sed::assets
