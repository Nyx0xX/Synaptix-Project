with open(r"D:\Coding Zone\Synaptix_Project\Materials\RF ONLINE - EXE (REFF)\Client\RF_Online_415.bin.c", "r", encoding="utf-8", errors="ignore") as f:
    for idx, line in enumerate(f):
        if "InternetOpenA" in line or "InternetOpenUrlA" in line:
            print(f"Line {idx+1}: {line.strip()[:100]}")
