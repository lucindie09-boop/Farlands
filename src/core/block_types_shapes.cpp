// data/block_shapes.json: the part/AABB vocabulary, the derivation that turns a
// shape's parts into its two static box lists, and the entry point that walks the
// file. The block definitions (data/block_definitions.json) are in
// core/block_types_load.cpp.
//
// The file is handed in as text, not opened here: the client reads res://
// through the platform's file interface (a packaged build keeps the data inside
// its pack, where a plain file read cannot reach it) and the tools and tests
// read it through core/json_file.hpp. Both hand the same bytes to the reader
// below, which is why this translation unit names no engine type and can be
// built into the test binary.

#include "core/block_types.hpp"
#include "core/block_types_internal.hpp"
#include "core/json_file.hpp"
#include "core/shape_resolver.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

namespace VoxelEngine {

#ifndef FUZZING_BUILD_MODE_UNSAFE_FOR_PRODUCTION

// The parsed value type, named once at namespace scope: the member declaration
// (in core/block_types.hpp) spells it the same way.
using block_json::JsonValue;

namespace {

void parse_aabb_array(const JsonValue& arr, std::vector<BlockAABB>& out) {
    out.reserve(arr.items().size());
    for (const JsonValue& box : arr.items()) {
        if (!box.is_array() || box.items().size() < 6) {
            continue;
        }
        // `static_cast<double>` of a non-number was a zero, which is what this
        // reads for one too: the six entries are numbers in every shape file.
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

// Two box lists are the same shape when every box matches within 1/16 of a
// voxel: the JSON carries exact 16ths and the derived list is a copy of parsed
// values, so this only has to absorb the double -> float round trip.
bool box_lists_equal(const std::vector<BlockAABB>& a, const std::vector<BlockAABB>& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        for (int k = 0; k < 3; ++k) {
            if (std::fabs(a[i].min[k] - b[i].min[k]) > 1e-4f) return false;
            if (std::fabs(a[i].max[k] - b[i].max[k]) > 1e-4f) return false;
        }
    }
    return true;
}

void parse_parts_array(const JsonValue& arr, std::vector<ShapePart>& out,
                       const std::string& owner) {
    out.reserve(arr.items().size());
    for (size_t i = 0; i < arr.items().size(); ++i) {
        const JsonValue& pd = arr.items()[i];
        if (!pd.is_object()) continue;
        ShapePart part;
        if (const JsonValue* boxes = block_json::array(pd, "boxes")) {
            parse_aabb_array(*boxes, part.boxes);
        }
        if (const JsonValue* boxes = block_json::array(pd, "collision_boxes")) {
            parse_aabb_array(*boxes, part.collision_boxes);
        }
        if (block_json::member(pd, "rule") != nullptr) {
            const std::string rule_name = block_json::text(pd, "rule");
            part.rule = shape_rule_from_name(rule_name);
            if (part.rule == ShapeRule::None) {
                std::string message = "BlockRegistry: unknown shape rule \"";
                message += rule_name;
                message += "\" in ";
                message += owner;
                message += " part ";
                message += std::to_string(i);
                message += " — the part stays unconditional";
                block_json::log_error(message);
            }
        }
        // The claim follows the geometry: which cell faces the boxes reach is read
        // off the boxes, so a rule can never be authored against a face the part
        // does not actually meet. A rule that asks about something other than the
        // geometry it reaches supplies its own faces instead (a stair's step face and
        // its guard side are not where its corner boxes are) — that happens in
        // apply_shape_to_block, which is where the block's own orientation is known.
        part.faces = shape_box_faces(part.boxes);
        if (const JsonValue* names = block_json::array(pd, "faces")) {
            uint8_t mask = 0;
            for (const JsonValue& name : names->items()) {
                const std::string face_name =
                    name.is_string() ? name.as_string() : std::string();
                const uint8_t bit = shape_face_from_name(face_name);
                if (bit == 0xFF) {
                    std::string message = "BlockRegistry: unknown face name \"";
                    message += face_name;
                    message += "\" in ";
                    message += owner;
                    message += " part ";
                    message += std::to_string(i);
                    message += " — expected n, s, e, w, up or down";
                    block_json::log_error(message);
                    continue;
                }
                mask |= static_cast<uint8_t>(1u << bit);
            }
            if (mask != 0) {
                part.faces = mask;
                part.faces_declared = true;
            }
        }
        out.push_back(std::move(part));
    }
}

void parse_shape_dict(const JsonValue& sd, BlockShape& shape, const std::string& owner) {
    if (const JsonValue* boxes = block_json::array(sd, "selection_boxes")) {
        parse_aabb_array(*boxes, shape.selection_boxes);
    }
    if (const JsonValue* boxes = block_json::array(sd, "collision_boxes")) {
        parse_aabb_array(*boxes, shape.collision_boxes);
    }
    if (const JsonValue* parts = block_json::array(sd, "parts")) {
        parse_parts_array(*parts, shape.parts, owner);
    }
    // A plant: two crossed planes instead of the boxes above. Clamped to the cell,
    // because the mesher multiplies corner positions by it.
    if (block_json::member(sd, "cross_height") != nullptr) {
        shape.cross_height = std::clamp(
            static_cast<float>(block_json::number(sd, "cross_height")), 0.0f, 1.0f);
    }
}

} // anonymous namespace

// Copy a shape into a block, then DERIVE the two static lists from the parts.
//
// Deriving rather than trusting the file matters because two readers see a
// shape: the mesher and outline (through the resolver, so always current), and
// the icon/viewmodel code (which reads data/block_shapes.json directly
// and has no world to resolve against). Those two views have to agree, so the
// declared list is only kept if the parts reproduce it — otherwise the file has
// drifted and the icon in the hand would show a different model from the world.
void apply_shape_to_block(const BlockShape& shape, BlockType& bt, std::string_view block_name,
                          std::string_view shape_name) {
    // The messages below are built as std::string and handed to the log sink; the
    // names arrive as views and are materialised by the concatenation.
    const std::string shape_name_str(shape_name);
    const std::string block_name_str(block_name);
    bt.selection_boxes = shape.selection_boxes;
    bt.collision_boxes = shape.collision_boxes;
    bt.parts = shape.parts;
    bt.cross_height = shape.cross_height;

    // A stair's step face is read off its variant name, the same winding the shape
    // file uses: stair/n has its step against the cell's -Z face. It lives on the
    // block so a neighbouring stair's corner rule needs nothing but that block.
    if (shape_name_str.rfind("stair/", 0) == 0) {
        std::string variant = shape_name_str.substr(6);
        // A hanging stair is the same five rules on mirrored geometry, so `_up` is
        // the whole of the difference: it names the way up, and the face is read
        // from what is left of the name exactly as for an upright one.
        bool hanging = false;
        if (variant.size() > 3 && variant.compare(variant.size() - 3, 3, "_up") == 0) {
            hanging = true;
            variant.erase(variant.size() - 3);
        }
        if (variant == "n")      bt.stair_step_face = static_cast<uint8_t>(ShapeFace::Back);
        else if (variant == "s") bt.stair_step_face = static_cast<uint8_t>(ShapeFace::Front);
        else if (variant == "e") bt.stair_step_face = static_cast<uint8_t>(ShapeFace::Right);
        else if (variant == "w") bt.stair_step_face = static_cast<uint8_t>(ShapeFace::Left);
        bt.stair_hanging = hanging && bt.stair_step_face != kNoStairFace;
    }

    if (bt.parts.empty()) return;

    // A rule that asks about something other than the faces its boxes reach supplies
    // those faces itself, now that the block's orientation is known. Loading them from
    // the data file instead would mean spelling out, for every variant, which of the
    // six faces a claim is read on — the same fact the rule already encodes.
    for (ShapePart& part : bt.parts) {
        const uint8_t from_rule = shape_rule_faces_for(part.rule, bt);
        if (from_rule == 0) continue;
        if (part.faces_declared && part.faces != from_rule) {
            block_json::log_warning(
                "BlockRegistry: shape \"" + shape_name_str +
                "\" declares faces that are not the ones rule \"" +
                std::string(shape_rule_name(part.rule)) +
                "\" reads; the rule wins, because a claim answered from the wrong "
                "neighbour draws the part in the wrong place rather than not at all");
        }
        part.faces = from_rule;
    }

    bool any_collision = false;
    for (const ShapePart& part : bt.parts) {
        if (part.rule != ShapeRule::None) {
            // Only connector rules answer "is that neighbour the same kind of thing as
            // me", which is the one property a shape can carry. A stair's step, its cut
            // remnants and its corners are four different rules on purpose.
            if (shape_rule_is_connector(part.rule)) {
                if (bt.connector == ShapeRule::None) {
                    bt.connector = part.rule;
                } else if (bt.connector != part.rule) {
                    block_json::log_error(
                        "BlockRegistry: shape \"" + shape_name_str + "\" mixes rules \"" +
                        std::string(shape_rule_name(bt.connector)) + "\" and \"" +
                        std::string(shape_rule_name(part.rule)) +
                        "\"; a neighbour asking \"are you the same kind of thing\" gets "
                        "one answer, so the first rule wins");
                }
            }
            if (!shape_rule_self_decided(part.rule) && part.faces == 0) {
                block_json::log_error(
                    "BlockRegistry: shape \"" + shape_name_str +
                    "\" puts a rule on a part that reaches no cell face, so nothing can "
                    "ever claim it; it is drawn unconditionally");
            } else if (!part.faces_declared && shape_rule_faces_for(part.rule, bt) == 0 &&
                       (part.faces & ~shape_box_faces(part.boxes)) != 0) {
                // A claim on a face the part does not even touch is always false,
                // which would silently delete the part, so it is a load error rather
                // than a quiet no. Only geometry-driven claims are checked this way: a
                // rule-supplied claim deliberately asks about faces the part's boxes do
                // not reach, and a declared list is the author's own statement.
                block_json::log_error(
                    "BlockRegistry: shape \"" + shape_name_str +
                    "\" claims a face its part does not reach; the part would never be "
                    "drawn");
            }
        }
        if (!part.collision_boxes.empty()) any_collision = true;
    }

    ShapeBoxes canonical;
    resolve_canonical_boxes(bt, ShapeBoxKind::Selection, canonical);
    if (canonical.overflowed) {
        block_json::log_error(
            "BlockRegistry: shape \"" + shape_name_str + "\" for block \"" + block_name_str +
            "\" resolves to more than " + std::to_string(ShapeBoxes::kCapacity) +
            " boxes, which the resolver cannot carry; raise ShapeBoxes::kCapacity");
    }
    std::vector<BlockAABB> derived(canonical.begin(), canonical.end());
    if (!box_lists_equal(derived, shape.selection_boxes)) {
        block_json::log_warning(
            "BlockRegistry: shape \"" + shape_name_str +
            "\" is part-based but its \"selection_boxes\" is not the canonical "
            "flattening of those parts; block_shapes.json needs updating (the parts win "
            "for the world, the file is what the inventory icon draws)");
    }
    bt.selection_boxes = std::move(derived);

    if (any_collision) {
        ShapeBoxes canonical_collision;
        resolve_canonical_boxes(bt, ShapeBoxKind::Collision, canonical_collision);
        std::vector<BlockAABB> derived_collision(canonical_collision.begin(),
                                                canonical_collision.end());
        if (!box_lists_equal(derived_collision, shape.collision_boxes)) {
            block_json::log_warning(
                "BlockRegistry: shape \"" + shape_name_str +
                "\" is part-based but its \"collision_boxes\" is not the canonical "
                "flattening of those parts; block_shapes.json needs updating");
        }
        bt.collision_boxes = std::move(derived_collision);
    }
}

bool BlockRegistry::load_shapes_from_json(const std::string& text, std::string* error) noexcept {
    if (!shapes.empty()) return true;  // already loaded

    JsonValue document;
    if (!json_detail::parse_document(text.data(), text.size(), document, error)) {
        return false;
    }
    if (!document.is_object()) {
        if (error != nullptr) *error = "the root is not an object of shapes";
        return false;
    }

    // Document order, as the Dictionary's key list was: a shape file's order is
    // part of what its author wrote and the tables below are keyed anyway.
    for (const auto& [key, val] : document.members()) {
        if (!val.is_object()) continue;
        const std::string& prefix = key;

        // Grouped: check if it's a leaf shape (has "selection_boxes") or a variant
        // group.
        if (block_json::member(val, "selection_boxes") != nullptr ||
            block_json::member(val, "parts") != nullptr) {
            // Leaf shape (e.g. "pole")
            BlockShape shape;
            parse_shape_dict(val, shape, prefix);
            shapes[prefix] = std::move(shape);
        } else {
            // Variant group (e.g. "stair" -> "n", "s", ...)
            for (const auto& [sub_key, sub_val] : val.members()) {
                if (!sub_val.is_object()) continue;
                std::string full_name = prefix;
                full_name += '/';
                full_name += sub_key;
                BlockShape shape;
                parse_shape_dict(sub_val, shape, full_name);
                shapes[full_name] = std::move(shape);
            }
        }
    }

    return true;
}

#endif  // FUZZING_BUILD_MODE_UNSAFE_FOR_PRODUCTION

} // namespace VoxelEngine
