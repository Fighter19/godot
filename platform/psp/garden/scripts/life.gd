class_name VillageLife
extends RefCounted
## The life of the creatures and of their island, as plain data. Knows nothing about the screen, so it can run for
## years in a test, see tools/simulate.gd. Time only passes while someone plays: nobody is lost while you are away.

signal happened(text: String, important: bool)
signal tile_changed(tile: int)
signal funeral_starts(record: Dictionary)
signal came(person: Dictionary) # A new egg.
signal left(person: Dictionary)

const DAY := 240.0 # Seconds.
const SIZE := 14 # The island has SIZE² tiles.
const MAX_PEOPLE := 9
const GROWING := 56 # Plants and other things to harvest, as many as the PSP draws well.
const STAGES := ["droplet", "trickle", "stream", "river"] # Baby, youth, adult, elder.
const STAGE_DAYS := [0.0, 2.5, 6.0, 30.0]
const NAMES := ["Pip", "Momo", "Bibi", "Lulu", "Taro", "Nemi", "Coco", "Fizz", "Olli", "Suki", "Dew", "Koi", "Miro", "Puca", "Rill", "Sora", "Tide",
	"Umi", "Wisp", "Yuzu", "Brook", "Delta", "Echo", "Fjord", "Gully", "Haze", "Juno", "Kelp", "Lagoon", "Mist"]
const COLORS := ["5cc8ff", "8ee35a", "ff9ac6", "ffd35a", "b79bff", "ff9d6b", "6fe8d2"]

enum Land { SEA, MEADOW, BEACH, GLOW, EMBER, CLOUD }
const LAND_NAMES := ["sea", "meadow", "beach", "glow grove", "ember rocks", "cotton hill"]
## What somebody eats decides which land they make.
const FOOD_LAND := { "berry": Land.MEADOW, "melon": Land.BEACH, "glowcap": Land.GLOW, "pepper": Land.EMBER, "cake": Land.CLOUD }
const LAND_FOOD := ["", "berry", "melon", "glowcap", "pepper", "cake"]
const LAND_STUFF := ["", "wood", "shell", "dust", "stone", "fluff"]
const STUFF := ["wood", "stone", "shell", "dust", "fluff"]

## hand: simple enough for the player. Everything else needs a creature that builds.
const BUILDINGS := {
	"bench": { "name": "Bench", "need": { "wood": 2 }, "hand": true, "note": "For a chat. Friends are made here." },
	"lamp": { "name": "Lamp", "need": { "wood": 1, "dust": 1 }, "hand": true, "note": "Nobody needs to fear the dark." },
	"flowerbed": { "name": "Flower bed", "need": { "wood": 1, "fluff": 1 }, "hand": true, "note": "For those who like gardening." },
	"hut": { "name": "Hut", "need": { "wood": 4, "stone": 2 }, "note": "A calm place to rest." },
	"kitchen": { "name": "Kitchen", "need": { "wood": 3, "stone": 3 }, "note": "Cooks turn harvests into meals." },
	"workshop": { "name": "Workshop", "need": { "wood": 4, "shell": 2 }, "note": "Crafters make goods to trade." },
	"bath": { "name": "Bath", "need": { "stone": 3, "shell": 2 }, "note": "Clean and playful swimmers." },
	"piano": { "name": "Piano", "need": { "wood": 5, "dust": 2 }, "note": "Somebody may turn out to be a pianist." },
	"studio": { "name": "Studio", "need": { "stone": 4, "wood": 2 }, "note": "A block of stone waits for an artist." },
	"telescope": { "name": "Telescope", "need": { "dust": 3, "wood": 2 }, "note": "For looking at the stars." },
}
const ROLES := {
	"gardener": ["calm", "tidy"], "builder": ["bold", "calm"], "cook": ["kind", "curious"], "cleaner": ["tidy", "calm"],
	"carer": ["kind", "calm"], "crafter": ["curious", "tidy"],
}
## hobby: what it needs nearby, and the trait that goes with it.
const HOBBIES := {
	"music": ["piano", "calm"], "sculpting": ["studio", "curious"], "swimming": ["bath", "playful"],
	"stargazing": ["telescope", "curious"], "gardening": ["flowerbed", "kind"],
}
const HOBBY_PEOPLE := { "music": "pianist", "sculpting": "sculptor", "swimming": "swimmer", "stargazing": "stargazer", "gardening": "gardener at heart" }
const RANKS := ["a beginner", "handy", "skilled", "a master", "a legend"]
const TRAITS := ["kind", "bold", "tidy", "curious", "calm", "playful"]
const FEARS := {
	"dark": "the dark", "lonely": "being alone", "hunger": "going hungry", "dirt": "dirt", "crowds": "crowds", "water": "being splashed", "loss": "losing somebody",
}
const GOALS := {
	"master": "to master a craft", "artist": "to make five things that stay", "friends": "to have three close friends", "love": "to share life with somebody",
	"land": "to raise ten pieces of land", "teacher": "to teach a junior everything", "swim": "to swim like a champion", "home": "to live in a village with six buildings",
}
## Tools open the way to a skill, others help with feelings.
const GIFT_SKILLS := { "chisel": "sculpting", "song": "music", "lens": "stargazing", "trowel": "gardening", "cookbook": "cook" }

## How minds can differ. Some are born with it, some comes from what happened. All of them can live well here.
const MINDS := {
	"autism": { "name": "Autistic", "born": true, "about": "Loves one thing deeply, and routines. Crowds are loud.", "helps": "Calm places, and time for the special interest." },
	"adhd": { "name": "ADHD", "born": true, "about": "Full of ideas, hops between tasks, sometimes unstoppable.", "helps": "Change, and joining in for a while." },
	"ptsd": { "name": "PTSD", "about": "Something bad still echoes. Startles, sleeps badly.", "helps": "Safety, comfort, a plush. It can heal." },
	"bpd": { "name": "Borderline", "about": "Feels everything at full strength. Fears being left.", "helps": "Steady care, day after day. It settles." },
	"npd": { "name": "Narcissistic", "about": "Needs to shine, and hides how fragile that is.", "helps": "Interest in the drop, not only in its deeds." },
}

var time := 0.0
var people: Array[Dictionary] = [] # Shared with the game, these are its pets.
var land := PackedByteArray()
var things := {} # tile (as text) -> { k: kind, g: growth, and more }
var store := {} # What the village owns: food, meals and materials.
var wares := [] # Goods crafters made, for trades.
var remembered := [] # Those who died.
var works := [] # What was created: { by, name, what, about, quality }
var tidiness := 70.0
var next_id := 1
var _slow := 0.0
var _since := 0.0
var _round := 0.0 # How long the last round through everybody took.
var _turn := 0
var outing: Array[String] = [] # Those who came along to another area.


#region Beginnings


