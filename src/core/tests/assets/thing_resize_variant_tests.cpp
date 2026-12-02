#include "sed/assets/thing_resize_variant.hpp"

#include "sed/assets/3do.hpp"
#include "sed/assets/cog_compiler.hpp"
#include "sed/assets/key.hpp"
#include "sed/assets/native_model_document.hpp"
#include "sed/assets/pup.hpp"
#include "sed/assets/snd.hpp"
#include "sed/assets/tpl.hpp"
#include "sed/assets/wav.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace
{

int g_failures = 0;

void check(const bool cond, const std::string& msg)
{
    if ( !cond )
    {
        ++g_failures;
        std::cerr << "FAIL: " << msg << '\n';
    }
}

bool nearEq(const double a, const double b, const double eps = 1e-5)
{
    return std::abs(a - b) <= eps;
}

std::vector<std::byte> makeTestPcm16Wav(const std::uint32_t sampleRate, const std::vector<std::int16_t>& samples)
{
    const std::uint16_t channels = 1;
    const std::uint16_t bitsPerSample = 16;
    const std::uint16_t blockAlign = channels * (bitsPerSample / 8u);
    const std::uint32_t byteRate = sampleRate * blockAlign;
    const std::uint32_t dataBytes = static_cast<std::uint32_t>(samples.size() * sizeof(std::int16_t));
    const std::uint32_t riffSize = 36u + dataBytes;

    std::vector<std::byte> out;
    out.reserve(44u + dataBytes);
    auto putTag = [&](const char (&tag)[5])
    {
        for ( int i = 0; i < 4; ++i )
        {
            out.push_back(static_cast<std::byte>(static_cast<unsigned char>(tag[i])));
        }
    };
    auto put16 = [&](const std::uint16_t v)
    {
        out.push_back(static_cast<std::byte>(v & 0xFFu));
        out.push_back(static_cast<std::byte>((v >> 8u) & 0xFFu));
    };
    auto put32 = [&](const std::uint32_t v)
    {
        out.push_back(static_cast<std::byte>(v & 0xFFu));
        out.push_back(static_cast<std::byte>((v >> 8u) & 0xFFu));
        out.push_back(static_cast<std::byte>((v >> 16u) & 0xFFu));
        out.push_back(static_cast<std::byte>((v >> 24u) & 0xFFu));
    };

    putTag("RIFF");
    put32(riffSize);
    putTag("WAVE");
    putTag("fmt ");
    put32(16u);
    put16(1u); // PCM
    put16(channels);
    put32(sampleRate);
    put32(byteRate);
    put16(blockAlign);
    put16(bitsPerSample);
    putTag("data");
    put32(dataBytes);
    for ( const std::int16_t s : samples )
    {
        put16(static_cast<std::uint16_t>(s));
    }
    return out;
}

void writeTextFile(const std::filesystem::path& path, const std::string& content)
{
    std::filesystem::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(content.data(), static_cast<std::streamsize>(content.size()));
}

void writeBinFile(const std::filesystem::path& path, const std::vector<std::byte>& content)
{
    std::filesystem::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(content.data()), static_cast<std::streamsize>(content.size()));
}

