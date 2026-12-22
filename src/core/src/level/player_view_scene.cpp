#include "player_view_scene.hpp"

#include <cstddef>
#include <exception>
#include <functional>
#include <numeric>
#include <span>
#include <tuple>
#include <utility>

#include "sed/assets/3do.hpp"
#include "sed/assets/mat.hpp"
#include "sed/assets/resource_locator.hpp"
#include "sed/assets/tpl.hpp"
#include "sed/level/geometry.hpp"
#include "sed/level/thing_frames.hpp"
#include "sed/parse_frame.hpp"
#include "sed/text.hpp"

namespace sed::level::player_view
{
namespace
{

constexpr std::size_t kMaxTriangles = 4'000'000;
constexpr std::size_t kMaxModelBytes = 16u * 1024u * 1024u;
constexpr std::int32_t kNoSinglePlayer = 0x10000;

/** File name of a resource. A path would let a level name files anywhere on the disk. */
std::string bareName(const std::string_view name)
{
    const auto folder = name.find_last_of("/\\:");
    return text::lowerAscii(folder == std::string_view::npos ? name : name.substr(folder + 1));
}

double lengthOf(const TVector& v) noexcept
{
    return std::sqrt(dot(v, v));
}

/** Newell normal of a polygon, not normalized: its length is twice the area. */
TVector polygonNormal(const std::vector<TVector>& corners) noexcept
{
    TVector sum{};
    for ( std::size_t i = 1; i + 1 < corners.size(); ++i )
    {
        sum = along(sum, cross(less(corners[i], corners[0]), less(corners[i + 1], corners[0])), 1.0);
    }
    return sum;
}

double pointTriangleSqr(const TVector& p, const Triangle& triangle) noexcept
{
    const TVector ab = less(triangle.b, triangle.a);
    const TVector ac = less(triangle.c, triangle.a);
    const TVector ap = less(p, triangle.a);
    const double d1 = dot(ab, ap);
    const double d2 = dot(ac, ap);
    if ( d1 <= 0.0 && d2 <= 0.0 )
    {
        return dot(ap, ap);
    }
    const TVector bp = less(p, triangle.b);
    const double d3 = dot(ab, bp);
    const double d4 = dot(ac, bp);
    if ( d3 >= 0.0 && d4 <= d3 )
    {
        return dot(bp, bp);
    }
    const double vc = d1 * d4 - d3 * d2;
    if ( vc <= 0.0 && d1 >= 0.0 && d3 <= 0.0 )
    {
        const TVector rest = along(ap, ab, -d1 / (d1 - d3));
        return dot(rest, rest);
    }
    const TVector cp = less(p, triangle.c);
    const double d5 = dot(ab, cp);
    const double d6 = dot(ac, cp);
    if ( d6 >= 0.0 && d5 <= d6 )
    {
        return dot(cp, cp);
    }
    const double vb = d5 * d2 - d1 * d6;
    if ( vb <= 0.0 && d2 >= 0.0 && d6 <= 0.0 )
    {
        const TVector rest = along(ap, ac, -d2 / (d2 - d6));
        return dot(rest, rest);
    }
    const double va = d3 * d6 - d5 * d4;
    if ( va <= 0.0 && d4 - d3 >= 0.0 && d5 - d6 >= 0.0 )
    {
        const double share = (d4 - d3) / ((d4 - d3) + (d5 - d6));
        const TVector rest = along(bp, less(triangle.c, triangle.b), -share);
        return dot(rest, rest);
    }
    const double scale = 1.0 / (va + vb + vc);
    const TVector rest = along(along(ap, ab, -vb * scale), ac, -vc * scale);
    return dot(rest, rest);
}

double segmentsSqr(const TVector& p, const TVector& q, const TVector& a, const TVector& b) noexcept
{
    constexpr double tiny = 1.0e-18;
    const TVector one = less(q, p);
    const TVector two = less(b, a);
    const TVector apart = less(p, a);
    const double oneSqr = dot(one, one);
    const double twoSqr = dot(two, two);
    const double f = dot(two, apart);
    double s = 0.0;
    double t = 0.0;
    if ( oneSqr <= tiny )
    {
        t = twoSqr <= tiny ? 0.0 : std::clamp(f / twoSqr, 0.0, 1.0);
    }
    else
    {
        const double c = dot(one, apart);
        if ( twoSqr <= tiny )
        {
            s = std::clamp(-c / oneSqr, 0.0, 1.0);
        }
        else
        {
            const double k = dot(one, two);
            const double skew = oneSqr * twoSqr - k * k;
            s = skew > tiny ? std::clamp((k * f - c * twoSqr) / skew, 0.0, 1.0) : 0.0;
            t = (k * s + f) / twoSqr;
            if ( t < 0.0 )
            {
                t = 0.0;
                s = std::clamp(-c / oneSqr, 0.0, 1.0);
            }
            else if ( t > 1.0 )
            {
                t = 1.0;
                s = std::clamp((k - c) / oneSqr, 0.0, 1.0);
            }
        }
    }
    const TVector rest = along(along(apart, one, s), two, -t);
    return dot(rest, rest);
}

/** The values each template ends up with, worked out once per template. */
class TemplateValues
{
public:
    using Values = std::map<std::string, const TplValue*, std::less<>>;

