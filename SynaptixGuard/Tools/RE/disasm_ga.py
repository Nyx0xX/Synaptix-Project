import capstone

cs = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
bin_path = r"D:\Coding Zone\Synaptix_Project\RFO_AoP_415\Client\RF_Online.bin"
with open(bin_path, "rb") as f:
    data = f.read()

def disasm_func(file_offset, length=100):
    va = 0x401000 + (file_offset - 0x400)
    chunk = data[file_offset:file_offset+length]
    print(f"\n--- Disassembly at VA 0x{va:X} (file offset 0x{file_offset:X}) ---")
    for ins in cs.disasm(chunk, va):
        print(f"  0x{ins.address:08X}: {ins.mnemonic} {ins.op_str}")

# GameAnalytics functions:
# Earlier xrefs:
# 0x79A466 (file offset 0x399866)
# 0x79AD35 (file offset 0x39A135) -> http://api.gameanalytics.com/
# 0x79B08B (file offset 0x39A48B) -> http://data-api.gameanalytics.com/heatmap

# Let's inspect function heads for GameAnalytics:
# Search backward from 0x39A135 for function prologue '55 8B EC' (push ebp; mov ebp, esp) or 'sub esp'
for target_offset in [0x399866, 0x39A135, 0x39A48B]:
    # find function start
    p = target_offset
    while p > target_offset - 0x500:
        if data[p:p+3] == b"\x55\x8b\xec" or (data[p] == 0x55 and data[p+1] == 0x8b):
            # check if previous byte is ret or int3 or nop
            if p > 0 and data[p-1] in [0xC3, 0xC2, 0xCC, 0x90]:
                print(f"Candidate func head at 0x{p:X} (VA 0x{0x401000 + p - 0x400:X})")
                disasm_func(p, 40)
                break
        p -= 1
