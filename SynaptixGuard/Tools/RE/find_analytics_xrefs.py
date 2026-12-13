import struct

bin_path = r"D:\Coding Zone\Synaptix_Project\RFO_AoP_415\Client\RF_Online.bin"
with open(bin_path, "rb") as f:
    data = f.read()

# Let's search any dword in .text (file offset 0x400 to 0x686E00) pointing into the .rdata range 0xAC1000 - 0xAC2200
base = 0x400000
text_start = 0x400
text_size = 0x686A00

for i in range(text_start, text_start + text_size - 4, 1):
    val = struct.unpack_from("<I", data, i)[0]
    if 0xAC1000 <= val <= 0xAC2200:
        va = 0x401000 + (i - text_start)
        # get string at val
        rdata_offset = 0x693600 + (val - 0xA95000)
        s = data[rdata_offset:rdata_offset+40].split(b"\x00")[0]
        if any(b in s.lower() for b in [b"gameanalytics", b"curl", b"http", b"secret", b"gamekey"]):
            print(f"XRef at code VA 0x{va:X} (file offset 0x{i:X}) -> VA 0x{val:X}: {s}")