std::string makeTwoLodHierarchical3do()
{
    return R"3DO(SECTION: HEADER
3DO 2.1

SECTION: MODELRESOURCE

MATERIALS 1
0: st_armor.mat

SECTION: GEOMETRYDEF

RADIUS 0.14
INSERT OFFSET 0 0 0.12
GEOSETS 2
GEOSET 0
MESHES 2

MESH 0
NAME torso
RADIUS 0.08
GEOMETRYMODE 4
LIGHTINGMODE 3
TEXTUREMODE 1

VERTICES 3
0: -0.04 0 0 1 1 1 1
1: 0.04 0 0 1 1 1 1
2: 0 0.04 0.08 1 1 1 1

TEXTURE VERTICES 3
0: 0 0
1: 16 0
2: 8 16

VERTEX NORMALS
0: 0 -1 0
1: 0 -1 0
2: 0 -1 0

FACES 1
0: 0 0x0 4 3 1 0 3 0, 0 1, 1 2, 2

FACE NORMALS
0: 0 -1 0

MESH 1
NAME rleg
RADIUS 0.06
GEOMETRYMODE 4
LIGHTINGMODE 3
TEXTUREMODE 1

VERTICES 3
0: -0.02 0 0 1 1 1 1
1: 0.02 0 0 1 1 1 1
2: 0 0.02 -0.07 1 1 1 1

TEXTURE VERTICES 3
0: 0 0
1: 8 0
2: 4 8

VERTEX NORMALS
0: 0 -1 0
1: 0 -1 0
2: 0 -1 0

FACES 1
0: 0 0x0 4 3 1 0 3 0, 0 1, 1 2, 2

FACE NORMALS
0: 0 -1 0

GEOSET 1
MESHES 1

MESH 0
NAME torso_lod1
RADIUS 0.08
GEOMETRYMODE 4
LIGHTINGMODE 3
TEXTUREMODE 1

VERTICES 3
0: -0.04 0 0 1 1 1 1
1: 0.04 0 0 1 1 1 1
2: 0 0.03 0.07 1 1 1 1

TEXTURE VERTICES 3
0: 0 0
1: 16 0
2: 8 16

VERTEX NORMALS
0: 0 -1 0
1: 0 -1 0
2: 0 -1 0

FACES 1
0: 0 0x0 4 3 1 0 3 0, 0 1, 1 2, 2

FACE NORMALS
0: 0 -1 0

SECTION: HIERARCHYDEF

HIERARCHY NODES 2
0: 0x0 0x1 0 -1 1 -1 1 0 0 0 0 0 0 0 0 0 torso
1: 0x0 0x1 1 0 -1 -1 0 0.02 0 -0.06 0 0 0 0 0 0.01 rleg
)3DO";
}

std::string makeSimpleBolt3do()
{
    return R"3DO(SECTION: HEADER
3DO 2.1

SECTION: MODELRESOURCE

MATERIALS 1
0: bolt.mat

SECTION: GEOMETRYDEF

RADIUS 0.02
INSERT OFFSET 0 0 0
GEOSETS 1
GEOSET 0
MESHES 1

MESH 0
NAME bolt
RADIUS 0.02
GEOMETRYMODE 4
LIGHTINGMODE 0
TEXTUREMODE 1

VERTICES 3
0: -0.01 0 0 1 1 1 1
1: 0.01 0 0 1 1 1 1
2: 0 0.05 0 1 1 1 1

TEXTURE VERTICES 3
0: 0 0
1: 8 0
2: 4 8

VERTEX NORMALS
0: 0 0 1
1: 0 0 1
2: 0 0 1

FACES 1
0: 0 0x0 4 0 1 0 3 0, 0 1, 1 2, 2

FACE NORMALS
0: 0 0 1

SECTION: HIERARCHYDEF

HIERARCHY NODES 1
0: 0x0 0x1 0 -1 -1 -1 0 0 0 0 0 0 0 0 0 0 bolt
)3DO";
}

struct TestFixture
{
    std::filesystem::path assetRoot;
    std::filesystem::path projectOut;
    sed::assets::ResourceLocator locator;
    sed::assets::Templates templates;
    sed::Level level;
    std::vector<std::byte> rawWavBytes;

