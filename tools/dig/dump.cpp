// Writes a soldier and his digging (skinned::delve) as text for dig.py: his mesh, and at every key of the stroke the spade
// and every bone. Built and run by dig.py.   dump MODEL.bin OUT.json
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>

#include "../../game/render/skinned.h"

using namespace illyria::game::skinned;

int main(int argc, char** argv) {
    if (argc < 3) return 2;
    std::ifstream f(argv[1], std::ios::binary);
    const std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(f)), {});
    Model m;
    if (!parse(bytes.data(), bytes.size(), m) || !m.handed) return std::fprintf(stderr, "not a man\n"), 1;
    FILE* o = std::fopen(argv[2], "w");
    const Lod& lod = m.lods.front();
    const size_t n = lod.vertices.size() / kVertexBytes;
    std::fprintf(o, "{\"bones\":%d,\"height\":%g,\"v\":[", m.bones, m.height);
    for (size_t i = 0; i < n; ++i) {
        const uint8_t* p = lod.vertices.data() + i * kVertexBytes;
        float at[3];
        uint16_t uv[2];
        std::memcpy(at, p, 12), std::memcpy(uv, p + 16, 4);
        std::fprintf(o, "%s[%.5f,%.5f,%.5f,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d]", i ? "," : "", at[0], at[1], at[2], uv[0], uv[1], p[20], p[21], p[22], p[23], p[24], p[25], p[26], p[27]);
    }
    std::fprintf(o, "],\"t\":[");
    for (size_t i = 0; i < lod.indices.size(); ++i) std::fprintf(o, "%s%d", i ? "," : "", lod.indices[i]);
    std::fprintf(o, "],\"cuts\":[");
    for (int k = 0; k < m.bones; ++k)
        std::fprintf(o, "%s[%d,%d,%g,%g,%g,%g]", k ? "," : "", m.cuts[k].part, m.cuts[k].root, m.cuts[k].joint[0], m.cuts[k].joint[1], m.cuts[k].joint[2], m.above.empty() ? 0.0f : m.above[static_cast<size_t>(k)]);
    std::fprintf(o, "],\"rootOf\":[");
    for (int k = 0; k < kParts; ++k) std::fprintf(o, "%s%d", k ? "," : "", m.rootOf[k]);
    std::fprintf(o, "],\"limbs\":[");
    for (int s = 0; s < 2; ++s) {
        const Model::Limb& l = m.limbs[s];
        std::fprintf(o, "%s{\"wrist\":[%g,%g,%g],\"grip\":[%g,%g,%g],\"ankle\":[%g,%g,%g],\"to\":%d}", s ? "," : "", l.wrist[0], l.wrist[1], l.wrist[2], l.grip[0], l.grip[1], l.grip[2], l.ankle[0], l.ankle[1], l.ankle[2], l.fingersTo);
    }
    std::fprintf(o, "],\"frames\":[");
    std::vector<float> pose(static_cast<size_t>(m.bones) * kPoseFloats);
    constexpr int kFrames = 100;  // (a stroke: a frame is a hundredth of it)
    for (int i = 0; i <= kFrames; ++i) {
        Spade s;
        std::fill(pose.begin(), pose.end(), 0.0f);
        delve(m, i == kFrames ? 0.0f : static_cast<float>(i) / kFrames, 0, 1, 1, pose.data(), s);
        std::fprintf(o, "%s{\"edge\":[%g,%g,%g],\"butt\":[%g,%g,%g],\"face\":[%g,%g,%g],\"pose\":[", i ? "," : "", s.edge[0], s.edge[1], s.edge[2], s.butt[0], s.butt[1], s.butt[2], s.face[0], s.face[1], s.face[2]);
        for (size_t k = 0; k < pose.size(); ++k) std::fprintf(o, "%s%.5g", k ? "," : "", pose[k]);
        std::fprintf(o, "]}");
    }
    std::fprintf(o, "]}\n");
    std::fclose(o);
}
