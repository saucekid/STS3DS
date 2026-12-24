// Host tool: poses a skeleton with src/spine and prints its draw list as text, for tools/spine_pose.py to rasterise
// (previews, and the bounds the packer records).
//   spine_dump <skeleton dir> <animation|-> <time> [more times...]
// Output per time: "F <time>", then per drawn piece "D <page> <blend> r g b a <n>" and n lines "x y u v",
// then "I <indices...>".
#include "spine/spine.h"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>

static std::string slurp(const std::string& p) { std::ifstream f(p, std::ios::binary); std::stringstream s; s << f.rdbuf(); return s.str(); }

int main(int argc, char** argv) {
    if (argc < 4) { std::fprintf(stderr, "usage: spine_dump <dir> <anim|-> <time>...\n"); return 2; }
    std::string dir = argv[1], js = slurp(dir + "/skeleton.json"), at = slurp(dir + "/skeleton.atlas");
    spine::Atlas atlas; spine::SkeletonData data; std::string err;
    if (!atlas.parse(at.data(), at.size()) || !data.load(js.data(), js.size(), atlas, &err)) { std::fprintf(stderr, "load failed: %s\n", err.c_str()); return 1; }
    const spine::Animation* anim = std::string(argv[2]) == "-" ? nullptr : data.findAnimation(argv[2]);
    if (std::string(argv[2]) != "-" && !anim) { std::fprintf(stderr, "no animation %s\n", argv[2]); return 1; }
    spine::Skeleton sk(data);
    std::printf("P");
    for (size_t i = 0; i < atlas.pages.size(); i++) std::printf(" %s", atlas.pages[i].c_str());
    std::printf("\nA %.4f\n", anim ? anim->duration : 0.0f);
    for (int k = 3; k < argc; k++) {
        float t = (float)std::atof(argv[k]);
        sk.pose(anim, t);
        std::printf("F %.4f\n", t);
        for (const spine::DrawItem& it : sk.drawList()) {
            std::printf("D %d %d %.4f %.4f %.4f %.4f %d\n", it.page, (int)it.blend, it.color.r, it.color.g, it.color.b, it.color.a, it.vertexCount);
            for (int v = 0; v < it.vertexCount; v++)
                std::printf("%.3f %.3f %.5f %.5f\n", sk.world[(it.firstVertex + v) * 2], sk.world[(it.firstVertex + v) * 2 + 1], it.attachment->uvs[v * 2], it.attachment->uvs[v * 2 + 1]);
            std::printf("I");
            if (it.attachment->type == spine::AttachmentType::Region) std::printf(" 0 1 2 0 2 3");
            else for (uint16_t i : it.attachment->triangles) std::printf(" %u", i);
            std::printf("\n");
        }
    }
    return 0;
}
