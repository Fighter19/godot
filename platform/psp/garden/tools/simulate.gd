extends SceneTree
## Runs the village without a screen: godot --headless --path . -s tools/simulate.gd -- [days] [care] [seed]
## care: 0 for a village left alone by its player, 1 for one that is looked after.


func _init() -> void:
	var args := OS.get_cmdline_user_args()
	var days := int(args[0]) if args.size() > 0 else 100
	var care := float(args[1]) if args.size() > 1 else 1.0
	seed(int(args[2]) if args.size() > 2 else 1)
	var life := VillageLife.new()
	life.start()
	var stats := {}
	var minds := {}
	for i in 3:
		life.people.append(life.new_person(i))
	var quiet := args.size() > 3
	life.happened.connect(func(text: String, important: bool) -> void:
		stats[text.get_slice(" ", 1)] = stats.get(text.get_slice(" ", 1), 0) + 1
		if important and not quiet:
			print("Day %3d  %s" % [life.day(), text]))
	var moods := 0.0
	var gloomy := 0
	var samples := 0
	var today := 1
	var step := 0.5
	for i in int(days * VillageLife.DAY / step):
		life.tick(step)
		for p in life.people:
			if p.egg > 0.0:
				p.egg += step
				if p.egg > 40.0:
					p.egg = 0.0
		if life.day() != today:
			today = life.day()
			life.new_day()
			for p in life.people:
				if p.egg > 0.0:
					continue
				moods += p.mood
				samples += 1
				gloomy += int(life.is_depressed(p) or life.is_anxious(p))
				for mind: String in p.minds:
					minds[mind] = minds.get(mind, 0) + 1
				if randf() < care:
					life.ask_how(p)
					life.comfort(p)
					if randf() < 0.2:
						life.gift(p, ["plush", "chisel", "song", "lens", "pearl", "cake"].pick_random())
					if p.food < 40.0:
						life.fed(p, VillageLife.FOOD_LAND.keys().pick_random())
	print("--- %d days, care %.1f" % [days, care])
	print("mood %.0f  low %.0f %%  people %d  remembered %d  works %d  land %d  tidiness %.0f" % [moods / samples, 100.0 * gloomy / samples, life.people.size(), life.remembered.size(), life.works.size(), life.land_count(), life.tidiness])
	print("store ", life.store, " wares ", life.wares)
	var kinds := {}
	for t: Dictionary in life.things.values():
		kinds[t.k] = kinds.get(t.k, 0) + 1
	print("things ", kinds)
	var biomes := []
	for i in 6:
		biomes.append(life.land.count(i))
	print("land ", biomes, "  minds (person days) ", minds, " of ", samples)
	for p in life.people:
		print("%-7s %-8s age %4.1f %-9s hobby %-11s mood %3.0f stress %3.0f gloom %3.0f goal %s %.2f fear %s made %d raised %d %s" % [p.name, VillageLife.STAGES[p.stage], p.age, p.role, p.hobby, p.mood, p.stress, p.gloom, p.goal, life.goal_progress(p), p.fear, p.made, p.raised, p.minds])
	var saved: Variant = JSON.parse_string(JSON.stringify(life.to_data()))
	var other := VillageLife.new()
	other.from_data(saved)
	print("save ok ", other.land == life.land and other.things.size() == life.things.size(), "  ", JSON.stringify(life.to_data()).length() + JSON.stringify(life.people).length(), " bytes")
	quit()
