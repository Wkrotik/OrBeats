// Reads the files that Unity packs PC models into: the container, the objects in it and their fields.
#pragma once
#include <deque>
#include <unordered_map>

#include "util.h"

namespace orb {

// Both throw Refuse for damaged data. `size` is what must come out.
void unpackLz4(std::string_view in, char* out, size_t size);
void unpackLzma(std::string_view in, char* out, size_t size);  // As Unity writes it: five bytes of settings, no length.

struct TypeNode {
    std::string type, name;
    int level = 0, bytes = -1;
    bool align = false;
    size_t next = 0;  // The node after this one and everything in it.
};
struct UnityObject {
    int64_t id = 0;
    int classId = 0;
    std::string_view data;
    const std::vector<TypeNode>* tree = nullptr;
};
enum UnityClass { GAME_OBJECT = 1, TRANSFORM = 4, MESH_RENDERER = 23, TEXTURE = 28, MESH_FILTER = 33, CLIP = 74, CUBE = 89, CONTROLLER = 91, ANIMATOR = 95, ANIMATION = 111, SCRIPT = 114,
                  CLOTH = 183, SKINNED = 137, ASSET_BUNDLE = 142, PARTICLES = 198, PARTICLE_RENDERER = 199, RECT_TRANSFORM = 224 };

class UnityFile {
public:
    explicit UnityFile(std::string_view file);  // Keeps nothing of `file`.
    UnityFile(const UnityFile&) = delete;

    const UnityObject* find(int64_t id) const;
    const std::vector<UnityObject>& objects() const { return list; }  // In the order of the file.
    // Its fields. Numbers, text and objects as in JSON; lists of plain numbers come as text with their raw bytes, and so do the bone weights
    // of older meshes. Maps are lists of [key, value]. Large fields that no model needs are left out.
    Value read(const UnityObject& object) const;
    std::string_view stream(const Value& where) const;  // A {path, offset, size}: large data kept beside the objects.
    int major = 0, minor = 0;                            // Of the Unity version that wrote it.

private:
    void readObjects(std::string_view file);
    Bytes data;
    std::map<std::string, std::string_view, std::less<>> files;
    std::deque<std::vector<TypeNode>> trees;
    std::vector<UnityObject> list;
    std::unordered_map<int64_t, size_t> places;
};

}  // namespace orb