func start() -> void:
	land.resize(SIZE * SIZE)
	land.fill(Land.SEA)
	for tile in SIZE * SIZE:
		var p := place_of(tile)
		if Vector2(p.x, p.z - 0.5).length() < 5.4:
			land[tile] = Land.MEADOW if p.x < 3.0 else Land.BEACH
	store = { "wood": 5, "stone": 3, "meal": 2, "shell": 1 }
	for at: Array in [[5, 5, "plant"], [5, 8, "plant"], [4, 7, "stuff"], [8, 6, "plant"], [9, 7, "stuff"], [7, 5, "stuff"], [6, 6, "bench"]]:
		things[str(at[1] * SIZE + at[0])] = { "k": at[2], "g": 1.0 }


func new_person(index: int, parents: Array = []) -> Dictionary:
	var taken := people.map(func(p: Dictionary) -> String: return p.name)
	taken.append_array(remembered.map(func(r: Dictionary) -> String: return r.name))
	var name: String = NAMES[index % NAMES.size()]
	for i in NAMES.size():
		if name not in taken:
			break
		name = NAMES[(index + i) % NAMES.size()]
	var person := {
		"name": name, "color": COLORS[index % COLORS.size()], "area": "isle", "egg": 0.0, "swim": 0.0, "food": 70.0, "clean": 60.0, "mood": 60.0,
		"bond": 0.0, "size": 0.8, "ring": "", "hat": "", "slides": 0,
		"id": "p%d" % next_id, "age": 0.0, "stage": 0, "genes": {}, "company": 60.0, "stress": 10.0, "gloom": 0.0, "scare": 0.0, "rut": 0.0, "habit": "",
		"role": "", "senior": "", "hobby": "", "skills": {}, "talent": [], "goal": GOALS.keys().pick_random(), "reached": false, "fear": FEARS.keys().pick_random(),
		"minds": [], "root": 0.0, "warm": 0.0, "harsh": 0.0, "praise": 0.0, "likes": "", "bonds": {}, "crush": "", "partner": "", "nest": 0.0, "told_full": false, "diet": {}, "taste": FOOD_LAND.keys().pick_random(), "raised": 0, "made": 0, "taught": 0,
		"feats": [], "spark": "", "offer": {}, "asked": -1.0, "news": "", "grief": 0.0, "grief_for": "", "wait": 0.0, "courage": false,
	}
	next_id += 1
	for gene: String in TRAITS:
		var value := randf()
		if not parents.is_empty():
			value = clampf(parents.pick_random().genes[gene] + randf_range(-0.2, 0.2), 0.0, 1.0)
		person.genes[gene] = value
	# These two run in families, no upbringing causes them.
	for mind: String in ["autism", "adhd"]:
		var chance := 0.09
		for parent: Dictionary in parents:
			if mind in parent.minds:
				chance += 0.25
		if randf() < chance:
			person.minds.append(mind)
	person.likes = ["ball", "hat", "plush", "shell", "cake", "melon", "berry", "pearl", "pebble"].pick_random()
	return person


## Fills in what older save files lack.
func complete(saved: Dictionary) -> Dictionary:
	var person := new_person(people.size())
	for key: String in saved:
		# JSON knows no integers.
		person[key] = int(saved[key]) if person.get(key) is int else saved[key]
	return person


func to_data() -> Dictionary:
	return {
		"time": time, "land": Array(land), "things": things, "store": store, "wares": wares, "remembered": remembered, "works": works,
		"tidiness": tidiness, "next_id": next_id,
	}


func from_data(data: Dictionary) -> void:
	time = data.time
	land = PackedByteArray(data.land)
	things = data.things
	store = data.store
	for item: String in store:
		store[item] = int(store[item])
	wares = data.wares
	remembered = data.remembered
	works = data.works
	tidiness = data.tidiness
	next_id = int(data.next_id)


## They looked after each other while you were gone.
func welcome_back(hours: float) -> void:
	if hours < 3.0:
		return
	for p in people:
		p.food = maxf(p.food, 60.0)
		p.clean = maxf(p.clean, 50.0)
		p.mood = maxf(p.mood, 50.0)
		p.stress = minf(p.stress, 50.0)
		p.news = "back"


#endregion
#region Looking things up


func find(id: String) -> Dictionary:
	for p in people:
		if p.id == id:
			return p
	return {}


func awake(p: Dictionary) -> bool:
	return p.egg <= 0.0


func here(area: String) -> Array[Dictionary]:
	return people.filter(func(p: Dictionary) -> bool: return p.area == area and p.egg <= 0.0)


func hour() -> float:
	return fmod(time / DAY + 0.3, 1.0) * 24.0


func is_night() -> bool:
	return hour() > 20.5 or hour() < 5.5


func day() -> int:
	return int(time / DAY) + 1


func place_of(tile: int) -> Vector3:
	return Vector3((tile % SIZE - SIZE * 0.5 + 0.5) * 2.0, 0, (tile / SIZE - SIZE * 0.5 + 0.5) * 2.0)


func tile_at(p: Vector3) -> int:
	var x := floori(p.x / 2.0 + SIZE * 0.5)
	var y := floori(p.z / 2.0 + SIZE * 0.5)
	return y * SIZE + x if x >= 0 and y >= 0 and x < SIZE and y < SIZE else -1


func neighbours(tile: int) -> PackedInt32Array:
	var list: PackedInt32Array = []
	var x := tile % SIZE
	if x > 0:
		list.append(tile - 1)
	if x < SIZE - 1:
		list.append(tile + 1)
	if tile >= SIZE:
		list.append(tile - SIZE)
	if tile < SIZE * (SIZE - 1):
		list.append(tile + SIZE)
	return list


func thing(tile: int) -> Dictionary:
	return things.get(str(tile), {})


func set_thing(tile: int, data: Dictionary) -> void:
	if data.is_empty():
		things.erase(str(tile))
	else:
		things[str(tile)] = data
	tile_changed.emit(tile)


func tiles_with(kind: String) -> PackedInt32Array:
	var list: PackedInt32Array = []
	for key: String in things:
		if things[key].k == kind:
			list.append(int(key))
	return list


func has_building(kind: String) -> bool:
	return not tiles_with(kind).is_empty()


## Whether the player may carry what is there somewhere else.
func can_move(tile: int) -> bool:
	var kind: String = thing(tile).get("k", "")
	return BUILDINGS.has(kind) or kind in ["site", "statue"]


func is_free(tile: int) -> bool:
	return tile >= 0 and land[tile] != 0 and thing(tile).is_empty() and not is_reserved(tile)


func move_thing(from: int, to: int) -> bool:
	if not can_move(from) or not is_free(to):
		return false
	var data := thing(from)
	set_thing(from, {})
	set_thing(to, data)
	return true


## Tile 97 and its neighbours are for the teleporter.
func is_reserved(tile: int) -> bool:
	return tile_at(PAD) == tile


const PAD := Vector3(-1, 0, 5)


