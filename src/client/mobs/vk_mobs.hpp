#ifndef FARLANDS_VK_MOBS_HPP
#define FARLANDS_VK_MOBS_HPP

// V1's mob bodies, split by what they own:
//
// - `MobSim` (`engine/mobs/mob_sim.hpp`): the simulation -- spawning, movement,
//   fighting, routes and loot. It reads the game's own mob data and never opens a
//   model file, so it links and tests with no Vulkan and no render device.
// - `MobDraw` (`vk_mob_draw.hpp`): the drawing -- the .obj models, the poses, the
//   held items and the skin pass. It reads `MobSim`'s bodies and owns every mesh
//   and layer.
// - `MobBody` (`engine/mobs/mob_body.hpp`): one body's whole state, the struct
//   both halves share.
//
// What was one `Mobs` class is now the two classes above; this header stays as the
// one include the call sites already use. `vk_mob_names.hpp` carries the aliases
// that keep the engine's names answering to the ones the client already says.

#include "src/client/mobs/vk_mob_draw.hpp"
#include "src/client/mobs/vk_mob_names.hpp"

#endif // FARLANDS_VK_MOBS_HPP
