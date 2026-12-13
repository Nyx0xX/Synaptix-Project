with open(r"D:\Coding Zone\Synaptix_Project\Materials\RF ONLINE - EXE (REFF)\Client\RF_Online_415.bin.c", "r", encoding="utf-8", errors="ignore") as f:
    for idx, line in enumerate(f):
        if "cash" in line.lower() and any(k in line.lower() for k in ["packet", "shop", "buy", "order", "shell"]):
            print(f"Line {idx+1}: {line.strip()[:100]}")