    TestFixture()
    {
        const auto base = std::filesystem::temp_directory_path() / "red_thing_resize_variant_test";
        std::filesystem::remove_all(base);
        assetRoot = base / "stock";
        projectOut = base / "project";
        std::filesystem::create_directories(assetRoot);
        std::filesystem::create_directories(projectOut);

        writeTextFile(assetRoot / "3do" / "st.3do", makeTwoLodHierarchical3do());
        writeTextFile(assetRoot / "3do" / "str0.3do", makeSimpleBolt3do());
        writeTextFile(assetRoot / "3do" / "strp.3do", makeSimpleBolt3do());

        sed::assets::KeyFile key{};
        key.flags = 0;
        key.type = 0x1;
        key.frames = 10;
        key.fps = 24.0;
        key.joints = 2;
        sed::assets::KeyNode n0{};
        n0.nodeIndex = 0;
        n0.meshName = "torso";
        n0.entries.push_back({ "0:", 0.0, 1u, { 0.0, 0.0, 0.02 }, { 0.0, 15.0, 0.0 }, { 0.0, 0.01, 0.0 }, { 0.0, 1.5, 0.0 } });
        n0.entries.push_back({ "1:", 5.0, 0u, { 0.0, 0.05, 0.02 }, { 0.0, 22.5, 0.0 }, { 0.0, 0.0, 0.0 }, { 0.0, 0.0, 0.0 } });
        key.nodes.push_back(n0);
        writeTextFile(assetRoot / "3do" / "key" / "stwalk.key", sed::assets::saveToKEYText(key));

        const std::string pupText =
            "MODE=0\n"
            "   walk   stwalk.key   0x1   0   3\n"
            "   joints\n"
            "      0=0\n"
            "   end\n"
            "end\n";
        writeTextFile(assetRoot / "misc" / "pup" / "st.pup", pupText);

        rawWavBytes = makeTestPcm16Wav(22050u, { 0, 8192, -8192, 16384, -16384, 4096, -4096, 0 });
        writeBinFile(assetRoot / "sound" / "stfire.wav", rawWavBytes);

        sed::assets::SoundClassFile snd{};
        snd.entries.push_back({ "fire1", "stfire.wav", 0x40u, 0.5f, 3.0f, 1.0f });
        writeTextFile(assetRoot / "misc" / "snd" / "st.snd", sed::assets::saveToSoundClassText(snd));

        const std::string aiText =
            "alignment=-1.0, rank=0.5, fov=180, maxstep=0.2, sightdist=5.0, heardist=3.0\n"
            "LookForTarget 500 180 4.0\n"
            "PrimaryFire 1000 0.8 0 2 0.5 3.5 0\n"
            "CircleStrafe 500 0.5 1.2\n";
        writeTextFile(assetRoot / "misc" / "ai" / "stdefault.ai", aiText);

        const std::string dropCog =
            "symbols\n"
            "message killed\n"
            "template powerup=+strifle local\n"
            "int dummy=0 local\n"
            "end\n"
            "code\n"
            "killed:\n"
            "   dummy = CreateThing(powerup, GetSenderRef());\n"
            "   return;\n"
            "end\n";
        writeTextFile(assetRoot / "cog" / "actor_st.cog", dropCog);

        locator.addRoot(assetRoot);

        // Populate base templates
        auto addTpl = [&](const std::string& name, const std::string& parent, std::initializer_list<std::pair<std::string_view, std::string_view>> kv)
        {
            sed::ThingTemplate t{};
            t.name = name;
            t.parent = parent;
            for ( const auto& [k, v] : kv )
            {
                t.values.push_back(sed::deserializeTplValue(k, v));
            }
            templates.addOrUpdate(t, true);
        };

        addTpl("_actor", "none", {
            { "type", "actor" },
            { "size", "0.065" },
            { "movesize", "0.065" },
            { "height", "0.24" },
            { "eyeoffset", "(0/0/0.04)" },
            { "weaponoffset", "(0.01/0.05/0.03)" },
            { "health", "30" },
            { "maxhealth", "30" },
        });
        addTpl("_weapon", "none", {
            { "type", "weapon" },
            { "collide", "1" },
            { "move", "physics" },
        });
        addTpl("_explosion", "none", {
            { "type", "explosion" },
        });
        addTpl("_powerup", "none", {
            { "type", "powerup" },
            { "size", "0.04" },
            { "movesize", "0.04" },
        });
        addTpl("+strifle", "_powerup", {
            { "model3d", "strp.3do" },
        });
        addTpl("+lasexp", "_explosion", {
            { "damage", "25" },
            { "blastradius", "0.5" },
            { "force", "40" },
            { "size", "0.1" },
            { "elementsize", "0.02" },
        });
        addTpl("+stlaser", "_weapon", {
            { "model3d", "str0.3do" },
            { "size", "0.01" },
            { "movesize", "0.01" },
            { "vel", "(0/6/0)" },
            { "explode", "+lasexp" },
        });
        addTpl("stormtrooper", "_actor", {
            { "model3d", "st.3do" },
            { "puppet", "st.pup" },
            { "soundclass", "st.snd" },
            { "aiclass", "stdefault.ai" },
            { "weapon", "+stlaser" },
            { "cog", "actor_st.cog" },
        });

        level.kind = sed::ProjectType::JKDF2;
        sed::Thing& placed = level.newThing();
        placed.templateName = "stormtrooper";
        placed.name = "stormtrooper";
        placed.x = 1.0;
        placed.y = 2.0;
        placed.z = 0.12; // Floor at z = 0.0 (supportHeight = 0.12: rleg pivot z=-0.06 + v2.z=-0.06 => -0.12)
    }
};

