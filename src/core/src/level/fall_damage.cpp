#include "sed/level/fall_damage.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace sed::level
{
namespace
{

constexpr int kMaxSteps = 200000;

bool usable(const FallParameters& p) noexcept
{
    return std::isfinite(p.gravity) && p.gravity > 0.0 && std::isfinite(p.airDrag) && p.airDrag >= 0.0
        && std::isfinite(p.tick) && p.tick > 0.0 && p.tick <= 1.0;
}

// One engine step: drag, then gravity, then the move.
void step(double& speed, double& fallen, const FallParameters& p) noexcept
{
    speed -= speed * std::min(p.airDrag * p.tick, 1.0);
    speed += p.gravity * p.tick;
    fallen += speed * p.tick;
}

} // namespace

double fallImpactSpeed(const double height, const FallParameters& parameters) noexcept
{
    if ( !usable(parameters) || !std::isfinite(height) || height <= 0.0 )
    {
        return 0.0;
    }
    double speed = 0.0;
    double fallen = 0.0;
    for ( int i = 0; i < kMaxSteps && fallen < height; ++i )
    {
        step(speed, fallen, parameters);
    }
    return speed;
}

double fallDamageAtSpeed(const double speed) noexcept
{
    if ( !std::isfinite(speed) || speed <= kFallHarmlessSpeed )
    {
        return 0.0;
    }
    const double damage = (speed - kFallHarmlessSpeed) * (speed - kFallHarmlessSpeed) * kFallDamageScale;
    return damage > 1.0 ? damage : 0.0;
}

std::optional<double> fallHeightForDamage(const double damage, const FallParameters& parameters) noexcept
{
    if ( !usable(parameters) || !std::isfinite(damage) || damage <= 0.0 )
    {
        return std::nullopt;
    }
    double speed = 0.0;
    double fallen = 0.0;
    for ( int i = 0; i < kMaxSteps; ++i )
    {
        const double before = fallen;
        step(speed, fallen, parameters);
        if ( fallDamageAtSpeed(speed) >= damage )
        {
            // A landing anywhere in this step's travel meets the ground at this speed, so the
            // lowest such drop is the first height past where the step began.
            return std::nextafter(before, std::numeric_limits<double>::infinity());
        }
    }
    return std::nullopt;
}

} // namespace sed::level
