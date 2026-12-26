#include "FolderSyncAdb.h"

#include <array>
#include <filesystem>
#include <string>

namespace gs::app {

namespace {

QString failureText(const adb::AdbError& error)
{
    const QString message = QString::fromStdString(error.message).trimmed();
    return message.isEmpty() ? QStringLiteral("adb refused") : message;
}

// adb's shell says nothing about failure on stdout: the exit code carries it, and the interesting
// sentence is usually on stderr. Both are folded into one line because that is what the report shows.
QString shellProblem(const adb::ShellResult& result)
{
    if (result.exitCode == 0) {
        return {};
    }
    QString detail = QString::fromStdString(result.err).trimmed();
    if (detail.isEmpty()) {
        detail = QString::fromStdString(result.out).trimmed();
    }
    if (detail.isEmpty()) {
        detail = QStringLiteral("shell exited with %1").arg(result.exitCode);
    }
    return detail;
}

}

SyncTransport makeAdbSyncTransport(adb::AdbClient client, QString serial)
{
    const std::string device = serial.toStdString();
    SyncTransport transport;

    transport.push = [client, device](const QString& local, const QString& remote, std::stop_token stop) {
        const adb::AdbResult<void> pushed =
            client.pushFile(device, std::filesystem::path(local.toStdWString()), remote.toStdString(), {}, stop);
        return pushed ? QString() : failureText(pushed.error());
    };

    transport.pull = [client, device](const QString& remote, const QString& local, std::stop_token stop) {
        const adb::AdbResult<void> pulled =
            client.pullFile(device, remote.toStdString(), std::filesystem::path(local.toStdWString()), {}, stop);
        return pulled ? QString() : failureText(pulled.error());
    };

    transport.shell = [client, device](const QString& command) {
        const adb::AdbResult<adb::ShellResult> ran = client.shell(device, command.toStdString());
        return ran ? shellProblem(*ran) : failureText(ran.error());
    };

    transport.makeRemoteFolder = [client, device](const QString& folder) {
        const std::array<std::string, 1> folders{folder.toStdString()};
        const adb::AdbResult<void> made = client.makeFolders(device, folders);
        return made ? QString() : failureText(made.error());
    };

    transport.removeRemote = [client, device](const QString& path) {
        const std::array<std::string, 1> paths{path.toStdString()};
        const adb::AdbResult<void> removed = client.removePaths(device, paths);
        return removed ? QString() : failureText(removed.error());
    };

    transport.renameRemote = [client, device](const QString& from, const QString& to) {
        const adb::AdbResult<void> moved = client.renamePath(device, from.toStdString(), to.toStdString());
        return moved ? QString() : failureText(moved.error());
    };

    return transport;
}

void attachLeftAdbSyncTransport(SyncTransport& transport, adb::AdbClient client, QString serial)
{
    SyncTransport left = makeAdbSyncTransport(std::move(client), std::move(serial));
    transport.pushLeft = std::move(left.push);
    transport.pullLeft = std::move(left.pull);
    transport.shellLeft = std::move(left.shell);
    transport.makeLeftFolder = std::move(left.makeRemoteFolder);
    transport.removeLeft = std::move(left.removeRemote);
    transport.renameLeft = std::move(left.renameRemote);
}

}
