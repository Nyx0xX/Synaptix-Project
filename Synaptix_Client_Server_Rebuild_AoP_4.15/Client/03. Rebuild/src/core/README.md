# core

Responsibility: Logging, configuration, timing, math helpers, memory arenas, job system, profiling.

Allowed dependencies (R3): core

R4: Direct3D, DXGI, D2D and DWrite headers are forbidden in this module.
R6: platform headers (windows.h, winsock2.h, ...) are allowed in this module.

Contents:
- Result, Assert, ByteReader (bounds-checked untrusted-data reader), File (read-only ReadFile and MappedFile), Text (code pages, UTF-8/UTF-16)
- Log (thread-safe, file + sinks), IniFile, EngineConfig (R3Engine.ini view)
- Clock, FrameTimer, FrameLimiter (high-resolution waitable timer), Profiler
- FrameArena (linear scratch allocator), MpmcQueue (Vyukov bounded queue), JobSystem (workers, WaitGroup, ParallelFor)
- MathTypes (Vec3, Mat4, Frustum; row-vector, Direct3D clip space)
- BuildInfo

Status: implemented (GM-1)
