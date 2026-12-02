extends "res://scripts/goblin_model.gd"
## The zombie's body: the goblin's rig, clips, walk blend and batch, wearing the zombie's own
## picture and its own six boxes.
##
## Nothing here is a second model script: a mob's model is the split of its source mesh into the
## six parts the player's clips turn (`goblin_model.gd`), and a mob whose export was authored
## with the same six parts changes only the two things that are actually its own -- which
## surfaces are which part, and which picture they wear. The mesh itself (assets/models/zombie.obj)
## is handed over by the spawn tool, so this file states no path to it.
##
## The zombie's export is ONE mesh of six surfaces, in this order: leg, leg, torso, arm, arm,
## head -- the goblin's six hung parts without its ears, chin and nose. So the head is a box of
## its own here, and its joint is that box's (the neck); nothing rides on it.

## The zombie's skin: one texture for all six surfaces (the obj's .mtl is not in the tree).
const ZOMBIE_TEXTURE: Texture2D = preload("res://assets/models/zombie.png")

## Surface index -> rig part, in the zombie obj's own order (one surface per `o` block). The
## names are the clips' own (`arm`/`leg` on -x, `arm2`/`leg2` on +x), as in the goblin's split.
const ZOMBIE_SURFACES := {
	"leg": [0],
	"leg2": [1],
	"torso": [2],
	"arm": [3],
	"arm2": [4],
	"head": [5],
}


func _skin_albedo() -> Texture2D:
	return ZOMBIE_TEXTURE


func _part_surfaces() -> Dictionary:
	return ZOMBIE_SURFACES


## The head is one box, so its joint is its own box: no ears, chin or nose to average in.
func _joint_surfaces() -> Dictionary:
	return {"head": [5]}