    TemplateValues(const Level& level, const assets::Templates* library) : library_(library)
    {
        for ( const ThingTemplate& own : level.templates )
        {
            embedded_.try_emplace(text::lowerAscii(own.name), &own);
        }
    }

    /** Null when no template has this name. */
    const Values* find(const std::string& name)
    {
        const auto [slot, added] = known_.try_emplace(text::lowerAscii(name));
        if ( added )
        {
            // The level's own templates win; the project's fill in the rest.
            Values values;
            const bool here = collect(slot->first, true, values);
            const bool there = library_ && collect(slot->first, false, values);
            if ( here || there )
            {
                slot->second = std::move(values);
            }
        }
        return slot->second ? &*slot->second : nullptr;
    }

private:
    const ThingTemplate* named(const std::string& name, const bool embedded) const
    {
        if ( !embedded )
        {
            return library_->find(name);
        }
        const auto found = embedded_.find(name);
        return found == embedded_.end() ? nullptr : found->second;
    }

    bool collect(std::string name, const bool embedded, Values& values) const
    {
        constexpr int kMaxDepth = 1000;
        bool found = false;
        for ( int depth = 0; depth < kMaxDepth && !name.empty() && name != "none"; ++depth )
        {
            const ThingTemplate* own = named(name, embedded);
            if ( !own )
            {
                break;
            }
            found = true;
            // The game reads arguments in order, so the last one counts.
            for ( auto value = own->values.rbegin(); value != own->values.rend(); ++value )
            {
                values.try_emplace(text::lowerAscii(value->name), &*value);
            }
            name = text::lowerAscii(own->parent);
        }
        return found;
    }

    const assets::Templates* library_;
    std::map<std::string, const ThingTemplate*> embedded_{};
    std::map<std::string, std::optional<Values>> known_{};
};

/** One Thing's effective values. */
class Fields
{
public:
    Fields(const Thing& thing, const TemplateValues::Values& values) noexcept : thing_(thing), values_(values)
    {
    }

    /** Lower-case text of a value, or nothing. */
    [[nodiscard]] std::string word(const std::string_view name) const
    {
        const TplValue* value = find(name);
        return value ? text::lowerAscii(text::trimView(value->stringValue.empty() ? value->asString()
                                                                                  : value->stringValue))
                     : std::string{};
    }

    [[nodiscard]] double number(const std::string_view name) const
    {
        const double value = text::parseDouble(word(name)).value_or(0.0);
        return std::isfinite(value) ? value : 0.0;
    }

    [[nodiscard]] std::int32_t flags() const
    {
        const TplValue* value = find("thingflags");
        if ( !value )
        {
            return 0;
        }
        if ( value->type == ValueType::integer || value->type == ValueType::flag || value->type == ValueType::ptr )
        {
            return value->intValue;
        }
        Value decoded{};
        decoded.type = ValueType::flag;
        return decoded.parse(value->stringValue) ? decoded.intValue : 0;
    }

private:
    [[nodiscard]] const TplValue* find(const std::string_view name) const
    {
        for ( auto own = thing_.values.rbegin(); own != thing_.values.rend(); ++own )
        {
            if ( text::iequalsAscii(own->name, name) )
            {
                return &*own;
            }
        }
        const auto found = values_.find(name);
        return found == values_.end() ? nullptr : found->second;
    }

