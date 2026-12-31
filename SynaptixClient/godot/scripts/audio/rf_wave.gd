extends RefCounted
## The verified bank is PCM8/16. Do not parse non-UTF-8 LIST/INFO tags as
## strings or reinterpret editor-private chunks as audio or loop metadata.

static func load_stream(path: String) -> AudioStreamWAV:
	var bytes: PackedByteArray = FileAccess.get_file_as_bytes(path)
	if bytes.size() < 12 or bytes.decode_u32(0) != 0x46464952 or bytes.decode_u32(8) != 0x45564157:
		return null
	if bytes.decode_u32(4) != bytes.size() - 8:
		return null
	var fmt: int = -1
	var cursor: int = 12
	var samples: PackedByteArray = PackedByteArray()
	var loop_start: int = -1
	var loop_end: int = -1
	while cursor < bytes.size():
		if cursor + 8 > bytes.size():
			return null
		var size: int = bytes.decode_u32(cursor + 4)
		var next: int = cursor + 8 + size + (size & 1)
		if next > bytes.size():
			return null
		var offset: int = cursor + 8
		match bytes.decode_u32(cursor):
			0x20746d66: # fmt
				if fmt >= 0 or size < 16 or bytes.decode_u16(offset) != 1:
					return null
				fmt = offset
			0x61746164: # data
				if not samples.is_empty() or size == 0:
					return null
				samples = bytes.slice(offset, offset + size)
			0x6c706d73: # smpl; end is inclusive in RIFF
				if size < 36:
					return null
				var count: int = bytes.decode_u32(offset + 28)
				if count != 0:
					if count != 1 or size < 60 or bytes.decode_u32(offset + 40) != 0 or loop_start >= 0:
						return null
					loop_start = bytes.decode_u32(offset + 44)
					loop_end = bytes.decode_u32(offset + 48) + 1
		cursor = next
	if fmt < 0 or samples.is_empty():
		return null
	var channels: int = bytes.decode_u16(fmt + 2)
	var rate: int = bytes.decode_u32(fmt + 4)
	var align: int = bytes.decode_u16(fmt + 12)
	var bits: int = bytes.decode_u16(fmt + 14)
	if channels not in [1, 2] or bits not in [8, 16] or rate == 0 or align * 8 != channels * bits:
		return null
	if samples.size() % align != 0 or bytes.decode_u32(fmt + 8) != rate * align:
		return null
	var wave: AudioStreamWAV = AudioStreamWAV.new()
	wave.format = AudioStreamWAV.FORMAT_16_BITS if bits == 16 else AudioStreamWAV.FORMAT_8_BITS
	wave.mix_rate = rate
	wave.stereo = channels == 2
	if bits == 8:
		for i: int in range(samples.size()):
			samples[i] ^= 128 # unsigned RIFF to signed Godot
	wave.data = samples
	if loop_start >= 0:
		if loop_end <= loop_start or loop_end * align > samples.size():
			return null
		wave.loop_begin = loop_start
		wave.loop_end = loop_end
		wave.loop_mode = AudioStreamWAV.LOOP_FORWARD
	return wave
