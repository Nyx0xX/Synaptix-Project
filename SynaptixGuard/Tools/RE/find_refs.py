import struct

bin_path = r"D:\Coding Zone\Synaptix_Project\RFO_AoP_415\Client\RF_Online.bin"
with open(bin_path, "rb") as f:
    data = f.read()

# Image base in RF_Online.bin is usually 0x400000
IMAGE_BASE = 0x400000

# String offsets:
# 0x6C0537 -> VA: 0x400000 + 0x6C0537? Wait, let's check PE section headers to find VA from file offset.

pe_offset = struct.unpack_from("<I", data, 0x3C)[0]
num_sections = struct.unpack_from("<H", data, pe_offset + 6)[0]
opt_hdr_size = struct.unpack_from("<H", data, pe_offset + 20)[0]
image_base = struct.unpack_from("<I", data, pe_offset + 24 + 28)[0] # for PE32
section_tbl_offset = pe_offset + 24 + opt_hdr_size

sections = []
for i in range(num_sections):
    sec = data[section_tbl_offset + i * 40 : section_tbl_offset + (i + 1) * 40]
    name = sec[:8].rstrip(b"\x00").decode("ascii", errors="ignore")
    vsize, vaddr, rsize, roffset = struct.unpack_from("<IIII", sec, 8)
    sections.append((name, vaddr, vsize, roffset, rsize))
    print(f"Section {name}: VA=0x{vaddr+image_base:X}, ROffset=0x{roffset:X}, Size=0x{rsize:X}")

def file_to_va(foffset):
    for name, vaddr, vsize, roffset, rsize in sections:
        if roffset <= foffset < roffset + rsize:
            return image_base + vaddr + (foffset - roffset)
    return None

def va_to_file(va):
    rva = va - image_base
    for name, vaddr, vsize, roffset, rsize in sections:
        if vaddr <= rva < vaddr + vsize:
            return roffset + (rva - vaddr)
    return None

print(f"ImageBase: 0x{image_base:X}")
va_ga1 = file_to_va(0x6C0537) # http://api.gameanalytics.com/
va_ga2 = file_to_va(0x6C0594) # http://data-api.gameanalytics.com/heatmap
print(f"VA ga1: 0x{va_ga1:X}, VA ga2: 0x{va_ga2:X}")

# Find references to va_ga1 and va_ga2 in .text or data
for target_va in [va_ga1, va_ga2]:
    needle = struct.pack("<I", target_va)
    pos = 0
    while True:
        pos = data.find(needle, pos)
        if pos == -1:
            break
        ref_va = file_to_va(pos)
        print(f"Reference to 0x{target_va:X} at file offset 0x{pos:X} (VA: 0x{ref_va:X if ref_va else 0:X})")
        pos += 1