func empty_tiles() -> PackedInt32Array:
	var list: PackedInt32Array = []
	for tile in land.size():
		if land[tile] and not things.has(str(tile)) and not is_reserved(tile):
			list.append(tile)
	return list


func land_count() -> int:
	return land.size() - land.count(Land.SEA)


func skill(p: Dictionary, name: String) -> float:
	return p.skills.get(name, 0.0)


static func rank(value: float) -> String:
	return RANKS[clampi(int(value / 22.0), 0, 4)]


func feels(p: Dictionary, other: Dictionary) -> float:
	return p.bonds.get(other.id, 0.0)


func is_anxious(p: Dictionary) -> bool:
	return p.stress > 65.0


func is_depressed(p: Dictionary) -> bool:
	return p.gloom > 55.0


## What somebody is known for: "the pianist". Never he or she, a deed says more.
func title(p: Dictionary) -> String:
	if p.hobby and skill(p, p.hobby) > 40.0 and skill(p, p.hobby) > skill(p, p.role):
		return HOBBY_PEOPLE[p.hobby]
	return p.role if p.role else STAGES[p.stage]


func goal_progress(p: Dictionary) -> float:
	match p.goal:
		"master":
			var best := 0.0
			for value: float in p.skills.values():
				best = maxf(best, value)
			return best / 88.0
		"artist": return p.made / 5.0
		"friends": return p.bonds.values().filter(func(v: float) -> bool: return v > 60.0).size() / 3.0
		"love": return 1.0 if p.partner else (0.4 if p.crush else 0.0)
		"land": return p.raised / 10.0
		"teacher": return p.taught / 60.0
		"swim": return p.swim / 100.0
		"home":
			var count := 0
			for t: Dictionary in things.values():
				count += int(BUILDINGS.has(t.k))
			return count / 6.0
	return 0.0


#endregion
#region Time


## visible: the area on the screen. There, the figures decide when something is done.
func tick(delta: float, visible := "") -> void:
	time += delta
	_slow += delta
	if _slow >= 1.0:
		var step := _slow
		_slow = 0.0
		for key: String in things:
			var t: Dictionary = things[key]
			if (t.k == "plant" or t.k == "stuff") and t.g < 1.0:
				t.g = minf(t.g + step / DAY * 0.9, 1.0)
				if t.g >= 1.0:
					tile_changed.emit(int(key))
		tidiness = maxf(tidiness - step * people.size() / DAY * 2.5, 0.0)
		if people.size() < 2 or (people.size() < 4 and randf() < step / DAY * 0.12):
			_new_egg([])
	# One of them per frame, so that no frame gets long.
	_since += delta
	_turn += 1
	if _turn >= people.size():
		_turn = 0
		_round = _since
		_since = 0.0
	if _turn < people.size():
		var one := people[_turn]
		if one.egg > 0.0 and one.area != visible:
			one.egg = 0.0 if one.egg > 40.0 else one.egg + _round * 0.4
		_live(one, _round)
	for p in people:
		if p.area == "isle" and visible != "isle" and awake(p):
			p.wait -= delta
			if p.wait <= 0.0:
				var what := choose(p)
				p.wait = seconds_for(p, what) + 4.0
				finish(p, what)


func _live(p: Dictionary, s: float) -> void:
	if p.egg > 0.0:
		return
	var d := s / DAY # Days.
	var genes: Dictionary = p.genes
	p.age += d
	p.food = maxf(p.food - d * 55.0, 0.0)
	p.clean = maxf(p.clean - d * 26.0, 0.0)
	p.company = maxf(p.company - d * (18.0 if "autism" in p.minds else 32.0), 0.0)
	p.grief = maxf(p.grief - d * 22.0, 0.0)
	p.size = lerpf(0.72, 1.2, clampf(p.age / STAGE_DAYS[2], 0.0, 1.0))

	# Fears: rarely is fine, all the time makes ill.
	var afraid := faces_fear(p)
	if "ptsd" in p.minds and is_night():
		p.stress += d * 40.0
	p.stress = clampf(p.stress + d * (150.0 * (1.3 - genes.calm * 0.6) if afraid else -45.0 - genes.calm * 20.0), 0.0, 100.0)
	if afraid and p.stage < 2:
		p.harsh += d * 6.0
	if p.fear == "loss" and p.grief > 40.0:
		p.scare += d * 20.0

	# The mood follows how things are, faster for those who feel strongly.
	var goal: float = 16.0 + p.root * 16.0 + p.food * 0.2 + p.clean * 0.12 + p.company * 0.2 + tidiness * 0.08 + p.bond * 0.13 + (12.0 if p.reached else 0.0)
	goal += minf(goal_progress(p), 1.0) * 10.0 - p.stress * 0.28 - p.grief * 0.45 - p.gloom * 0.15 - (15.0 if p.food < 15.0 else 0.0)
	var speed := 260.0 if "bpd" in p.minds else 120.0
	p.mood = clampf(move_toward(p.mood, clampf(goal, 0.0, 100.0), d * speed), 0.0, 100.0)
	var dark: bool = p.stress > 70.0 or p.mood < 27.0
	p.gloom = clampf(p.gloom + d * (30.0 if dark else (9.0 if p.root < -0.2 and p.bond < 12.0 else -26.0)), 0.0, 100.0)
	p.scare = maxf(p.scare - d * (1.5 + p.bond * 0.05), 0.0)
	# Neglected ones flee into one thing, whatever it is.
	p.rut = clampf(p.rut + d * (0.35 if is_depressed(p) else -0.25), 0.0, 1.0)
	if p.stage < 2 and p.mood < 30.0:
		p.harsh += d * 10.0
	if p.stage >= 2 and "bpd" in p.minds and p.warm > 60.0 and p.harsh < 12.0:
		_outgrow(p, "bpd")
	if p.stage >= 2:
		p.harsh = maxf(p.harsh - d * 3.0, 0.0)
	if p.scare > 60.0 and "ptsd" not in p.minds:
		p.minds.append("ptsd")
		happened.emit("%s has been through too much, and can't let go of it." % p.name, true)
	elif p.scare < 12.0 and "ptsd" in p.minds:
		_outgrow(p, "ptsd")

	var stage := 3 if p.age >= STAGE_DAYS[3] else (2 if p.age >= STAGE_DAYS[2] else (1 if p.age >= STAGE_DAYS[1] else 0))
	if stage != p.stage:
		p.stage = stage
		_grow_up(p)
	if not p.reached and goal_progress(p) >= 1.0:
		p.reached = true
		p.mood = 100.0
		p.gloom = 0.0
		p.feats.append("lived the dream " + GOALS[p.goal])
		happened.emit("%s did it: the dream was %s!" % [p.name, GOALS[p.goal]], true)
	if p.age > 36.0 and randf() < d * 0.02 * (p.age - 34.0):
		die(p)


