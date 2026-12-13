import capstone

cs = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
bin_path = r"D:\Coding Zone\Synaptix_Project\RFO_AoP_415\Client\RF_Online.bin"
with open(bin_path, "rb") as f:
    data = f.read()

# Let's inspect the end of sub_79AC80 (around 0x79B010)
# VA 0x79B000:
foffset = 0x400 + (0x79B000 - 0x401000)
for ins in cs.disasm(data[foffset:foffset+20], 0x79B000):
    print(f"0x{ins.address:08X}: {ins.bytes.hex(' ')}  {ins.mnemonic} {ins.op_str}")
