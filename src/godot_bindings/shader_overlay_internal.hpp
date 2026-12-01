#ifndef FARLANDS_GODOT_BINDINGS_SHADER_OVERLAY_INTERNAL_HPP
#define FARLANDS_GODOT_BINDINGS_SHADER_OVERLAY_INTERNAL_HPP

// Shared between the overlay's layer builders and its frame body: the uniform a
// pass declares to be handed the frame before the one it draws into. It is one
// name in one place because the builder decides a pass has a history by looking
// for it and the walk feeds it every frame; two spellings would be a pass whose
// history is built and never advanced.
inline constexpr const char* kPreviousFrameUniform = "previous_frame";

#endif  // FARLANDS_GODOT_BINDINGS_SHADER_OVERLAY_INTERNAL_HPP
