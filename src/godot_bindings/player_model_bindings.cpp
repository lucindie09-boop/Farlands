// The ClassDB surface of the native PlayerModel: method, signal and property bindings.

#include "godot_bindings/player_model.hpp"

#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/object.hpp>
#include <godot_cpp/variant/variant.hpp>

using namespace godot;

void PlayerModel::_bind_methods() {
    ADD_SIGNAL(MethodInfo("texel_painted", PropertyInfo(Variant::INT, "px"),
                          PropertyInfo(Variant::INT, "py"),
                          PropertyInfo(Variant::COLOR, "old_color"),
                          PropertyInfo(Variant::COLOR, "new_color")));

    ClassDB::bind_method(D_METHOD("rig_parts"), &PlayerModel::rig_parts);
    ClassDB::bind_method(D_METHOD("_apply_rest_pose"), &PlayerModel::apply_rest_pose);
    ClassDB::bind_method(D_METHOD("_bake_pose_tables", "parts"), &PlayerModel::bake_pose_tables);
    ClassDB::bind_method(D_METHOD("_make_body_material"), &PlayerModel::make_body_material);
    ClassDB::bind_method(D_METHOD("_held_arm_name"), &PlayerModel::held_arm_name);
    ClassDB::bind_method(D_METHOD("_inspect_arm"), &PlayerModel::inspect_arm);
    ClassDB::bind_method(D_METHOD("_inspect_sign"), &PlayerModel::inspect_sign);
    ClassDB::bind_method(D_METHOD("_track_head_look"), &PlayerModel::track_head_look);
    ClassDB::bind_method(D_METHOD("_arms_are_batched"), &PlayerModel::arms_are_batched);
    ClassDB::bind_method(D_METHOD("_push_batch_hands"), &PlayerModel::push_batch_hands);
    ClassDB::bind_method(D_METHOD("_feed_hands"), &PlayerModel::feed_hands);
    ClassDB::bind_method(D_METHOD("_skin_albedo"), &PlayerModel::skin_albedo);
    ClassDB::bind_method(D_METHOD("_animate_body", "delta"), &PlayerModel::animate_body);
    ClassDB::bind_method(D_METHOD("_push_world_lighting", "delta"),
                         &PlayerModel::push_world_lighting);
    ClassDB::bind_method(D_METHOD("_apply_hand_swing", "delta"),
                         &PlayerModel::apply_hand_swing);
    ClassDB::bind_method(D_METHOD("_walk_speed"), &PlayerModel::walk_speed);
    ClassDB::bind_method(D_METHOD("_full_swing_rate"), &PlayerModel::full_swing_rate);
    ClassDB::bind_method(D_METHOD("_on_swung", "strength"), &PlayerModel::on_swung);

    ClassDB::bind_method(D_METHOD("hold_offhand", "arm_name", "id", "facing"),
                         &PlayerModel::hold_offhand, DEFVAL(1.0));
    ClassDB::bind_method(D_METHOD("hold_main", "arm_name", "id", "facing"),
                         &PlayerModel::hold_main, DEFVAL(1.0));
    ClassDB::bind_method(D_METHOD("get_offhand_global_position"),
                         &PlayerModel::get_offhand_global_position);
    ClassDB::bind_method(D_METHOD("get_main_hand_global_position"),
                         &PlayerModel::get_main_hand_global_position);
    ClassDB::bind_method(D_METHOD("set_inspect_pose", "on", "pitch"),
                         &PlayerModel::set_inspect_pose, DEFVAL(0.0));

    ClassDB::bind_method(D_METHOD("set_uv_overlay", "enabled"), &PlayerModel::set_uv_overlay);
    ClassDB::bind_method(D_METHOD("apply_skin_texture"), &PlayerModel::apply_skin_texture);
    ClassDB::bind_method(D_METHOD("set_paint_color", "color"), &PlayerModel::set_paint_color);
    ClassDB::bind_method(D_METHOD("paint_texel", "uv", "color"), &PlayerModel::paint_texel);
    ClassDB::bind_method(D_METHOD("undo_texel", "px", "py", "color"), &PlayerModel::undo_texel);
    ClassDB::bind_method(D_METHOD("get_paint_image"), &PlayerModel::get_paint_image);
    ClassDB::bind_method(D_METHOD("load_skin_image", "image"), &PlayerModel::load_skin_image);
    ClassDB::bind_method(D_METHOD("apply_gray_noise", "base", "noise_map", "amount"),
                         &PlayerModel::apply_gray_noise);
    ClassDB::bind_method(D_METHOD("set_noise", "severity"), &PlayerModel::set_noise);
    ClassDB::bind_method(D_METHOD("fill_uv_rect", "lo", "hi", "color"),
                         &PlayerModel::fill_uv_rect);
    ClassDB::bind_method(D_METHOD("fill_box_local", "lo", "hi", "color"),
                         &PlayerModel::fill_box_local);
    ClassDB::bind_method(D_METHOD("_manager"), &PlayerModel::manager);
    ClassDB::bind_method(D_METHOD("native_ready"), &PlayerModel::native_ready);
    ClassDB::bind_method(D_METHOD("_resolve_speed_owner"), &PlayerModel::resolve_speed_owner);
    ClassDB::bind_method(D_METHOD("native_process", "delta"), &PlayerModel::native_process);
    ClassDB::bind_method(D_METHOD("native_exit_tree"), &PlayerModel::native_exit_tree);
    ClassDB::bind_method(D_METHOD("bind_owner", "owner"), &PlayerModel::bind_owner);
    ClassDB::bind_method(D_METHOD("_track_head_look_native"),
                         &PlayerModel::track_head_look_internal);

    // Every property accessor has to be a bound method before ADD_PROPERTY names it.
    ClassDB::bind_method(D_METHOD("set_skin_texture", "value"), &PlayerModel::set_skin_texture);
    ClassDB::bind_method(D_METHOD("get_skin_texture"), &PlayerModel::get_skin_texture);
    ClassDB::bind_method(D_METHOD("set_uv_overlay_enabled", "value"),
                         &PlayerModel::set_uv_overlay_enabled);
    ClassDB::bind_method(D_METHOD("get_uv_overlay_enabled"), &PlayerModel::get_uv_overlay_enabled);
    ClassDB::bind_method(D_METHOD("set_skip_head_look", "value"),
                         &PlayerModel::set_skip_head_look);
    ClassDB::bind_method(D_METHOD("get_skip_head_look"), &PlayerModel::get_skip_head_look);
    ClassDB::bind_method(D_METHOD("set_inspect_pose_flag", "value"),
                         &PlayerModel::set_inspect_pose_flag);
    ClassDB::bind_method(D_METHOD("get_inspect_pose"), &PlayerModel::get_inspect_pose);
    ClassDB::bind_method(D_METHOD("set_inspect_pitch", "value"), &PlayerModel::set_inspect_pitch);
    ClassDB::bind_method(D_METHOD("get_inspect_pitch"), &PlayerModel::get_inspect_pitch);
    ClassDB::bind_method(D_METHOD("get_paint_color"), &PlayerModel::get_paint_color);
    ClassDB::bind_method(D_METHOD("set_swing", "value"), &PlayerModel::set_swing);
    ClassDB::bind_method(D_METHOD("get_swing"), &PlayerModel::get_swing);
    ClassDB::bind_method(D_METHOD("set_hand_swing", "value"), &PlayerModel::set_hand_swing);
    ClassDB::bind_method(D_METHOD("get_hand_swing"), &PlayerModel::get_hand_swing);
    ClassDB::bind_method(D_METHOD("set_hand_swing_strength", "value"),
                         &PlayerModel::set_hand_swing_strength);
    ClassDB::bind_method(D_METHOD("get_hand_swing_strength"),
                         &PlayerModel::get_hand_swing_strength);
    ClassDB::bind_method(D_METHOD("get_inspect_share"), &PlayerModel::get_inspect_share);
    ClassDB::bind_method(D_METHOD("set_run_time", "value"), &PlayerModel::set_run_time);
    ClassDB::bind_method(D_METHOD("get_run_time"), &PlayerModel::get_run_time);
    ClassDB::bind_method(D_METHOD("set_idle_time", "value"), &PlayerModel::set_idle_time);
    ClassDB::bind_method(D_METHOD("get_idle_time"), &PlayerModel::get_idle_time);
    ClassDB::bind_method(D_METHOD("set_body_height", "value"), &PlayerModel::set_body_height);
    ClassDB::bind_method(D_METHOD("get_body_height"), &PlayerModel::get_body_height);
    ClassDB::bind_method(D_METHOD("set_body_light", "value"), &PlayerModel::set_body_light);
    ClassDB::bind_method(D_METHOD("get_body_light"), &PlayerModel::get_body_light);
    ClassDB::bind_method(D_METHOD("get_body_light_ready"), &PlayerModel::get_body_light_ready);
    ClassDB::bind_method(D_METHOD("get_light_cell"), &PlayerModel::get_light_cell);
    ClassDB::bind_method(D_METHOD("get_light_refresh"), &PlayerModel::get_light_refresh);
    ClassDB::bind_method(D_METHOD("set_hand_feed_timer", "value"),
                         &PlayerModel::set_hand_feed_timer);
    ClassDB::bind_method(D_METHOD("get_hand_feed_timer"), &PlayerModel::get_hand_feed_timer);
    ClassDB::bind_method(D_METHOD("set_native_posed", "value"), &PlayerModel::set_native_posed);
    ClassDB::bind_method(D_METHOD("get_native_posed"), &PlayerModel::get_native_posed);
    ClassDB::bind_method(D_METHOD("set_native_frame", "value"), &PlayerModel::set_native_frame);
    ClassDB::bind_method(D_METHOD("get_native_frame"), &PlayerModel::get_native_frame);
    ClassDB::bind_method(D_METHOD("set_scripted_frame", "value"),
                         &PlayerModel::set_scripted_frame);
    ClassDB::bind_method(D_METHOD("get_scripted_frame"), &PlayerModel::get_scripted_frame);
    ClassDB::bind_method(D_METHOD("set_pose_native", "value"), &PlayerModel::set_pose_native);
    ClassDB::bind_method(D_METHOD("get_pose_native"), &PlayerModel::get_pose_native);
    ClassDB::bind_method(D_METHOD("set_pose_rig", "value"), &PlayerModel::set_pose_rig);
    ClassDB::bind_method(D_METHOD("get_pose_rig"), &PlayerModel::get_pose_rig);
    ClassDB::bind_method(D_METHOD("get_held_swing_half"), &PlayerModel::get_held_swing_half);
    ClassDB::bind_method(D_METHOD("set_body_meshes", "value"), &PlayerModel::set_body_meshes);
    ClassDB::bind_method(D_METHOD("get_body_meshes"), &PlayerModel::get_body_meshes);
    ClassDB::bind_method(D_METHOD("get_clip"), &PlayerModel::get_clip);
    ClassDB::bind_method(D_METHOD("set_restart_blend", "value"), &PlayerModel::set_restart_blend);
    ClassDB::bind_method(D_METHOD("get_restart_blend"), &PlayerModel::get_restart_blend);
    ClassDB::bind_method(D_METHOD("_inspect_sign_native"), &PlayerModel::inspect_sign_base);
    ClassDB::bind_method(D_METHOD("get_chest_pivot"), &PlayerModel::get_chest_pivot);
    ClassDB::bind_method(D_METHOD("feed_material", "material"), &PlayerModel::feed_material);
    ClassDB::bind_method(D_METHOD("set_clip_rest", "value"), &PlayerModel::set_clip_rest);
    ClassDB::bind_method(D_METHOD("get_clip_rest"), &PlayerModel::get_clip_rest);
    ClassDB::bind_method(D_METHOD("set_body_material", "value"), &PlayerModel::set_body_material);
    ClassDB::bind_method(D_METHOD("get_body_material"), &PlayerModel::get_body_material);
    ClassDB::bind_method(D_METHOD("set_chunk_manager", "value"), &PlayerModel::set_chunk_manager);
    ClassDB::bind_method(D_METHOD("get_chunk_manager"), &PlayerModel::get_chunk_manager);
    ClassDB::bind_method(D_METHOD("set_animation_tree", "value"),
                         &PlayerModel::set_animation_tree);
    ClassDB::bind_method(D_METHOD("get_animation_tree"), &PlayerModel::get_animation_tree);
    ClassDB::bind_method(D_METHOD("set_clip_player", "value"), &PlayerModel::set_clip_player);
    ClassDB::bind_method(D_METHOD("get_clip_player"), &PlayerModel::get_clip_player);
    ClassDB::bind_method(D_METHOD("set_run_clip", "value"), &PlayerModel::set_run_clip);
    ClassDB::bind_method(D_METHOD("get_run_clip"), &PlayerModel::get_run_clip);
    ClassDB::bind_method(D_METHOD("get_head"), &PlayerModel::get_head);
    ClassDB::bind_method(D_METHOD("get_held_arm"), &PlayerModel::get_held_arm);
    ClassDB::bind_method(D_METHOD("get_held_pivot"), &PlayerModel::get_held_pivot);
    ClassDB::bind_method(D_METHOD("get_swing_pivot"), &PlayerModel::get_swing_pivot);
    ClassDB::bind_method(D_METHOD("get_other_pivot"), &PlayerModel::get_other_pivot);
    ClassDB::bind_method(D_METHOD("get_held_item"), &PlayerModel::get_held_item);
    ClassDB::bind_method(D_METHOD("set_offhand", "value"), &PlayerModel::set_offhand);
    ClassDB::bind_method(D_METHOD("get_offhand"), &PlayerModel::get_offhand);
    ClassDB::bind_method(D_METHOD("set_main_hand_item", "value"),
                         &PlayerModel::set_main_hand_item);
    ClassDB::bind_method(D_METHOD("get_main_hand_item"), &PlayerModel::get_main_hand_item);
    ClassDB::bind_method(D_METHOD("get_held_meshes"), &PlayerModel::get_held_meshes);
    ClassDB::bind_method(D_METHOD("set_speed_owner", "value"), &PlayerModel::set_speed_owner);
    ClassDB::bind_method(D_METHOD("get_speed_owner"), &PlayerModel::get_speed_owner);
    ClassDB::bind_method(D_METHOD("set_speed_owner_resolved", "value"),
                         &PlayerModel::set_speed_owner_resolved);
    ClassDB::bind_method(D_METHOD("get_speed_owner_resolved"),
                         &PlayerModel::get_speed_owner_resolved);

    ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "skin_texture", PROPERTY_HINT_RESOURCE_TYPE,
                              "Texture2D"),
                 "set_skin_texture", "get_skin_texture");
    ADD_PROPERTY(PropertyInfo(Variant::BOOL, "uv_overlay_enabled"), "set_uv_overlay_enabled",
                 "get_uv_overlay_enabled");
    ADD_PROPERTY(PropertyInfo(Variant::COLOR, "paint_color"), "set_paint_color", "get_paint_color");
    ADD_PROPERTY(PropertyInfo(Variant::BOOL, "skip_head_look"), "set_skip_head_look",
                 "get_skip_head_look");
    ADD_PROPERTY(PropertyInfo(Variant::BOOL, "inspect_pose"), "set_inspect_pose_flag",
                 "get_inspect_pose");
    ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "inspect_pitch"), "set_inspect_pitch",
                 "get_inspect_pitch");

    // Probe surface, under the script's own member names.
    ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "_swing"), "set_swing", "get_swing");
    ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "_hand_swing"), "set_hand_swing", "get_hand_swing");
    ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "_hand_swing_strength"),
                 "set_hand_swing_strength", "get_hand_swing_strength");
    ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "_inspect_share"), "", "get_inspect_share");
    ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "_run_time"), "set_run_time", "get_run_time");
    ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "_idle_time"), "set_idle_time", "get_idle_time");
    ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "_body_height"), "set_body_height", "get_body_height");
    ADD_PROPERTY(PropertyInfo(Variant::VECTOR4, "_body_light"), "set_body_light", "get_body_light");
    ADD_PROPERTY(PropertyInfo(Variant::BOOL, "_body_light_ready"), "", "get_body_light_ready");
    ADD_PROPERTY(PropertyInfo(Variant::VECTOR3I, "_light_cell"), "", "get_light_cell");
    ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "_light_refresh"), "", "get_light_refresh");
    ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "_hand_feed_timer"), "set_hand_feed_timer",
                 "get_hand_feed_timer");
    ADD_PROPERTY(PropertyInfo(Variant::BOOL, "_native_posed"), "set_native_posed",
                 "get_native_posed");
    ADD_PROPERTY(PropertyInfo(Variant::BOOL, "_native_frame"), "set_native_frame",
                 "get_native_frame");
    ADD_PROPERTY(PropertyInfo(Variant::BOOL, "_scripted_frame"), "set_scripted_frame",
                 "get_scripted_frame");
    ADD_PROPERTY(PropertyInfo(Variant::BOOL, "_pose_native"), "set_pose_native",
                 "get_pose_native");
    ADD_PROPERTY(PropertyInfo(Variant::STRING, "_pose_rig"), "set_pose_rig", "get_pose_rig");
    ADD_PROPERTY(PropertyInfo(Variant::BOOL, "_held_swing_half"), "", "get_held_swing_half");
    ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "_body_meshes"), "set_body_meshes",
                 "get_body_meshes");
    ADD_PROPERTY(PropertyInfo(Variant::STRING, "_clip"), "", "get_clip");
    ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "_restart_blend"), "set_restart_blend",
                 "get_restart_blend");
    ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "_clip_rest"), "set_clip_rest",
                 "get_clip_rest");
    ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "_body_material", PROPERTY_HINT_NONE, "",
                              PROPERTY_USAGE_DEFAULT, "ShaderMaterial"),
                 "set_body_material", "get_body_material");
    ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "_chunk_manager", PROPERTY_HINT_NONE, "",
                              PROPERTY_USAGE_DEFAULT, "Node"),
                 "set_chunk_manager", "get_chunk_manager");
    ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "_tree", PROPERTY_HINT_NONE, "",
                              PROPERTY_USAGE_DEFAULT, "AnimationTree"),
                 "set_animation_tree", "get_animation_tree");
    ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "_clip_player", PROPERTY_HINT_NONE, "",
                              PROPERTY_USAGE_DEFAULT, "AnimationPlayer"),
                 "set_clip_player", "get_clip_player");
    ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "_run_clip", PROPERTY_HINT_NONE, "",
                              PROPERTY_USAGE_DEFAULT, "Animation"),
                 "set_run_clip", "get_run_clip");
    ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "_head", PROPERTY_HINT_NONE, "",
                              PROPERTY_USAGE_DEFAULT, "Node3D"),
                 "", "get_head");
    ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "_chest_pivot", PROPERTY_HINT_NONE, "",
                              PROPERTY_USAGE_DEFAULT, "Node3D"),
                 "", "get_chest_pivot");
    ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "_held_arm", PROPERTY_HINT_NONE, "",
                              PROPERTY_USAGE_DEFAULT, "MeshInstance3D"),
                 "", "get_held_arm");
    ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "_held_pivot", PROPERTY_HINT_NONE, "",
                              PROPERTY_USAGE_DEFAULT, "Node3D"),
                 "", "get_held_pivot");
    ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "_swing_pivot", PROPERTY_HINT_NONE, "",
                              PROPERTY_USAGE_DEFAULT, "Node3D"),
                 "", "get_swing_pivot");
    ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "_other_pivot", PROPERTY_HINT_NONE, "",
                              PROPERTY_USAGE_DEFAULT, "Node3D"),
                 "", "get_other_pivot");
    ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "_held_item", PROPERTY_HINT_NONE, "",
                              PROPERTY_USAGE_DEFAULT, "MeshInstance3D"),
                 "", "get_held_item");
    ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "_offhand"), "set_offhand", "get_offhand");
    ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "_main_hand_item"), "set_main_hand_item",
                 "get_main_hand_item");
    ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "_held_meshes"), "", "get_held_meshes");
    ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "_speed_owner", PROPERTY_HINT_NONE, "",
                              PROPERTY_USAGE_DEFAULT, "Node"),
                 "set_speed_owner", "get_speed_owner");
    ADD_PROPERTY(PropertyInfo(Variant::BOOL, "_speed_owner_resolved"), "set_speed_owner_resolved",
                 "get_speed_owner_resolved");
}
