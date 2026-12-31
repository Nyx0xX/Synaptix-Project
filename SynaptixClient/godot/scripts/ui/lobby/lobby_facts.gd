extends RefCounted
## Facts for the character screen, from the server's own data: `Class.dat` for the classes, `CUserDB::Insert_Char_Request`
## and `CPlayerDB` for the name rule and the base look. The server stays the judge.

const NAME_BYTES: int = 16
const SLOTS: int = 3
## Looks 0..4 of every body part exist as models.
const LOOKS: int = 5
const RACES: Array[String] = ["bellato", "cora", "accretia"]
## Place of each part in `base_shape`, four bits a part: [part, text, place].
const PARTS: Array[Array] = [["helmet", "Hair", 4], ["face", "Face", 5], ["upper", "Upper body", 0], ["lower", "Lower body", 1], ["gloves", "Gloves", 2], ["shoes", "Shoes", 3]]
const BODIES: Array[String] = ["belmale", "belfemale", "cormale", "corfemale", "accretia"]
## First classes: [letter in the code, what it does].
const FIRST: Array[Array] = [["W", "Fights close, with strong armour."], ["R", "Fights from a distance."], ["F", "Fights with forces."], ["S", "Makes and improves equipment."]]
## Class code -> name. Codes without a name in the data are left out.
const CLASSES: Dictionary = {
	"BWB0": "Warrior", "BWF1": "Commando", "BWF2": "Miler", "BWS1": "Berserker", "BWS2": "Armsman", "BWS3": "Shield Miler",
	"BRB0": "Ranger", "BRF1": "Desperado", "BRF2": "Sniper", "BRS1": "Hidden Soldier", "BRS2": "Sentinel", "BRS3": "Infiltrator",
	"BFB0": "Spiritualist", "BFF1": "Psyper", "BFF2": "Candra", "BFS1": "Wizard", "BFS2": "Astral", "BFS3": "Holy Candra",
	"BSB0": "Specialist", "BSF1": "Craftsman", "BSF2": "Driver", "BSS1": "Mental Smith", "BSS2": "Armor Rider",
	"CWB0": "Warrior", "CWF1": "Champion", "CWF2": "Knights", "CWS1": "Templar", "CWS2": "Guardian", "CWS3": "Black Knights",
	"CRB0": "Ranger", "CRF1": "Archer", "CRF2": "Hunter", "CRS1": "Adventurer", "CRS2": "Steeler", "CRS3": "Assassin",
	"CFB0": "Spiritualist", "CFF1": "Caster", "CFF2": "Summoner", "CFS1": "Warlock", "CFS2": "Dark Priest", "CFS3": "Grazier",
	"CSB0": "Specialist", "CSF1": "Craftsman", "CSS1": "Artist",
	"AWB0": "Warrior", "AWF1": "Destroyer", "AWF2": "Gladius", "AWS1": "Punisher", "AWS2": "Assaulter", "AWS3": "Mercenary",
	"ARB0": "Ranger", "ARF1": "Gunner", "ARF2": "Scouter", "ARS1": "Striker", "ARS2": "Dementer", "ARS3": "Phantom Shadow",
	"ASB0": "Specialist", "ASF1": "Engineer", "ASS1": "Scientist", "ASS2": "Battle Leader",
}
const CREATE_CODES: Dictionary = {
	9: "This place or race does not exist on the server.",
	10: "This place is already used, your account has another race, or this class cannot be a first class.",
	11: "The server is busy. Try again in a moment.",
	24: "The server could not save the character. Try again later.",
	25: "This name is already used. Choose another one.",
	47: "This name is not allowed. Choose another one.",
}
const DELETE_CODES: Dictionary = {
	10: "This place is already empty.",
	24: "The server could not delete the character. Try again later.",
	74: "This character is moving to another server.",
	76: "This character is in a tournament.",
}
const LOCKS: Dictionary = {1: "This character is moving to another server.", 2: "This character is in a tournament."}

static func answer(codes: Dictionary, code: int) -> String:
	return str(codes.get(code, "Not possible (code %d)." % code))

## Race 0 Bellato, 1 Cora, 2 Accretia.
static func race_of(race_sex: int) -> int:
	return clampi(race_sex >> 1, 0, 2)

static func class_text(code: String) -> String:
	return str(CLASSES.get(code, code if not code.is_empty() else "No class"))

## First class codes of a race. Accretia has no Spiritualist.
static func first_classes(race: int) -> Array[String]:
	var out: Array[String] = []
	for def: Array in FIRST:
		var code: String = "%s%sB0" % [RACES[race][0].to_upper(), def[0]]
		if CLASSES.has(code):
			out.append(code)
	return out

static func class_note(code: String) -> String:
	for def: Array in FIRST:
		if code.substr(1, 1) == str(def[0]):
			var later: PackedStringArray = []
			for id: String in CLASSES:
				if id.begins_with(code.left(2) + "F"):
					later.append(str(CLASSES[id]))
			return "%s Later: %s." % [def[1], " or ".join(later)]
	return ""

## The five faces of the Cora men are one and the same picture in the original data.
static func has_choice(race_sex: int, part: String) -> bool:
	return not (race_sex == 2 and part == "face")

static func part_look(base_shape: int, place: int) -> int:
	return mini((base_shape >> (4 * place)) & 0xF, LOOKS - 1)

static func with_look(base_shape: int, place: int, look: int) -> int:
	return (base_shape & ~(0xF << (4 * place))) | (look << (4 * place))

## Empty when the server's name rule lets it through, else what is wrong.
static func name_fault(text: String) -> String:
	var raw: PackedByteArray = text.to_utf8_buffer()
	if raw.is_empty():
		return "Enter a name."
	if raw.size() > NAME_BYTES:
		return "The name is too long."
	for b: int in raw:
		if b <= 0x20 or b == 0x7F or char(b) in "'\"*%;\\/,`":
			return "Spaces and the signs ' \" * % ; \\ / , ` are not allowed."
	if text.contains("--"):
		return "Two lines in a row are not allowed."
	if text.to_lower().begins_with("gm"):
		return "A name cannot start with GM."
	return ""
