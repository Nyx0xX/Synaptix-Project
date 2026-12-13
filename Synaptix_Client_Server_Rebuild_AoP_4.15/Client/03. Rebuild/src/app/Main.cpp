#include "app/ClientApp.h"
#include "app/CommandLine.h"
#include "core/BuildInfo.h"

#include <windows.h>

#include <string>

namespace
{
void WriteStandardOutput(const std::string& text)
{
    const HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    if (out != nullptr && out != INVALID_HANDLE_VALUE)
    {
        DWORD written = 0;
        WriteFile(out, text.data(), static_cast<DWORD>(text.size()), &written, nullptr);
    }
}
} // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int)
{
    const synaptix::core::Result<synaptix::app::AppOptions> parsed =
        synaptix::app::ParseCommandLine(synaptix::app::GetProcessArguments());
    if (!parsed)
    {
        WriteStandardOutput("error: " + parsed.GetError().message + "\n");
        return 2;
    }
    const synaptix::app::AppOptions& options = parsed.Value();
    if (options.showVersion)
    {
        WriteStandardOutput(synaptix::core::FormatBuildInfo() + "\n");
        return 0;
    }
    synaptix::app::ClientApp app;
    return app.Run(options);
}
