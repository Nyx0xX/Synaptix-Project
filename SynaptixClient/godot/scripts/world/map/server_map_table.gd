extends RefCounted
## The server names a map by number: the row order of `RF_Bin/Map/Map_Data.spt`.
## `_Ch2` and `_Ch3` rows are channel copies of a map and use its model.

const CODES: Array[String] = [
	"NeutralB", "NeutralC", "resources", "NeutralA",
	"NeutralBS1", "NeutralBS2", "NeutralCS1", "NeutralCS2",
	"NeutralAS1", "NeutralAS2", "Platform01", "Sette",
	"Cauldron01", "Elan", "Dungeon00", "Transport01",
	"Dungeon01", "AccGSD", "BellaGSD", "CoraGSD",
	"AccGSP", "BellaGSP", "CoraGSP", "Dungeon02",
	"Exile_Land", "Mountain_Beast", "Medicallab", "Cora",
	"Dungeon03", "Medicallab2", "Dungeon04", "Wounded_Land",
	"Forrest03B", "Forrest03C", "Forrest03A", "Dungeon05",
	"Dungeon06", "Cora2", "Platform02", "Platform03",
	"Platform04", "Cauldron_TowerA", "Cauldron_TowerB", "Cauldron_TowerC",
	"Platform01_Ch2", "Platform01_Ch3", "Sette_Ch2", "Sette_Ch3",
	"Cauldron01_Ch2", "Cauldron01_Ch3", "Elan_Ch2", "Elan_Ch3",
	"Exile_Land_Ch2", "Exile_Land_Ch3", "Mountain_Beast_Ch2", "Mountain_Beast_Ch3",
	"Medicallab_Ch2", "Medicallab_Ch3", "Medicallab2_Ch2", "Medicallab2_Ch3",
	"Wounded_Land_Ch2", "Wounded_Land_Ch3", "Forrest03B_Ch2", "Forrest03B_Ch3",
	"Forrest03C_Ch2", "Forrest03C_Ch3", "Forrest03A_Ch2", "Forrest03A_Ch3",
	"Dungeon05_Ch2", "Dungeon05_Ch3", "Dungeon06_Ch2", "Dungeon06_Ch3",
	"Cora2_Ch2", "Cora2_Ch3", "Platform02_Ch2", "Platform02_Ch3",
	"Etherfall",
]

static func map_id_for(index: int) -> String:
	if index < 0 or index >= CODES.size():
		return ""
	return CODES[index].trim_suffix("_Ch2").trim_suffix("_Ch3")