func faces_fear(p: Dictionary) -> bool:
	match p.fear:
		"dark": return is_night() and not has_building("lamp") if p.area == "isle" else p.area == "night"
		"lonely": return p.company < 25.0
		"hunger": return p.food < 25.0
		"dirt": return p.clean < 25.0 or tidiness < 20.0
		"crowds": return here(p.area).size() > 5 and p.company > 80.0
		"loss": return p.grief > 25.0
	return false


func _outgrow(p: Dictionary, mind: String) -> void:
	p.minds.erase(mind)
	p.feats.append("found calmer waters")
	happened.emit("%s found calmer waters. It took time and care." % p.name, true)


func _grow_up(p: Dictionary) -> void:
	happened.emit("%s is a %s now." % [p.name, STAGES[p.stage]], true)
	if p.stage == 1:
		_find_role(p)
	elif p.stage == 2:
		if not p.role:
			_find_role(p)
		p.senior = ""
		# What the early days left behind, for life.
		p.root = clampf((p.warm - 8.0 - p.harsh) / 22.0, -1.0, 1.0)
		if p.genes.calm < 0.45 and p.warm > 8.0 and p.harsh > 10.0 and randf() < 0.55:
			p.minds.append("bpd")
		elif p.genes.bold > 0.55 and (p.praise > 8.0 and p.warm < p.praise or p.harsh > 14.0) and randf() < 0.5:
			p.minds.append("npd")


## The young look for somebody to learn from. Only when every superior has a junior they fill a gap.
func _find_role(p: Dictionary) -> void:
	var best := ""
	var best_score := -1.0
	for role: String in ROLES:
		var wish := _suits(p, role)
		var seniors := people.filter(func(o: Dictionary) -> bool: return o.role == role and o.stage >= 2)
		var free := seniors.filter(func(o: Dictionary) -> bool: return not people.any(func(j: Dictionary) -> bool: return j.senior == o.id))
		var score := wish + (2.0 if seniors.size() == 1 and not free.is_empty() else (1.0 if not people.any(func(o: Dictionary) -> bool: return o.role == role) else 0.0))
		if score > best_score:
			best_score = score
			best = role
			p.senior = free[0].id if seniors.size() == 1 and not free.is_empty() else ""
	p.role = best
	if p.senior:
		happened.emit("%s learns from %s now, to be a %s." % [p.name, find(p.senior).name, best], false)
	else:
		happened.emit("%s is the village's %s now." % [p.name, best], false)


func _suits(p: Dictionary, role: String) -> float:
	return (p.genes[ROLES[role][0]] + p.genes[ROLES[role][1]]) * 0.5


#endregion
#region What they do


func choose(p: Dictionary) -> String:
	var g: Dictionary = p.genes
	if p.food < 45.0 and not _food_source(p).is_empty():
		return "eat"
	if p.mood < 32.0 and randf() < (0.3 if "bpd" in p.minds or g.calm < 0.35 else 0.12):
		return "tantrum"
	if is_anxious(p) or is_depressed(p):
		# Withdraws, and does the bare minimum.
		if randf() < 0.55:
			return "alone"
	if p.rut > 0.5 and p.habit and randf() < 0.65:
		return p.habit
	if p.grief > 15.0 and randf() < 0.25 and has_building("grave"):
		return "grave"
	if is_night() and randf() < 0.55:
		return "sleep"
	# Before there is a bath, the sea has to do.
	if p.clean < 30.0 + g.tidy * 30.0:
		return "bathe"
	if p.stage == 0:
		return ["play", "play", "chat", "wander", "watch"].pick_random()
	if p.crush and p.courage:
		return "confess"
	var options := { "chat": 0.16 + (100.0 - p.company) * 0.003, "wander": 0.1, "explore": 0.1 + g.bold * 0.1 }
	var will := clampf((p.mood - 15.0) / 45.0, 0.0, 1.0) * (0.35 if is_anxious(p) or is_depressed(p) else 1.0)
	if p.mood > 25.0:
		options.work = 0.5 * will
	var hobbies := near_hobbies()
	if not hobbies.is_empty():
		options.hobby = (0.17 + (0.14 if p.spark else 0.0) + (0.2 if "autism" in p.minds else 0.0)) * (1.5 if p.stage == 3 else 1.0)
	if "adhd" in p.minds:
		# Anything new wins.
		options.erase(p.habit)
	var total := 0.0
	for weight: float in options.values():
		total += weight
	var dice := randf() * total
	for option: String in options:
		dice -= options[option]
		if dice <= 0.0:
			return option
	return "wander"


func near_hobbies() -> Array:
	return HOBBIES.keys().filter(func(h: String) -> bool: return has_building(HOBBIES[h][0]))


func seconds_for(p: Dictionary, what: String) -> float:
	var base: float = { "eat": 3.0, "sleep": 16.0, "work": 9.0, "hobby": 12.0, "explore": 9.0, "chat": 5.0, "alone": 14.0, "tantrum": 5.0, "grave": 8.0 }.get(what, 5.0)
	return base * randf_range(0.8, 1.2) * (0.7 if "adhd" in p.minds else 1.0)


func _food_source(p: Dictionary) -> Dictionary:
	if store.get("meal", 0) > 0:
		return { "item": "meal" }
	var foods := FOOD_LAND.keys().filter(func(food: String) -> bool: return store.get(food, 0) > 0)
	if not foods.is_empty():
		return { "item": p.taste if p.taste in foods else foods.pick_random() }
	var plants := ripe("plant")
	if not plants.is_empty():
		var at := plants[randi() % plants.size()]
		for tile in plants:
			if LAND_FOOD[land[tile]] == p.taste:
				at = tile
		return { "item": LAND_FOOD[land[at]], "tile": at }
	return {}


func ripe(kind: String) -> PackedInt32Array:
	var list := tiles_with(kind)
	var result: PackedInt32Array = []
	for tile in list:
		if things[str(tile)].g >= 1.0:
			result.append(tile)
	return result


## The tile where something happens, or -1 for anywhere.
func spot(p: Dictionary, what: String) -> int:
	var kind := ""
	match what:
		"hobby": kind = HOBBIES[_pick_hobby(p)][0]
		"sleep", "alone": kind = "hut"
		"bathe":
			if not has_building("bath"):
				return spot(p, "explore")
			kind = "bath"
		"grave": kind = "grave"
		"explore":
			var shore := _shore()
			return shore[randi() % shore.size()].x if not shore.is_empty() else -1
		"work":
			match p.role:
				"cook": kind = "kitchen"
				"crafter": kind = "workshop"
				"builder": kind = "site" if has_building("site") else "stuff"
				"gardener": kind = "plant"
				_: return -1
		"eat":
			var plants := ripe("plant")
			return plants[0] if store.get("meal", 0) == 0 and not plants.is_empty() else -1
	var list := tiles_with(kind)
	return list[randi() % list.size()] if not list.is_empty() else -1


