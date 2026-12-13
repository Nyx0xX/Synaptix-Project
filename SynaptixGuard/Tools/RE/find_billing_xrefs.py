import struct

bin_path = r"D:\Coding Zone\Synaptix_Project\RFO_AoP_415\Client\RF_Online.bin"
with open(bin_path, "rb") as f:
    data = f.read()

base = 0x400000
text_start = 0x400
text_size = 0x686A00

# Daum offsets from earlier:
# Offset 0x6A3BA8 -> VA = 0xA95000 + (0x6A3BA8 - 0x693600) = 0xAA55A8
# Offset 0x6CC0C8 -> VA = 0xA95000 + (0x6CC0C8 - 0x693600) = 0xACDAC8
# Offset 0x6A4743 -> VA = 0xA95000 + (0x6A4743 - 0x693600) = 0xAA6143

for target_val in [0xAA55A8, 0xACDAC8, 0xAA6143]:
    needle = struct.pack("<I", target_val)
    pos = 0
    while True:
        pos = data.find(needle, pos)
        if pos == -1:
            break
        print(f"Found xref to 0x{target_val:X} at file offset 0x{pos:X} (Code VA: 0x{0x401000 + (pos - 0x400):X})")
        pos += 1
