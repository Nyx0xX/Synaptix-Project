#include "app/ClientApp.h"

#include "app/InteractivePlaySession.h"
#include "app/RuntimeHardening.h"
#include "app/modes/ClientAppInternal.h"
#include "core/BuildInfo.h"
#include "core/Log.h"

#include <filesystem>

namespace synaptix::app
{
int ClientApp::Run(const AppOptions& options)
{
    struct CrashScope
    {
        explicit CrashScope(const std::filesystem::path& dumpDir)
        {
            CrashHandler::Install(dumpDir, core::FormatBuildInfo());
        }
        ~CrashScope() { CrashHandler::Uninstall(); }
    } crashScope(options.minidumpDir.value_or(detail::ExecutableDirectory() / "crashdumps"));

    AppOptions effective = options;
    core::Log log;
    log.SetLevel(core::LogLevel::Info);
    const std::filesystem::path logPath =
        effective.logPath.value_or(detail::ExecutableDirectory() / "logs" / "client.log");
    if (core::Result<void> opened = log.OpenFile(logPath, false); !opened)
    {
        log.Write(core::LogLevel::Warn, "app", opened.GetError().message);
    }
    log.Write(core::LogLevel::Info, "app", core::FormatBuildInfo());

    const ProcessMemoryStats startupMem = CaptureProcessMemoryStats();
    log.Format(core::LogLevel::Info, "app", "startup memory: workingSet={:.1f} MB private={:.1f} MB handles={}",
               static_cast<double>(startupMem.workingSetBytes) / (1024.0 * 1024.0),
               static_cast<double>(startupMem.privateUsageBytes) / (1024.0 * 1024.0), startupMem.handleCount);

    SingleInstanceGuard singleInstance;
    if (effective.enforceSingleInstance && !effective.allowMultiInstance && !effective.selfTest && !effective.netProbe)
    {
        if (!singleInstance.TryAcquire())
        {
            log.Write(core::LogLevel::Warn, "app", "another SynaptixClient instance is already running");
            const ProcessMemoryStats shutdownMem = CaptureProcessMemoryStats();
            log.Format(core::LogLevel::Info, "app", "shutdown memory: workingSet={:.1f} MB private={:.1f} MB handles={}",
                       static_cast<double>(shutdownMem.workingSetBytes) / (1024.0 * 1024.0),
                       static_cast<double>(shutdownMem.privateUsageBytes) / (1024.0 * 1024.0),
                       shutdownMem.handleCount);
            log.Flush();
            return 0;
        }
    }

    const bool isDiagnosticOrPreview =
        effective.selfTest || effective.netProbe || effective.previewMap.has_value() ||
        effective.previewChar.has_value() || effective.proxyEntities > 0u || effective.frames.has_value() ||
        effective.reportPath.has_value() || effective.screenshotPath.has_value();
    if (!effective.playMode && !effective.launcherMode && !isDiagnosticOrPreview)
    {
        effective.playMode = true;
    }

    detail::ApplyLauncherConfigAndDefaultSet(effective, log);

    if (effective.netProbe)
    {
        return detail::RunNetProbe(effective, log);
    }
    if (effective.playMode ||
        (effective.launcherMode && !effective.selfTest && !effective.frames.has_value()))
    {
        return RunInteractivePlaySession(effective, log);
    }

    return detail::RunSelfTestAndPreviewLoop(options, effective, log);
}
} // namespace synaptix::app
