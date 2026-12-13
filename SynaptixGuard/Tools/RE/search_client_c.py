with open(r"D:\Coding Zone\Synaptix_Project\Materials\RF ONLINE - EXE (REFF)\Client\RF_Online_415.bin.c", "r", encoding="utf-8", errors="ignore") as f:
    for idx, line in enumerate(f):
        if any(w in line.lower() for w in ["internetopen", "wininet", "daum", "cash", "billing"]):
            if any(w in line.lower() for w in ["http", "url", "open", "send", "curl"]):
                print(f"Line {idx+1}: {line.strip()[:100]}")
