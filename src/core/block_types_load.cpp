// data/block_definitions.json: the block reader, and the drop-chain resolution that
// runs once every block is in. The shape file's reader is in
// core/block_types_shapes.cpp; the derivation this calls is declared in
// core/block_types_internal.hpp; the family tables the reader builds afterwards are
// in core/block_types_families.cpp.
//
// load_from_json is a frame: parse the text it was handed, hand each entry to the
// helpers below, one per group of keys, and the finished table to the passes in the
// companion file. The helpers are file-local free functions taking the BlockType they
// fill, so the only registry state they touch is the shape table (read) and the
// "hidden" flag (handed back per entry for the caller to store).
//
// The text arrives rather than a path: the client reads res:// through the
// platform's file interface (a packaged build keeps the data inside its pack,
// where a plain file read cannot reach it) and the tools and tests read it
// through core/json_file.hpp. Both hand the same bytes here, which is why no
// engine type is named in this file.
//
// Each field keeps the clamping its consumers' arithmetic needs — read the helper
// before deciding a bound is redundant.

#include "core/block_types.hpp"
#include "core/block_types_internal.hpp"
#include "core/json_file.hpp"
#include "core/shape_resolver.hpp"

#include <algorithm>
#include <deque>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace VoxelEngine {

#ifndef FUZZING_BUILD_MODE_UNSAFE_FOR_PRODUCTION

// The parsed value type, named once at namespace scope: the member declarations
// (in core/block_types.hpp) spell it the same way.
using block_json::JsonValue;

