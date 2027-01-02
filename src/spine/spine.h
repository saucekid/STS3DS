// STS3DS's own evaluator for the game's Spine 3.4 skeletons (JSON + libGDX atlas): bones with their inheritance flags,
// IK, transform and path constraints, region / mesh / path attachments, and the animation timelines the creatures use
// (rotate, translate, scale, shear, attachment, colour, deform, draw order, IK, transform and path constraint values).
// Written from the Spine JSON format and checked as a black box against the game's runtime (tools/gen_golden_spine.sh,
// tests/host/test_spine.cpp). No platform code: the 3DS renderer (src/gfx/spine_render.*) draws what pose() leaves.
//
// Poses are stateless: pose(anim, t) is the setup pose plus the animation at time t. A looping track in the game keeps
// last-loop values before an animation's first key; pose() does the same by using the last key there.
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace spine {

struct JsonValue;
struct Atlas;

struct Color { float r = 1, g = 1, b = 1, a = 1; };
enum class Blend : uint8_t { Normal, Additive, Multiply, Screen };

struct AtlasRegion {
    std::string name;
    int page = 0;
    int x = 0, y = 0, w = 0, h = 0;         // packed size (unrotated), position on the page
    int origW = 0, origH = 0;               // before whitespace stripping
    float offX = 0, offY = 0;               // stripped margin, from the bottom-left
    bool rotate = false;                    // stored turned 90 degrees on the page
    int texX = -1, texY = 0, texW = 0, texH = 0;  // STS3DS repack: the stored rectangle on the page (else xy and size)
    // Page-normalised corners of the stored rectangle.
    void uv(const Atlas& a, float& u, float& v, float& u2, float& v2) const;
};
struct Atlas {
    std::vector<std::string> pages;          // file names
    std::vector<int> pageW, pageH;
    std::vector<AtlasRegion> regions;
    const AtlasRegion* find(const std::string& name) const;
    bool parse(const char* text, size_t len);
};

struct BoneData {
    std::string name;
    int parent = -1;
    float length = 0, x = 0, y = 0, rotation = 0, scaleX = 1, scaleY = 1, shearX = 0, shearY = 0;
    bool inheritRotation = true, inheritScale = true;
};

enum class AttachmentType : uint8_t { Region, Mesh, Path, BoundingBox };

struct Attachment {
    AttachmentType type = AttachmentType::Region;
    std::string name, path;
    Color color;
    // Region: the four corners in bone space (BL, UL, UR, BR) and their texture coordinates.
    float offset[8] = {};
    // Mesh and path: Spine vertex data. bones empty = unweighted (x, y pairs); else per vertex
    // [count, bone...] in bones and [x, y, weight] triples in vertices.
    std::vector<int> bones;
    std::vector<float> vertices;
    int worldVerticesLength = 0;
    std::vector<float> uvs;                 // per vertex (region: 4), page-normalised, v down from the top of the page
    std::vector<uint16_t> triangles;
    int page = -1;
    // Path
    bool closed = false, constantSpeed = true;
    std::vector<float> lengths;
};

struct SlotData {
    std::string name;
    int bone = 0;
    Color color;
    std::string attachment;
    Blend blend = Blend::Normal;
};

struct IkData { std::string name; std::vector<int> bones; int target = 0; float mix = 1; int bendDirection = 1; };
struct TransformData {
    std::string name; std::vector<int> bones; int target = 0;
    float offsetRotation = 0, offsetX = 0, offsetY = 0, offsetScaleX = 0, offsetScaleY = 0, offsetShearY = 0;
    float rotateMix = 1, translateMix = 1, scaleMix = 1, shearMix = 1;
};
enum class PositionMode : uint8_t { Fixed, Percent };
enum class SpacingMode : uint8_t { Length, Fixed, Percent };
enum class RotateMode : uint8_t { Tangent, Chain, ChainScale };
struct PathData {
    std::string name; std::vector<int> bones; int target = 0;   // target: a slot
    PositionMode positionMode = PositionMode::Percent; SpacingMode spacingMode = SpacingMode::Length;
    RotateMode rotateMode = RotateMode::Tangent;
    float offsetRotation = 0, position = 0, spacing = 0, rotateMix = 1, translateMix = 1;
};

// A keyframed timeline. frames: time-major, `stride` floats per key (time first). curves: per key but the last,
// 19 floats (type, then nine bezier samples x, y) as the 3.4 runtime approximates them.
struct Timeline {
    enum Kind : uint8_t { Rotate, Translate, Scale, Shear, Attachment, Color, Deform, DrawOrder, Ik, Transform,
                          PathPosition, PathSpacing, PathMix } kind;
    int index = 0;                           // bone, slot or constraint
    int stride = 1;
    std::vector<float> frames;
    std::vector<float> curves;
    std::vector<std::string> names;          // Attachment keys ("" = none)
    mutable std::vector<const struct Attachment*> found; // their attachments, looked up by name once
    std::vector<std::vector<float>> verts;   // Deform keys, full length
    std::vector<std::vector<int>> orders;    // DrawOrder keys (empty = setup order)
    const spine::Attachment* attachment = nullptr;  // Deform target
    int frameCount() const { return (int)frames.size() / stride; }
    float curvePercent(int frame, float percent) const;
};

struct Animation {
    std::string name;
    float duration = 0;
    std::vector<Timeline> timelines;
    std::vector<float> events;               // the event timeline's keys (their times; every event in the game's files is a listener's cue)
};

struct SkeletonData {
    std::vector<BoneData> bones;
    std::vector<SlotData> slots;
    std::vector<IkData> iks;
    std::vector<TransformData> transforms;
    std::vector<PathData> paths;
    // Default skin: per slot, (name, attachment) pairs.
    std::vector<std::vector<std::pair<std::string, std::unique_ptr<Attachment>>>> skin;
    std::vector<Animation> animations;

    const Attachment* attachment(int slot, const std::string& name) const;
    const Animation* findAnimation(const char* name) const;
    int findBone(const std::string& name) const;
    int findSlot(const std::string& name) const;
    // Fills this from skeleton.json text; the atlas gives region sizes, offsets and texture coordinates.
    bool load(const char* json, size_t len, const Atlas& atlas, std::string* error = nullptr);
};

struct Bone {
    float x, y, rotation, scaleX, scaleY, shearX, shearY;   // local, after the animation
    float appliedRotation = 0;
    float a = 1, b = 0, c = 0, d = 1, worldX = 0, worldY = 0;
    float worldSignX = 1, worldSignY = 1;
    bool sorted = false;
};

// One drawable piece, in draw order.
struct DrawItem {
    const Attachment* attachment;
    int page;
    Blend blend;
    Color color;                             // slot colour x attachment colour (straight, not premultiplied)
    int firstVertex, vertexCount;            // into Skeleton::world (x, y pairs)
    int slot;
};

class Skeleton {
public:
    explicit Skeleton(const SkeletonData& data);
    const SkeletonData& data;
    std::vector<Bone> bones;

    // Setup pose + anim at time t (looped over the animation's duration). anim may be null: the setup pose.
    void pose(const Animation* anim, float t);
    // Stateful use, as the game's AnimationState drives it: the skeleton keeps its pose between frames; mix() applies
    // anim at `time` with weight alpha (1 = replace), then finish() solves constraints and builds the draw list.
    void setToSetupPose() { setupPose(); }
    void mix(const Animation& anim, float time, bool loop, float alpha);
    void finish();
    // After pose() or finish(): what to draw, in order, with world vertices in `world` (y up, skeleton origin at 0, 0).
    const std::vector<DrawItem>& drawList() const { return items; }
    std::vector<DrawItem>& drawItems() { return items; }   // to draw it otherwise than posed (ragdoll.h)
    std::vector<float> world;
    // Axis-aligned bounds of the drawn vertices of the last pose.
    void bounds(float& minX, float& minY, float& maxX, float& maxY) const { minX = box[0]; minY = box[1]; maxX = box[2]; maxY = box[3]; }

private:
    float box[4] = {3.4e38f, 3.4e38f, -3.4e38f, -3.4e38f};
    struct Slot { const Attachment* attachment; Color color; std::vector<float> deform; };
    struct Ik { float mix; int bend; };
    struct Tf { float rotateMix, translateMix, scaleMix, shearMix; };
    struct Pc { float position, spacing, rotateMix, translateMix; };
    enum class Up : uint8_t { Bone, Ik, Transform, Path };
    std::vector<Slot> slots;
    std::vector<int> drawOrder;
    std::vector<Ik> iks; std::vector<Tf> tfs; std::vector<Pc> pcs;
    std::vector<std::pair<Up, int>> cache;
    std::vector<DrawItem> items;
    std::vector<std::vector<int>> children;
    std::vector<float> scratch, spaces, positions, lengthsTmp, curvesTmp;

    void buildCache();
    void sortBone(int b);
    void sortReset(const std::vector<int>& bs);
    void sortPathAttachment(const Attachment* a, int slotBone);
    void setupPose();
    void apply(const Animation& anim, float t, float alpha, bool hold);
    void updateWorldTransform();
    void boneUpdate(int i, float x, float y, float rotation, float sx, float sy, float shx, float shy);
    void ik1(int bone, float tx, float ty, float alpha);
    void ik2(int parent, int child, float tx, float ty, int bend, float alpha);
    void transform(int k);
    void path(int k);
    void computeWorldVertices(int slot, const Attachment& a, int start, int count, float* out) const;
    const float* pathPositions(int slot, const Attachment& a, int spacesCount, bool tangents, bool percentPosition, bool percentSpacing, float position);
};

} // namespace spine