## Pairs of (land, sea) tiles that touch. The rim of the map stays water.
func _shore() -> Array[Vector2i]:
	var list: Array[Vector2i] = []
	for tile in land.size():
		if land[tile]:
			for n in neighbours(tile):
				var x := n % SIZE
				var y := n / SIZE
				if land[n] == Land.SEA and x > 0 and y > 0 and x < SIZE - 1 and y < SIZE - 1:
					list.append(Vector2i(tile, n))
	return list


func finish(p: Dictionary, what: String) -> void:
	p.habit = what if what in ["work", "hobby", "eat", "explore", "sleep"] and p.rut < 0.5 else p.habit
	match what:
		"eat": _eat(p)
		"sleep", "alone":
			p.stress = maxf(p.stress - (12.0 if has_building("hut") else 6.0), 0.0)
			p.mood = minf(p.mood + 2.0, 100.0)
		"bathe":
			if has_building("bath"):
				p.clean = 100.0
				learn_swimming(p, 1.5)
			else:
				p.clean = maxf(p.clean, 70.0)
		"play", "watch":
			p.mood = minf(p.mood + 4.0, 100.0)
			if what == "watch":
				var teachers := here(p.area).filter(func(o: Dictionary) -> bool: return o.hobby != "")
				if not teachers.is_empty():
					var teacher: Dictionary = teachers.pick_random()
					practise(p, teacher.hobby, 0.6)
		"tantrum":
			p.mood = minf(p.mood + 9.0, 100.0)
			tidiness = maxf(tidiness - 6.0, 0.0)
			for o in here(p.area):
				if o != p and randf() < 0.4:
					change_bond(o, p, -4.0)
		"grave":
			p.grief = maxf(p.grief - 12.0, 0.0)
			p.stress = maxf(p.stress - 5.0, 0.0)
		"chat":
			var others := here(p.area).filter(func(o: Dictionary) -> bool: return o != p)
			if not others.is_empty():
				chat(p, _pick_company(p, others))
		"confess": _confess(p)
		"explore": raise_land(p)
		"work": _work(p)
		"hobby": _hobby(p)


func _eat(p: Dictionary) -> void:
	var source := _food_source(p)
	if source.is_empty():
		return
	if source.has("tile"):
		harvest(source.tile)
	store[source.item] = maxi(store.get(source.item, 0) - 1, 0)
	fed(p, source.item)


## A meal is made of what grows most here, so it does not change what land comes next.
func fed(p: Dictionary, item: String) -> void:
	p.food = minf(p.food + { "meal": 65.0, "berry": 35.0, "melon": 55.0, "cake": 45.0, "glowcap": 40.0, "pepper": 40.0 }.get(item, 20.0), 100.0)
	if FOOD_LAND.has(item):
		for old: String in p.diet:
			p.diet[old] *= 0.8
		p.diet[item] = p.diet.get(item, 0.0) + 1.0
	elif item == "meal":
		p.mood = minf(p.mood + 6.0, 100.0)


func _wants(p: Dictionary, food: String) -> float:
	return p.diet.get(food, 0.0) + (2.5 if food == p.taste else 0.0)


func favourite_food(p: Dictionary) -> String:
	var best := "berry"
	for food: String in p.diet:
		if _wants(p, food) > _wants(p, best):
			best = food
	return best


func harvest(tile: int) -> String:
	var t := thing(tile)
	if t.is_empty() or t.k not in ["plant", "stuff"] or t.g < 1.0:
		return ""
	t.g = 0.0
	var item: String = (LAND_FOOD if t.k == "plant" else LAND_STUFF)[land[tile]]
	keep(item, 2 if t.k == "plant" else 1)
	if t.k == "stuff" and randf() < 0.45:
		# Whoever digs finds more.
		keep(STUFF.pick_random(), 1)
	tile_changed.emit(tile)
	return item


func keep(item: String, amount: int) -> void:
	store[item] = mini(store.get(item, 0) + amount, 30)


## Grown ones wander to the shore and push new ground out of the sea. The food in their tummy decides which.
func raise_land(p: Dictionary) -> int:
	var shore := _shore()
	if p.food < 20.0 or randf() < 0.45:
		# Just a walk. The sea washes something ashore.
		keep(STUFF.pick_random(), 1)
		return -1
	var kind: int = FOOD_LAND[favourite_food(p)]
	if randf() < 0.12:
		kind = randi_range(1, 5) # Nature has ideas too.
	if shore.is_empty() or randf() < 0.1:
		return _change_land(p, kind)
	# Rounder islands: prefer water with more land around it.
	var best := shore[randi() % shore.size()]
	for i in 5:
		var other := shore[randi() % shore.size()]
		if _touching(other.y) > _touching(best.y):
			best = other
	land[best.y] = kind
	p.food = maxf(p.food - 8.0, 0.0)
	p.raised += 1
	var dice := randf()
	if dice < 0.6 and tiles_with("plant").size() + tiles_with("stuff").size() < GROWING:
		things[str(best.y)] = { "k": "plant" if dice < 0.36 else "stuff", "g": 0.3 }
	tile_changed.emit(best.y)
	if p.raised == 1 or p.raised % 10 == 0:
		p.feats.append("raised %d piece%s of land from the sea" % [p.raised, "" if p.raised == 1 else "s"])
	happened.emit("%s raised new land: %s." % [p.name, LAND_NAMES[kind]], false)
	return best.y


## Land that is there already takes on another nature.
func _change_land(p: Dictionary, kind: int) -> int:
	var tile := randi() % land.size()
	for i in 30:
		if land[tile] and land[tile] != kind and not is_reserved(tile):
			land[tile] = kind
			p.food = maxf(p.food - 8.0, 0.0)
			tile_changed.emit(tile)
			happened.emit("%s turned some land into %s." % [p.name, LAND_NAMES[kind]], false)
			return tile
		tile = randi() % land.size()
	return -1


func _touching(tile: int) -> int:
	var count := 0
	for n in neighbours(tile):
		count += int(land[n] != Land.SEA)
	return count


func practise(p: Dictionary, name: String, amount: float) -> void:
	# Who was looked after dares more, for life.
	var gain: float = amount * (1.3 - skill(p, name) * 0.009) * (1.0 + p.root * 0.35)
	if name in p.talent:
		gain *= 1.5
	if name == p.hobby and "autism" in p.minds:
		gain *= 1.6
	if "adhd" in p.minds:
		gain *= randf_range(0.3, 2.4)
	var before := skill(p, name)
	p.skills[name] = clampf(before + gain, 0.0, 100.0)
	if rank(before) != rank(p.skills[name]):
		var trade: String = HOBBY_PEOPLE.get(name, name)
		happened.emit("%s is %s as a %s." % [p.name, rank(p.skills[name]), trade], true)
		if p.skills[name] >= 66.0:
			p.feats.append("became %s as a %s" % [rank(p.skills[name]), trade])