namespace {

// The shape table a block's "shape" field is looked up in.
using ShapeTable = std::unordered_map<std::string, BlockShape>;
// The baked-model table a block's "model" field is looked up in.
using ModelTable = std::unordered_map<std::string, BlockModel>;

// "name": the pointer a BlockType keeps has to stay valid for the process lifetime,
// and a deque's element addresses are stable across pushes, so bt.name keeps
// pointing at valid storage (a vector would dangle every earlier pointer on
// reallocation).
const char* intern_block_name(const std::string& name) {
    static std::deque<std::string> name_storage;
    name_storage.push_back(name);
    return name_storage.back().c_str();
}

// A list of [min_x, min_y, min_z, max_x, max_y, max_z] boxes, in block-local space.
// Selection and collision boxes are both declared this way, so they share a reader;
// a box with fewer than six numbers is skipped rather than read past its end. A
// non-number in a box reads as the zero the engine's null Variant converted to.
void read_boxes(const JsonValue& boxes, std::vector<BlockAABB>& out) {
    out.clear();
    out.reserve(boxes.items().size());
    for (const JsonValue& box : boxes.items()) {
        if (!box.is_array() || box.items().size() < 6) {
            continue;
        }
        const auto& cell = box.items();
        const auto component = [&cell](size_t index) {
            return cell[index].is_number() ? cell[index].as_number() : 0.0;
        };
        BlockAABB aabb;
        aabb.min[0] = static_cast<float>(component(0));
        aabb.min[1] = static_cast<float>(component(1));
        aabb.min[2] = static_cast<float>(component(2));
        aabb.max[0] = static_cast<float>(component(3));
        aabb.max[1] = static_cast<float>(component(4));
        aabb.max[2] = static_cast<float>(component(5));
        out.push_back(aabb);
    }
}

// The render keys: "properties", "visible_faces", "textures" and
// "emissive_textures". Texture *indices* are all left 0 — the layer a texture name
// resolves to is assigned later, by TextureArrayGenerator.
void parse_render_tables(const JsonValue& d, BlockType& bt) {
    // properties
    if (const JsonValue* props = block_json::array(d, "properties")) {
        for (const JsonValue& flag : props->items()) {
            const std::string name = flag.is_string() ? flag.as_string() : std::string();
            if (name == "Solid")            bt.properties = bt.properties | BlockProperty::Solid;
            else if (name == "Transparent") bt.properties = bt.properties | BlockProperty::Transparent;
            else if (name == "Opaque")      bt.properties = bt.properties | BlockProperty::Opaque;
            else if (name == "Liquid")      bt.properties = bt.properties | BlockProperty::Liquid;
            else if (name == "RenderAllFaces") bt.properties = bt.properties | BlockProperty::RenderAllFaces;
            else if (name == "NoOcclusion") bt.properties = bt.properties | BlockProperty::NoOcclusion;
            else if (name == "Emissive")    bt.properties = bt.properties | BlockProperty::Emissive;
        }
    }

    // visible_faces
    if (const JsonValue* vf = block_json::array(d, "visible_faces")) {
        for (size_t f = 0; f < 6 && f < vf->items().size(); ++f) {
            bt.visible_faces[f] = block_json::truth(vf->items()[f]);
        }
    }

    // textures
    if (const JsonValue* tx = block_json::array(d, "textures")) {
        for (size_t f = 0; f < 6 && f < tx->items().size(); ++f) {
            const JsonValue& name = tx->items()[f];
            bt.texture_names[f] = name.is_string() ? name.as_string() : std::string();
            bt.texture_indices[f] = 0;  // resolved later by TextureArrayGenerator
        }
    }

    // emissive_textures
    if (const JsonValue* etx = block_json::array(d, "emissive_textures")) {
        for (size_t f = 0; f < 6 && f < etx->items().size(); ++f) {
            const JsonValue& name = etx->items()[f];
            bt.emissive_texture_names[f] = name.is_string() ? name.as_string() : std::string();
            bt.emissive_texture_indices[f] = 0;  // resolved later by TextureArrayGenerator
        }
    }
}

// "light" and "light_opacity": the emitted colour and how much light the block
// removes from what crosses it, both on the 0..15 scale.
void parse_light(const JsonValue& d, BlockType& bt) {
    // light [r, g, b]
    if (const JsonValue* lt = block_json::array(d, "light")) {
        const auto& rgb = lt->items();
        if (rgb.size() >= 3) {
            const auto channel = [&rgb](size_t index) {
                return static_cast<int64_t>(rgb[index].is_number() ? rgb[index].as_number() : 0.0);
            };
            bt.light_r = static_cast<uint8_t>(channel(0));
            bt.light_g = static_cast<uint8_t>(channel(1));
            bt.light_b = static_cast<uint8_t>(channel(2));
            bt.light_level = (bt.light_r > 0 || bt.light_g > 0 || bt.light_b > 0) ? 15 : 0;
        }
    }

    // light_opacity (extra light levels removed crossing this block;
    // clamped to the 0..15 light scale, 15 = stops light like opaque)
    if (block_json::member(d, "light_opacity") != nullptr) {
        int64_t opacity = block_json::integer(d, "light_opacity");
        if (opacity < 0) opacity = 0;
        if (opacity > 15) opacity = 15;
        bt.light_opacity = static_cast<uint8_t>(opacity);
    }
}

// The three floats gameplay arithmetic divides by — "top_face_offset",
// "slipperiness" and "hardness" — which is why each is clamped here rather than
// trusted from the file.
void parse_physics(const JsonValue& d, BlockType& bt) {
    // top_face_offset
    if (block_json::member(d, "top_face_offset") != nullptr) {
        float offset = static_cast<float>(block_json::number(d, "top_face_offset"));
        // Clamp to [0.0, 1.0] to prevent UB in vertex format conversion
        // (negative values wrap when cast to uint16_t, >1.0 exceeds chunk bounds)
        if (offset < 0.0f) offset = 0.0f;
        if (offset > 1.0f) offset = 1.0f;
        bt.top_face_offset = offset;
    }

    // slipperiness. Vanilla's range is 0.6 (most blocks) to 0.98 (ice); a
    // value outside 0.05..1.0 is clamped rather than honoured, because the
    // ground-acceleration arithmetic divides by it (pow(0.6 / s, 3)) and a
    // zero or negative would turn velocities into inf then NaN — the same
    // divisor class of bug hardness above guards.
    if (block_json::member(d, "slipperiness") != nullptr) {
        float slip = static_cast<float>(block_json::number(d, "slipperiness"));
        bt.slipperiness = std::clamp(slip, 0.05f, 1.0f);
    }

    // hardness (break time in seconds; -1.0 = unbreakable). Clamped like
    // light_opacity above, because both end up as divisors in gameplay
    // arithmetic: the break path divides by hardness, and the physics
    // divides by slipperiness twice over.
    //
    // A ZERO is not the unbreakable sentinel here - -1 is, and that is left
    // alone. Zero in this table means "breaks at once": the torch family
    // (light_torch and its four wall variants) declares it, and reading it
    // as unbreakable would leave a player unable to take down a torch they
    // can place. So zero is lifted to the same floor as any other value
    // under it, which is 0.05s: fast enough that holding the mouse is the
    // whole of the interaction, and no longer a zero divisor.
    //
    // That floor is on any sub-floor value rather than on zero alone, because
    // a hundredth of a second is not a break time a player can see the
    // difference of, and it keeps tool_speed / hardness inside the range the
    // progress accumulator was tuned for. The divisor the floor is really
    // guarding is NaN on a zero-delta frame, which never breaks at all.
    if (block_json::member(d, "hardness") != nullptr) {
        float hardness = static_cast<float>(block_json::number(d, "hardness"));
        if (hardness >= 0.0f && hardness < 0.05f) hardness = 0.05f;
        bt.hardness = hardness;
    }
}

// "preferred_tool" (tool class mined fastest against this block; "" = none) and
// "min_tier" (the tier the speed bonus needs, 0 = any).
void parse_tool(const JsonValue& d, BlockType& bt) {
    if (block_json::member(d, "preferred_tool") != nullptr) {
        bt.preferred_tool = block_json::text(d, "preferred_tool");
    }

    if (block_json::member(d, "min_tier") != nullptr) {
        bt.min_tier = static_cast<int32_t>(block_json::integer(d, "min_tier"));
        if (bt.min_tier < 0) bt.min_tier = 0;
    }
}

// "contact_damage": half-hearts a body touching this block takes per contact
// tick (cactus). Negative is clamped away rather than trusted, since the value
// is applied straight to health.
void parse_hazard(const JsonValue& d, BlockType& bt) {
    if (block_json::member(d, "contact_damage") != nullptr) {
        const int64_t damage = block_json::integer(d, "contact_damage");
        bt.contact_damage = damage < 0 ? 0 : static_cast<int>(damage);
    }
}

// "fluid": which fluid state this block IS (see fluids/fluid_state_table.hpp). An
// entry the table does not know is logged and left None rather than guessed at,
// because a block that is silently not a fluid stops the simulation from ever
// touching it.
void parse_fluid_state(const JsonValue& d, BlockType& bt, const std::string& name_str) {
    const JsonValue* fluid = block_json::member(d, "fluid");
    if (fluid == nullptr) {
        return;
    }
    if (fluid->is_object()) {
        if (block_json::member(*fluid, "kind") != nullptr) {
            const std::string kind_name = block_json::text(*fluid, "kind");
            bt.fluid_kind = fluid_kind_from_name(kind_name.c_str());
            if (bt.fluid_kind == FluidKind::None) {
                block_json::log_error("BlockRegistry: unknown fluid kind \"" + kind_name +
                                      "\" for block \"" + name_str + "\"");
            }
        }
        if (block_json::member(*fluid, "depth") != nullptr) {
            const int64_t depth = block_json::integer(*fluid, "depth");
            bt.fluid_depth = static_cast<uint8_t>(depth < 0 ? 0 : (depth > 255 ? 255 : depth));
        }
        if (block_json::member(*fluid, "falling") != nullptr) {
            bt.fluid_falling = block_json::flag(*fluid, "falling", false);
        }
    }
    if (bt.fluid_kind == FluidKind::None) {
        block_json::log_error("BlockRegistry: block \"" + name_str +
                              "\" has a \"fluid\" entry but no usable \"kind\"");
    }
}

// The shape the block draws with: "shape" resolved against block_shapes.json,
// the "selection_boxes" / "collision_boxes" overrides, and the two flags derived
// from them that every hot path checks. A shape name the file does not declare only
// logs — the block stays a full cube, which is the same fallback an absent "shape"
// gets.
void parse_geometry(const JsonValue& d, BlockType& bt, const std::string& name_str,
                    const ShapeTable& shapes, const ModelTable& models) {
    // Resolve shape reference from block_shapes.json
    if (block_json::member(d, "shape") != nullptr) {
        const std::string shape_key = block_json::text(d, "shape");
        auto it = shapes.find(shape_key);
        if (it != shapes.end()) {
            apply_shape_to_block(it->second, bt, name_str, shape_key);
        } else {
            block_json::log_error("BlockRegistry: unknown shape \"" + shape_key +
                                  "\" for block \"" + name_str + "\"");
        }
    }

    // "model" resolves against block_models.json (tools/bake_block_model.py's
    // output): the baked geometry the mesher draws instead of the shape's boxes.
    // Selection still comes from the shape path -- the model's box list feeds it
    // below so raycast/outline/collision see one box per model box.
    if (block_json::member(d, "model") != nullptr) {
        const std::string model_key = block_json::text(d, "model");
        auto it = models.find(model_key);
        if (it != models.end()) {
            bt.model = &it->second;
            bt.selection_boxes.clear();
            bt.selection_boxes.reserve(it->second.boxes.size());
            for (const BlockModelBox& box : it->second.boxes) {
                bt.selection_boxes.push_back(
                    {{box.min[0], box.min[1], box.min[2]},
                     {box.max[0], box.max[1], box.max[2]}});
            }
        } else {
            block_json::log_error("BlockRegistry: unknown model \"" + model_key +
                                  "\" for block \"" + name_str + "\"");
        }
    }

    // selection_boxes: array of [min_x, min_y, min_z, max_x, max_y, max_z]
    //
    // Gated on the key being PRESENT rather than on it being an array: read_boxes
    // clears the list first, which is what a present-but-malformed list did through
    // the old bindings too (an empty list), and what keeps a block's shape-derived boxes
    // from surviving an override the file meant to replace them with.
    if (const JsonValue* boxes = block_json::member(d, "selection_boxes")) {
        read_boxes(*boxes, bt.selection_boxes);
    }

    // collision_boxes: optional override for collision only
    if (const JsonValue* cboxes = block_json::member(d, "collision_boxes")) {
        read_boxes(*cboxes, bt.collision_boxes);
    }

    // Compute cached full_cube_ flag
    bt.full_cube_ = (bt.selection_boxes.empty()) ||
        (bt.selection_boxes.size() == 1 &&
         bt.selection_boxes[0].min[0] == 0.0f && bt.selection_boxes[0].min[1] == 0.0f && bt.selection_boxes[0].min[2] == 0.0f &&
         bt.selection_boxes[0].max[0] == 1.0f && bt.selection_boxes[0].max[1] == 1.0f && bt.selection_boxes[0].max[2] == 1.0f);

    // Compute greedy_mergeable: full cubes, or bottom-anchored full-XZ columns
    // whose height is exactly 1 - top_face_offset — the only non-full geometry
    // the greedy flush can emit (it lowers tops via top_face_offset).
    // Slabs/stairs/walls/poles don't qualify and use per-AABB emission.
    bt.greedy_mergeable = bt.full_cube_ ||
        (bt.top_face_offset > 0.0f &&
         bt.selection_boxes.size() == 1 &&
         bt.selection_boxes[0].min[0] == 0.0f && bt.selection_boxes[0].max[0] == 1.0f &&
         bt.selection_boxes[0].min[1] == 0.0f &&
         bt.selection_boxes[0].max[1] == 1.0f - bt.top_face_offset &&
         bt.selection_boxes[0].min[2] == 0.0f && bt.selection_boxes[0].max[2] == 1.0f);
}

// One entry of the top-level array, in field groups. `hidden` is the one field the
// registry stores out of line: it is per id, not on the BlockType.
BlockType parse_block_entry(const JsonValue& d, const ShapeTable& shapes,
                            const ModelTable& models, bool& hidden) {
    BlockType bt{};

    // name
    const std::string name_str = block_json::text(d, "name");
    bt.name = intern_block_name(name_str);

    // hidden (placement-only variants are kept out of the inventory /give list)
    hidden = block_json::flag(d, "hidden", false);

    parse_render_tables(d, bt);
    parse_light(d, bt);
    parse_physics(d, bt);
    parse_tool(d, bt);
    parse_hazard(d, bt);
    parse_fluid_state(d, bt, name_str);
    parse_geometry(d, bt, name_str, shapes, models);

    return bt;
}

} // namespace

