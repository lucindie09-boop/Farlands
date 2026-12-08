#include "godot_bindings/register_types.hpp"
#include "godot_bindings/block_break_overlay.hpp"
#include "godot_bindings/godot_log_sink.hpp"
#include "godot_bindings/platform_godot.hpp"
#include "godot_bindings/block_icon_renderer.hpp"
#include "godot_bindings/block_preview.hpp"
#include "godot_bindings/block_outline.hpp"
#include "godot_bindings/block_outline_builder.hpp"
#include "godot_bindings/biome_search.hpp"
#include "godot_bindings/block_icon_art.hpp"
#include "godot_bindings/block_textures.hpp"
#include "godot_bindings/chunk_manager.hpp"
#include "godot_bindings/render_seam_probe.hpp"
#include "godot_bindings/cloud_layer.hpp"
#include "godot_bindings/crafting_table_menu.hpp"
#include "godot_bindings/crosshair.hpp"
#include "godot_bindings/dropped_items.hpp"
#include "godot_bindings/fps_counter.hpp"
#include "godot_bindings/goblin.hpp"
#include "godot_bindings/goblin_model.hpp"
#include "godot_bindings/godrays_overlay.hpp"
#include "godot_bindings/hurt_overlay.hpp"
#include "godot_bindings/hotbar.hpp"
#include "debug/crash_dump.hpp"
#include "debug/system_stats_binding.hpp"
#include "godot_bindings/item_names.hpp"
#include "godot_bindings/liquid_texture_gen.hpp"
#include "godot_bindings/mob_lights.hpp"
#include "godot_bindings/loot_tables.hpp"
#include "godot_bindings/blur_chain.hpp"
#include "godot_bindings/body_batch.hpp"
#include "godot_bindings/mob_body.hpp"
#include "godot_bindings/mob_crowd.hpp"
#include "godot_bindings/bodies.hpp"
#include "godot_bindings/mob_sleep.hpp"
#include "godot_bindings/mob_behaviors.hpp"
#include "godot_bindings/mobs.hpp"
#include "godot_bindings/nav_route_cache.hpp"
#include "godot_bindings/player_controller.hpp"
#include "godot_bindings/player_model.hpp"
#include "godot_bindings/shader_overlay.hpp"
#include "godot_bindings/airbar.hpp"
#include "godot_bindings/block_break_particles.hpp"
#include "godot_bindings/chat.hpp"
#include "godot_bindings/chunk_borders.hpp"
#include "godot_bindings/compass_hud.hpp"
#include "godot_bindings/crosshair_preview.hpp"
#include "godot_bindings/death_screen.hpp"
#include "godot_bindings/debug_screen.hpp"
#include "godot_bindings/debug_tick_marker.hpp"
#include "godot_bindings/healthbar.hpp"
#include "godot_bindings/hitbox_overlay.hpp"
#include "godot_bindings/inventory.hpp"
#include "godot_bindings/liquid_animator.hpp"
#include "godot_bindings/liquid_texture_lab.hpp"
#include "godot_bindings/nav_trace.hpp"
#include "godot_bindings/pose_clone_debug.hpp"
#include "godot_bindings/skin_pixels.hpp"
#include "godot_bindings/skin_preview.hpp"
#include "godot_bindings/spike_logger.hpp"
#include "godot_bindings/tool_loader.hpp"
#include "godot_bindings/tooltips.hpp"
#include "godot_bindings/ui_art.hpp"
#include "godot_bindings/settings_menu.hpp"
#include "godot_bindings/title_screen.hpp"
#include "godot_bindings/ui_sheen.hpp"
#include "godot_bindings/menu_layer.hpp"
#include "godot_bindings/boot_scene.hpp"
#include "godot_bindings/ui_icon_throw.hpp"
#include "godot_bindings/ui_shatter.hpp"
#include "godot_bindings/ui_block_curtain.hpp"
#include "godot_bindings/wand.hpp"
#include "godot_bindings/zombie_model.hpp"
#include "godot_bindings/viewmodel_meshes.hpp"
#include "godot_bindings/viewmodel_pose.hpp"
#include "godot_bindings/viewmodel.hpp"
#include "godot_bindings/block_manager.hpp"
#include "godot_bindings/clip_retarget.hpp"
#include "godot_bindings/dummy.hpp"
#include "godot_bindings/goblin_spawn.hpp"
#include "godot_bindings/item_poses.hpp"
#include "godot_bindings/mob_equipment.hpp"
#include "godot_bindings/schematic_files.hpp"
#include "godot_bindings/skin_manager.hpp"
#include "godot_bindings/ui_scale.hpp"
#include "render/texture_array_generator.hpp"
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/defs.hpp>
#include <godot_cpp/godot.hpp>

using namespace godot;
using namespace VoxelEngine;