func _work(p: Dictionary) -> void:
	if not p.role:
		return
	var lazy := is_anxious(p) or is_depressed(p)
	var good := skill(p, p.role) / 100.0
	practise(p, p.role, 0.15 if lazy else 0.42)
	var senior := find(p.senior) if p.senior else {}
	if not senior.is_empty():
		practise(p, p.role, 0.25)
		senior.taught += 1
		change_bond(p, senior, 1.0)
		change_bond(senior, p, 1.0)
	if lazy and randf() < 0.6:
		return
	p.mood = minf(p.mood + 1.0, 100.0)
	tidiness = minf(tidiness + p.genes.tidy, 100.0)
	if p.role != "builder" and has_building("site") and randf() < (0.15 if people.any(func(o: Dictionary) -> bool: return o.role == "builder") else 0.4):
		work_on(tiles_with("site")[0], 0.1, p)
		return
	if randf() < 0.06 and not has_building("site") and not people.any(func(o: Dictionary) -> bool: return o.role == "builder"):
		_plan_something(p)
	match p.role:
		"gardener":
			var ready := ripe("plant")
			if not ready.is_empty():
				harvest(ready[randi() % ready.size()])
			for tile in tiles_with("plant"):
				if randf() < 0.3 + good * 0.5:
					things[str(tile)].g = minf(things[str(tile)].g + 0.25, 1.0)
			if randf() < 0.15 + good * 0.1:
				var free := empty_tiles()
				if free.size() > 6 and tiles_with("plant").size() < GROWING / 2:
					set_thing(free[randi() % free.size()], { "k": "plant", "g": 0.2 })
		"builder": _build(p, good)
		"cook":
			var made := 0
			for food: String in FOOD_LAND:
				if store.get(food, 0) > 0 and made < 1 + int(good * 2.0):
					store[food] -= 1
					keep("meal", 2 if has_building("kitchen") else 1)
					made += 1
		"cleaner":
			tidiness = minf(tidiness + 10.0 + good * 14.0, 100.0)
			for o in here("isle"):
				if o.clean < 40.0:
					o.clean = minf(o.clean + 30.0, 100.0)
					change_bond(o, p, 1.5)
					break
		"carer":
			var worst: Dictionary = {}
			for o in here(p.area):
				if o != p and (worst.is_empty() or o.mood - o.stress < worst.mood - worst.stress):
					worst = o
			if not worst.is_empty():
				soothe(worst, 8.0 + good * 14.0)
				change_bond(worst, p, 3.0)
				if worst.stage < 2:
					worst.warm += 1.0
		"crafter":
			if has_building("workshop") and wares.size() < 6 and randf() < 0.35 + good * 0.4:
				for stuff: String in STUFF:
					if store.get(stuff, 0) > 2:
						store[stuff] -= 1
						wares.append((["trowel", "plush", "chisel", "song"] if good < 0.5 else ["lens", "cookbook", "chisel", "song", "pearl", "plush"]).pick_random())
						break
			elif randf() < 0.5:
				gather()


func gather() -> void:
	var ready := ripe("stuff")
	if not ready.is_empty():
		harvest(ready[randi() % ready.size()])


func _build(p: Dictionary, good: float) -> void:
	var sites := tiles_with("site")
	if sites.is_empty():
		# Has an own idea now and then: what somebody misses.
		gather()
		if randf() < 0.3:
			_plan_something(p)
		return
	work_on(sites[0], 0.16 + good * 0.2, p)


func _plan_something(p: Dictionary) -> void:
	for kind: String in ["hut", "lamp", "flowerbed", "studio", "kitchen", "piano", "bath", "workshop", "telescope"]:
		if not has_building(kind) and can_pay(kind):
			var free := _building_tiles()
			if not free.is_empty():
				plan(kind, free[randi() % free.size()], p.name)
			break


func _building_tiles() -> PackedInt32Array:
	var list: PackedInt32Array = []
	for tile in empty_tiles():
		if _touching(tile) == 4 and place_of(tile).distance_to(PAD) > 2.5:
			list.append(tile)
	return list


func can_pay(kind: String) -> bool:
	var need: Dictionary = BUILDINGS[kind].need
	return need.keys().all(func(stuff: String) -> bool: return store.get(stuff, 0) >= need[stuff])


func plan(kind: String, tile: int, by: String) -> bool:
	if not can_pay(kind) or not land[tile] or things.has(str(tile)) or is_reserved(tile):
		return false
	for stuff: String in BUILDINGS[kind].need:
		store[stuff] -= BUILDINGS[kind].need[stuff]
	set_thing(tile, { "k": "site", "what": kind, "g": 0.0, "by": by })
	if by != "You":
		happened.emit("%s plans a %s." % [by, BUILDINGS[kind].name.to_lower()], false)
	return true


func work_on(tile: int, amount: float, p: Dictionary) -> bool:
	var t := thing(tile)
	if t.get("k", "") != "site":
		return false
	t.g += amount
	if t.g < 1.0:
		return false
	var kind: String = t.what
	set_thing(tile, { "k": kind, "g": 1.0, "by": p.get("name", "You") })
	happened.emit("The %s is ready!" % BUILDINGS[kind].name.to_lower(), true)
	if not p.is_empty():
		p.made += 1
		p.feats.append("built the " + BUILDINGS[kind].name.to_lower())
	for o in here("isle"):
		o.mood = minf(o.mood + 8.0, 100.0)
	return true


func _pick_hobby(p: Dictionary) -> String:
	var options := near_hobbies()
	if options.is_empty():
		return p.hobby if p.hobby else "gardening"
	if p.hobby and skill(p, p.hobby) < 35.0 and randf() < 0.07:
		p.hobby = "" # Not the right one, perhaps.
	if p.hobby in options and ("adhd" not in p.minds or randf() < 0.55):
		return p.hobby
	var best: String = options[0]
	var best_score := -1.0
	for hobby: String in options:
		var score: float = p.genes[HOBBIES[hobby][1]] + skill(p, hobby) * 0.02 + randf() * 0.6 - 0.35 * people.filter(func(o: Dictionary) -> bool: return o != p and o.hobby == hobby).size() + (0.6 if hobby in p.talent else 0.0) + (0.7 if hobby == p.spark else 0.0)
		if score > best_score:
			best_score = score
			best = hobby
	if not p.hobby:
		p.hobby = best
		happened.emit("%s takes up %s." % [p.name, best], false)
	return best


