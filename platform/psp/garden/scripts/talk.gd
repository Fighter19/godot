class_name GardenTalk
extends RefCounted
## What the creatures say.
##
## The rules of their language, for everything that is written here:
## - They are drops of water. "This drop" is I, "that drop" or a name is anybody else, and the player is "Tall One".
##   Nobody is ever he, she or anything like it, so nobody has to ask.
## - Feelings are weather: clear skies, drizzle, thunder. A life is a droplet, a trickle, a stream and a river.
##   Whoever dies goes back to the rain.
## - Somebody is best described by what they do: "the pianist".
## - The droplets are still learning to talk. They repeat what matters: "Splash! Splash!"

const WEATHER := ["a thunderstorm", "cold rain", "drizzle", "clouds, with gaps", "a mild breeze", "clear skies", "nothing but sunshine"]


static func pick(list: Array) -> String:
	return list[randi() % list.size()]


static func weather(p: Dictionary) -> String:
	return WEATHER[clampi(int((p.mood - p.stress * 0.25) / 100.0 * WEATHER.size()), 0, WEATHER.size() - 1)]


static func greeting(life: VillageLife, p: Dictionary) -> String:
	if p.news == "back":
		p.news = ""
		return pick(["Tall One! The village is just as you left it. This drop kept your place warm.", "There you are! No harm came to anybody. We told stories about you."])
	if p.stage == 0:
		return pick(["Tall! Tall One! Up, up!", "Splash? Splash!", "Drop hungry. Drop also happy.", "Blub! Look, look, a cloud!"])
	if p.news.begins_with("inspired:"):
		var by: String = p.news.trim_prefix("inspired:")
		p.news = ""
		return "This drop saw what %s created. Now there are ripples everywhere inside. This drop has to make something, too!" % by
	if p.grief > 35.0 and p.grief_for:
		return pick(["%s went back to the rain. When it drizzles, this drop holds still and listens." % p.grief_for, "It is quiet without %s." % p.grief_for])
	if "npd" in p.minds and randf() < 0.5:
		return pick(["Ah, the Tall One came to see the best drop of the village. Understandable.", "Did you hear them talk about this drop? They should."])
	if life.is_depressed(p):
		return pick(["Oh. You came. This drop did not think anybody would.", "This drop is a puddle today. It is fine. Puddles are fine."])
	if life.is_anxious(p):
		return pick(["Quietly, please. This drop's surface won't stop trembling.", "Did you hear that, too? No? Then... never mind."])
	if p.mood < 32.0:
		return pick(["What is it now?", "This drop is close to boiling. Keep it short."])
	if "adhd" in p.minds and randf() < 0.4:
		return "Tall One! This drop was just about to... wait, what a stone! No. Yes. Hello!"
	if p.bond > 60.0:
		return pick(["Tall One! The day gets warmer when you come by.", "This drop saved a story for you!"])
	return pick(["Clear water to you, Tall One.", "The Tall One! Sit, sit.", "Hello up there!"])


static func feeling(life: VillageLife, p: Dictionary) -> String:
	if p.stage == 0:
		return pick(["Good! Good good good.", "Drop wants hug. And berry. Hug first."]) if p.mood > 40.0 else "Drop sad. Drop wants Tall One stay."
	var text := "The weather inside: %s." % weather(p)
	if p.food < 25.0:
		text += " And an empty tummy."
	elif life.faces_fear(p):
		text += " It is because of %s. This drop can't stand it." % VillageLife.FEARS[p.fear]
	elif p.grief > 25.0:
		text += " This drop misses %s." % p.grief_for
	elif "ptsd" in p.minds and randf() < 0.6:
		text += " At night the old storm comes back. But it gets shorter when somebody stays."
	elif "bpd" in p.minds and randf() < 0.6:
		text += " An hour ago it was all different. You won't leave, will you?"
	elif "autism" in p.minds and randf() < 0.5:
		text += " Today everything was where it belongs." if p.stress < 40.0 else " Too many voices today. This drop needs the quiet."
	elif p.company < 30.0 and life.is_anxious(p):
		text += " This drop would like company, but the way to the others is so long."
	elif life.is_depressed(p):
		text += " This drop does the same thing over and over. It is the only thing that still works."
	elif p.reached:
		text += " The dream came true. What a life!"
	elif p.mood > 70.0:
		text += pick([" Thank you for asking!", " This drop could jump up a waterfall!"])
	else:
		text += pick([" It passes. It is only weather.", " Nice that somebody asks."])
	return text


