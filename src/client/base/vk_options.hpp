#ifndef FARLANDS_VK_OPTIONS_HPP
#define FARLANDS_VK_OPTIONS_HPP

// -----------------------------------------------------------------------------
// What the command line can ask V1 for.
//
// Split out of vk_scene.cpp when that file reached the line cap, along the
// responsibility the split should follow: the flags are the measurement harness, and the
// driver's job is the window and the frame loop. The flags are parsed here and not in
// `main`, which owns the window and nothing else.
// -----------------------------------------------------------------------------

#include "core/base_types.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace vk1 {
namespace detail {

// Defaults are the shipped behaviour: vsync OFF, the game's own `vsync_mode=0`
// (`project.godot:34`) -- `--vsync` asks for the FIFO frame time a measurement
// wants. `--novsync` still parses, as the flag's old name.
struct Options {
    const char* shader_dir = "build/vk";
    int32_t columns = 0;    // 0 = the driver's default
    int32_t frames = 0;     // 0 = until the window closes
    bool vsync = false;
    // Validation code is compiled into both build kinds, but the default follows the build:
    // off in a release build (`NDEBUG`, as the release preset sets) so a measurement run does not
    // pay the layer's wall-time cost, on in a debug build where it names mistakes.
#ifdef NDEBUG
    bool validation = false;
#else
    bool validation = true;
#endif
    // `--validate-strict`: turn the layer and its synchronization validation on, and let a
    // single ERROR it prints fail the run (exit code 7; 8 if the layer never loaded). Off by
    // default because it is the layer's slowest feature; a smoke test or a CI leg turns it on.
    bool validation_strict = false;
    bool draw_tiny = false;  // same draw calls, three indices each
    // `--occlusion`: wrap every indirect draw in an occlusion query and report the
    // share of submitted geometry that produced no samples -- what a Hi-Z cull
    // would remove. A measurement flag, not a rendering change.
    bool occlusion_probe = false;
    // `--pull-index`: keep the pull shader fetching each index itself instead of
    // routing indexed surfaces through vkCmdDrawIndexedIndirect. The A/B for
    // the hardware-indexed path, which lets the vertex cache reuse shading.
    bool pull_index = false;
    // `--no-face-cull`: the A/B for the facing split, which is on by default --
    // it measured 0.03-0.09 ms GPU across rd 32-64 for 23-33% fewer triangles
    // (docs/archive/v1-runs.md, runs 245-246). `--face-cull` still parses, as the flag's
    // old name.
    bool face_cull = true;
    // `--nohiz`/`--hiz`: the Hi-Z occlusion pass tests each drawable's box
    // against a depth pyramid built from the frame's own depth and skips the
    // proven invisible ones (vk_hiz.hpp). The persisted switch is the
    // settings file's `hiz_occlusion` row (default off); these flags are the
    // run's own A/B and are not written back.
    bool hiz = true;
    bool hiz_force = false;
    // `--merge-probe`: the greedy mesher ignores light and AO in its merge
    // key, pricing what lighting-independent merging would save. WRONG
    // shading by design -- a measurement flag, never a look.
    bool merge_probe = false;
    // `--walk-threads N`: the flush() cull walk's pool width including the
    // frame thread. 1 (the default) is the serial walk; N > 1 adds N - 1 pool
    // workers. Measured a wash on the dev box -- the stream pool already
    // saturates every core, so the walk's slices queue behind mesh work --
    // but the split is there for hardware with cores to spare.
    int walk_threads = 1;
    // `--walk-profile`: per-phase rdtsc attribution inside the cull walk,
    // printed as percentages beside the flush cpu line. Measurement only.
    bool walk_profile = false;
    // `--region-size N` / `--lod0-distance N`: the far-merge tuning
    // `MeshManager::set_far_merge_tuning` exposes, for A/B on other hardware --
    // the 2x2 / 8 optimum was measured on one CPU. 0 keeps the defaults.
    int32_t region_size = 0;
    int32_t lod0_distance = 0;
    // `--far2-distance N` / `--far2-detail F`: the fourth LOD tier's start and
    // detail level. The defaults turn it on at 50 chunks / 0.125 (stride 8);
    // `--far2-distance 0` disables it.
    int32_t far2_distance = 50;
    float far2_detail = 0.125f;
    // Stream through the game's ChunkWorld/WorldUpdater/MeshManager instead of
    // building the fixed region once. `columns` becomes the render distance in
    // chunks, which is the same knob the game's RD setting turns.
    bool stream = false;
    // `--far-hole`: the band where the world's geometry stops short of the far plane, filled
    // with the frame's fog colour, so the horizon reads as distance instead of as sky
    // (`src/client/render/vk_far_hole_pass.*`).
    bool far_hole = false;
    bool cull = true;        // frustum-cull the chunk surfaces; --nocull is the A/B
    // `--cull-fault`: make the cull test wrong on purpose -- it drops the chunks the
    // camera can see and draws the ones it cannot. Off by default, so a normal run is
    // unchanged; `tools/v1_cull_sweep.py --self-test` turns it on to prove the sweep
    // reports a difference when culling really hides something.
    bool cull_fault = false;
    // Write the frame the run ends on to this path (`--shot out.bmp`). Null means no
    // capture, which is every run that does not ask: the read-back is a stall.
    // `--cam yaw,pitch[,x[,z[,y]]]`: degrees and absolute blocks, overriding whatever the
    // mode picks. `tools/v1_cull_sweep.py` needs to look straight up, straight down and
    // stand on chunk boundaries; no single still camera covers those.
    float cam[5] = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
    int cam_fields = 0;
    const char* shot = nullptr;
    // `--shot-alt other.bmp`: the SAME frame drawn a second time with culling off, from
    // the same camera and the same world. Two runs cannot be compared -- the streamed
    // world differs between them (3,657 surfaces against 5,006 in one such pair, which is
    // what the first cull diff measured) -- so the A/B a pixel diff can trust has to
    // happen inside one process.
    const char* shot_alt = nullptr;
    // `--shot-control other.bmp`: the same frame a third time with culling ON, which is the
    // A/B's own control. It has to be 0 pixels from `--shot`; when it is not, the two pictures
    // differ for a reason other than the cull test and the pair is not evidence.
    const char* shot_control = nullptr;
    // `--look-demo dx,dy`: one synthetic mouse movement through the same rule the captured
    // mouse uses, printed and then exit. It needs no window, no world and no GPU, which is
    // what makes it the check a machine without a mouse can run.
    double look_demo[2] = {0.0, 0.0};
    int look_demo_fields = 0;
    // `--bind action=Name`, repeatable: a binding set from the command line, applied after the
    // controls file so a scripted run can ask for one key without touching the file. All of them
    // are applied as one set, which is what lets a swap (`sprint=LeftCtrl sneak=LeftShift`) work.
    std::vector<std::string> binds;
    // `--press Enter`, repeatable: a key held down for the whole run, as if a hand were on it.
    // It goes through the bindings, so `--press Enter --bind jump=Enter` jumps and `--press
    // Enter` alone does nothing: the check that a binding is really in the path.
    std::vector<std::string> press;
    // `--input seconds,Name[,hold]`, repeatable: a timed key or mouse button through `Window`,
    // and `--pointer seconds,x,y`: a timed pointer position. Both reach every reader, not only
    // the action map (`vk_input_script.hpp`).
    std::vector<std::string> inputs;
    std::vector<std::string> pointers;
    // `--effect <id>`, repeatable: the screen-effect passes a run draws, by the ids in
    // `data/shaders.json`. Empty means the picture goes straight to the window.
    std::vector<std::string> effects;
    // `--far-hole-demo`: build the mesh layer's camera and print how far its projection times
    // its inverse is from the identity. No window: the claim is arithmetic.
    bool far_hole_demo = false;
    // `--clock <seconds>`: one value every wall-clock read in the frame uses for the whole run,
    // so the same pose on the same world draws the same frame twice. Unpinned by default.
    bool clock_pinned = false;
    double clock_seconds = 0.0;
    // A scripted straight-line flight: a still camera never asks the updater for a
    // new ring, so a hitch count taken without it would be a count of nothing. The
    // flight clock starts once the world has settled.
    bool fly = false;
    // `--fly-seconds <s>`: fly for this many seconds of frame time (implies `--fly`) and
    // stop the run when it is done, so the flight matches a fixed wall-clock probe. Zero
    // keeps the frame-count stop (`--frames`).
    double fly_seconds = 0.0;
    // `--player`: the camera becomes the eye of the game's own `PlayerSim` body,
    // which walks, falls, jumps and swims against the world this run streams. It
    // needs `--stream` (the body collides with the streamed map). F toggles back to
    // the free-fly camera, which is what `--cam` and the cull sweeps still use.
    bool player = false;
    // `--player-demo`: the body walks, sprints and jumps on a scripted input instead
    // of the keyboard, and prints where it got to. A body nobody drives proves only
    // that it stands still.
    bool player_demo = false;
    // Which way the demo walks, in degrees. Terrain can wall a body in on one side
    // (a cliff at its feet), so the direction is a knob rather than an assumption.
    float demo_yaw = 0.0f;
    // `--edit`: the selection ray, the block outline, the crosshair, and the two mouse
    // buttons (left breaks, right places) through the game's own BlockEditor. It needs
    // `--stream`, because the editor writes into the streamed map. The outline and the
    // crosshair are drawn whenever there is an eye to draw them for.
    bool edit = false;
    // What a placement puts down (`--held <block id>`), and the game's default when the
    // flag is not given: stone, which is also what the demo places back.
    int32_t held = 0;
    // The Shaders menu's Noisy Blocks grain, on the block makers' 0..100 scale. 25 is
    // V1's own default: the game ships the effect off, and a port nobody can see is
    // not a port.
    float noise = 25.0f;
    // Print the highest water surface in the ring when the run ends, so a shot of the
    // water has somewhere to point at.
    bool find_water = false;
    // Fills a square pond of this radius (0 = no pond) into the world once the fill
    // settles, and puts the eye above it. The generated world has no surface water to
    // aim at, so a water shot needs one poured (src/client/render/vk_pond.hpp).
    int32_t pond = 0;
    // Opens the inventory screen at startup, so a run can take a shot of it: the
    // screen is otherwise behind the E key, which a shot cannot press.
    bool inventory = false;
    // Opens the chat with a few lines in it, for the same reason: no shot can press T.
    bool chat = false;
    // `--chat-line <text>`, repeatable: a line handed to the chat at the start of the run,
    // through the same box and hooks a typed line takes, with its answers printed. A run
    // proves a command without a window to type in.
    std::vector<std::string> chat_lines;
    // `--chat-tab <text>`, repeatable: a line typed into the open box with no Enter, then one
    // Tab pressed at its end; the run prints the input before and after, the ghost text and
    // the parameter hint. A headless box has no window to press a key on.
    std::vector<std::string> chat_tabs;
    // `--chat-after N`: run the scripted lines after N presented frames instead of before
    // the first one. A command that needs a body or a settled world needs the delay.
    int32_t chat_after = 0;
    // `--debug-screen`: the F3 panel open from the first frame, which a shot can show.
    bool debug_screen = false;
    // `--chunk-borders`: the debug lattice on every chunk boundary near the camera. Off by
    // default: it is a debug visual, not a feature of the game's frame.
    bool chunk_borders = false;
    // `--hitboxes`: a box around the player and the first live body. Off by default, like the
    // borders.
    bool hitboxes = false;
    // `--seam-probe`: build one chunk's surface twice and compare the two builds, printed and
    // then exit. Headless: no window, no GPU.
    bool seam_probe = false;
    // `--mob-spawn`: the timed goblin rule (one every 200 ticks, four at most). Off by
    // default, because the game does not have it (D3).
    bool mob_spawn = false;
    // `--mob-roll <0..1>`: a forced offhand dice roll, so a run can show a body carrying
    // its torch. Negative means the generator.
    float mob_roll = -1.0f;
    // `--mob-kill`: the first body dies once it stands, so its kit's drop is printed.
    bool mob_kill = false;
    // `--mob-loot-demo`: one body, one pile at its feet, the take and the throw, printed.
    bool mob_loot_demo = false;
    // `--mob-crowd N`: the summon ring once, the first settled frame -- `spawn_many`'s
    // own pattern, the same call the chat's `/spawn` makes. The benchmark's crowd case.
    int32_t mob_crowd = 0;
    // `--no-mouse-capture`: the cursor is never hidden or confined, however the run is
    // shaped -- for scripted runs whose window must not steal the pointer.
    bool no_mouse_capture = false;
    // `--measure-delay N`: settled frames the stats skip before they start counting, so
    // a benchmark's window is the steady state and not the fill's tail.
    int32_t measure_delay = 0;
    // Opens the pause column (`--pause`) or settings menu (`--menu`) at startup.
    bool menu = false;
    bool pause = false;
    // `--menu-page n`: the settings page the menu opens on (`--menu` alone opens General).
    // A toggle row lives on the Vulkan page, so a shot of it needs a way there.
    int32_t menu_page = 0;
    // `--menu-shader n`: a shader's own page, the one its settings square opens. -1 for none.
    int32_t menu_shader = -1;
    // `--menu-hover n`: pin the hover to row n. A shot has no pointer in it, so the hover state
    // the pictures must show needs a way to be held still. Negative means no pin.
    int32_t menu_hover = -1;
    // `--menu-scroll px`: the body's offset a shot is taken at, so a picture can show a part of
    // the page that is below the fold.
    float menu_scroll = 0.0f;
    // `--menu-select n`: the row the page opens on, so a shot can show the part of the page a
    // row sits in.
    int32_t menu_select = -1;
    // `--window WxH`: the framebuffer a run opens at. The default is the 1152x648 the briefs
    // measure at; 1894x954 is the other size the owner holds against the game's pictures.
    int32_t window_w = 1152;
    int32_t window_h = 648;
    // `--borderless`: cover the primary display without decorations, the mode that can take
    // an independent flip where a decorated window goes through DWM composition.
    bool borderless = false;
    // `--resize-after N`: ask the window for 1600x900 after N presented frames, so a run can
    // take the swapchain rebuild a person takes by maximizing. The scene pass is rebuilt with
    // it, which is the state the hand's pipeline has to be built against.
    int32_t resize_after = 0;
    // `--ui-demo`: a fixed pointer script through the pause menu, printed and then exit.
    // It needs no window and no GPU, and it calls the same `Menu::pointer` the frame loop
    // calls, so a click can be checked on a machine with no display.
    bool ui_demo = false;
    // `--launcher`: the title screen over the running world. It implies `--stream`: the
    // backdrop is the world the run is streaming, and PLAY is not a load.
    bool launcher = false;
    // `--launcher-demo`: the title's pointer and key script, printed and then exit. No
    // window, no GPU, same `Launcher::update` the frame loop calls.
    bool launcher_demo = false;
    // `--launcher-start [frames]`: press the title's primary row once the world behind it is
    // ready, or after that many frames, so a run can enter the world without a key press.
    // The frame after it is the one a person sees when they press CONTINUE.
    bool launcher_start = false;
    int32_t launcher_start_frames = 0;
    // `--third-person`: the body's camera four blocks back on the look ray, so a scripted
    // run can show the view without a key press. The aim ray stays the eye's.
    bool third_person = false;
    // `--skin <name>`: which skin the body wears, from `userdata/skins/<name>.png` or "skin" for
    // the shipped one. Empty reads the shipped file.
    std::string skin;
    // `--skin-demo`: the skin this run would wear, its size and its palette, printed and then
    // exit. Headless: no window, no world.
    bool skin_demo = false;
    // `--skin-preview`: the skin's head, front face, as 64 quads at the top-left of the HUD.
    bool skin_preview = false;
    // `--ui-rules-demo`: brief 40's five UI rules and the reticle card, printed with no window:
    // the compass's letters, the tooltip's box, the curtain's lattice, a burst of shards and the
    // plate's first lift.
    bool ui_rules_demo = false;
    // `--brief41-demo`, `--brief42-demo`, `--brief43-demo`: the settings filter and rail, the
    // last-tier shaders, and the block tools, each printed with no window and no GPU.
    bool brief41_demo = false;
    bool brief42_demo = false;
    bool brief43_demo = false;
    // `--skin-tools-demo`, `--liquid-lab-demo`, `--pose-tools-demo`: brief 44's three tools,
    // printed with no window and no GPU.
    bool skin_tools_demo = false;
    bool liquid_lab_demo = false;
    bool pose_tools_demo = false;
    // `--pose-clone`: the tool's own K key, for a run that has no keyboard: one frozen copy of
    // the player's pose, put down once the body has stepped its frame.
    bool pose_clone = false;
    // `--dummy-demo`: the dummy's rules headless. `--dummy`: one put down three blocks ahead of
    // the eye at the first frame, so a shot has a body in it and the swing path is live.
    bool dummy_demo = false;
    bool dummy_ahead = false;