func _hobby(p: Dictionary) -> void:
	var hobby := _pick_hobby(p)
	practise(p, hobby, 1.1)
	p.mood = minf(p.mood + 6.0, 100.0)
	p.stress = maxf(p.stress - 7.0, 0.0)
	var good := skill(p, hobby)
	var chance := 0.015 + good * 0.0007 + (0.1 if p.spark else 0.0)
	match hobby:
		"swimming": learn_swimming(p, 3.0)
		"gardening":
			tidiness = minf(tidiness + 3.0, 100.0)
	if randf() > chance or good < 12.0:
		return
	var about := _muse(p)
	var work := { "by": p.name, "what": hobby, "about": about, "quality": snappedf(good, 1.0), "day": day() }
	match hobby:
		"sculpting":
			var free := empty_tiles()
			if free.size() < 8 or tiles_with("statue").size() >= 8:
				return
			work.name = "Statue of " + about
			var model := find_name(about)
			set_thing(free[randi() % free.size()], { "k": "statue", "g": 1.0, "by": p.name, "about": about, "quality": good, "color": model.get("color", "ffffff") })
		"music": work.name = "%s for %s" % [["Rain song", "Ripples", "Slow waves", "Little storm", "Tides"].pick_random(), about]
		"stargazing": work.name = "The star \"%s\"" % about
		_: return
	works.append(work)
	if works.size() > 40:
		works.pop_front()
	p.made += 1
	p.spark = ""
	p.feats.append("created \"%s\"" % work.name)
	happened.emit("%s created \"%s\"!" % [p.name, work.name], true)
	for o in here(p.area):
		if o == p:
			continue
		o.mood = minf(o.mood + 3.0 + good * 0.07, 100.0)
		change_bond(o, p, 2.0 + (4.0 if about == o.name else 0.0))
		# Art makes art.
		if randf() < 0.25 + o.genes.curious * 0.3:
			o.spark = hobby
			o.news = "inspired:" + p.name


## Who or what it is about.
func _muse(p: Dictionary) -> String:
	if p.crush and not find(p.crush).is_empty() and randf() < 0.6:
		return find(p.crush).name
	if p.grief_for and randf() < 0.6:
		return p.grief_for
	var best: Dictionary = {}
	for o in people:
		if o != p and awake(o) and (best.is_empty() or feels(p, o) > feels(p, best)):
			best = o
	if not best.is_empty() and feels(p, best) > 25.0 and randf() < 0.7:
		return best.name
	return "the Tall One" if p.bond > 40.0 else ["the first rain", "the sea", "the morning", "the wind"].pick_random()


func find_name(name: String) -> Dictionary:
	for p in people:
		if p.name == name:
			return p
	for r: Dictionary in remembered:
		if r.name == name:
			return r
	return {}


func learn_swimming(p: Dictionary, amount: float) -> void:
	p.swim = minf(p.swim + amount, 100.0)


#endregion
#region Each other


func change_bond(p: Dictionary, other: Dictionary, amount: float) -> void:
	if "bpd" in p.minds:
		amount *= 2.0
	p.bonds[other.id] = clampf(p.bonds.get(other.id, 0.0) + amount, -100.0, 100.0)


func _pick_company(p: Dictionary, others: Array) -> Dictionary:
	var best: Dictionary = others.pick_random()
	for i in 2:
		var o: Dictionary = others.pick_random()
		if feels(p, o) + randf() * 40.0 > feels(p, best) + randf() * 40.0:
			best = o
	return best


func chat(p: Dictionary, o: Dictionary) -> float:
	var alike := 0.0
	for gene: String in TRAITS:
		alike += 0.33 - absf(p.genes[gene] - o.genes[gene])
	var luck: float = alike * 2.2 + (p.mood + o.mood - 90.0) * 0.04 + (p.genes.kind + o.genes.kind) * 2.0 + randf_range(-3.0, 4.0)
	if "npd" in p.minds and randf() < 0.4:
		luck -= 4.0
	if has_building("bench"):
		luck += 0.8
	change_bond(p, o, luck)
	change_bond(o, p, luck * randf_range(0.6, 1.1))
	for one: Dictionary in [p, o]:
		one.company = minf(one.company + (26.0 if luck > 0.0 else 12.0), 100.0)
		one.mood = clampf(one.mood + luck * 0.6, 0.0, 100.0)
		if "autism" in one.minds and here(one.area).size() > 5:
			one.stress = minf(one.stress + 4.0, 100.0)
	if p.stage >= 2 and o.stage >= 2 and not p.partner and not p.crush and feels(p, o) > 45.0 and randf() < 0.12 and not o.partner:
		p.crush = o.id
		happened.emit("%s blushes whenever %s is near." % [p.name, o.name], false)
	if p.crush == o.id and feels(p, o) > 75.0 and randf() < 0.1:
		p.courage = true
	return luck


func _confess(p: Dictionary) -> void:
	p.courage = false
	var o := find(p.crush)
	if o.is_empty() or o.partner:
		p.crush = ""
		return
	if feels(o, p) > 45.0 or o.crush == p.id:
		p.partner = o.id
		o.partner = p.id
		p.crush = ""
		o.crush = ""
		for one: Dictionary in [p, o]:
			one.mood = 100.0
			one.gloom = 0.0
		p.feats.append("found love with " + o.name)
		o.feats.append("found love with " + p.name)
		happened.emit("%s and %s flow together now!" % [p.name, o.name], true)
	else:
		p.mood = maxf(p.mood - 30.0, 0.0)
		change_bond(o, p, 6.0)
		happened.emit("%s told %s. It stays a friendship." % [p.name, o.name], true)
		if randf() < 0.6:
			p.crush = ""


func soothe(p: Dictionary, amount: float) -> void:
	p.stress = maxf(p.stress - amount, 0.0)
	p.mood = minf(p.mood + amount * 0.6, 100.0)
	p.gloom = maxf(p.gloom - amount * 0.35, 0.0)
	p.scare = maxf(p.scare - amount * 0.2, 0.0)


func _new_egg(parents: Array) -> void:
	if people.size() >= MAX_PEOPLE:
		return
	var p := new_person(randi() % NAMES.size(), parents)
	p.egg = 1.0
	if not parents.is_empty():
		p.color = Color(parents[0].color).lerp(Color(parents[1].color), randf_range(0.3, 0.7)).to_html(false)
		for parent: Dictionary in parents:
			p.bonds[parent.id] = 50.0
			parent.bonds[p.id] = 60.0
		happened.emit("%s and %s look after an egg!" % [parents[0].name, parents[1].name], true)
	else:
		happened.emit("The waves brought an egg.", true)
	people.append(p)
	came.emit(p)


## Whether a couple is able to have an egg, apart from the room in the village.
func can_nest(p: Dictionary, o: Dictionary) -> bool:
	return p.stage == 2 and o.stage == 2 and p.mood + o.mood > 80.0


## Happy couples get an egg every two to four days. A hut of their own makes it quicker.
func _nest(p: Dictionary, o: Dictionary) -> void:
	if not can_nest(p, o):
		return
	p.nest = minf(p.nest + randf_range(0.25, 0.45) + (0.1 if has_building("hut") else 0.0), 1.0)
	if p.nest < 1.0:
		return
	if people.size() >= MAX_PEOPLE:
		if not p.told_full:
			p.told_full = true
			happened.emit("%s and %s wish for an egg, but the village is full." % [p.name, o.name], true)
		return
	p.nest = 0.0
	p.told_full = false
	_new_egg([p, o])