static func deeds(life: VillageLife, p: Dictionary) -> String:
	if p.stage == 0:
		return pick(["Drop makes puddles! Many!", "Drop watches big ones. Big ones make things!"])
	var text := ""
	if p.role:
		text = "This drop is a %s, %s by now." % [p.role, VillageLife.rank(life.skill(p, p.role))]
		if p.senior and life.find(p.senior):
			text = "This drop learns to be a %s. %s shows how it is done." % [p.role, life.find(p.senior).name]
	if p.hobby:
		text += " " + {
			"music": "When the piano sounds, everything else gets still.", "sculpting": "There is somebody in every stone. This drop only lets them out.",
			"swimming": "In the bath, this drop is everywhere at once!", "stargazing": "The stars are drops as well, only very far up.",
			"gardening": "The flowers know this drop's steps.",
		}[p.hobby]
		if p.rut > 0.5:
			text = "%s. All day. %s. There is nothing else anymore." % [p.habit.capitalize(), p.habit.capitalize()]
	if not p.feats.is_empty() and randf() < 0.6:
		text += " This drop %s!" % p.feats[-1]
	return text


static func dream(life: VillageLife, p: Dictionary) -> String:
	if p.reached:
		return "This drop wanted %s. And look, it happened! Now every day is a present." % VillageLife.GOALS[p.goal]
	var done := life.goal_progress(p)
	var text := "This drop dreams %s." % ("of being this big!" if p.stage == 0 else VillageLife.GOALS[p.goal])
	if p.stage > 0:
		text += " " + ("It is so close now!" if done > 0.7 else ("One wave after the other." if done > 0.25 else "It is still far away."))
	return text + (" What frightens this drop? %s." % VillageLife.FEARS[p.fear].capitalize() if p.bond > 15.0 or p.stage == 0 else "")


## About somebody else, or about somebody who died.
static func gossip(life: VillageLife, p: Dictionary) -> String:
	if not life.remembered.is_empty() and randf() < 0.35:
		return memory(life.remembered[randi() % life.remembered.size()], p)
	if p.crush and life.find(p.crush) and (p.bond > 20.0 or randf() < 0.3):
		var name: String = life.find(p.crush).name
		return pick([
			"Do you know %s? When %s is near, this drop's surface shivers. Don't tell! If only there was a pearl..." % [name, name],
			"%s laughed today. This drop counted: four times. What? No, nothing." % name,
		])
	var known := life.people.filter(func(o: Dictionary) -> bool: return o != p and o.egg <= 0.0 and p.bonds.has(o.id))
	if known.is_empty():
		return pick(["This drop does not know anybody well yet.", "The sea is so big. And this drop is so small.", "What is over there? And there? And there?", "So many legs to count. Two!"])
	var o: Dictionary = known[randi() % known.size()]
	if randf() < 0.6:
		for other: Dictionary in known:
			if absf(life.feels(p, other)) > absf(life.feels(p, o)):
				o = other
	var felt := life.feels(p, o)
	if p.partner == o.id:
		return "%s and this drop flow together. Two currents, one river." % o.name
	if felt > 55.0:
		return pick(["%s is like the sea: always there, and good to float on.", "If %s is having a bad day, this drop has one as well."]) % o.name + (" And what a %s!" % life.title(o) if o.stage > 1 else "")
	if felt > 15.0:
		return pick(["%s, the %s? A nice drop." % [o.name, life.title(o)], "This drop likes to talk with %s. Mostly about clouds." % o.name])
	if felt < -20.0:
		return pick(["%s! That drop spoils any water.", "This drop goes around %s. In a wide curve."]) % o.name
	return "%s? This drop can not tell yet what to think of the %s." % [o.name, life.title(o)]


