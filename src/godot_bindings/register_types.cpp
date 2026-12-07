#include "godot_bindings/register_types.hpp"
#include "godot_bindings/block_break_overlay.hpp"
#include "godot_bindings/block_icon_renderer.hpp"
#include "godot_bindings/block_preview.hpp"
#include "godot_bindings/block_outline.hpp"
#include "godot_bindings/block_outline_builder.hpp"
#include "godot_bindings/biome_search.hpp"
#include "godot_bindings/block_icon_art.hpp"
#include "godot_bindings/block_textures.hpp"
#include "godot_bindings/chunk_manager.hpp"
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
#include "godot_bindings/skin_pixels.hpp"
#include "godot_bindings/skin_preview.hpp"
#include "godot_bindings/ui_block_curtain.hpp"
#include "godot_bindings/wand.hpp"
#include "godot_bindings/zombie_model.hpp"
#include "godot_bindings/viewmodel_meshes.hpp"
#include "godot_bindings/viewmodel_pose.hpp"
#include "godot_bindings/viewmodel.hpp"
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