void initialize_chunk_module(ModuleInitializationLevel p_level) {
    if (p_level != MODULE_INITIALIZATION_LEVEL_SCENE) {
        return;
    }

    // First, so anything that faults or complains on the way up still reaches the
    // engine's own printers through the core's LogSink
    // (src/core/base_types.hpp). Core files that no longer include a Godot header
    // report through farlands::active_log_sink(); this is what that points at.
    install_godot_log_sink();
    // Same reason, and the same place: core code that reads a file, a clock or the
    // command line asks farlands::active_platform() rather than reaching for the
    // engine, and this is what that points at.
    install_godot_platform();

    // Before anything else can fault. The engine's own crash log has been useless
    // for this: the process dies before its handler prints, so the log just stops
    // mid-initialization. See debug/crash_dump.hpp for what is written instead.
    {
        OS* os = OS::get_singleton();
        if (os != nullptr) {
            const String directory = os->get_user_data_dir() + "/crashes";
            const String used =
                String(debug::install_crash_dump_handler(std::string(directory.utf8().get_data())).c_str());
            if (!used.is_empty()) {
                print_line(String("[crash] unhandled-exception reports go to ") + used);
            }
        }
    }

    ClassDB::register_class<VoxelEngine::RenderSeamProbe>();
    ClassDB::register_class<VoxelEngine::ChunkManager>();
    ClassDB::register_class<::PlayerController>();
    ClassDB::register_class<::PlayerModel>();
    ClassDB::register_class<::BlockTextures>();
    ClassDB::register_class<::ItemNames>();
    ClassDB::register_class<::BlockIconArt>();
    ClassDB::register_class<::BlockOutlineBuilder>();
    ClassDB::register_class<::BlockOutline>();
    ClassDB::register_class<::SkinPixels>();
    ClassDB::register_class<::ViewmodelMeshes>();
    ClassDB::register_class<::ViewmodelPose>();
    ClassDB::register_class<::LiquidTextureGen>();
    ClassDB::register_class<::LootTables>();
    ClassDB::register_class<::Mobs>();
    ClassDB::register_class<::MobBehaviors>();
    ClassDB::register_class<::Bodies>();
    ClassDB::register_class<::BodyBatch>();
    ClassDB::register_class<::BlurChain>();
    ClassDB::register_class<::UIScale>();
    ClassDB::register_class<::MobEquipment>();
    ClassDB::register_class<::ItemPoses>();
    ClassDB::register_class<::SchematicFiles>();
    ClassDB::register_class<::SkinManager>();
    ClassDB::register_class<::BlockManager>();
    ClassDB::register_class<::Dummy>();
    ClassDB::register_class<::ClipRetarget>();
    ClassDB::register_class<::GoblinSpawn>();
    ClassDB::register_class<::SystemStats>();
    ClassDB::register_class<::BiomeSearch>();
    ClassDB::register_class<::MobBody>();
    ClassDB::register_class<::MobCrowd>();
    ClassDB::register_class<::Goblin>();
    ClassDB::register_class<::DroppedItems>();
    ClassDB::register_class<::Viewmodel>();
    ClassDB::register_class<::ShaderOverlay>();
    ClassDB::register_class<::FpsCounter>();
    ClassDB::register_class<::GodRaysOverlay>();
    ClassDB::register_class<::HurtOverlay>();
    ClassDB::register_class<::BlockBreakOverlay>();
    ClassDB::register_class<::CloudLayer>();
    ClassDB::register_class<::Hotbar>();
    ClassDB::register_class<::Crosshair>();
    ClassDB::register_class<::MobLights>();
    ClassDB::register_class<::NavRouteCache>();
    ClassDB::register_class<::MobSleep>();
    ClassDB::register_class<::BlockIconRenderer>();
    ClassDB::register_class<::BlockPreview>();
    ClassDB::register_class<::SkinPreview>();
    ClassDB::register_class<::Wand>();
    ClassDB::register_class<::CraftingTableMenu>();
    ClassDB::register_class<::UIBlockCurtain>();
    ClassDB::register_class<::GoblinModel>();
    ClassDB::register_class<::ZombieModel>();
    ClassDB::register_class<::Healthbar>();
    ClassDB::register_class<::Airbar>();
    ClassDB::register_class<::DeathScreen>();
    ClassDB::register_class<::CompassHud>();
    ClassDB::register_class<::CrosshairPreview>();
    ClassDB::register_class<::BlockBreakParticles>();
    ClassDB::register_class<::Tooltips>();
    ClassDB::register_class<::LiquidTextureLab>();
    ClassDB::register_class<::LiquidAnimator>();
    ClassDB::register_class<::DebugScreen>();
    ClassDB::register_class<::SpikeLogger>();
    ClassDB::register_class<::DebugTickMarker>();
    ClassDB::register_class<::NavTrace>();
    ClassDB::register_class<::HitboxOverlay>();
    ClassDB::register_class<::ChunkBorders>();
    ClassDB::register_class<::PoseCloneDebug>();
    ClassDB::register_class<::Chat>();
    ClassDB::register_class<::ToolLoader>();
    // Qualified: `src/core/inventory.hpp` owns VoxelEngine::Inventory, and this file has
    // `using namespace VoxelEngine` above.
    ClassDB::register_class<::Inventory>();
    ClassDB::register_class<::UIShatter>();
    ClassDB::register_class<::UIShatterSurface>();
    ClassDB::register_class<::UIIconThrow>();
    ClassDB::register_class<::UIArt>();
    ClassDB::register_class<::SettingsMenu>();
    ClassDB::register_class<::TitleScreen>();
    ClassDB::register_class<::UISheen>();
    ClassDB::register_class<::MenuLayer>();
    ClassDB::register_class<::BootScene>();
}

void terminate_chunk_module(ModuleInitializationLevel p_level) {
    if (p_level != MODULE_INITIALIZATION_LEVEL_SCENE) {
        return;
    }
    TextureArrayGenerator::cleanup();
}

extern "C" {
    GDExtensionBool GDE_EXPORT gdextension_init(GDExtensionInterfaceGetProcAddress p_get_proc_address, GDExtensionClassLibraryPtr p_library, GDExtensionInitialization *r_initialization) {
        godot::GDExtensionBinding::InitObject init_obj(p_get_proc_address, p_library, r_initialization);
        
        init_obj.register_initializer(initialize_chunk_module);
        init_obj.register_terminator(terminate_chunk_module);
        init_obj.set_minimum_library_initialization_level(MODULE_INITIALIZATION_LEVEL_SCENE);
        
        return init_obj.init();
    }
}
