import pefile

pe = pefile.PE(r"D:\Coding Zone\Synaptix_Project\RFO_AoP_415\Client\RF_Online.bin")
print("Imported DLLs:")
for entry in pe.DIRECTORY_ENTRY_IMPORT:
    dll_name = entry.dll.decode("utf-8", errors="ignore")
    if any(k in dll_name.lower() for k in ["inet", "http", "curl", "ws2", "url", "win"]):
        print(f"DLL: {dll_name}")
        for imp in entry.imports:
            if imp.name:
                name = imp.name.decode("utf-8", errors="ignore")
                if any(x in name.lower() for x in ["http", "internet", "connect", "send", "open", "url", "curl", "socket"]):
                    print(f"  {name}")
