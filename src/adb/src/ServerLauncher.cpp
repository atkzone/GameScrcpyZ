#include "gs/adb/ServerLauncher.h"

#include "HostProtocol.h"

#include <windows.h>

#include <format>
#include <string>

namespace gs::adb {

namespace {

AdbResult<int> checkVersion(int version)
{
    if (version < AdbClient::kMinimumServerVersion) {
        return detail::failure(AdbErrorKind::ServerTooOld,
                               std::format("adb server version {} is older than the required {}", version,
                                           AdbClient::kMinimumServerVersion));
    }
    return version;
}

AdbResult<void> runAdb(const std::filesystem::path& adbExecutable, std::uint16_t port, const wchar_t* command,
                       std::chrono::milliseconds timeout)
{
    std::wstring commandLine = std::format(L"\"{}\" -P {} {}", adbExecutable.native(), port, command);
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(adbExecutable.c_str(), commandLine.data(), nullptr, nullptr, FALSE,
                        CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process)) {
        return detail::failure(AdbErrorKind::LaunchFailed,
                               std::format("cannot run the bundled adb (error {})", GetLastError()));
    }
    CloseHandle(process.hThread);
    const DWORD waited = WaitForSingleObject(process.hProcess, static_cast<DWORD>(timeout.count()));
    DWORD exitCode = 0;
    GetExitCodeProcess(process.hProcess, &exitCode);
    CloseHandle(process.hProcess);
    if (waited != WAIT_OBJECT_0) {
        return detail::failure(AdbErrorKind::LaunchFailed, "adb did not finish in time");
    }
    if (exitCode != 0) {
        return detail::failure(AdbErrorKind::LaunchFailed, std::format("adb exited with {}", exitCode));
    }
    return {};
}

// The bundled adb discovers wireless debugging devices itself; a vendor adb may answer host:version
// but run an mDNS backend that never lists anything, which is why QR pairing and finding a paired
// phone at its new port can both stall.
bool hasMdnsDiscovery(const AdbClient& client)
{
    const AdbResult<std::string> check = client.mdnsCheck();
    return check && check->find("adb discovery") != std::string::npos;
}

}

AdbResult<int> ensureServer(const AdbClient& client, const std::filesystem::path& adbExecutable,
                            std::chrono::milliseconds timeout)
{
    AdbResult<int> running = client.serverVersion();
    if (running) {
        AdbResult<int> version = checkVersion(*running);
        if (!version) {
            return version;
        }
        if (hasMdnsDiscovery(client)) {
            return version;
        }
        // Replace a server whose mDNS discovery cannot see wireless debugging devices (a vendor
        // daemon answered the version check) with the bundled one, without touching any other port.
        if (AdbResult<void> stopped = runAdb(adbExecutable, client.port(), L"kill-server", timeout); !stopped) {
            return makeUnexpected(std::move(stopped.error()));
        }
        if (AdbResult<void> started = runAdb(adbExecutable, client.port(), L"start-server", timeout); !started) {
            return makeUnexpected(std::move(started.error()));
        }
        AdbResult<int> replaced = client.serverVersion();
        if (!replaced) {
            return replaced;
        }
        if (!hasMdnsDiscovery(client)) {
            return detail::failure(AdbErrorKind::Protocol, "the adb server does not list wireless debugging devices");
        }
        return checkVersion(*replaced);
    }
    if (running.error().kind != AdbErrorKind::ServerUnavailable) {
        return running;
    }
    if (AdbResult<void> started = runAdb(adbExecutable, client.port(), L"start-server", timeout); !started) {
        return makeUnexpected(std::move(started.error()));
    }
    AdbResult<int> version = client.serverVersion();
    if (!version) {
        return version;
    }
    return checkVersion(*version);
}

}
