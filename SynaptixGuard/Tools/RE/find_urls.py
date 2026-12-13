import re
import struct

bin_path = r"D:\Coding Zone\Synaptix_Project\RFO_AoP_415\Client\RF_Online.bin"
with open(bin_path, "rb") as f:
    data = f.read()

print(f"Total size: {len(data)} bytes")

# Find occurrences of strings
queries = [b"gameanalytics", b"bill.daum.net", b"5u56.com", b"InternetOpen", b"HttpSendRequest", b"curl"]
for q in queries:
    matches = [m.start() for m in re.finditer(re.escape(q), data, re.IGNORECASE)]
    print(f"Query '{q.decode()}': found {len(matches)} matches")
    for m in matches[:10]:
        start = max(0, m - 20)
        end = min(len(data), m + 60)
        snippet = data[start:end]
        print(f"  Offset 0x{m:X}: {snippet}")