    const Thing& thing_;
    const TemplateValues::Values& values_;
};

std::string modelName(const Fields& fields)
{
    std::string name = fields.word("model3d");
    if ( name.empty() )
    {
        name = fields.word("model3do");
    }
    name = bareName(name);
    if ( !name.empty() && name != "none" && !name.ends_with(".3do") )
    {
        name += ".3do";
    }
    return name == "none" ? std::string{} : name;
}

/** Marks the faces of every closed, outward facing shell. */
void findSealed(std::vector<ShapeFace>& faces)
{
    using Spot = std::array<std::int64_t, 3>;
    std::map<Spot, std::int32_t> spots;
    const auto spot = [&](const TVector& corner)
    {
        const auto snapped = [](const double value) { return static_cast<std::int64_t>(std::llround(value * 1.0e4)); };
        return spots.try_emplace({ snapped(corner.x), snapped(corner.y), snapped(corner.z) },
            static_cast<std::int32_t>(spots.size())).first->second;
    };

    struct Edge
    {
        std::int32_t balance{};
        std::int32_t uses{};
        std::size_t face{};
    };
    std::map<std::pair<std::int32_t, std::int32_t>, Edge> edges;
    std::vector<std::size_t> shell(faces.size());
    std::iota(shell.begin(), shell.end(), std::size_t{ 0 });
    const auto root = [&](std::size_t face)
    {
        while ( shell[face] != face )
        {
            shell[face] = shell[shell[face]];
            face = shell[face];
        }
        return face;
    };
    std::vector<double> volume(faces.size());
    for ( std::size_t f = 0; f < faces.size(); ++f )
    {
        auto corners = faces[f].corners;
        if ( dot(polygonNormal(corners), faces[f].normal) < 0.0 )
        {
            std::reverse(corners.begin(), corners.end());
        }
        for ( std::size_t i = 1; i + 1 < corners.size(); ++i )
        {
            volume[f] += dot(corners[0], cross(corners[i], corners[i + 1]));
        }
        for ( std::size_t i = 0; i < corners.size(); ++i )
        {
            const auto from = spot(corners[i]);
            const auto to = spot(corners[(i + 1) % corners.size()]);
            if ( from == to )
            {
                continue;
            }
            auto& edge = edges.try_emplace(std::minmax(from, to), Edge{ 0, 0, f }).first->second;
            edge.balance += from < to ? 1 : -1;
            ++edge.uses;
            shell[root(f)] = root(edge.face);
        }
    }
    std::vector<bool> open(faces.size());
    std::vector<double> total(faces.size());
    for ( const auto& [ends, edge] : edges )
    {
        if ( edge.balance != 0 || edge.uses != 2 )
        {
            open[root(edge.face)] = true;
        }
    }
    for ( std::size_t f = 0; f < faces.size(); ++f )
    {
        total[root(f)] += volume[f];
    }
    for ( std::size_t f = 0; f < faces.size(); ++f )
    {
        faces[f].sealed = !open[root(f)] && total[root(f)] > 0.0;
    }
}

} // namespace

double lineTriangle(const TVector& from, const TVector& way, const Triangle& triangle) noexcept
{
    constexpr double edge = 1.0e-9;
    const TVector ab = less(triangle.b, triangle.a);
    const TVector ac = less(triangle.c, triangle.a);
    const TVector across = cross(way, ac);
    const double scale = dot(ab, across);
    if ( std::abs(scale) < 1.0e-16 )
    {
        return -1.0;
    }
    const double inverse = 1.0 / scale;
    const TVector offset = less(from, triangle.a);
    const double u = dot(offset, across) * inverse;
    if ( u < -edge || u > 1.0 + edge )
    {
        return -1.0;
    }
    const TVector turned = cross(offset, ab);
    const double v = dot(way, turned) * inverse;
    if ( v < -edge || u + v > 1.0 + edge )
    {
        return -1.0;
    }
    const double distance = dot(ac, turned) * inverse;
    return distance < -1.0e-12 ? -1.0 : std::max(distance, 0.0);
}

double segmentPointSqr(const TVector& from, const TVector& to, const TVector& point) noexcept
{
    const TVector way = less(to, from);
    const double sqr = dot(way, way);
    const double share = sqr > 0.0 ? std::clamp(dot(less(point, from), way) / sqr, 0.0, 1.0) : 0.0;
    const TVector rest = less(point, along(from, way, share));
    return dot(rest, rest);
}

double segmentTriangleSqr(const TVector& from, const TVector& to, const Triangle& triangle) noexcept
{
    const double crossing = lineTriangle(from, less(to, from), triangle);
    if ( crossing >= 0.0 && crossing <= 1.0 )
    {
        return 0.0;
    }
    return std::min({ pointTriangleSqr(from, triangle), pointTriangleSqr(to, triangle),
        segmentsSqr(from, to, triangle.a, triangle.b), segmentsSqr(from, to, triangle.b, triangle.c),
        segmentsSqr(from, to, triangle.c, triangle.a) });
}

std::int32_t TriangleTree::add(std::vector<Triangle> triangles)
{
    if ( triangles.empty() )
    {
        return -1;
    }
    const auto first = static_cast<std::int32_t>(triangles_.size());
    const auto count = static_cast<std::int32_t>(triangles.size());
    triangles_.insert(triangles_.end(), triangles.begin(), triangles.end());
    return split(first, count);
}

std::int32_t TriangleTree::split(const std::int32_t first, const std::int32_t count)
{
    Bounds box{};
    for ( std::int32_t i = first; i < first + count; ++i )
    {
        const Triangle& own = triangles_[static_cast<std::size_t>(i)];
        box.add(own.a);
        box.add(own.b);
        box.add(own.c);
    }
    const auto index = static_cast<std::int32_t>(nodes_.size());
    Node node{};
    node.box = box.grown(1.0e-6);
    node.first = first;
    node.count = count;
    nodes_.push_back(node);
    const TVector size = less(box.hi, box.lo);
    const int side = size.x >= size.y && size.x >= size.z ? 0 : size.y >= size.z ? 1 : 2;
    // Standard libraries leave equal elements, and each half, in an order of
    // their own. Settling both gives every build the same tree and report.
    const auto before = [side](const Triangle& left, const Triangle& right)
    {
        const double one = axis(left.a, side) + axis(left.b, side) + axis(left.c, side);
        const double two = axis(right.a, side) + axis(right.b, side) + axis(right.c, side);
        if ( one != two || left.face != right.face )
        {
            return one != two ? one < two : left.face < right.face;
        }
        // Triangles of one face share their first corner.
        return std::tie(left.b.x, left.b.y, left.b.z) < std::tie(right.b.x, right.b.y, right.b.z);
    };
    const auto begin = triangles_.begin() + first;
    constexpr std::int32_t kLeaf = 4;
    if ( count <= kLeaf )
    {
        std::sort(begin, begin + count, before);
        return index;
    }
    const std::int32_t half = count / 2;
    std::nth_element(begin, begin + half, begin + count, before);
    const std::int32_t left = split(first, half);
    const std::int32_t right = split(first + half, count - half);
    Node& parent = nodes_[static_cast<std::size_t>(index)];
    parent.left = left;
    parent.right = right;
    parent.count = 0;
    parent.axis = side;
    return index;
}

Scene::Scene(const Level& level, const PlayerViewOptions& options, std::vector<PlayerViewSkipped>& skipped)
    : level_(level)
{
    // Room surfaces ask for MATs only where a texture covers an opening.
    for ( std::size_t s = 0; s < level.sectors.size(); ++s )
    {
        for ( const Surface& surface : level.sectors[s].surfaces )
        {
            if ( surface.adjoin && surface.geo >= 3 && !surface.material.empty() )
            {
                (void)colourKeyed(surface.material, options.resources);
            }
        }
    }
    readRooms();
    readThings(options, skipped);
}

void Scene::readRooms()
{
    const std::size_t count = level_.sectors.size();
    roots_.assign(count, -1);
    roomBounds_.assign(count, Bounds{});
    roomSeen_.assign(count, 0);
    floors_.assign(count, false);
    std::vector<Triangle> triangles;
    for ( std::size_t s = 0; s < count; ++s )
    {
        const Sector& sector = level_.sectors[s];
        if ( (sector.editorFlags & EF_DoNotExport) != 0u )
        {
            continue;
        }
        triangles.clear();
        for ( std::size_t f = 0; f < sector.surfaces.size(); ++f )
        {
            const Surface& surface = sector.surfaces[f];
            std::vector<TVector> corners;
            for ( const std::int32_t index : surface.vertices )
            {
                if ( index < 0 || static_cast<std::size_t>(index) >= sector.vertices.size() )
                {
                    corners.clear();
                    break;
                }
                const Vertex& vertex = sector.vertices[static_cast<std::size_t>(index)];
                corners.push_back({ vertex.x, vertex.y, vertex.z });
                if ( !usable(corners.back()) )
                {
                    corners.clear();
                    break;
                }
            }
            if ( corners.size() < 3 )
            {
                continue;
            }
            TVector normal = surface.normal;
            if ( !usable(normal) || dot(normal, normal) < 1.0e-6 )
            {
                normal = surfaceCalcNormalNewell(sector, surface);
            }
            const double size = lengthOf(normal);
            if ( !std::isfinite(size) || size < 1.0e-9 )
            {
                continue;
            }

            Face own{};
            own.normal = along({}, normal, 1.0 / size);
            own.surface = { static_cast<std::int32_t>(s), static_cast<std::int32_t>(f) };
            own.material = surface.material;
            const bool textured = surface.geo >= 3 && !surface.material.empty();
            const auto key = keyed_.find(bareName(surface.material));
            own.opaque = textured && (surface.faceFlags & FF_Transluent) == 0u
                && (key == keyed_.end() || !key->second);
            if ( surface.adjoin && surface.adjoin->sector >= 0
                && static_cast<std::size_t>(surface.adjoin->sector) < count )
            {
                own.beyond = surface.adjoin->sector;
                own.letsBodyPass = (surface.adjoinFlags & SAF_Move) != 0
                    && (surface.adjoinFlags & SAF_NoPlayerMove) == 0;
                own.letsSightPass = (surface.adjoinFlags & SAF_Visible) != 0 && !own.opaque;
            }
            const auto id = static_cast<std::int32_t>(faces_.size());
            faces_.push_back(own);
            for ( std::size_t i = 1; i + 1 < corners.size(); ++i )
            {
                if ( lengthOf(cross(less(corners[i], corners[0]), less(corners[i + 1], corners[0]))) > 1.0e-12 )
                {
                    triangles.push_back({ corners[0], corners[i], corners[i + 1], id });
                }
            }
            for ( const TVector& corner : corners )
            {
                roomBounds_[s].add(corner);
            }
            if ( !own.letsBodyPass && own.normal.z >= kStandSlope )
            {
                floors_[s] = true;
            }
        }
        roots_[s] = rooms_.add(triangles);
    }
}

bool Scene::colourKeyed(const std::string& material, const assets::ResourceLocator* resources)
{
    const std::string name = bareName(material);
    if ( const auto known = keyed_.find(name); known != keyed_.end() )
    {
        return known->second;
    }
    bool keyed = false;
    if ( resources )
    {
        try
        {
            if ( auto bytes = resources->tryReadBinary(name, kMaxModelBytes) )
            {
                keyed = assets::MatFile::parse(std::move(*bytes)).hasColorKey();
            }
        }
        catch ( const std::exception& )
        {
            // An unreadable texture is reported by the material checks. Taking
            // it as opaque here can hide a gap behind it, never invent one.
            keyed = false;
        }
    }
    keyed_.emplace(name, keyed);
    return keyed;
}

const Shape* Scene::shapeNamed(
    const std::string& name, const assets::ResourceLocator* resources, std::string& problem)
{
    if ( const auto known = shapes_.find(name); known != shapes_.end() )
    {
        if ( !known->second )
        {
            problem = shapeProblems_[name];
        }
        return known->second ? &*known->second : nullptr;
    }
    auto& slot = shapes_[name];
    const auto refuse = [&](const char* reason) -> const Shape*
    {
        shapeProblems_[name] = reason;
        problem = reason;
        return nullptr;
    };
    if ( !resources )
    {
        return refuse("modelMissing");
    }
    std::optional<std::vector<std::byte>> bytes;
    bool tooLarge = false;
    try
    {
        bytes = resources->tryReadBinary(name, kMaxModelBytes, tooLarge);
        if ( !bytes && !tooLarge )
        {
            bytes = resources->tryReadBinary("3do/" + name, kMaxModelBytes, tooLarge);
        }
    }
    catch ( const std::exception& )
    {
        return refuse("modelUnreadable");
    }
    if ( !bytes )
    {
        return refuse(tooLarge ? "tooLarge" : "modelMissing");
    }

    Shape shape{};
    shape.name = name;
    const auto read = [&](const assets::Model3do& model, const bool drawn, std::vector<ShapeFace>& into)
    {
        for ( std::size_t m = 0; m < model.meshes.size(); ++m )
        {
            const auto& mesh = model.meshes[m];
            for ( std::size_t f = 0; f < mesh.faces.size(); ++f )
            {
                const auto& face = mesh.faces[f];
                if ( drawn && (std::min(mesh.geo, face.geo) < 3 || (face.faceFlags & FF_Transluent) != 0u) )
                {
                    continue;
                }
                ShapeFace added{};
                for ( const std::int32_t index : face.vertices )
                {
                    if ( index < 0 || static_cast<std::size_t>(index) >= mesh.vertices.size() )
                    {
                        added.corners.clear();
                        break;
                    }
                    const auto& vertex = mesh.vertices[static_cast<std::size_t>(index)];
                    added.corners.push_back({ vertex.x, vertex.y, vertex.z });
                    if ( !usable(added.corners.back()) )
                    {
                        added.corners.clear();
                        break;
                    }
                }
                // The game culls and collides by the stored normal alone, so
                // a face without one is neither drawn nor solid.
                const TVector normal = f < mesh.faceNormals.size() ? mesh.faceNormals[f] : TVector{};
                const double size = lengthOf(normal);
                if ( added.corners.size() < 3 || !std::isfinite(size) || size < 1.0e-6 )
                {
                    continue;
                }
                added.normal = along({}, normal, 1.0 / size);
                added.mesh = m < model.meshSourceIndices.size() ? model.meshSourceIndices[m]
                                                                 : static_cast<std::int32_t>(m);
                added.polygon = static_cast<std::int32_t>(f);
                added.twoSided = (face.faceFlags & FF_DoubleSided) != 0u;
                if ( face.material >= 0 && static_cast<std::size_t>(face.material) < model.materials.size() )
                {
                    added.material = model.materials[static_cast<std::size_t>(face.material)];
                }
                if ( drawn && !added.material.empty() && colourKeyed(added.material, resources) )
                {
                    continue;
                }
                if ( drawn && std::min(mesh.light, face.light) >= 3 )
                {
                    for ( const std::int32_t index : face.vertices )
                    {
                        const auto& colour = mesh.vertices[static_cast<std::size_t>(index)].color;
                        shape.light = std::max({ shape.light, colour.r, colour.g, colour.b });
                    }
                }
                into.push_back(std::move(added));
            }
        }
    };
    try
    {
        assets::Model3doLoadOptions seen{};
        const auto model = assets::loadFrom3DO(std::span<const std::byte>(*bytes), seen);
        shape.radius = model.authoredModelRadius.value_or(model.radius);
        read(model, true, shape.drawn);
        // Face collision uses the first geoset's vertices as stored, without
        // the hierarchy that places its meshes on screen.
        assets::Model3doLoadOptions touched{};
        touched.applyHierarchyTransforms = false;
        touched.useNativeCollisionOrder = true;
        read(assets::loadFrom3DO(std::span<const std::byte>(*bytes), touched), false, shape.solid);
    }
    catch ( const std::exception& )
    {
        return refuse("modelUnreadable");
    }
    findSealed(shape.drawn);
    slot = std::move(shape);
    return &*slot;
}

std::vector<std::int32_t> Scene::roomsAround(const std::int32_t room, const Bounds& box)
{
    ++roomSearch_;
    std::vector<std::int32_t> found{ room };
    roomSeen_[static_cast<std::size_t>(room)] = roomSearch_;
    for ( std::size_t i = 0; i < found.size(); ++i )
    {
        for ( const Surface& surface : level_.sectors[static_cast<std::size_t>(found[i])].surfaces )
        {
            if ( !surface.adjoin || !validRoom(surface.adjoin->sector) )
            {
                continue;
            }
            const auto next = static_cast<std::size_t>(surface.adjoin->sector);
            if ( roomSeen_[next] != roomSearch_ && roomBounds_[next].meets(box) )
            {
                roomSeen_[next] = roomSearch_;
                found.push_back(surface.adjoin->sector);
            }
        }
    }
    std::sort(found.begin(), found.end());
    return found;
}

void Scene::readThings(const PlayerViewOptions& options, std::vector<PlayerViewSkipped>& skipped)
{
    TemplateValues templates(level_, options.templates);
    const auto valuesOf = [&](const Thing& thing)
    { return templates.find(thing.templateName.empty() ? thing.name : thing.templateName); };
    std::vector<std::string> types(level_.things.size());
    for ( std::size_t t = 0; t < level_.things.size(); ++t )
    {
        const Thing& thing = level_.things[t];
        if ( (thing.editorFlags & EF_DoNotExport) != 0u )
        {
            continue;
        }
        const auto index = static_cast<std::int32_t>(t);
        const auto* values = valuesOf(thing);
        types[t] = values ? Fields(thing, *values).word("type") : std::string{};
        if ( types[t].empty() )
        {
            skipped.push_back({ index, values ? "typeMissing" : "templateMissing",
                thing.templateName.empty() ? thing.name : thing.templateName });
        }
        else if ( types[t] == "player" )
        {
            starts_.push_back(index);
        }
    }

    // Several starts make a multiplayer level, which leaves out other Things.
    const std::int32_t absent = starts_.size() > 1u ? TF_NOMULTI : kNoSinglePlayer;
    std::vector<Triangle> drawn;
    std::vector<Triangle> solid;
    for ( std::size_t t = 0; t < level_.things.size(); ++t )
    {
        const std::string& type = types[t];
        if ( type != "item" && type != "cog" && type != "debris" )
        {
            continue;
        }
        const Thing& thing = level_.things[t];
        const auto index = static_cast<std::int32_t>(t);
        const Fields fields(thing, *valuesOf(thing));
        const std::int32_t flags = fields.flags();
        const TVector at{ thing.x, thing.y, thing.z };
        const TVector turn{ thing.pch, thing.yaw, thing.rol };
        if ( (flags & (TF_DISABLED | absent)) != 0 || !usable(at) || !usable(turn) )
        {
            continue;
        }
        if ( type == "item" )
        {
            pickups_.push_back({ index, at, thing.sector, flags });
            continue;
        }

        const std::string name = modelName(fields);
        if ( name.empty() )
        {
            continue;
        }
        if ( !validRoom(thing.sector) )
        {
            skipped.push_back({ index, "roomInvalid", name });
            continue;
        }
        std::string problem;
        Prop prop{};
        prop.thing = index;
        prop.shape = shapeNamed(name, options.resources, problem);
        if ( !prop.shape )
        {
            skipped.push_back({ index, problem, name });
            continue;
        }
        if ( drawn.size() + solid.size() > kMaxTriangles )
        {
            skipped.push_back({ index, "tooLarge", name });
            continue;
        }
        prop.pose = TMatrix43::Create(at, turn);
        prop.at = at;
        prop.room = thing.sector;
        prop.flags = flags;
        prop.size = fields.number("size");
        if ( prop.size <= 0.0 )
        {
            prop.size = prop.shape->radius;
        }
        const std::string move = fields.word("move");
        if ( move == "path" )
        {
            for ( const TplValue& value : thing.values )
            {
                if ( !text::iequalsAscii(value.name, "frame") )
                {
                    continue;
                }
                const auto frame = parse::frameValue(value.asString());
                if ( !frame )
                {
                    continue;
                }
                const TVector stop{ frame->x, frame->y, frame->z };
                const TVector angles{ frame->pch, frame->yaw, frame->rol };
                if ( usable(stop) && usable(angles) )
                {
                    prop.stops.push_back(TMatrix43::Create(stop, angles));
                }
            }
            if ( !prop.stops.empty() && lengthOf(less(prop.stops.front().dvec, at)) > 1.0e-3 )
            {
                prop.stops.insert(prop.stops.begin(), prop.pose);
            }
            // Many permanent buildings are path Things that never got a frame.
            prop.moves = !prop.stops.empty()
                || thingInheritedPathFrameState(level_, options.templates, thing).activeFrames > 0u;
        }
        prop.moves = prop.moves || move == "physics";
        const auto collide = static_cast<int>(fields.number("collide"));
        addProp(std::move(prop), collide, drawn, solid);
    }
    drawnRoot_ = drawn_.add(std::move(drawn));
    solidRoot_ = solids_.add(std::move(solid));
}

void Scene::addProp(Prop prop, const int collide, std::vector<Triangle>& drawn, std::vector<Triangle>& solid)
{
    const auto id = static_cast<std::int32_t>(props_.size());
    Bounds box{};
    box.add(prop.at);
    const auto put = [&](const std::vector<ShapeFace>& from, const bool visible, std::vector<Triangle>& into)
    {
        for ( const ShapeFace& part : from )
        {
            Face own{};
            own.normal = prop.pose.TransformVector(part.normal);
            own.prop = id;
            own.mesh = part.mesh;
            own.polygon = part.polygon;
            own.opaque = visible;
            own.twoSided = visible && part.twoSided;
            own.material = part.material;
            const auto index = static_cast<std::int32_t>(faces_.size());
            faces_.push_back(own);
            std::vector<TVector> corners;
            corners.reserve(part.corners.size());
            for ( const TVector& corner : part.corners )
            {
                corners.push_back(prop.pose.TransformPoint(corner));
                box.add(corners.back());
            }
            for ( std::size_t i = 1; i + 1 < corners.size(); ++i )
            {
                if ( lengthOf(cross(less(corners[i], corners[0]), less(corners[i + 1], corners[0]))) > 1.0e-12 )
                {
                    into.push_back({ corners[0], corners[i], corners[i + 1], index });
                }
            }
        }
    };
    prop.solid = collide == 3;
    prop.drawn = (prop.flags & TF_INVISIBLE) == 0;
    if ( prop.drawn )
    {
        put(prop.shape->drawn, true, drawn);
    }
    if ( prop.solid && !prop.moves )
    {
        put(prop.shape->solid, false, solid);
    }
    if ( (collide == 1 || collide == 2) && !prop.moves )
    {
        balls_.push_back({ id, prop.at, prop.size });
        box.add({ prop.at.x - prop.size, prop.at.y - prop.size, prop.at.z - prop.size });
        box.add({ prop.at.x + prop.size, prop.at.y + prop.size, prop.at.z + prop.size });
    }
    prop.rooms = roomsAround(prop.room, box);
    prop.bounds = box;
    props_.push_back(std::move(prop));
}

bool Scene::neighbours(const std::int32_t one, const std::int32_t two) const
{
    if ( !validRoom(one) || !validRoom(two) )
    {
        return false;
    }
    const auto& surfaces = level_.sectors[static_cast<std::size_t>(one)].surfaces;
    return one == two || std::any_of(surfaces.begin(), surfaces.end(),
        [two](const Surface& surface) { return surface.adjoin && surface.adjoin->sector == two; });
}

void Scene::gather(const std::int32_t room, const Bounds& box, Nearby& nearby) const
{
    constexpr std::size_t kMaxNear = 64;
    nearby.rooms.assign(1, room);
    nearby.walls.clear();
    nearby.balls.clear();
    for ( std::size_t i = 0; i < nearby.rooms.size(); ++i )
    {
        rooms_.overlapping(roots_[static_cast<std::size_t>(nearby.rooms[i])], box,
            [&](const Triangle& triangle)
            {
                const Face& own = face(triangle);
                if ( !own.letsBodyPass )
                {
                    nearby.walls.push_back(&triangle);
                }
                else if ( nearby.rooms.size() < kMaxNear && validRoom(own.beyond)
                    && std::find(nearby.rooms.begin(), nearby.rooms.end(), own.beyond) == nearby.rooms.end() )
                {
                    nearby.rooms.push_back(own.beyond);
                }
            });
    }
    const auto here = [&](const std::int32_t prop)
    {
        return std::any_of(nearby.rooms.begin(), nearby.rooms.end(),
            [&](const std::int32_t in) { return touches(prop, in); });
    };
    solids_.overlapping(solidRoot_, box,
        [&](const Triangle& triangle)
        {
            if ( here(face(triangle).prop) )
            {
                nearby.walls.push_back(&triangle);
            }
        });
    for ( const Ball& ball : balls_ )
    {
        Bounds own{};
        own.add(ball.at);
        if ( own.grown(ball.radius).meets(box) && here(ball.prop) )
        {
            nearby.balls.push_back(&ball);
        }
    }
}

bool Scene::withinSize(const Face& face, const double distanceSqr) const
{
    if ( face.prop < 0 )
    {
        return true;
    }
    const double size = props_[static_cast<std::size_t>(face.prop)].size + kPlayerRadius;
    return distanceSqr < size * size;
}

bool Scene::passes(const Nearby& nearby, const TVector& from, const TVector& to) const
{
    const TVector way = less(to, from);
    for ( const Triangle* wall : nearby.walls )
    {
        // Like the game, stop only for faces the body moves toward from their front.
        const Face& own = face(*wall);
        if ( dot(way, own.normal) >= -1.0e-9 || dot(less(from, wall->a), own.normal) < -kTouch )
        {
            continue;
        }
        if ( segmentTriangleSqr(from, to, *wall) < kBody * kBody
            && (own.prop < 0
                || withinSize(own, segmentPointSqr(from, to, props_[static_cast<std::size_t>(own.prop)].at))) )
        {
            return false;
        }
    }
    return std::none_of(nearby.balls.begin(), nearby.balls.end(),
        [&](const Ball* ball)
        {
            const double apart = ball->radius + kBody;
            return dot(way, less(ball->at, from)) > 0.0 && segmentPointSqr(from, to, ball->at) < apart * apart;
        });
}

bool Scene::fits(const Nearby& nearby, const TVector& at, const double radius) const
{
    const auto touching = [&](const Triangle* wall)
    {
        const Face& own = face(*wall);
        return dot(less(at, wall->a), own.normal) >= 0.0 && pointTriangleSqr(at, *wall) < radius * radius
            && (own.prop < 0
                || withinSize(own, segmentPointSqr(at, at, props_[static_cast<std::size_t>(own.prop)].at)));
    };
    return std::none_of(nearby.walls.begin(), nearby.walls.end(), touching)
        && std::none_of(nearby.balls.begin(), nearby.balls.end(),
            [&](const Ball* ball) { return segmentPointSqr(at, at, ball->at) < ball->radius * ball->radius; });
}

std::int32_t Scene::roomAfter(const std::int32_t room, const TVector& from, const TVector& to) const
{
    const TVector way = less(to, from);
    const double length = lengthOf(way);
    if ( length <= kTouch )
    {
        return room;
    }
    const Path path = follow(room, from, along({}, way, 1.0 / length), length,
        [](const Face& opening) { return opening.letsBodyPass; },
        [](std::int32_t, double, double) { return false; });
    return path.end == Path::End::Reached ? path.room : -1;
}

Hit Scene::solidOnLine(
    const TVector& from, const TVector& direction, const double minimum, const double maximum) const
{
    return solids_.nearest(solidRoot_, from, direction, minimum, maximum,
        [&](const Triangle& candidate) { return dot(face(candidate).normal, direction) < 0.0; });
}

std::optional<Landing> Scene::drop(const std::int32_t room, const TVector& from) const
{
    const TVector down{ 0.0, 0.0, -1.0 };
    Hit prop = solidOnLine(from, down, 0.0, kFar);
    std::optional<Landing> found;
    const Path path = follow(room, from, down, kFar, [](const Face& opening) { return opening.letsBodyPass; },
        [&](const std::int32_t in, double, const double end)
        {
            while ( prop && prop.distance <= end )
            {
                const Face& own = face(solids_.triangle(prop.triangle));
                const TVector at = along(from, down, prop.distance);
                if ( touches(own.prop, in)
                    && withinSize(own, segmentPointSqr(at, at, props_[static_cast<std::size_t>(own.prop)].at)) )
                {
                    found = Landing{ at.z, own.normal.z, in };
                    return true;
                }
                prop = solidOnLine(from, down, prop.distance + kTouch, kFar);
            }
            return false;
        });
    if ( !found && path.end == Path::End::Stopped && path.face )
    {
        found = Landing{ from.z - path.distance, path.face->normal.z, path.room };
    }
    return found;
}

Lifted Scene::lift(const std::int32_t room, const TVector& from, const double wanted) const
{
    constexpr double kHeadroom = 0.03;
    const TVector up{ 0.0, 0.0, 1.0 };
    const double limit = wanted + kHeadroom;
    const Hit first = solidOnLine(from, up, 0.0, limit);
    Hit prop = first;
    double ceiling = limit;
    const Path path = follow(room, from, up, limit, [](const Face& opening) { return opening.letsBodyPass; },
        [&](const std::int32_t in, double, const double end)
        {
            while ( prop && prop.distance <= end )
            {
                if ( touches(face(solids_.triangle(prop.triangle)).prop, in) )
                {
                    ceiling = prop.distance;
                    return true;
                }
                prop = solidOnLine(from, up, prop.distance + kTouch, limit);
            }
            return false;
        });
    ceiling = std::min(ceiling, path.distance);
    const TVector at = along(from, up, std::clamp(ceiling - kHeadroom, 0.0, wanted));
    const std::int32_t end = roomAfter(room, from, at);
    return { at, end };
}

Depth Scene::depth(const std::int32_t room, const TVector& from) const
{
    const TVector up{ 0.0, 0.0, 1.0 };
    const Path path = follow(room, from, up, kFar,
        [&](const Face& opening)
        {
            return opening.letsBodyPass && validRoom(opening.beyond) && underwater(opening.beyond);
        },
        [](std::int32_t, double, double) { return false; });
    if ( path.end != Path::End::Stopped || !path.face )
    {
        return {};
    }
    return { path.distance, path.face->letsBodyPass };
}

bool Scene::seesPast(const std::int32_t room, const TVector& eye, const TVector& direction, const double limit,
    const std::int32_t prop, const double at) const
{
    // The rooms alone settle most lines, and tell where each model can show.
    std::array<std::pair<std::int32_t, double>, 64> stretches{};
    std::size_t count = 0;
    const Path path = follow(room, eye, direction, limit, [](const Face& opening) { return opening.letsSightPass; },
        [&](const std::int32_t in, double, const double end)
        {
            stretches[count++] = { in, end };
            return count == stretches.size();
        });
    if ( path.end != Path::End::Reached )
    {
        return false;
    }
    const auto roomAt = [&](const double distance)
    {
        std::size_t k = 0;
        while ( k + 1 < count && stretches[k].second < distance )
        {
            ++k;
        }
        return stretches[k].first;
    };
    if ( prop >= 0 && !touches(prop, roomAt(at)) )
    {
        return false;
    }
    return !drawn_.any(drawnRoot_, eye, direction, kTouch, limit,
        [&](const Triangle& candidate, const double distance)
        {
            const Face& own = face(candidate);
            return shows(own, direction) && touches(own.prop, roomAt(distance));
        });
}

std::pair<std::int32_t, double> Scene::backOnLine(
    const std::int32_t room, const TVector& eye, const TVector& direction, const double limit) const
{
    const Hit first = drawn_.nearest(drawnRoot_, eye, direction, kTouch, limit,
        [&](const Triangle& candidate) { return touches(face(candidate).prop, room); });
    // A wall or another model's front up to the same spot is what the player sees there.
    if ( !first || !seesPast(room, eye, direction, first.distance + kTouch) )
    {
        return { -1, limit };
    }
    return { face(drawn_.triangle(first.triangle)).prop, first.distance };
}

} // namespace sed::level::player_view
