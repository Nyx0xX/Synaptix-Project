extends RefCounted
## [T7-4] GM commands the zone server knows (zs-sim/src/chat_and_gm.rs, GM_COMMAND_SPECS).
## Data for the GM window: send one with `ClientSession.send_gm_command(cmd, args)`.
## `grade` is the least account grade the server asks for. The server checks it again on every command.
## `risky` (only where true): it hurts somebody or changes the world for everybody, so ask first.
## Aliases (help, loot, level, recalllv, where, fullpoint) are left out. `args` are typed after the command.

const LIST: Array[Dictionary] = [
	{"group": "Help", "cmd": "gm", "text": "List the GM commands", "args": "[category]", "grade": 1},

	{"group": "Self", "cmd": "neverdie", "text": "Cannot be hurt (on/off)", "args": "", "grade": 1},
	{"group": "Self", "cmd": "matchless", "text": "One hit kills monsters and players (on)", "args": "", "grade": 1, "risky": true},
	{"group": "Self", "cmd": "nomatchless", "text": "End one hit kills (off)", "args": "", "grade": 1},
	{"group": "Self", "cmd": "full", "text": "Fill HP, FP and SP", "args": "", "grade": 1},
	{"group": "Self", "cmd": "hide", "text": "Only game masters see you", "args": "", "grade": 2},
	{"group": "Self", "cmd": "show", "text": "Everybody sees you again", "args": "", "grade": 2},

	{"group": "Character", "cmd": "lv", "text": "Set your level", "args": "<1..80>", "grade": 1},
	{"group": "Character", "cmd": "dalant", "text": "Set Dalant / Disena / CP", "args": "<amount>", "grade": 1},
	{"group": "Character", "cmd": "gold", "text": "Set gold", "args": "<amount>", "grade": 1},
	{"group": "Character", "cmd": "allskill", "text": "Set all skill and PT points", "args": "<points>", "grade": 1},
	{"group": "Character", "cmd": "allskillpt", "text": "Set all PT levels", "args": "<1..99>", "grade": 1},
	{"group": "Character", "cmd": "fullforce", "text": "Give all force reavers", "args": "", "grade": 1},
	{"group": "Character", "cmd": "upskill", "text": "Set one skill", "args": "<index> <points>", "grade": 1},
	{"group": "Character", "cmd": "upforce", "text": "Set one force", "args": "<index> <points>", "grade": 1},
	{"group": "Character", "cmd": "animuslv", "text": "Level of the animus not summoned", "args": "<level>", "grade": 1},
	{"group": "Character", "cmd": "recallexp", "text": "EXP of the animus not summoned", "args": "<exp>", "grade": 1},
	{"group": "Character", "cmd": "anipow", "text": "Fill the animus not summoned", "args": "", "grade": 1},

	{"group": "Items and craft", "cmd": "item", "text": "Put an item in the bag", "args": "<code> [count] [talic] [upgrade]", "grade": 1},
	{"group": "Items and craft", "cmd": "100succ", "text": "Upgrade and craft always succeed (on/off)", "args": "", "grade": 1},
	{"group": "Items and craft", "cmd": "freemake", "text": "Craft without materials (on/off)", "args": "", "grade": 1},
	{"group": "Items and craft", "cmd": "freerecall", "text": "Next animus call without waiting", "args": "", "grade": 1},

	{"group": "Monsters", "cmd": "spawn", "text": "Put monsters next to you", "args": "<record> [count]", "grade": 1},
	{"group": "Monsters", "cmd": "kill", "text": "Kill a player or the nearest monster", "args": "<name|mob>", "grade": 1, "risky": true},
	{"group": "Monsters", "cmd": "passdungeon", "text": "Finish the dungeon mission", "args": "", "grade": 1},

	{"group": "Travel", "cmd": "move", "text": "Go to a map or a place", "args": "<map> [x z | x y z]", "grade": 1},
	{"group": "Travel", "cmd": "goto", "text": "Go to a player", "args": "<player>", "grade": 1},
	{"group": "Travel", "cmd": "recall", "text": "Call a player to you", "args": "<player>", "grade": 1},
	{"group": "Travel", "cmd": "pos", "text": "Show the map and position", "args": "", "grade": 1},
	{"group": "Travel", "cmd": "ship", "text": "Ship: landing, departure, board", "args": "<step|ride|out 0|1>", "grade": 2},

	{"group": "World", "cmd": "time", "text": "Set the world clock (everybody)", "args": "<0..24>", "grade": 1, "risky": true},
	{"group": "World", "cmd": "weather", "text": "Set the weather (everybody)", "args": "<id> [0..1]", "grade": 1, "risky": true},
	{"group": "World", "cmd": "chipwar", "text": "Control the Chip War", "args": "<start|status|phase N>", "grade": 2, "risky": true},
	{"group": "World", "cmd": "settlement", "text": "Owner of a settlement and mine", "args": "<set 0|1 guild> | <clear [race] [0|1]>", "grade": 2, "risky": true},
	{"group": "World", "cmd": "event", "text": "Action point and golden box events", "args": "<process|hunt|gold|goldenbox> <start|stop> [min]", "grade": 2, "risky": true},
	{"group": "World", "cmd": "cashevent", "text": "Cash shop sale", "args": "<set|oneone|limited|discount|conditional|stop> [sec]", "grade": 2, "risky": true},
	{"group": "World", "cmd": "points", "text": "Set your action points", "args": "<0|1|2> <amount>", "grade": 2},
	{"group": "World", "cmd": "timelimit", "text": "Play time limit of the server", "args": "<0 off|1 on|2 suspend>", "grade": 2, "risky": true},
	{"group": "World", "cmd": "fatigue", "text": "Show or set your fatigue", "args": "[0..100]", "grade": 2},
	{"group": "World", "cmd": "pcroom", "text": "PC room rates for yourself (on/off)", "args": "", "grade": 2},

	{"group": "Players", "cmd": "notice", "text": "Notice to the whole world", "args": "<message>", "grade": 1, "risky": true},
	{"group": "Players", "cmd": "kick", "text": "Disconnect a player", "args": "<player>", "grade": 1, "risky": true},
	{"group": "Players", "cmd": "mute", "text": "Mute a player", "args": "<player> [minutes]", "grade": 1, "risky": true},
	{"group": "Players", "cmd": "steal", "text": "Read a player's chat", "args": "<player|off>", "grade": 2},
	{"group": "Players", "cmd": "ban", "text": "Ban an account", "args": "<player> [hours] [reason]", "grade": 2, "risky": true},
	{"group": "Players", "cmd": "userchatban", "text": "Lock the chat of an account", "args": "<player> <hours> <reason>", "grade": 2, "risky": true},
]

static func find(cmd: String) -> Dictionary:
	for entry: Dictionary in LIST:
		if str(entry["cmd"]) == cmd:
			return entry
	return {}