## Mostly kind words. Somebody who was not loved gets honest ones.
static func memory(r: Dictionary, p: Dictionary = {}) -> String:
	var feat: String = r.feats[randi() % r.feats.size()] if not r.feats.is_empty() else ""
	if r.loved < -5.0 or (p and p.bonds.is_empty() and r.loved < 5.0):
		return pick([
			"%s could be a cold rain. Still, the %s is missing in the village." % [r.name, r.role],
			"This drop and %s never found one word. A pity. Now it is too late." % r.name,
		])
	if feat:
		return pick([
			"Remember %s? The %s who %s!" % [r.name, r.role, feat], "%s %s. This drop tells it to all droplets." % [r.name, feat],
			"When it rains, this drop greets %s. There was no better %s." % [r.name, r.role],
		])
	return pick(["%s was here for %d days. Every one of them was good." % [r.name, r.days], "%s had the warmest laugh of all." % r.name])


static func thanks(p: Dictionary, result: String, item_name: String, life: VillageLife) -> String:
	match result:
		"loved": return "A %s?! How did you know? This drop is overflowing!" % item_name
		"pearl":
			var other := life.find(p.crush)
			return "A pearl... This drop knows who should have it. %s! This drop will dare it. Today!" % other.name
		"calm": return "So soft. The storm gets quieter when this drop holds it."
		"useful": return "A %s! With this, whole new waters open up. This drop will start right now!" % item_name
	return pick(["For this drop? Thank you, Tall One!", "How kind! This drop will keep it."])


static func comforted(p: Dictionary) -> String:
	if p.stage == 0:
		return "Mmmh. Warm. Again!"
	if "ptsd" in p.minds or p.scare > 30.0:
		return "...Stay a little. When you are here, the thunder is farther away."
	if "bpd" in p.minds:
		return "You are still here. You are still here. Good. That is good."
	return pick(["That was good. The waves get smaller.", "This drop did not know how much that was needed."])


static func praised(p: Dictionary) -> String:
	if "npd" in p.minds:
		return "Obviously! Say it louder, so that the others hear it. ...You mean it, though, don't you?"
	if p.stage == 0:
		return "Drop did good! Drop did good!"
	return pick(["Oh! Now this drop glows.", "You noticed! That means the sea to this drop."])


static func offer(p: Dictionary, want: String, give: String) -> String:
	return pick(["This drop has a %s, and dreams of a %s. How about it?" % [give, want], "One %s for your %s? A fair current, isn't it?" % [give, want]])


## What is said at a farewell, one after the other.
static func eulogy(life: VillageLife, r: Dictionary) -> Array[Dictionary]:
	var lines: Array[Dictionary] = []
	var guests := life.people.filter(func(o: Dictionary) -> bool: return o.egg <= 0.0 and o.area == "isle" and (o.grief_for == r.name or randf() < 0.4))
	guests.sort_custom(func(a: Dictionary, b: Dictionary) -> bool: return a.grief > b.grief)
	for guest: Dictionary in guests.slice(0, 3):
		var text := ""
		if guest.grief > 60.0:
			text = pick(["%s was this drop's harbour. This drop does not know where to flow now.", "Rain, be careful with %s. That drop is precious."]) % r.name
		elif guest.grief_for == r.name:
			text = memory(r)
		else:
			text = "This drop hardly knew %s. But nobody should go back to the rain alone." % r.name
		lines.append({ "who": guest, "text": text })
	return lines


static func reaction(kind: String) -> String:
	match kind:
		"giggle": return pick(["Hihihi! Now you! Take that!", "Again, again! And... SPLASH!", "Got you, Tall One!"])
		"startled": return pick(["Stop! Please, stop!", "Not in the face! This drop can't breathe!"])
	return pick(["ENOUGH! See how YOU like it!", "Is that funny? Is THAT funny, then?!"])
