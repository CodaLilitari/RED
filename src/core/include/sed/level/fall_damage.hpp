#pragma once

#include <optional>

namespace sed::level
{

/**
 * How the Sith engine hurts a player who lands, from its own source
 * (sithCollision_FallHurt and the free-fall step of sithPhysics): a landing
 * slower than 2.5 units a second costs nothing, a faster one costs
 * (speed - 2.5)^2 * 45 when that is more than one point.
 */
inline constexpr double kFallHarmlessSpeed = 2.5;
inline constexpr double kFallDamageScale = 45.0;

struct FallParameters
{
    /** The level's gravity; 4 in every stock level. */
    double gravity{ 4.0 };
    /** The falling Thing's airdrag; 0.5 for the stock player. */
    double airDrag{ 0.5 };
    /** Seconds per physics step. The engine steps once a frame; 0.02 is fifty frames a second. */
    double tick{ 0.02 };
};

/**
 * The downward speed after falling `height` from rest. Each step the engine
 * scales the velocity by (1 - airDrag * tick), adds gravity * tick and moves,
 * so air drag takes a real share: a 1.6 drop lands at 3.06, not the 3.58 of
 * a fall without drag. Zero for a height that is not positive.
 */
[[nodiscard]] double fallImpactSpeed(double height, const FallParameters& parameters = {}) noexcept;

/** The damage a landing at `speed` deals: (speed - 2.5)^2 * 45, or nothing when that is one point or less. */
[[nodiscard]] double fallDamageAtSpeed(double speed) noexcept;

/**
 * The lowest drop whose landing deals at least `damage`. Nothing when the
 * fall never gets that fast: with air drag a falling Thing approaches
 * gravity / airDrag and no further.
 */
[[nodiscard]] std::optional<double> fallHeightForDamage(double damage, const FallParameters& parameters = {}) noexcept;

} // namespace sed::level
