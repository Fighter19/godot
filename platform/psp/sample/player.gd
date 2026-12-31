extends CharacterBody2D

const SPEED := 130.0
const JUMP := -300.0
const GRAVITY := 700.0


func _physics_process(delta: float) -> void:
	# The D-pad and the analog nub arrive as joypad 0. The default ui_* actions already
	# include both. Cross is JOY_BUTTON_A, see the "jump" action in the project settings.
	velocity.x = Input.get_axis(&"ui_left", &"ui_right") * SPEED
	velocity.y += GRAVITY * delta
	if is_on_floor() and Input.is_action_just_pressed(&"jump"):
		velocity.y = JUMP
		$Jump.play()
	if velocity.x != 0.0:
		$Sprite.flip_h = velocity.x < 0.0
	move_and_slide()
	for i in get_slide_collision_count():
		var hit := get_slide_collision(i)
		if hit.get_collider() is RigidBody2D:
			hit.get_collider().apply_central_impulse(-hit.get_normal() * 8.0)
