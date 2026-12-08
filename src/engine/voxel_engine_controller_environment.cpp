#include "engine/voxel_engine_controller.hpp"

#include "godot_bindings/convert.hpp"

// The environment forwarders: each is one line onto EnvironmentController, split
// out when this file reached the 500-line cap. Text moved verbatim.

namespace VoxelEngine {

void VoxelEngineController::set_night_sky_color(const godot::Color& color) { environment_controller.set_night_sky_color(convert::to_farlands(color)); }
godot::Color VoxelEngineController::get_night_sky_color() const { return convert::to_godot(environment_controller.get_night_sky_color()); }

void VoxelEngineController::set_day_zenith_color(const godot::Color& color) { environment_controller.set_day_zenith_color(convert::to_farlands(color)); }
godot::Color VoxelEngineController::get_day_zenith_color() const { return convert::to_godot(environment_controller.get_day_zenith_color()); }

void VoxelEngineController::set_night_zenith_color(const godot::Color& color) { environment_controller.set_night_zenith_color(convert::to_farlands(color)); }
godot::Color VoxelEngineController::get_night_zenith_color() const { return convert::to_godot(environment_controller.get_night_zenith_color()); }

void VoxelEngineController::set_day_horizon_color(const godot::Color& color) { environment_controller.set_day_horizon_color(convert::to_farlands(color)); }
godot::Color VoxelEngineController::get_day_horizon_color() const { return convert::to_godot(environment_controller.get_day_horizon_color()); }

void VoxelEngineController::set_night_horizon_color(const godot::Color& color) { environment_controller.set_night_horizon_color(convert::to_farlands(color)); }
godot::Color VoxelEngineController::get_night_horizon_color() const { return convert::to_godot(environment_controller.get_night_horizon_color()); }

void VoxelEngineController::set_contrast(double contrast) { environment_controller.set_contrast(contrast); }
double VoxelEngineController::get_contrast() const { return environment_controller.get_contrast(); }
void VoxelEngineController::set_saturation(double saturation) { environment_controller.set_saturation(saturation); }
double VoxelEngineController::get_saturation() const { return environment_controller.get_saturation(); }
void VoxelEngineController::set_ao_color(const godot::Color& color) { environment_controller.set_ao_color(convert::to_farlands(color)); }
godot::Color VoxelEngineController::get_ao_color() const { return convert::to_godot(environment_controller.get_ao_color()); }
void VoxelEngineController::set_ao_strength(double strength) { environment_controller.set_ao_strength(strength); }
double VoxelEngineController::get_ao_strength() const { return environment_controller.get_ao_strength(); }
void VoxelEngineController::set_darkness_color(const godot::Color& color) { environment_controller.set_darkness_color(convert::to_farlands(color)); }
godot::Color VoxelEngineController::get_darkness_color() const { return convert::to_godot(environment_controller.get_darkness_color()); }

void VoxelEngineController::set_fog_density(double density) { environment_controller.set_fog_density(density); }
double VoxelEngineController::get_fog_density() const { return environment_controller.get_fog_density(); }
void VoxelEngineController::set_fog_mode(int32_t mode) { environment_controller.set_fog_mode(mode); }
int32_t VoxelEngineController::get_fog_mode() const { return environment_controller.get_fog_mode(); }
void VoxelEngineController::set_mipmaps_enabled(bool enabled) { environment_controller.set_mipmaps_enabled(enabled); }
bool VoxelEngineController::get_mipmaps_enabled() const { return environment_controller.get_mipmaps_enabled(); }
void VoxelEngineController::set_mipmap_bias(double bias) { environment_controller.set_mipmap_bias(bias); }
double VoxelEngineController::get_mipmap_bias() const { return environment_controller.get_mipmap_bias(); }
void VoxelEngineController::set_textures_enabled(bool enabled) { environment_controller.set_textures_enabled(enabled); }
bool VoxelEngineController::get_textures_enabled() const { return environment_controller.get_textures_enabled(); }
void VoxelEngineController::set_compression_enabled(bool enabled) { environment_controller.set_compression_enabled(enabled); }
bool VoxelEngineController::get_compression_enabled() const { return environment_controller.get_compression_enabled(); }
void VoxelEngineController::set_render_distance_blocks(float blocks) { environment_controller.set_render_distance_blocks(blocks); }
float VoxelEngineController::get_render_distance_blocks() const { return environment_controller.get_render_distance_blocks(); }

} // namespace VoxelEngine