bool BlockRegistry::load_from_json(const std::string& text, std::string* error) noexcept {
    JsonValue document;
    if (!json_detail::parse_document(text.data(), text.size(), document, error)) {
        return false;
    }
    if (!document.is_array()) {
        if (error != nullptr) *error = "the root is not an array of block entries";
        return false;
    }

    const ShapeTable& shape_table = shapes;
    const ModelTable& model_table = models_;
    const auto& entries = document.items();
    // "aliases" wait for the second pass: a canonical name registered later in
    // the file must win over an earlier entry's alias for the same spelling.
    std::vector<std::pair<size_t, std::string>> pending_aliases;
    for (size_t i = 0; i < entries.size(); ++i) {
        bool hidden = false;
        const BlockType bt = parse_block_entry(entries[i], shape_table, model_table, hidden);
        hidden_[static_cast<BlockID>(i)] = hidden;
        register_block(bt);
        if (const JsonValue* aliases = block_json::array(entries[i], "aliases")) {
            for (const JsonValue& alias : aliases->items()) {
                if (alias.is_string()) {
                    pending_aliases.emplace_back(i, alias.as_string());
                }
            }
        }
    }
    for (const auto& [index, alias] : pending_aliases) {
        add_block_alias(alias, static_cast<BlockID>(index));
    }

    // The two passes that need every id to exist first, in the order their results
    // are asked for: the references ("drops", "crush_result") resolve against ids,
    // then the families the placement code looks blocks up by.
    resolve_block_references(document);
    build_slab_families(document);
    build_stair_families(document);
    build_wall_families(document);

    return true;
}

void BlockRegistry::resolve_pending_drops(
    const std::function<BlockID(const char*)>& item_lookup) noexcept {
    for (const auto& [id, name] : pending_drops_) {
        BlockID target = get_block_id_by_name(name.c_str());
        if (target == BlockIDs::AIR && item_lookup) {
            target = item_lookup(name.c_str());
        }
        if (target == BlockIDs::AIR) {
            block_json::log_error("BlockRegistry: unknown drops \"" + name + "\" for block \"" +
                                  std::string(get_block(id).name) +
                                  "\" (not a block or an item)");
            continue;
        }
        get_block_mutable(id)->drops = target;
    }
    pending_drops_.clear();
}

#endif  // FUZZING_BUILD_MODE_UNSAFE_FOR_PRODUCTION

} // namespace VoxelEngine
