import struct

bin_path = r"D:\Coding Zone\Synaptix_Project\RFO_AoP_415\Client\RF_Online.bin"
with open(bin_path, "rb") as f:
    data = f.read()

# Let's inspect the context around 0x6A3BA8 and 0x6CC0C8
for foffset in [0x6A3BA8, 0x6CC0C8, 0x6A4743]:
    va = 0xA95000 + (foffset - 0x693600)
    print(f"\n--- Context for offset 0x{foffset:X} (VA 0x{va:X}) ---")
    print(data[max(0, foffset-32) : min(len(data), foffset+64)])
    # Search for pointers to anywhere within [va-16, va+16]
    for delta in range(-16, 17):
        target = va + delta
        needle = struct.pack("<I", target)
        idx = 0
        while True:
            idx = data.find(needle, idx)
            if idx == -1: break
            print(f"  Pointer to 0x{target:X} found at offset 0x{idx:X}")
            idx += 1