const sed::TplValue* tplField(const sed::ThingTemplate& t, std::string_view key)
{
    for ( const auto& v : t.values )
    {
        if ( v.name == key )
        {
            return &v;
        }
    }
    return nullptr;
}

void testScale2xAndHalfxFullFamily()
{
    TestFixture fx{};

    // 1. Test 2.0x scaling
    sed::assets::ThingResizeOptions opt2{};
    opt2.scale = 2.0;
    const auto plan2 = sed::assets::planScaledThingFamily(fx.level, fx.templates, fx.locator, 0, opt2);
    check(plan2.ok, "2.0x plan succeeds: " + plan2.error);
    check(plan2.derivedTemplateName == "stormtrooper_2x", "derived template named stormtrooper_2x");
    check(nearEq(plan2.supportHeight, 0.12), "bind-pose support height is 0.12 JKU");
    check(nearEq(plan2.deltaZ, 0.12) && nearEq(plan2.groundedPosition.z, 0.24), "2.0x shifts z from 0.12 to 0.24 so feet stay at z=0");

    const auto receipt2 = sed::assets::applyScaledThingFamily(fx.level, fx.templates, plan2, fx.projectOut);
    check(receipt2.ok, "2.0x apply succeeds: " + receipt2.error);
    check(fx.level.things[0].templateName == "stormtrooper_2x", "Thing switched to stormtrooper_2x");
    check(nearEq(fx.level.things[0].z, 0.24), "Placed Thing z updated to 0.24");

    // Verify stock template was NOT mutated
    const auto* stockSt = fx.templates.find("stormtrooper");
    check(stockSt != nullptr && tplField(*stockSt, "model3d")->asString() == "st.3do", "stock stormtrooper template untouched");

    // Verify derived actor template fields
    const auto* st2 = fx.templates.find("stormtrooper_2x");
    check(st2 != nullptr, "stormtrooper_2x registered in Templates");
    if ( st2 )
    {
        check(nearEq(std::stod(tplField(*st2, "size")->asString()), 0.13), "actor size scaled 2x");
        check(nearEq(std::stod(tplField(*st2, "movesize")->asString()), 0.13), "actor movesize scaled 2x");
        check(nearEq(std::stod(tplField(*st2, "height")->asString()), 0.48), "actor height scaled 2x");
        check(nearEq(std::stod(tplField(*st2, "health")->asString()), 60.0), "actor health scaled 2x");
        check(tplField(*st2, "eyeoffset")->asString() == "(0/0/0.08)", "eyeoffset scaled 2x");
        check(tplField(*st2, "weaponoffset")->asString() == "(0.02/0.1/0.06)", "weaponoffset scaled 2x");
    }

    // Verify scaled 3DO preserves BOTH LODs, scales hierarchy pivots/positions, and keeps grounded foot Z = 0!
    const auto st2ModelPath = fx.projectOut / "3do" / "st_2x.3do";
    check(std::filesystem::exists(st2ModelPath), "st_2x.3do staged");
    {
        std::ifstream in(st2ModelPath, std::ios::binary);
        const std::string modelSrc((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        const auto geosets = sed::assets::readModelGeosets(modelSrc);
        check(geosets.size() == 2, "both LOD geosets preserved by default");
        check(nearEq(geosets[0].radius, 0.28), "3DO RADIUS scaled 2x");
        check(nearEq(geosets[0].insertOffset.z, 0.24), "3DO INSERT OFFSET scaled 2x");
        check(nearEq(geosets[0].nodes[1].position.z, -0.12), "HNode position scaled 2x");
        check(nearEq(geosets[0].nodes[1].pivot.z, 0.02), "HNode pivot scaled 2x");
        check(nearEq(geosets[1].meshes[0].vertices[0].x, -0.08), "LOD1 vertex scaled 2x");

        const auto bindPose = sed::assets::loadFrom3DO(st2ModelPath, { .lod = 0, .applyHierarchyTransforms = true });
        double minBindZ = 1e9;
        for ( const auto& m : bindPose.meshes )
        {
            for ( const auto& v : m.vertices )
            {
                minBindZ = std::min(minBindZ, v.z);
            }
        }
        check(nearEq(fx.level.things[0].z + minBindZ, 0.0), "2.0x world foot Z invariant == 0.0 exactly");
    }

    // Verify PUP & KEY (fps 24 -> 12, position & dPosition scaled 2x, rotation untouched)
    const auto key2 = sed::assets::loadFromKEY(fx.projectOut / "3do" / "key" / "stwalk_2x.key");
    check(nearEq(key2.fps, 12.0), "2.0x KEY fps scaled to 12.0");
    check(nearEq(key2.nodes[0].entries[1].position.y, 0.10), "KEY position scaled 2x");
    check(nearEq(key2.nodes[0].entries[0].dPosition.y, 0.02), "KEY dPosition scaled 2x");
    check(nearEq(key2.nodes[0].entries[0].rotation.y, 15.0) && nearEq(key2.nodes[0].entries[0].dRotation.y, 1.5),
        "KEY rotations untouched");

    const auto pup2 = sed::assets::loadFromPUP(fx.projectOut / "misc" / "pup" / "st_2x.pup");
    check(pup2.keys.size() == 1 && pup2.keys[0] == "stwalk_2x.key", "PUP remapped to stwalk_2x.key");

    // Verify SND radii & WAV sample rate (22050 -> 11025) with zero PCM sample requantization
    const auto snd2 = sed::assets::loadFromSoundClass(fx.projectOut / "misc" / "snd" / "st_2x.snd");
    check(snd2.entries.size() == 1 && nearEq(snd2.entries[0].minRadius, 1.0) && nearEq(snd2.entries[0].maxRadius, 6.0),
        "SND minRadius/maxRadius scaled 2x");
    {
        std::ifstream wavIn(fx.projectOut / "sound" / "stfire_2x.wav", std::ios::binary);
        const std::string wavStr((std::istreambuf_iterator<char>(wavIn)), std::istreambuf_iterator<char>());
        const auto span = std::as_bytes(std::span<const char>(wavStr.data(), wavStr.size()));
        const auto decodedOrig = sed::assets::decodePcmWave(fx.rawWavBytes);
        const auto decodedNew = sed::assets::decodePcmWave(span);
        check(decodedNew.has_value() && decodedNew->sampleRate == 11025u, "2.0x WAV sample rate rewritten to 11025 Hz");
        check(decodedOrig.has_value() && decodedNew.has_value() && decodedOrig->samples == decodedNew->samples,
            "WAV PCM samples have zero requantization loss");
    }

    // Verify AI distances, projectile (speed unchanged!), explosion, and drop COG
    {
        std::ifstream aiIn(fx.projectOut / "misc" / "ai" / "stdefault_2x.ai");
        const std::string aiStr((std::istreambuf_iterator<char>(aiIn)), std::istreambuf_iterator<char>());
        check(aiStr.find("maxstep=0.4") != std::string::npos && aiStr.find("sightdist=10") != std::string::npos,
            "AI maxstep and sightdist scaled 2x");
        check(aiStr.find("PrimaryFire 1000 0.8 0 2 1 7 0") != std::string::npos,
            "AI PrimaryFire engagement distances scaled 2x");
    }
    const auto* proj2 = fx.templates.find("+stlaser_2x");
    check(proj2 != nullptr, "projectile +stlaser_2x cloned");
    if ( proj2 )
    {
        check(nearEq(std::stod(tplField(*proj2, "size")->asString()), 0.02), "projectile size scaled 2x");
        check(tplField(*proj2, "vel")->asString() == "(0/6/0)", "projectile velocity unchanged");
        check(tplField(*proj2, "explode")->asString() == "+lasexp_2x", "projectile points to +lasexp_2x");
    }
    const auto* exp2 = fx.templates.find("+lasexp_2x");
    check(exp2 != nullptr && nearEq(std::stod(tplField(*exp2, "damage")->asString()), 50.0)
        && nearEq(std::stod(tplField(*exp2, "blastradius")->asString()), 1.0)
        && nearEq(std::stod(tplField(*exp2, "force")->asString()), 80.0),
        "explosion damage/blastradius/force scaled 2x");
    check(fx.templates.find("+strifle_2x") != nullptr && std::filesystem::exists(fx.projectOut / "cog" / "actor_st_2x.cog"),
        "actor drop COG and pickup template cloned");

    // 2. Test 0.5x scaling on a fresh Thing in the same fixture
    sed::Thing& tiny = fx.level.newThing();
    tiny.templateName = "stormtrooper";
    tiny.x = -1.0;
    tiny.y = 0.0;
    tiny.z = 0.12;

    sed::assets::ThingResizeOptions optHalf{};
    optHalf.scale = 0.5;
    optHalf.scaleHealth = false;
    const auto planHalf = sed::assets::planScaledThingFamily(fx.level, fx.templates, fx.locator, 1, optHalf);
    check(planHalf.ok, "0.5x plan succeeds: " + planHalf.error);
    check(nearEq(planHalf.groundedPosition.z, 0.06), "0.5x shifts z from 0.12 to 0.06 so feet stay at z=0");

    const auto recHalf = sed::assets::applyScaledThingFamily(fx.level, fx.templates, planHalf, fx.projectOut);
    check(recHalf.ok, "0.5x apply succeeds");

    const auto* stHalf = fx.templates.find("stormtrooper_0_5x");
    check(stHalf != nullptr && tplField(*stHalf, "health") == nullptr, "scaleHealth=false leaves inherited health untouched");
    const auto keyHalf = sed::assets::loadFromKEY(fx.projectOut / "3do" / "key" / "stwalk_0_5x.key");
    check(nearEq(keyHalf.fps, 48.0), "0.5x KEY fps scaled to 48.0");
    {
        std::ifstream wavIn(fx.projectOut / "sound" / "stfire_0_5x.wav", std::ios::binary);
        const std::string wavStr((std::istreambuf_iterator<char>(wavIn)), std::istreambuf_iterator<char>());
        const auto decoded = sed::assets::decodePcmWave(std::as_bytes(std::span<const char>(wavStr.data(), wavStr.size())));
        check(decoded.has_value() && decoded->sampleRate == 44100u, "0.5x WAV sample rate rewritten to 44100 Hz");
    }
}

void test8xClampsAndRefusalsAndCreateOnly()
{
    TestFixture fx{};

    // 8.0x scale: playback clamped to 4.0x (fps * 0.25, wav / 4.0), explosion capped at 4.0x, visual debris at 8.0x
    sed::assets::ThingResizeOptions opt8{};
    opt8.scale = 8.0;
    opt8.collapseToLod0WhenEnlarged = true;
    const auto plan8 = sed::assets::planScaledThingFamily(fx.level, fx.templates, fx.locator, 0, opt8);
    check(plan8.ok, "8.0x plan succeeds: " + plan8.error);
    check(nearEq(plan8.clampedPlaybackScale, 4.0) && nearEq(plan8.explosionCapScale, 4.0), "8.0x clamps playback & blast to 4.0x");

    const auto rec8 = sed::assets::applyScaledThingFamily(fx.level, fx.templates, plan8, fx.projectOut);
    check(rec8.ok, "8.0x apply succeeds");

    {
        std::ifstream in(fx.projectOut / "3do" / "st_8x.3do", std::ios::binary);
        const std::string src((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        const auto geosets = sed::assets::readModelGeosets(src);
        check(geosets.size() == 1, "collapseToLod0WhenEnlarged collapses 8x 3DO to 1 geoset");
    }

    const auto key8 = sed::assets::loadFromKEY(fx.projectOut / "3do" / "key" / "stwalk_8x.key");
    check(nearEq(key8.fps, 6.0), "8.0x KEY fps clamped at 0.25x (24 -> 6)");
    {
        std::ifstream wavIn(fx.projectOut / "sound" / "stfire_8x.wav", std::ios::binary);
        const std::string wavStr((std::istreambuf_iterator<char>(wavIn)), std::istreambuf_iterator<char>());
        const auto decoded = sed::assets::decodePcmWave(std::as_bytes(std::span<const char>(wavStr.data(), wavStr.size())));
        check(decoded.has_value() && decoded->sampleRate == 5513u, "8.0x WAV rate clamped at round(22050 / 4.0) = 5513 Hz");
    }
    const auto* exp8 = fx.templates.find("+lasexp_8x");
    check(exp8 != nullptr
        && nearEq(std::stod(tplField(*exp8, "damage")->asString()), 100.0)
        && nearEq(std::stod(tplField(*exp8, "blastradius")->asString()), 2.0)
        && nearEq(std::stod(tplField(*exp8, "force")->asString()), 160.0)
        && nearEq(std::stod(tplField(*exp8, "size")->asString()), 0.8),
        "8.0x explosion blast capped at 4.0x while visual size scales 8.0x");

    // Create-only staging refusal: re-applying the exact same plan must refuse to overwrite existing files!
    const auto recDup = sed::assets::applyScaledThingFamily(fx.level, fx.templates, plan8, fx.projectOut);
    check(!recDup.ok && recDup.errorCode == "fileAlreadyExists", "create-only staging refuses overwriting existing files");

    // Collision-free suffix when planning a second 8.0x variant with projectOut mounted in locator
    fx.locator.addRoot(fx.projectOut);
    const auto plan8b = sed::assets::planScaledThingFamily(fx.level, fx.templates, fx.locator, 0, opt8);
    check(plan8b.ok && plan8b.derivedTemplateName != "stormtrooper_8x", "collision-free template & asset suffix generated");

    // Out-of-range sample rate refusal (< 1000 Hz)
    TestFixture lowWavFx{};
    writeBinFile(lowWavFx.assetRoot / "sound" / "stfire.wav", makeTestPcm16Wav(2000u, { 0, 1000, -1000, 0 }));
    const auto badWavPlan = sed::assets::planScaledThingFamily(lowWavFx.level, lowWavFx.templates, lowWavFx.locator, 0, opt8);
    check(!badWavPlan.ok && badWavPlan.errorCode == "wavSampleRateOutOfRange",
        "WAV sample rate < 1000 Hz refused cleanly");

    // Out-of-range scale factor refusal
    sed::assets::ThingResizeOptions badScale{};
    badScale.scale = 32.0;
    const auto badScalePlan = sed::assets::planScaledThingFamily(fx.level, fx.templates, fx.locator, 0, badScale);
    check(!badScalePlan.ok && badScalePlan.errorCode == "invalidScale", "scale > 16.0 refused cleanly");
}

} // namespace

int main()
{
    testScale2xAndHalfxFullFamily();
    test8xClampsAndRefusalsAndCreateOnly();
    return g_failures == 0 ? 0 : 1;
}
