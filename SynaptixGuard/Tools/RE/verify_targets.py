import struct
import capstone

cs = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
bin_path = r"D:\Coding Zone\Synaptix_Project\RFO_AoP_415\Client\RF_Online.bin"
with open(bin_path, "rb") as f:
    data = f.read()

# 0x0084D5B0:
# File offset = 0x400 + (0x84D5B0 - 0x401000) = 0x44C9B0
for va in [0x0084D5B0, 0x0079AC80, 0x0079B040, 0x007D5730]:
    foffset = 0x400 + (va - 0x401000)
    chunk = data[foffset:foffset+32]
    print(f"\n--- Disasm at VA 0x{va:08X} (file offset 0x{foffset:X}):")
    for ins in cs.disasm(chunk, va):
        print(f"  0x{ins.address:08X}: {ins.bytes.hex(' '):16} {ins.mnemonic} {ins.op_str}")
