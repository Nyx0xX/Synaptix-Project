#pragma once
// Suite entry points for AutoReconnectTests. Each returns the number of failed checks (0 = pass).
int RunProtocolTests(); // ProtocolTests.cpp - wire contract golden fixtures (header offsets, every fixed body)
int RunCoreTests();     // CoreTests.cpp     - journal/receiver/episode/parser logic (pure)
int RunTlsTests();      // TlsTests.cpp      - real Schannel/SSPI in-memory pump
int RunBridgeTests();   // BridgeTests.cpp   - client<->server bridge over loopback TCP with fault injection