## Once a day, from the game's clock.
func new_day() -> void:
	for p in people.duplicate():
		if not awake(p):
			continue
		if p.stage >= 1 and not p.role:
			_find_role(p)
		_make_offer(p)
		var partner := find(p.partner) if p.partner else {}
		if not partner.is_empty() and p.id < partner.id:
			_nest(p, partner)


#endregion
#region Farewells


func die(p: Dictionary) -> void:
	people.erase(p)
	var record := {
		"name": p.name, "color": p.color, "role": title(p), "feats": p.feats.slice(-4), "days": int(p.age), "day": day(), "loved": 0.0, "reached": p.reached, "hat": p.hat,
	}
	var loved := 0.0
	var count := 0
	for o in people:
		var felt := feels(o, p)
		loved += felt
		count += 1
		if felt > 15.0:
			o.grief = minf(o.grief + felt * 0.9, 100.0)
			o.grief_for = p.name
			if felt > 70.0:
				o.scare += 20.0
		if o.crush == p.id:
			o.crush = ""
		if o.partner == p.id:
			o.partner = ""
			o.grief = 100.0
		if o.senior == p.id:
			o.senior = ""
	record.loved = loved / maxf(count, 1.0)
	remembered.append(record)
	if remembered.size() > 12:
		remembered.pop_front()
	var free := empty_tiles()
	if not free.is_empty():
		var graves := tiles_with("grave")
		if graves.size() >= 5:
			set_thing(graves[0], {})
		set_thing(free[randi() % free.size()], { "k": "grave", "g": 1.0, "about": p.name, "color": p.color })
	happened.emit("%s, %s, went back to the rain." % [p.name, record.role], true)
	left.emit(p)
	funeral_starts.emit(record)


#endregion
#region The player


## A kind word, once in a while. Returns how much it meant.
func ask_how(p: Dictionary) -> float:
	if time - p.asked < DAY * 0.25 and p.asked >= 0.0:
		return 0.0
	p.asked = time
	p.bond = minf(p.bond + 5.0, 100.0)
	p.company = minf(p.company + 20.0, 100.0)
	soothe(p, 8.0)
	p.warm += 2.0
	return 5.0


func comfort(p: Dictionary) -> void:
	soothe(p, 16.0)
	p.bond = minf(p.bond + 2.0, 100.0)
	p.warm += 2.0


func praise(p: Dictionary) -> void:
	p.mood = minf(p.mood + (18.0 if "npd" in p.minds else 9.0), 100.0)
	p.bond = minf(p.bond + 1.5, 100.0)
	p.praise += 1.0


## Doing it together. This is how a hobby begins.
func join_in(p: Dictionary, hobby: String) -> void:
	practise(p, hobby, 3.5)
	p.mood = minf(p.mood + 10.0, 100.0)
	p.bond = minf(p.bond + 4.0, 100.0)
	p.warm += 1.5
	if p.hobby != hobby and (not p.hobby or randf() < 0.4 + p.bond * 0.004 - skill(p, p.hobby) * 0.006):
		p.hobby = hobby
		happened.emit("%s loves %s now!" % [p.name, hobby], true)


## With the water gun. Answers with "giggle", "startled" or "angry".
func sprayed(p: Dictionary) -> String:
	p.clean = minf(p.clean + 8.0, 100.0)
	if p.fear == "water" or "ptsd" in p.minds:
		p.stress = minf(p.stress + 14.0, 100.0)
		p.scare += 5.0
		p.bond = maxf(p.bond - 3.0, 0.0)
		p.harsh += 1.0
		p.mood = maxf(p.mood - 6.0, 0.0)
		return "startled" if p.genes.bold < 0.5 else "angry"
	var likes: float = p.genes.playful * 55.0 + p.mood * 0.4 + p.bond * 0.2 + p.genes.calm * 12.0 - p.stress * 0.35
	if likes > 42.0:
		p.mood = minf(p.mood + 6.0, 100.0)
		p.bond = minf(p.bond + 1.5, 100.0)
		return "giggle"
	p.mood = maxf(p.mood - 5.0, 0.0)
	p.bond = maxf(p.bond - 2.0, 0.0)
	return "angry"


## Returns "loved", "useful", "pearl", "calm" or "fine".
func gift(p: Dictionary, item: String) -> String:
	p.bond = minf(p.bond + 3.0, 100.0)
	p.warm += 1.0
	p.mood = minf(p.mood + 6.0, 100.0)
	if item == "pearl" and p.stage >= 2 and not p.partner:
		if not p.crush:
			var best: Dictionary = {}
			for o in people:
				if o != p and o.stage >= 2 and not o.partner and (best.is_empty() or feels(p, o) > feels(p, best)):
					best = o
			if not best.is_empty() and feels(p, best) > 20.0:
				p.crush = best.id
		if p.crush:
			# Something to hand over. It opens the other one's heart a little.
			change_bond(find(p.crush), p, 22.0)
			p.courage = true
			return "pearl"
	if item == "plush":
		soothe(p, 45.0)
		p.scare = maxf(p.scare - 22.0, 0.0)
		return "calm"
	if GIFT_SKILLS.has(item):
		var skill_name: String = GIFT_SKILLS[item]
		if skill_name not in p.talent:
			p.talent.append(skill_name)
		p.spark = skill_name if HOBBIES.has(skill_name) else p.spark
		practise(p, skill_name, 9.0)
		return "useful"
	if item == p.likes:
		p.bond = minf(p.bond + 9.0, 100.0)
		p.mood = minf(p.mood + 20.0, 100.0)
		return "loved"
	return "fine"


## Values of what can be traded. A little is gained with each swap: that is how a pebble becomes a pearl.
const VALUES := {
	"pebble": 1, "berry": 5, "shell": 7, "fluff": 9, "soap": 10, "melon": 12, "cake": 20, "ball": 25, "float_ring": 30, "trowel": 34, "hat": 40,
	"plush": 48, "song": 55, "chisel": 60, "cookbook": 72, "lens": 85, "pearl": 110,
}


func _make_offer(p: Dictionary) -> void:
	p.offer = {}
	if p.stage < 1 or p.mood < 30.0:
		return
	var give: String = wares.pick_random() if not wares.is_empty() and randf() < 0.6 else ["berry", "shell", "fluff", "soap", "melon", "ball", "cake", "float_ring", "hat"].pick_random()
	var options := VALUES.keys().filter(func(item: String) -> bool:
		return item != give and VALUES[item] < VALUES[give] and VALUES[item] >= VALUES[give] * (0.35 if p.bond > 40.0 else 0.5) - 4)
	if not options.is_empty():
		p.offer = { "want": options.pick_random(), "give": give }


func trade(p: Dictionary) -> void:
	if p.offer.give in wares:
		wares.erase(p.offer.give)
	p.bond = minf(p.bond + 3.0, 100.0)
	p.offer = {}


#endregion