    // The Tools page's screens, for a shot: 0 none (the pause column opens the page), 1 the block
    // maker, 2 the skin maker, 3 the liquid lab, 4 the Tools page itself.
    int32_t maker_screen = 0;
    // `--skin-maker-demo`, `--block-painter-demo`, `--liquid-lab-screen-demo`: the three makers'
    // own rules -- painting, saving, reading back -- printed with no window and no GPU.
    bool skin_maker_demo = false;
    bool block_painter_demo = false;
    bool liquid_lab_screen_demo = false;

    // `--clips-demo`: the baked pose tables, the retargeted tracks and the blend tree's
    // weights, printed and then exit. Headless.
    bool clips_demo = false;
    // `--texturepack <name>`: a pack under `userdata/packs/<name>/pack.json` whose block faces
    // win over `assets/textures/blocks`. Empty means the shipped textures.
    std::string texture_pack;
    // `--biome x,z`: print the biome at that column and exit. `--nearest-biome <name>`
    // adds the nearest column of that biome, from the same point (0,0 when no
    // `--biome` came first). Both are headless: no window, no world.
    float biome_at[2] = {0.0f, 0.0f};
    int32_t biome_fields = 0;
    std::string nearest_biome;
    // `--settings-demo`: three settings rows set, saved to V1's own file, read back, and each
    // reported as applied or not. Headless, so the file's round trip is checkable.
    bool settings_demo = false;
    // `--export-codes`: the crosshair's and the block outline's share codes out of the page's own
    // tables, each imported back, printed and then exit. Headless (`run_codes_demo`).
    bool export_codes = false;
    // `--code <text>`: a share code to apply to the settings rows by the same path the page's
    // import button uses. Empty means nothing to import; the caller hands it to the menu.
    std::string share_code;
    // `--shift-demo`: one shift-click and one shift-drag through the inventory's own rule,
    // printed. Headless: it needs the pack and nothing else.
    bool shift_demo = false;
    // `--mine-demo <block>,<tool>[,<ticks>]`: hold the button on a named block with a
    // named tool for N ticks and print the stage and the drop. Headless on purpose.
    std::string mine_block;
    std::string mine_tool;
    int32_t mine_ticks = 60;
    // `--kit-demo <item>`: one item's `use`, `tool` and `pose` entries as the game reads
    // them, printed and then exit. Headless, like `--mine-demo`: it needs no window and no GPU.
    std::string kit_item;
    // `--schematic <file>`: decode and plan one block file and print its facts and its
    // counters. Headless: no window, no world, no GPU.
    std::string schematic_path;
    // `--liquid-demo <water|lava|acid>`: one preset's strip generated, saved and played,
    // printed. Headless.
    std::string liquid_demo;
    // `--fill-demo`: pour a water source at the aim and fill it back with the bucket.
    bool fill_demo = false;
    // `--paste <file>`: paste at the aimed cell once the world has settled; `--paste-undo`
    // takes it back a little later, so one run shows both halves of the handshake.
    std::string paste_path;
    bool paste_dry_run = false;
    bool paste_undo = false;
    // `--paste-at x,y,z`: anchor the paste on a known cell instead of the crosshair.
    int32_t paste_at[3] = {0, 0, 0};
    bool paste_at_given = false;
    // `--mob-demo`: one goblin's whole loop on a scripted player, printed tick by tick with a
    // hash of the trace. Headless, because the loop it runs (`core/mob_loop`) asks no world a
    // question: this is the one run of the goblin a machine without a display can check.
    bool mob_demo = false;
    // Where `user://` points: the directory the save is read from and written to. The game's
    // own is its user data directory; pointing this at it opens the game's world here.
    std::string user_dir = "userdata";
    // A world cell to print when the run ends (`--block x,y,z`), for checking that a save is
    // the world the next run opens.
    int32_t block_at[3] = {-1, -1, -1};
    // A pile to drop in front of the camera when the world is ready (`--drop id[,count]`):
    // the first entity a run can look at, and the thing a headless run checks.
    int32_t drop_block = 0;
    int32_t drop_count = 1;
    // A second pile a little to the side, so a run can show the merge (`--drop2 id[,count]`).
    int32_t drop2_block = 0;
    int32_t drop2_count = 1;
    // What age the piles start at, in seconds (`--age s`): the fade and the end of a life are
    // minutes away otherwise, and a shot cannot wait five of them.
    double drop_age = 0.0;
    // A mob to walk beside the player (`--mob goblin`), and the flat direction it walks in
    // (`--mob-walk dx,dz`, normalised here): the first half of step 5's larger half.
    std::string mob;
    // Half-hearts the player takes the frame the body spawns (`--hurt 6`): the bars and the death
    // screen need a hit, and a run cannot wait for a mob to land one yet.
    float player_hurt = 0.0f;
    // `--table`: the crafting table's 3x3 screen, filled from the first recipe the table's grid
    // makes, because a shot cannot click a table block.
    bool table = false;
    // `--audio`: open the sound device and play the three clips (a measurement run leaves it off).
    // `--audio-probe`: decode the three files and print their lengths, with no device at all, which
    // is the part a headless run can check.
    bool audio = false;
    bool audio_probe = false;
    // `--audio-play`: with `--audio`, play each of the three clips once at start, so the call path
    // is in the log and a person at the machine can hear that the device works.
    bool audio_play = false;
    // Breath at spawn, in ticks (`--air 120`): the bubble row shows only while it is not full.
    int32_t player_air = -1;
    farlands::Vec3 mob_walk{0.0f, 0.0f, 0.0f};
    // Auto-respawn tick delay after death (-1 waits for the death screen's Respawn button).
    int32_t respawn_after_ticks = -1;
    // `--lose-device N`: pretend the GPU reported VK_ERROR_DEVICE_LOST once N frames have
    // been presented, so the device's exit path -- stop the loop, save, say so, exit
    // nonzero -- can be exercised on a driver that never loses anything. 0 is off.
    int32_t lose_device = 0;
    // Settings set before the first frame (`--set key=value`), applied through the same path
    // the menu's keys take. A menu a person has to press is a menu no script can check.
    struct SettingEdit {
        std::string key;
        double value = 0.0;
        std::string text;
    };
    std::vector<SettingEdit> settings;
};

// Every flag, in one pass. An argument that does not start with `-` is the shader
// directory, which is how a run points at SPIR-V built somewhere else.
[[nodiscard]] Options parse_options(int argc, char** argv);

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_OPTIONS_HPP
