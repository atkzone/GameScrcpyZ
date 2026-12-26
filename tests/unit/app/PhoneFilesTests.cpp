#include "FileBookmarks.h"
#include "FilePanes.h"
#include "FileTransfers.h"
#include "PhoneFiles.h"

#include "unit/adb/FakeAdbServer.h"

#include <doctest/doctest.h>

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QObject>
#include <QStringList>
#include <QTemporaryDir>
#include <QUrl>
#include <QVariantMap>

#include <algorithm>
#include <array>
#include <chrono>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <vector>

using gs::adb::AdbClient;
using gs::adb::test::FakeAdbServer;
using gs::adb::test::FakeCluster;
using gs::adb::test::FakeConnection;
using gs::adb::test::FakeStorage;
using gs::app::checkName;
using gs::app::DropFeedback;
using gs::app::DropNotice;
using gs::app::FileBookmarks;
using gs::app::FilePanes;
using gs::app::FilesAvailability;
using gs::app::FileTransfers;
using gs::app::NameProblem;
using gs::app::PhoneEntry;
using gs::app::PhoneFileModel;
using gs::app::PhoneFiles;
using gs::app::TransferState;

namespace {

class FilesApplication
{
public:
    FilesApplication()
    {
        if (QCoreApplication::instance() == nullptr) {
            m_application = std::make_unique<QCoreApplication>(m_argc, m_argv.data());
        }
    }

private:
    int m_argc = 1;
    std::string m_name = "gs_app_tests";
    std::array<char*, 2> m_argv{m_name.data(), nullptr};
    std::unique_ptr<QCoreApplication> m_application;
};

template <typename Predicate>
bool waitUntil(Predicate done)
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (!done()) {
        if (std::chrono::steady_clock::now() > deadline) {
            return false;
        }
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        std::this_thread::yield();
    }
    return true;
}

std::filesystem::path pathOf(const QTemporaryDir& dir)
{
    return std::filesystem::path(dir.path().toStdWString());
}

void writeFile(const QString& path, const QByteArray& content)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    REQUIRE(file.open(QIODevice::WriteOnly));
    file.write(content);
}

QByteArray readFile(const QString& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

QByteArray pattern(int size)
{
    QByteArray content(size, '\0');
    for (int i = 0; i < size; ++i) {
        content[i] = static_cast<char>((i * 13 + 5) & 0xFF);
    }
    return content;
}

QStringList shownNames(const PhoneFileModel& model)
{
    QStringList shown;
    for (int row = 0; row < model.rowCount(); ++row) {
        shown.append(model.data(model.index(row), PhoneFileModel::NameRole).toString());
    }
    return shown;
}

int rowOf(const PhoneFileModel& model, const QString& name)
{
    return static_cast<int>(shownNames(model).indexOf(name));
}

PhoneEntry file(const char* name, quint64 size = 5)
{
    return PhoneEntry{.name = QString::fromUtf8(name), .directory = false, .size = size, .modified = 1700000000};
}

PhoneEntry folder(const char* name)
{
    return PhoneEntry{.name = QString::fromUtf8(name), .directory = true, .size = 0, .modified = 1700000000};
}

QVariantMap pushJob(qint64 id, const QString& state, double done, double total, const QString& message = {})
{
    return {{QStringLiteral("id"), id},       {QStringLiteral("state"), state},
            {QStringLiteral("done"), done},   {QStringLiteral("total"), total},
            {QStringLiteral("name"), QString()}, {QStringLiteral("message"), message}};
}

QVariantMap installJob(qint64 id, const QString& name, const QString& state, double done = 0, double total = 0)
{
    return {{QStringLiteral("id"), id},     {QStringLiteral("name"), name}, {QStringLiteral("state"), state},
            {QStringLiteral("done"), done}, {QStringLiteral("total"), total}};
}

PhoneFiles::Source onlinePhone(const bool& online)
{
    return {.availability = [&online](const QString&) {
        return FilesAvailability{.name = QStringLiteral("Pixel 8"), .online = online};
    }};
}

std::optional<gs::app::TransferJob> finished(const FileTransfers& transfers, qint64 id)
{
    const std::optional<gs::app::TransferJob> job = transfers.job(id);
    return job && job->finished() ? job : std::nullopt;
}

}

TEST_CASE("phone files: folders come first and names sort the way Explorer sorts them")
{
    PhoneFileModel model;
    model.reset(QStringLiteral("/sdcard/Download"),
                {file("b.txt"), file("A.txt", 2048), folder("Photos"), file("file10.txt"), file("file9.txt"),
                 folder("alpha"), folder("Zeta")});
    CHECK(shownNames(model) == QStringList{QStringLiteral("alpha"), QStringLiteral("Photos"), QStringLiteral("Zeta"),
                                           QStringLiteral("A.txt"), QStringLiteral("b.txt"),
                                           QStringLiteral("file9.txt"), QStringLiteral("file10.txt")});
    const QModelIndex photos = model.index(1);
    CHECK(model.data(photos, PhoneFileModel::DirectoryRole).toBool());
    CHECK(model.data(photos, PhoneFileModel::SizeTextRole).toString().isEmpty());
    CHECK(model.data(photos, PhoneFileModel::PathRole).toString() == QStringLiteral("/sdcard/Download/Photos"));
    const QModelIndex a = model.index(3);
    CHECK(model.data(a, PhoneFileModel::SizeTextRole).toString() == QStringLiteral("2.0 KB"));
    CHECK(model.data(a, PhoneFileModel::ModifiedRole).toDateTime().toSecsSinceEpoch() == 1700000000);
    CHECK_FALSE(model.data(a, PhoneFileModel::SelectedRole).toBool());
    CHECK(model.roleNames().value(PhoneFileModel::SelectedRole) == "selected");
    CHECK(model.roleNames().value(PhoneFileModel::SizeTextRole) == "sizeText");
}

TEST_CASE("phone files: a click selects one row, Ctrl adds or removes, Shift selects a range")
{
    PhoneFileModel model;
    model.reset(QStringLiteral("/sdcard"),
                {folder("DCIM"), file("a.txt", 10), file("b.txt", 20), file("c.txt", 30), file("d.txt", 40)});
    int changes = 0;
    QObject::connect(&model, &PhoneFileModel::selectionChanged, [&changes] { ++changes; });

    model.select(1, Qt::NoModifier);
    CHECK(model.selectedNames() == QStringList{QStringLiteral("a.txt")});
    model.select(3, Qt::ShiftModifier);
    CHECK(model.selectedNames() == QStringList{QStringLiteral("a.txt"), QStringLiteral("b.txt"), QStringLiteral("c.txt")});
    CHECK(model.selectedBytes() == 60);
    model.select(0, Qt::ControlModifier);
    CHECK(model.selectionHasFolders());
    model.select(2, Qt::ControlModifier);
    CHECK(model.selectedNames() == QStringList{QStringLiteral("DCIM"), QStringLiteral("a.txt"), QStringLiteral("c.txt")});
    model.select(4, Qt::NoModifier);
    CHECK(model.selectedNames() == QStringList{QStringLiteral("d.txt")});
    CHECK_FALSE(model.selectionHasFolders());
    model.selectAll();
    CHECK(model.selected().size() == 5);
    model.select(-1, Qt::NoModifier);
    CHECK(model.selected().empty());
    model.selectNames({QStringLiteral("b.txt"), QStringLiteral("gone.txt")});
    CHECK(model.selectedNames() == QStringList{QStringLiteral("b.txt")});
    const int before = changes;
    model.select(2, Qt::NoModifier);
    CHECK(changes == before);
    CHECK(model.data(model.index(2), PhoneFileModel::SelectedRole).toBool());
}

TEST_CASE("phone files: folders stay inside /sdcard and the crumbs lead back up")
{
    CHECK(gs::app::phoneFolder(QStringLiteral("/sdcard")) == QStringLiteral("/sdcard"));
    CHECK(gs::app::phoneFolder(QStringLiteral("/sdcard/")) == QStringLiteral("/sdcard"));
    CHECK(gs::app::phoneFolder(QStringLiteral("/sdcard//DCIM/Camera/")) == QStringLiteral("/sdcard/DCIM/Camera"));
    CHECK_FALSE(gs::app::phoneFolder(QStringLiteral("/sdcard/../data")).has_value());
    CHECK_FALSE(gs::app::phoneFolder(QStringLiteral("/sdcard/./x")).has_value());
    CHECK_FALSE(gs::app::phoneFolder(QStringLiteral("/data")).has_value());
    CHECK_FALSE(gs::app::phoneFolder(QStringLiteral("/sdcardx")).has_value());

    const QVariantList crumbs = gs::app::folderCrumbs(QStringLiteral("/sdcard/DCIM/Camera"));
    REQUIRE(crumbs.size() == 3);
    CHECK(crumbs[0].toMap().value(QStringLiteral("name")).toString().isEmpty());
    CHECK(crumbs[0].toMap().value(QStringLiteral("path")).toString() == QStringLiteral("/sdcard"));
    CHECK(crumbs[2].toMap().value(QStringLiteral("name")).toString() == QStringLiteral("Camera"));
    CHECK(crumbs[2].toMap().value(QStringLiteral("path")).toString() == QStringLiteral("/sdcard/DCIM/Camera"));
    CHECK(gs::app::folderCrumbs(QStringLiteral("/sdcard")).size() == 1);

    CHECK(gs::app::remoteChild(QStringLiteral("/sdcard"), QStringLiteral("a b")) == QStringLiteral("/sdcard/a b"));
    CHECK(gs::app::remoteParent(QStringLiteral("/sdcard/DCIM")) == QStringLiteral("/sdcard"));
    CHECK(gs::app::remoteName(QStringLiteral("/sdcard/DCIM/x.jpg")) == QStringLiteral("x.jpg"));
}

TEST_CASE("phone files: names are checked before a folder is made or something is renamed")
{
    const QStringList taken{QStringLiteral("Photos"), QStringLiteral("photo.jpg")};
    CHECK(checkName(QString(), taken) == NameProblem::Empty);
    CHECK(checkName(QStringLiteral("   "), taken) == NameProblem::Empty);
    CHECK(checkName(QStringLiteral("a/b"), taken) == NameProblem::Slash);
    CHECK(checkName(QStringLiteral(".."), taken) == NameProblem::Dots);
    CHECK(checkName(QString(256, u'x'), taken) == NameProblem::TooLong);
    CHECK(checkName(QString(86, QChar(0x7167)), taken) == NameProblem::TooLong);
    CHECK(checkName(QString(85, QChar(0x7167)), taken) == NameProblem::None);
    CHECK(checkName(QStringLiteral("photos"), taken) == NameProblem::Taken);
    CHECK(checkName(QStringLiteral("Photo.jpg"), taken, QStringLiteral("photo.jpg")) == NameProblem::None);
    CHECK(checkName(QStringLiteral("新建 文件夹"), taken) == NameProblem::None);
}

TEST_CASE("file names: copies keep their extension and names unsafe on Windows are made safe")
{
    CHECK(gs::app::numberedName(QStringLiteral("photo.jpg"), 2, false) == QStringLiteral("photo (2).jpg"));
    CHECK(gs::app::numberedName(QStringLiteral("archive.tar.gz"), 3, false) == QStringLiteral("archive.tar (3).gz"));
    CHECK(gs::app::numberedName(QStringLiteral(".nomedia"), 2, false) == QStringLiteral(".nomedia (2)"));
    CHECK(gs::app::numberedName(QStringLiteral("v1.2"), 2, true) == QStringLiteral("v1.2 (2)"));
    CHECK(gs::app::numberedName(QStringLiteral("a%2b.txt"), 2, false) == QStringLiteral("a%2b (2).txt"));
    CHECK(gs::app::windowsName(QStringLiteral("a:b?.txt")) == QStringLiteral("a_b_.txt"));
    CHECK(gs::app::windowsName(QStringLiteral("con.txt")) == QStringLiteral("_con.txt"));
    CHECK(gs::app::windowsName(QStringLiteral("con .txt")) == QStringLiteral("_con .txt"));
    CHECK(gs::app::windowsName(QStringLiteral("CONIN$")) == QStringLiteral("_CONIN$"));
    CHECK(gs::app::windowsName(QStringLiteral("lpt0.log")) == QStringLiteral("_lpt0.log"));
    CHECK(gs::app::windowsName(QStringLiteral("COM\u00B9.txt")) == QStringLiteral("_COM\u00B9.txt"));
    CHECK(gs::app::windowsName(QStringLiteral("console.txt")) == QStringLiteral("console.txt"));
    CHECK(gs::app::windowsName(QStringLiteral("name. ")) == QStringLiteral("name"));
    CHECK(gs::app::windowsName(QStringLiteral("...")) == QStringLiteral("_"));
    CHECK(gs::app::windowsName(QStringLiteral("照片.jpg")) == QStringLiteral("照片.jpg"));
}

TEST_CASE("file sizes read in B, KB, MB and GB")
{
    CHECK(gs::app::fileSizeText(0) == QStringLiteral("0 B"));
    CHECK(gs::app::fileSizeText(1023) == QStringLiteral("1023 B"));
    CHECK(gs::app::fileSizeText(1536) == QStringLiteral("1.5 KB"));
    CHECK(gs::app::fileSizeText(5ULL * 1024 * 1024) == QStringLiteral("5.0 MB"));
    CHECK(gs::app::fileSizeText(3ULL * 1024 * 1024 * 1024) == QStringLiteral("3.0 GB"));
}

TEST_CASE("phone files: opening a phone lists /sdcard, and folders can be entered and left")
{
    const FilesApplication application;
    FakeStorage storage;
    storage.addFolder("/sdcard/DCIM");
    storage.addFile("/sdcard/DCIM/a.jpg", "aaa");
    storage.addFile("/sdcard/notes.txt", "hello");
    FakeAdbServer server([&storage](FakeConnection& c) { storage.serve(c); });
    FileTransfers transfers{AdbClient(server.port())};
    const QTemporaryDir temp;
    bool online = true;
    PhoneFiles files(AdbClient(server.port()), transfers, onlinePhone(online), pathOf(temp) / L"drag");

    files.open(QStringLiteral("emulator-5556"));
    CHECK(files.loading());
    REQUIRE(waitUntil([&] { return !files.loading(); }));
    CHECK(files.phoneName() == QStringLiteral("Pixel 8"));
    CHECK(files.folder() == QStringLiteral("/sdcard"));
    CHECK(files.problem().isEmpty());
    CHECK_FALSE(files.canGoUp());
    CHECK(shownNames(files.model()) == QStringList{QStringLiteral("DCIM"), QStringLiteral("notes.txt")});
    CHECK(files.itemCount() == 2);

    files.enter(rowOf(files.model(), QStringLiteral("DCIM")));
    CHECK(files.folder() == QStringLiteral("/sdcard/DCIM"));
    REQUIRE(waitUntil([&] { return !files.loading(); }));
    CHECK(shownNames(files.model()) == QStringList{QStringLiteral("a.jpg")});
    CHECK(files.canGoUp());
    CHECK(files.crumbs().size() == 2);

    files.enter(rowOf(files.model(), QStringLiteral("a.jpg")));
    CHECK(files.folder() == QStringLiteral("/sdcard/DCIM"));
    files.up();
    REQUIRE(waitUntil([&] { return !files.loading(); }));
    CHECK(files.folder() == QStringLiteral("/sdcard"));
    files.openFolder(QStringLiteral("/data"));
    CHECK(files.folder() == QStringLiteral("/sdcard"));

    online = false;
    files.refreshAvailability();
    CHECK_FALSE(files.online());
    CHECK_FALSE(files.problem().isEmpty());
    CHECK_FALSE(files.makeFolder(QStringLiteral("x")));
    online = true;
    files.refreshAvailability();
    REQUIRE(waitUntil([&] { return !files.loading(); }));
    CHECK(files.problem().isEmpty());

    files.close();
    CHECK(files.serial().isEmpty());
    CHECK(files.itemCount() == 0);
}

TEST_CASE("phone files: a new folder, a rename and a delete go through the phone's shell and the list follows")
{
    const FilesApplication application;
    FakeStorage storage;
    storage.addFolder("/sdcard/DCIM");
    storage.addFile("/sdcard/notes.txt", "hello");
    FakeAdbServer server([&storage](FakeConnection& c) { storage.serve(c); });
    FileTransfers transfers{AdbClient(server.port())};
    const QTemporaryDir temp;
    const bool online = true;
    PhoneFiles files(AdbClient(server.port()), transfers, onlinePhone(online), pathOf(temp) / L"drag");
    QStringList notices;
    QObject::connect(&files, &PhoneFiles::notice,
                     [&notices](const QString& text, const QString& tone) { notices.append(tone + u' ' + text); });
    files.open(QStringLiteral("emulator-5556"));
    REQUIRE(waitUntil([&] { return !files.loading(); }));
    const auto settled = [&] { return !files.busy() && !files.loading(); };

    CHECK_FALSE(files.nameProblem(QStringLiteral("dcim")).isEmpty());
    CHECK_FALSE(files.makeFolder(QStringLiteral("dcim")));
    REQUIRE(files.makeFolder(QStringLiteral("  新建 文件夹 ")));
    CHECK(files.busy());
    REQUIRE(waitUntil(settled));
    CHECK(storage.exists("/sdcard/新建 文件夹"));
    CHECK(storage.commands().back() ==
          AdbClient::makeFoldersCommand(std::vector<std::string>{"/sdcard/新建 文件夹"}));
    CHECK(rowOf(files.model(), QStringLiteral("新建 文件夹")) >= 0);
    REQUIRE_FALSE(notices.isEmpty());
    CHECK(notices.back().startsWith(QStringLiteral("ok ")));

    files.select(rowOf(files.model(), QStringLiteral("notes.txt")), 0);
    CHECK(files.selectedName() == QStringLiteral("notes.txt"));
    REQUIRE(files.rename(QStringLiteral("notes.txt"), QStringLiteral("it's notes.txt")));
    REQUIRE(waitUntil(settled));
    CHECK(storage.exists("/sdcard/it's notes.txt"));
    CHECK_FALSE(storage.exists("/sdcard/notes.txt"));
    CHECK(rowOf(files.model(), QStringLiteral("it's notes.txt")) >= 0);

    files.select(rowOf(files.model(), QStringLiteral("it's notes.txt")), 0);
    files.select(rowOf(files.model(), QStringLiteral("新建 文件夹")), Qt::ControlModifier);
    CHECK(files.selectedCount() == 2);
    REQUIRE(files.removeSelected());
    REQUIRE(waitUntil(settled));
    CHECK_FALSE(storage.exists("/sdcard/it's notes.txt"));
    CHECK_FALSE(storage.exists("/sdcard/新建 文件夹"));
    CHECK(shownNames(files.model()) == QStringList{QStringLiteral("DCIM")});
    CHECK(files.selectedCount() == 0);
}

TEST_CASE("file transfers: each transfer reports queued, running and done with its bytes, both ways")
{
    const FilesApplication application;
    FakeStorage storage;
    FakeAdbServer server([&storage](FakeConnection& c) { storage.serve(c); });
    FileTransfers transfers{AdbClient(server.port())};
    std::vector<QVariantMap> updates;
    QObject::connect(&transfers, &FileTransfers::updated, [&updates](const QVariantMap& job) { updates.push_back(job); });
    const QTemporaryDir temp;
    const QByteArray content = pattern(150000);
    const QString local = temp.filePath(QStringLiteral("report.pdf"));
    writeFile(local, content);

    const qint64 id = transfers.push(QStringLiteral("emulator-5556"), local, QStringLiteral("/sdcard/Download/"),
                                     QStringLiteral("files"));
    REQUIRE_FALSE(updates.empty());
    const QVariantMap queued = updates.front();
    CHECK(queued.value(QStringLiteral("id")).toLongLong() == id);
    CHECK(queued.value(QStringLiteral("state")).toString() == QStringLiteral("queued"));
    CHECK(queued.value(QStringLiteral("direction")).toString() == QStringLiteral("push"));
    CHECK(queued.value(QStringLiteral("serial")).toString() == QStringLiteral("emulator-5556"));
    CHECK(queued.value(QStringLiteral("name")).toString() == QStringLiteral("report.pdf"));
    for (const char* key : {"done", "total", "message"}) {
        CHECK_MESSAGE(queued.contains(QString::fromLatin1(key)), key);
    }
    REQUIRE(waitUntil([&] { return finished(transfers, id).has_value(); }));
    const QVariantMap done = updates.back();
    CHECK(done.value(QStringLiteral("state")).toString() == QStringLiteral("done"));
    CHECK(done.value(QStringLiteral("done")).toDouble() == 150000);
    CHECK(done.value(QStringLiteral("total")).toDouble() == 150000);
    CHECK(done.value(QStringLiteral("remote")).toString() == QStringLiteral("/sdcard/Download/report.pdf"));
    CHECK(std::ranges::any_of(updates, [](const QVariantMap& job) {
        return job.value(QStringLiteral("state")).toString() == QStringLiteral("running");
    }));
    const auto stored = storage.node("/sdcard/Download/report.pdf");
    REQUIRE(stored.has_value());
    CHECK(QByteArray::fromStdString(stored->content) == content);

    const qint64 back = transfers.pull(QStringLiteral("emulator-5556"), QStringLiteral("/sdcard/Download/report.pdf"),
                                       temp.filePath(QStringLiteral("back")));
    REQUIRE(waitUntil([&] { return finished(transfers, back).has_value(); }));
    const auto pulled = transfers.job(back);
    REQUIRE(pulled.has_value());
    CHECK(pulled->state == TransferState::Done);
    CHECK(pulled->direction == gs::app::TransferDirection::Pull);
    CHECK(pulled->local.endsWith(QStringLiteral("/back/report.pdf")));
    CHECK(readFile(pulled->local) == content);
    CHECK(transfers.jobs(QStringLiteral("emulator-5556")).front().id == back);
}

TEST_CASE("file transfers: a name already taken is kept and the copy gets a number")
{
    const FilesApplication application;
    FakeStorage storage;
    storage.addFile("/sdcard/Download/a.txt", "phone");
    FakeAdbServer server([&storage](FakeConnection& c) { storage.serve(c); });
    FileTransfers transfers{AdbClient(server.port())};
    const QTemporaryDir temp;
    writeFile(temp.filePath(QStringLiteral("a.txt")), "computer");

    const qint64 up = transfers.push(QStringLiteral("emulator-5556"), temp.filePath(QStringLiteral("a.txt")),
                                     QStringLiteral("/sdcard/Download"));
    REQUIRE(waitUntil([&] { return finished(transfers, up).has_value(); }));
    CHECK(transfers.job(up)->remote == QStringLiteral("/sdcard/Download/a (2).txt"));
    CHECK(storage.node("/sdcard/Download/a.txt")->content == "phone");
    CHECK(storage.node("/sdcard/Download/a (2).txt")->content == "computer");

    const qint64 down =
        transfers.pull(QStringLiteral("emulator-5556"), QStringLiteral("/sdcard/Download/a.txt"), temp.path());
    REQUIRE(waitUntil([&] { return finished(transfers, down).has_value(); }));
    CHECK(transfers.job(down)->local.endsWith(QStringLiteral("/a (2).txt")));
    CHECK(readFile(temp.filePath(QStringLiteral("a.txt"))) == "computer");
    CHECK(readFile(temp.filePath(QStringLiteral("a (2).txt"))) == "phone");
}

TEST_CASE("file transfers: folders are copied with everything in them, both ways")
{
    const FilesApplication application;
    FakeStorage storage;
    FakeAdbServer server([&storage](FakeConnection& c) { storage.serve(c); });
    FileTransfers transfers{AdbClient(server.port())};
    const QTemporaryDir temp;
    writeFile(temp.filePath(QStringLiteral("Trip/day1/a.jpg")), pattern(70000));
    writeFile(temp.filePath(QStringLiteral("Trip/b.txt")), "bbb");
    QDir().mkpath(temp.filePath(QStringLiteral("Trip/empty")));

    const qint64 up = transfers.push(QStringLiteral("emulator-5556"), temp.filePath(QStringLiteral("Trip")),
                                     QStringLiteral("/sdcard/Download"));
    REQUIRE(waitUntil([&] { return finished(transfers, up).has_value(); }));
    const auto pushed = transfers.job(up);
    CHECK(pushed->state == TransferState::Done);
    CHECK(pushed->total == 70003);
    CHECK(storage.node("/sdcard/Download/Trip/day1/a.jpg")->content.size() == 70000);
    CHECK(storage.node("/sdcard/Download/Trip/b.txt")->content == "bbb");
    CHECK(storage.node("/sdcard/Download/Trip/empty").value_or(FakeStorage::Node{}).directory);

    const qint64 down = transfers.pull(QStringLiteral("emulator-5556"), QStringLiteral("/sdcard/Download/Trip"),
                                       temp.filePath(QStringLiteral("copy")));
    REQUIRE(waitUntil([&] { return finished(transfers, down).has_value(); }));
    CHECK(transfers.job(down)->state == TransferState::Done);
    CHECK(readFile(temp.filePath(QStringLiteral("copy/Trip/day1/a.jpg"))) == pattern(70000));
    CHECK(readFile(temp.filePath(QStringLiteral("copy/Trip/b.txt"))) == "bbb");
    CHECK(QFileInfo(temp.filePath(QStringLiteral("copy/Trip/empty"))).isDir());
}

TEST_CASE("file transfers: a waiting transfer is cancelled at once and a running one stops")
{
    const FilesApplication application;
    FakeStorage storage;
    storage.addFile("/sdcard/big.bin", pattern(400000).toStdString());
    storage.addFile("/sdcard/next.bin", "next");
    storage.setStall(true);
    FakeAdbServer server([&storage](FakeConnection& c) { storage.serve(c); });
    FileTransfers transfers{AdbClient(server.port())};
    const QTemporaryDir temp;

    const qint64 running = transfers.pull(QStringLiteral("emulator-5556"), QStringLiteral("/sdcard/big.bin"), temp.path());
    const qint64 waiting = transfers.pull(QStringLiteral("emulator-5556"), QStringLiteral("/sdcard/next.bin"), temp.path());
    REQUIRE(waitUntil([&] { return transfers.job(running)->state == TransferState::Running; }));
    CHECK(transfers.job(waiting)->state == TransferState::Queued);

    CHECK(transfers.cancel(waiting));
    CHECK(transfers.job(waiting)->state == TransferState::Cancelled);
    CHECK(transfers.cancel(running));
    REQUIRE(waitUntil([&] { return finished(transfers, running).has_value(); }));
    CHECK(transfers.job(running)->state == TransferState::Cancelled);
    CHECK(transfers.job(running)->message.isEmpty());
    CHECK_FALSE(QFileInfo::exists(temp.filePath(QStringLiteral("big.bin"))));
    CHECK_FALSE(QFileInfo::exists(temp.filePath(QStringLiteral("big.bin.gs-part"))));
    CHECK_FALSE(QFileInfo::exists(temp.filePath(QStringLiteral("next.bin"))));
    CHECK_FALSE(transfers.cancel(running));
    CHECK_FALSE(transfers.cancel(12345));
}

TEST_CASE("file transfers: a missing file fails with a reason, and a request without a phone fails at once")
{
    const FilesApplication application;
    FakeStorage storage;
    FakeAdbServer server([&storage](FakeConnection& c) { storage.serve(c); });
    FileTransfers transfers{AdbClient(server.port())};
    const QTemporaryDir temp;

    const qint64 missing =
        transfers.pull(QStringLiteral("emulator-5556"), QStringLiteral("/sdcard/none.bin"), temp.path());
    REQUIRE(waitUntil([&] { return finished(transfers, missing).has_value(); }));
    CHECK(transfers.job(missing)->state == TransferState::Failed);
    CHECK_FALSE(transfers.job(missing)->message.isEmpty());

    const qint64 nowhere = transfers.push(QString(), temp.path(), QStringLiteral("/sdcard/Download"));
    CHECK(transfers.job(nowhere)->state == TransferState::Failed);
    CHECK_FALSE(transfers.job(nowhere)->message.isEmpty());

    transfers.clearFinished(QStringLiteral("emulator-5556"));
    CHECK(transfers.jobs(QStringLiteral("emulator-5556")).empty());
}

TEST_CASE("phone files: dragging out downloads to a temporary folder first, up to 200 MB of files and a folder too")
{
    const FilesApplication application;
    FakeStorage storage;
    storage.addFolder("/sdcard/DCIM");
    storage.addFile("/sdcard/DCIM/pic.jpg", "pic");
    storage.addFile("/sdcard/one.txt", "first");
    storage.addFile("/sdcard/two.txt", "second");
    storage.addFile("/sdcard/movie.mkv", "m");
    storage.setReportedSize("/sdcard/movie.mkv", 300ULL * 1024 * 1024);
    FakeAdbServer server([&storage](FakeConnection& c) { storage.serve(c); });
    FileTransfers transfers{AdbClient(server.port())};
    const QTemporaryDir temp;
    const bool online = true;
    PhoneFiles files(AdbClient(server.port()), transfers, onlinePhone(online), pathOf(temp) / L"drag");
    files.open(QStringLiteral("emulator-5556"));
    REQUIRE(waitUntil([&] { return !files.loading(); }));

    CHECK_FALSE(files.prepareDrag().isEmpty());
    files.select(rowOf(files.model(), QStringLiteral("movie.mkv")), 0);
    CHECK_FALSE(files.prepareDrag().isEmpty());

    files.select(rowOf(files.model(), QStringLiteral("one.txt")), 0);
    files.select(rowOf(files.model(), QStringLiteral("two.txt")), Qt::ControlModifier);
    // Nothing is ready yet, and a drag asks this before it starts: no copies of this selection, no
    // drag out.
    CHECK_FALSE(files.dragMatchesSelection());
    REQUIRE(files.prepareDrag().isEmpty());
    CHECK(files.dragPhase() == PhoneFiles::kDragPreparing);
    CHECK(files.dragCount() == 2);
    CHECK(files.dragMatchesSelection());
    REQUIRE(waitUntil([&] { return files.dragPhase() == PhoneFiles::kDragReady; }));
    CHECK(files.dragMatchesSelection());
    const QStringList urls = files.dragUrls();
    REQUIRE(urls.size() == 2);
    const QString first = QUrl(urls[0]).toLocalFile();
    CHECK(first.endsWith(QStringLiteral("/one.txt")));
    CHECK(QDir::cleanPath(first).startsWith(QDir::cleanPath(temp.filePath(QStringLiteral("drag")))));
    CHECK(readFile(first) == "first");
    CHECK(readFile(QUrl(urls[1]).toLocalFile()) == "second");
    CHECK(files.transferCount() == 2);

    // The selection moving on leaves the copies where they are: a drag of the new selection must not
    // take the old files with it.
    files.select(rowOf(files.model(), QStringLiteral("one.txt")), 0);
    CHECK_FALSE(files.dragMatchesSelection());
    files.select(rowOf(files.model(), QStringLiteral("two.txt")), Qt::ControlModifier);

    files.finishDrag();
    CHECK(files.dragPhase() == PhoneFiles::kDragIdle);
    CHECK(files.dragUrls().isEmpty());

    // A folder drags out too now, together with whatever it holds.
    files.select(rowOf(files.model(), QStringLiteral("DCIM")), 0);
    REQUIRE(files.prepareDrag().isEmpty());
    CHECK(files.dragPhase() == PhoneFiles::kDragPreparing);
    files.cancelDrag();
    CHECK(files.dragPhase() == PhoneFiles::kDragIdle);
}

TEST_CASE("phone files: pasting from an empty system clipboard queues nothing")
{
    const FilesApplication application;
    FakeStorage storage;
    storage.addFolder("/sdcard/DCIM");
    FakeAdbServer server([&storage](FakeConnection& c) { storage.serve(c); });
    FileTransfers transfers{AdbClient(server.port())};
    const QTemporaryDir temp;
    PhoneFiles files(AdbClient(server.port()), transfers, onlinePhone(true), pathOf(temp) / L"drag");
    files.open(QStringLiteral("emulator-5556"));
    REQUIRE(waitUntil([&] { return !files.loading(); }));

    // The app tests run under QCoreApplication, which has no system clipboard: nothing to paste,
    // and no crash for the missing clipboard either.
    CHECK(files.pasteFromSystemClipboard() == 0);
}

TEST_CASE("drops on the mirror: APKs are installed and the other local files and folders are pushed")
{
    const QTemporaryDir temp;
    writeFile(temp.filePath(QStringLiteral("game.apk")), "apk");
    writeFile(temp.filePath(QStringLiteral("SHOUT.APK")), "apk");
    writeFile(temp.filePath(QStringLiteral("notes.txt")), "txt");
    QDir().mkpath(temp.filePath(QStringLiteral("pack.apk")));
    QDir().mkpath(temp.filePath(QStringLiteral("Photos")));
    const gs::app::DropPlan plan = gs::app::planDrop(
        {QUrl::fromLocalFile(temp.filePath(QStringLiteral("game.apk"))),
         QUrl::fromLocalFile(temp.filePath(QStringLiteral("notes.txt"))),
         QUrl::fromLocalFile(temp.filePath(QStringLiteral("SHOUT.APK"))),
         QUrl::fromLocalFile(temp.filePath(QStringLiteral("pack.apk"))),
         QUrl::fromLocalFile(temp.filePath(QStringLiteral("Photos"))), QUrl(QStringLiteral("https://example.com/x.apk")),
         QUrl::fromLocalFile(temp.filePath(QStringLiteral("gone.apk")))});
    CHECK(plan.apks == QStringList{temp.filePath(QStringLiteral("game.apk")), temp.filePath(QStringLiteral("SHOUT.APK"))});
    CHECK(plan.files == QStringList{temp.filePath(QStringLiteral("notes.txt")), temp.filePath(QStringLiteral("pack.apk")),
                                    temp.filePath(QStringLiteral("Photos"))});
    CHECK(plan.skipped == 2);
}

TEST_CASE("drops on the mirror: one progress card while pushing, one result, and install progress by name")
{
    DropFeedback feedback;
    const DropNotice start = feedback.startPush({1, 2}, {QStringLiteral("a.txt"), QStringLiteral("b.txt")});
    CHECK(start.source == QStringLiteral("gs-files-push"));
    CHECK_FALSE(start.title.isEmpty());
    CHECK(start.progress == doctest::Approx(0));
    CHECK_FALSE(feedback.idle());

    const auto halfway = feedback.pushUpdated(pushJob(1, QStringLiteral("running"), 50, 100));
    REQUIRE(halfway.has_value());
    CHECK(halfway->progress == doctest::Approx(0.5));
    CHECK_FALSE(halfway->clear);
    CHECK_FALSE(feedback.pushUpdated(pushJob(7, QStringLiteral("done"), 1, 1)).has_value());
    const auto first = feedback.pushUpdated(pushJob(1, QStringLiteral("done"), 100, 100));
    REQUIRE(first.has_value());
    CHECK(first->toast.isEmpty());
    const auto last = feedback.pushUpdated(pushJob(2, QStringLiteral("done"), 10, 10));
    REQUIRE(last.has_value());
    CHECK(last->clear);
    CHECK(last->toast.contains(QStringLiteral("2")));
    CHECK(last->icon == QStringLiteral("check"));
    CHECK(feedback.idle());

    (void)feedback.startPush({3}, {QStringLiteral("c.txt")});
    const auto failed = feedback.pushUpdated(pushJob(3, QStringLiteral("failed"), 0, 5, QStringLiteral("no space")));
    REQUIRE(failed.has_value());
    CHECK(failed->toast.contains(QStringLiteral("c.txt")));
    CHECK(failed->toast.contains(QStringLiteral("no space")));
    CHECK(failed->icon == QStringLiteral("triangle-alert"));

    const DropNotice installing = feedback.startInstall(QStringLiteral("game.apk"));
    CHECK(installing.source == QStringLiteral("gs-files-install-game.apk"));
    CHECK(installing.title.contains(QStringLiteral("game.apk")));
    const auto copying = feedback.installUpdated(installJob(9, QStringLiteral("game.apk"), QStringLiteral("copying"), 25, 100));
    REQUIRE(copying.has_value());
    CHECK(copying->progress == doctest::Approx(0.25));
    CHECK_FALSE(feedback.installUpdated(installJob(10, QStringLiteral("other.apk"), QStringLiteral("done"))).has_value());
    const auto installed = feedback.installUpdated(installJob(9, QStringLiteral("game.apk"), QStringLiteral("done")));
    REQUIRE(installed.has_value());
    CHECK(installed->clear);
    CHECK(installed->toast.contains(QStringLiteral("game.apk")));
    CHECK(feedback.idle());
}

TEST_CASE("paste targets keep the name of each source and land inside the open folder")
{
    const QStringList sources{QStringLiteral("/sdcard/DCIM/a.jpg"), QStringLiteral("/sdcard/照片 2026/b c.png")};
    CHECK(gs::app::pasteTargets(sources, QStringLiteral("/sdcard/backup")) ==
          QStringList{QStringLiteral("/sdcard/backup/a.jpg"), QStringLiteral("/sdcard/backup/b c.png")});
    CHECK(gs::app::pasteTargets(sources, QStringLiteral("/sdcard/backup/")) ==
          QStringList{QStringLiteral("/sdcard/backup/a.jpg"), QStringLiteral("/sdcard/backup/b c.png")});
    CHECK(gs::app::pasteTargets({QStringLiteral("/sdcard/a.jpg")}, QStringLiteral("/")) == QStringList{QStringLiteral("/a.jpg")});
    CHECK(gs::app::pasteTargets({}, QStringLiteral("/sdcard")).isEmpty());
}

TEST_CASE("the file menu copies and cuts one folder to another, and a copy stays on the clipboard")
{
    const FilesApplication application;
    FakeStorage storage;
    storage.addFile("/sdcard/DCIM/a.jpg", "first");
    storage.addFile("/sdcard/DCIM/b.jpg", "second");
    storage.addFolder("/sdcard/backup");
    storage.addFolder("/sdcard/pics");
    FakeAdbServer server([&storage](FakeConnection& c) { storage.serve(c); });
    FileTransfers transfers{AdbClient(server.port())};
    const QTemporaryDir temp;
    const bool online = true;
    PhoneFiles files(AdbClient(server.port()), transfers, onlinePhone(online), pathOf(temp) / L"drag");
    QStringList notices;
    QObject::connect(&files, &PhoneFiles::notice,
                     [&notices](const QString& text, const QString& tone) { notices.append(tone + u' ' + text); });
    files.open(QStringLiteral("emulator-5556"));
    REQUIRE(waitUntil([&] { return !files.loading(); }));
    const auto settled = [&] { return !files.busy() && !files.loading(); };

    files.enter(rowOf(files.model(), QStringLiteral("DCIM")));
    REQUIRE(waitUntil([&] { return files.folder() == QStringLiteral("/sdcard/DCIM") && !files.loading(); }));

    files.select(rowOf(files.model(), QStringLiteral("a.jpg")), 0);
    CHECK(files.selectedFolder().isEmpty());
    files.copySelection(false);
    CHECK(files.clipboardCount() == 1);
    CHECK_FALSE(files.clipboardIsCut());
    CHECK_FALSE(files.clipboardText().isEmpty());

    // Pasting where the file already is would only ask the phone to overwrite itself.
    CHECK_FALSE(files.paste());
    CHECK(notices.back().startsWith(QStringLiteral("warn ")));
    CHECK_FALSE(files.busy());

    files.openFolder(QStringLiteral("/sdcard/backup"));
    REQUIRE(waitUntil([&] { return files.folder() == QStringLiteral("/sdcard/backup") && !files.loading(); }));
    REQUIRE(files.paste());
    REQUIRE(waitUntil(settled));
    CHECK(notices.back().startsWith(QStringLiteral("ok ")));
    CHECK(storage.exists("/sdcard/backup/a.jpg"));
    CHECK(storage.exists("/sdcard/DCIM/a.jpg"));
    CHECK(files.clipboardCount() == 1);

    files.openFolder(QStringLiteral("/sdcard/DCIM"));
    REQUIRE(waitUntil([&] { return files.folder() == QStringLiteral("/sdcard/DCIM") && !files.loading(); }));
    files.select(rowOf(files.model(), QStringLiteral("b.jpg")), 0);
    files.copySelection(true);
    CHECK(files.clipboardIsCut());

    files.openFolder(QStringLiteral("/sdcard/backup"));
    REQUIRE(waitUntil([&] { return files.folder() == QStringLiteral("/sdcard/backup") && !files.loading(); }));
    REQUIRE(files.paste());
    REQUIRE(waitUntil(settled));
    CHECK(storage.exists("/sdcard/backup/b.jpg"));
    CHECK_FALSE(storage.exists("/sdcard/DCIM/b.jpg"));
    // A move empties the clipboard once it has landed, so the next paste cannot move nothing.
    CHECK(files.clipboardCount() == 0);
    CHECK(files.clipboardText().isEmpty());

    // The row menu pastes into the folder that was clicked while the pane stays where it is: that is
    // the whole point of the entry, since right-clicking copies nothing but a row and a folder.
    files.openFolder(QStringLiteral("/sdcard/DCIM"));
    REQUIRE(waitUntil([&] { return files.folder() == QStringLiteral("/sdcard/DCIM") && !files.loading(); }));
    files.select(rowOf(files.model(), QStringLiteral("a.jpg")), 0);
    files.copySelection(false);
    REQUIRE(files.pasteInto(QStringLiteral("/sdcard/pics")));
    REQUIRE(waitUntil(settled));
    CHECK(storage.exists("/sdcard/pics/a.jpg"));
    CHECK(files.folder() == QStringLiteral("/sdcard/DCIM"));
    CHECK(notices.back().startsWith(QStringLiteral("ok ")));
    CHECK(files.clipboardCount() == 1);

    files.forgetClipboard();
    CHECK(files.clipboardCount() == 0);
    CHECK_FALSE(files.pasteInto(QStringLiteral("/sdcard/pics")));
    CHECK_FALSE(files.pasteInto(QString()));
}

TEST_CASE("a pane hands its selection to the other pane without going through this computer")
{
    const FilesApplication application;
    FakeStorage storage;
    storage.addFile("/sdcard/DCIM/a.jpg", "first");
    storage.addFolder("/sdcard/DCIM/holiday");
    storage.addFile("/sdcard/DCIM/holiday/day1.jpg", "day");
    storage.addFolder("/sdcard/backup");
    FakeAdbServer server([&storage](FakeConnection& c) { storage.serve(c); });
    FileTransfers transfers{AdbClient(server.port())};
    const bool online = true;
    const QTemporaryDir temp;
    PhoneFiles here(AdbClient(server.port()), transfers, onlinePhone(online), pathOf(temp) / L"drag-one");
    PhoneFiles there(AdbClient(server.port()), transfers, onlinePhone(online), pathOf(temp) / L"drag-two");
    QStringList notices;
    const auto listen = [&notices](PhoneFiles& files) {
        QObject::connect(&files, &PhoneFiles::notice,
                         [&notices](const QString& text, const QString& tone) {
                             notices.append(tone + u' ' + text);
                         });
    };
    listen(here);
    // The carry is carried out by the pane that receives, so its notices are the ones to read.
    listen(there);
    const auto settled = [&] { return !here.busy() && !here.loading() && !there.busy() && !there.loading(); };

    here.open(QStringLiteral("emulator-5556"));
    there.open(QStringLiteral("emulator-5556"));
    REQUIRE(waitUntil([&] { return !here.loading() && !there.loading(); }));

    there.openFolder(QStringLiteral("/sdcard/backup"));
    REQUIRE(waitUntil([&] { return there.folder() == QStringLiteral("/sdcard/backup") && !there.loading(); }));

    // Nothing selected yet: there is nothing to carry.
    CHECK(here.selectedPaths().isEmpty());
    CHECK_FALSE(there.receive(here.selectedPaths(), false));

    here.enter(rowOf(here.model(), QStringLiteral("DCIM")));
    REQUIRE(waitUntil([&] { return here.folder() == QStringLiteral("/sdcard/DCIM") && !here.loading(); }));
    here.select(rowOf(here.model(), QStringLiteral("holiday")), 0);
    here.select(rowOf(here.model(), QStringLiteral("a.jpg")), Qt::ControlModifier);
    // The paths are absolute and follow the listing, which puts the folder first.
    CHECK(here.selectedPaths() ==
          QStringList{QStringLiteral("/sdcard/DCIM/holiday"), QStringLiteral("/sdcard/DCIM/a.jpg")});

    REQUIRE(there.receive(here.selectedPaths(), false));
    REQUIRE(waitUntil(settled));
    CHECK(notices.back().startsWith(QStringLiteral("ok ")));
    CHECK(storage.exists("/sdcard/backup/a.jpg"));
    CHECK(storage.exists("/sdcard/backup/holiday/day1.jpg"));
    // A copy leaves the side it came from alone.
    CHECK(storage.exists("/sdcard/DCIM/a.jpg"));
    CHECK(storage.exists("/sdcard/DCIM/holiday/day1.jpg"));

    // The target is the folder this pane is on, so a path already there is refused instead of being
    // asked to overwrite itself.
    CHECK_FALSE(here.receive(QStringList{QStringLiteral("/sdcard/DCIM/a.jpg")}, false));
    CHECK(notices.back().startsWith(QStringLiteral("warn ")));

    // A folder carried into itself would move a tree while it is being read.
    here.enter(rowOf(here.model(), QStringLiteral("holiday")));
    REQUIRE(waitUntil([&] { return here.folder() == QStringLiteral("/sdcard/DCIM/holiday") && !here.loading(); }));
    CHECK_FALSE(here.receive(QStringList{QStringLiteral("/sdcard/DCIM")}, true));
    CHECK(notices.back().startsWith(QStringLiteral("warn ")));
    CHECK(storage.exists("/sdcard/DCIM/holiday/day1.jpg"));

    CHECK_FALSE(here.receive({}, true));
}

TEST_CASE("a move between panes reads the side it left")
{
    const FilesApplication application;
    FakeStorage storage;
    storage.addFile("/sdcard/DCIM/b.jpg", "second");
    storage.addFolder("/sdcard/backup");
    FakeAdbServer server([&storage](FakeConnection& c) { storage.serve(c); });
    FileTransfers transfers{AdbClient(server.port())};
    const bool online = true;
    const QTemporaryDir temp;
    PhoneFiles here(AdbClient(server.port()), transfers, onlinePhone(online), pathOf(temp) / L"drag-one");
    PhoneFiles there(AdbClient(server.port()), transfers, onlinePhone(online), pathOf(temp) / L"drag-two");
    bool asked = false;
    bool moved = false;
    const auto settled = [&] { return !here.busy() && !here.loading() && !there.busy() && !there.loading(); };

    here.open(QStringLiteral("emulator-5556"));
    there.open(QStringLiteral("emulator-5556"));
    REQUIRE(waitUntil([&] { return !here.loading() && !there.loading(); }));
    there.openFolder(QStringLiteral("/sdcard/backup"));
    REQUIRE(waitUntil([&] { return there.folder() == QStringLiteral("/sdcard/backup") && !there.loading(); }));
    here.enter(rowOf(here.model(), QStringLiteral("DCIM")));
    REQUIRE(waitUntil([&] { return here.folder() == QStringLiteral("/sdcard/DCIM") && !here.loading(); }));
    here.select(rowOf(here.model(), QStringLiteral("b.jpg")), 0);

    // The split view reads the source again once a move lands; a copy leaves it alone, so the
    // callback is how it knows which of the two happened.
    REQUIRE(there.receive(here.selectedPaths(), true, [&](bool ok) {
        asked = true;
        moved = ok;
    }));
    REQUIRE(waitUntil([&] { return asked && settled(); }));
    CHECK(moved);
    CHECK(storage.exists("/sdcard/backup/b.jpg"));
    CHECK_FALSE(storage.exists("/sdcard/DCIM/b.jpg"));
}

TEST_CASE("a drag dropped on another pane is copied by the phone, not uploaded again")
{
    const FilesApplication application;
    FakeStorage storage;
    storage.addFile("/sdcard/DCIM/a.jpg", "first");
    storage.addFolder("/sdcard/backup");
    FakeAdbServer server([&storage](FakeConnection& c) { storage.serve(c); });
    FileTransfers transfers{AdbClient(server.port())};
    const bool online = true;
    const QTemporaryDir temp;
    PhoneFiles here(AdbClient(server.port()), transfers, onlinePhone(online), pathOf(temp) / L"drag-one");
    PhoneFiles there(AdbClient(server.port()), transfers, onlinePhone(online), pathOf(temp) / L"drag-two");
    FileBookmarks memory(pathOf(temp) / L"files.json");
    FilePanes panes(memory);
    panes.setPanes(&here, &there);
    panes.setSplit(true);
    QStringList notices;
    QObject::connect(&here, &PhoneFiles::notice,
                     [&notices](const QString& text, const QString& tone) { notices.append(tone + u' ' + text); });
    QObject::connect(&there, &PhoneFiles::notice,
                     [&notices](const QString& text, const QString& tone) { notices.append(tone + u' ' + text); });
    const auto settled = [&] { return !here.busy() && !here.loading() && !there.busy() && !there.loading(); };

    here.open(QStringLiteral("emulator-5556"));
    there.open(QStringLiteral("emulator-5556"));
    REQUIRE(waitUntil([&] { return !here.loading() && !there.loading(); }));
    there.openFolder(QStringLiteral("/sdcard/backup"));
    REQUIRE(waitUntil([&] { return there.folder() == QStringLiteral("/sdcard/backup") && !there.loading(); }));
    here.enter(rowOf(here.model(), QStringLiteral("DCIM")));
    REQUIRE(waitUntil([&] { return here.folder() == QStringLiteral("/sdcard/DCIM") && !here.loading(); }));

    here.select(rowOf(here.model(), QStringLiteral("a.jpg")), 0);
    // Nothing is being dragged yet, so there is nothing to carry.
    panes.beginCarry(0);
    CHECK_FALSE(panes.canDropCarry(1));
    CHECK_FALSE(panes.dropCarry(1));
    panes.endCarry();

    REQUIRE(here.prepareDrag().isEmpty());
    REQUIRE(waitUntil([&] { return here.dragPhase() == 2; }));
    // The copies made for dragging out are beside the point for a drop inside this window; the
    // paths on the phone are what the other pane needs.
    REQUIRE(here.dragUrls().size() == 1);
    CHECK(here.dragPaths() == QStringList{QStringLiteral("/sdcard/DCIM/a.jpg")});
    const QString copy = QUrl(here.dragUrls().constFirst()).toLocalFile();
    REQUIRE(QFileInfo::exists(copy));

    panes.beginCarry(0);
    CHECK(panes.canDropCarry(1));
    // The pane the drag started on, and a pane that is not on screen, are not drop targets.
    CHECK_FALSE(panes.canDropCarry(0));
    CHECK_FALSE(panes.canDropCarry(2));
    REQUIRE(panes.dropCarry(1));
    REQUIRE(waitUntil(settled));
    CHECK(storage.exists("/sdcard/backup/a.jpg"));
    // A drop copies: what it came from is still there.
    CHECK(storage.exists("/sdcard/DCIM/a.jpg"));
    CHECK(notices.back().startsWith(QStringLiteral("ok ")));
    // The copies made for dragging out go away as soon as the drop turns out to be inside.
    CHECK_FALSE(QFileInfo::exists(copy));
    CHECK(here.dragPhase() == 0);
    CHECK(here.dragUrls().isEmpty());
    CHECK_FALSE(panes.canDropCarry(1));

    // A closed split has no second pane to drop on.
    panes.beginCarry(0);
    panes.setSplit(false);
    CHECK_FALSE(panes.canDropCarry(1));
    panes.setSplit(true);
    panes.endCarry();

    CHECK(waitUntil(settled));
}

TEST_CASE("a drag dropped on a folder row lands in that folder, and asks for a move there")
{
    const FilesApplication application;
    FakeStorage storage;
    storage.addFile("/sdcard/DCIM/a.jpg", "first");
    storage.addFolder("/sdcard/DCIM/holiday");
    storage.addFile("/sdcard/DCIM/holiday/day1.jpg", "day");
    storage.addFolder("/sdcard/backup");
    FakeAdbServer server([&storage](FakeConnection& c) { storage.serve(c); });
    FileTransfers transfers{AdbClient(server.port())};
    const bool online = true;
    const QTemporaryDir temp;
    PhoneFiles here(AdbClient(server.port()), transfers, onlinePhone(online), pathOf(temp) / L"row-one");
    PhoneFiles there(AdbClient(server.port()), transfers, onlinePhone(online), pathOf(temp) / L"row-two");
    FileBookmarks memory(pathOf(temp) / L"row.json");
    FilePanes panes(memory);
    panes.setPanes(&here, &there);
    panes.setSplit(true);
    const auto settled = [&] { return !here.busy() && !here.loading() && !there.busy() && !there.loading(); };

    here.open(QStringLiteral("emulator-5556"));
    there.open(QStringLiteral("emulator-5556"));
    REQUIRE(waitUntil([&] { return !here.loading() && !there.loading(); }));
    here.enter(rowOf(here.model(), QStringLiteral("DCIM")));
    REQUIRE(waitUntil([&] { return here.folder() == QStringLiteral("/sdcard/DCIM") && !here.loading(); }));
    here.select(rowOf(here.model(), QStringLiteral("a.jpg")), 0);
    REQUIRE(here.prepareDrag().isEmpty());
    REQUIRE(waitUntil([&] { return here.dragPhase() == 2; }));
    const QString copy = QUrl(here.dragUrls().constFirst()).toLocalFile();
    REQUIRE(QFileInfo::exists(copy));

    panes.beginCarry(0);
    CHECK(panes.dragPane() == 0);
    // The row the pane already shows is not a destination: the file is there already.
    CHECK_FALSE(panes.canDropCarryIn(0, QStringLiteral("/sdcard/DCIM")));
    CHECK_FALSE(panes.canDropCarryIn(0, QString()));
    // A folder row inside the same pane is, and the drop into it is a move.
    CHECK(panes.canDropCarryIn(0, QStringLiteral("/sdcard/DCIM/holiday")));
    REQUIRE(panes.dropCarryIn(0, true, QStringLiteral("/sdcard/DCIM/holiday")));
    REQUIRE(waitUntil(settled));
    CHECK(storage.exists("/sdcard/DCIM/holiday/a.jpg"));
    CHECK_FALSE(storage.exists("/sdcard/DCIM/a.jpg"));
    // The copies made for dragging out are gone, and so is the drag.
    CHECK_FALSE(QFileInfo::exists(copy));
    CHECK(panes.dragPane() == -1);
    CHECK(here.dragPhase() == 0);
}

TEST_CASE("carryInto names its own folder and keeps the guards the clipboard path uses")
{
    const FilesApplication application;
    FakeStorage storage;
    storage.addFile("/sdcard/DCIM/a.jpg", "first");
    storage.addFolder("/sdcard/DCIM/holiday");
    storage.addFile("/sdcard/DCIM/holiday/day1.jpg", "day");
    storage.addFolder("/sdcard/backup");
    FakeAdbServer server([&storage](FakeConnection& c) { storage.serve(c); });
    FileTransfers transfers{AdbClient(server.port())};
    const bool online = true;
    const QTemporaryDir temp;
    PhoneFiles files(AdbClient(server.port()), transfers, onlinePhone(online), pathOf(temp) / L"carryinto");
    QStringList notices;
    QObject::connect(&files, &PhoneFiles::notice,
                     [&notices](const QString& text, const QString& tone) { notices.append(tone + u' ' + text); });
    const auto settled = [&] { return !files.busy() && !files.loading(); };

    files.open(QStringLiteral("emulator-5556"));
    REQUIRE(waitUntil([&] { return !files.loading(); }));
    files.enter(rowOf(files.model(), QStringLiteral("DCIM")));
    REQUIRE(waitUntil([&] { return files.folder() == QStringLiteral("/sdcard/DCIM") && !files.loading(); }));

    // A copy to a folder the pane is not showing, which is what a drop on a row asks for.
    REQUIRE(files.carryInto(QStringList{QStringLiteral("/sdcard/DCIM/a.jpg")},
                            QStringLiteral("/sdcard/backup"), false));
    REQUIRE(waitUntil(settled));
    CHECK(storage.exists("/sdcard/backup/a.jpg"));
    CHECK(storage.exists("/sdcard/DCIM/a.jpg"));

    // The same two refusals the clipboard path has, because it is the same guard.
    CHECK_FALSE(files.carryInto(QStringList{QStringLiteral("/sdcard/backup/a.jpg")},
                                QStringLiteral("/sdcard/backup"), false));
    CHECK(notices.back().startsWith(QStringLiteral("warn ")));
    CHECK_FALSE(files.carryInto(QStringList{QStringLiteral("/sdcard/DCIM/holiday")},
                                QStringLiteral("/sdcard/DCIM/holiday/day1"), true));
    CHECK(notices.back().startsWith(QStringLiteral("warn ")));

    // And a move, which leaves the folder it came from.
    REQUIRE(files.carryInto(QStringList{QStringLiteral("/sdcard/DCIM/a.jpg")},
                            QStringLiteral("/sdcard/DCIM/holiday"), true));
    REQUIRE(waitUntil(settled));
    CHECK(storage.exists("/sdcard/DCIM/holiday/a.jpg"));
    CHECK_FALSE(storage.exists("/sdcard/DCIM/a.jpg"));
}

TEST_CASE("a row drag carries the paths it names, and needs no copies to drop inside the window")
{
    const FilesApplication application;
    FakeStorage storage;
    storage.addFile("/sdcard/DCIM/a.jpg", "first");
    storage.addFolder("/sdcard/DCIM/holiday");
    storage.addFolder("/sdcard/backup");
    FakeAdbServer server([&storage](FakeConnection& c) { storage.serve(c); });
    FileTransfers transfers{AdbClient(server.port())};
    const bool online = true;
    const QTemporaryDir temp;
    PhoneFiles here(AdbClient(server.port()), transfers, onlinePhone(online), pathOf(temp) / L"rows-one");
    PhoneFiles there(AdbClient(server.port()), transfers, onlinePhone(online), pathOf(temp) / L"rows-two");
    FileBookmarks memory(pathOf(temp) / L"rows.json");
    FilePanes panes(memory);
    panes.setPanes(&here, &there);
    panes.setSplit(true);
    const auto settled = [&] { return !here.busy() && !here.loading() && !there.busy() && !there.loading(); };

    here.open(QStringLiteral("emulator-5556"));
    there.open(QStringLiteral("emulator-5556"));
    REQUIRE(waitUntil([&] { return !here.loading() && !there.loading(); }));
    here.enter(rowOf(here.model(), QStringLiteral("DCIM")));
    REQUIRE(waitUntil([&] { return here.folder() == QStringLiteral("/sdcard/DCIM") && !here.loading(); }));
    there.openFolder(QStringLiteral("/sdcard/backup"));
    REQUIRE(waitUntil([&] { return there.folder() == QStringLiteral("/sdcard/backup") && !there.loading(); }));

    // A row of the list says where it is, which is what a drop on it names.
    const int folderRow = rowOf(here.model(), QStringLiteral("holiday"));
    const int fileRow = rowOf(here.model(), QStringLiteral("a.jpg"));
    CHECK(here.rowIsFolder(folderRow));
    CHECK(here.rowPath(folderRow) == QStringLiteral("/sdcard/DCIM/holiday"));
    CHECK_FALSE(here.rowIsFolder(fileRow));
    CHECK(here.rowPath(fileRow) == QStringLiteral("/sdcard/DCIM/a.jpg"));
    // A row that is not there names nothing, so a drop cannot read a destination out of it.
    CHECK(here.rowPath(-1).isEmpty());
    CHECK(here.rowPath(here.model().rowCount()).isEmpty());
    CHECK_FALSE(here.rowIsFolder(-1));

    here.select(fileRow, 0);
    // Nothing is being dragged out, so nothing was prepared: a row drag carries the paths themselves.
    CHECK(here.dragPhase() == 0);
    panes.beginCarryPaths(0, here.selectedPaths());
    CHECK(panes.dragPane() == 0);
    CHECK(here.dragPhase() == 0);
    CHECK(panes.canDropCarry(1));
    // The folder the rows sit in is not a destination for them; a folder row inside the pane is.
    CHECK_FALSE(panes.canDropCarryIn(0, QStringLiteral("/sdcard/DCIM")));
    CHECK(panes.canDropCarryIn(0, QStringLiteral("/sdcard/DCIM/holiday")));

    REQUIRE(panes.dropCarry(1));
    REQUIRE(waitUntil(settled));
    CHECK(storage.exists("/sdcard/backup/a.jpg"));
    CHECK(storage.exists("/sdcard/DCIM/a.jpg"));
    CHECK(panes.dragPane() == -1);

    // A drag that names no paths carries nothing, so no folder offers to take it.
    panes.beginCarryPaths(0, {});
    CHECK(panes.dragPane() == -1);
    CHECK_FALSE(panes.canDropCarry(1));
    panes.endCarry();

    CHECK(waitUntil(settled));
}

TEST_CASE("a copy into the other pane is offered for the same folder only on the same phone")
{
    const FilesApplication application;
    FakeStorage storage;
    storage.addFile("/sdcard/DCIM/a.jpg", "first");
    storage.addFolder("/sdcard/backup");
    FakeAdbServer server([&storage](FakeConnection& c) { storage.serve(c); });
    FileTransfers transfers{AdbClient(server.port())};
    const bool online = true;
    const QTemporaryDir temp;
    PhoneFiles here(AdbClient(server.port()), transfers, onlinePhone(online), pathOf(temp) / L"carryhere");
    PhoneFiles there(AdbClient(server.port()), transfers, onlinePhone(online), pathOf(temp) / L"carrythere");
    FileBookmarks memory(pathOf(temp) / L"carry.json");
    FilePanes panes(memory);
    panes.setPanes(&here, &there);
    panes.setSplit(true);
    const auto settled = [&] { return !here.busy() && !here.loading() && !there.busy() && !there.loading(); };

    here.open(QStringLiteral("emulator-5556"));
    there.open(QStringLiteral("emulator-5556"));
    REQUIRE(waitUntil([&] { return !here.loading() && !there.loading(); }));
    here.enter(rowOf(here.model(), QStringLiteral("DCIM")));
    REQUIRE(waitUntil([&] { return here.folder() == QStringLiteral("/sdcard/DCIM") && !here.loading(); }));

    // Nothing picked yet, so there is nothing to carry wherever the other pane is.
    CHECK(panes.carryProblem(0) == QStringLiteral("nothing is selected here"));

    here.select(rowOf(here.model(), QStringLiteral("a.jpg")), 0);
    // The other pane is still on the phone's root folder, which is a folder like any other.
    CHECK(panes.carryProblem(0).isEmpty());
    CHECK(panes.canCarry(0));

    // Both panes on one folder: the files are already there, and a copy would be refused anyway.
    there.openFolder(QStringLiteral("/sdcard/DCIM"));
    REQUIRE(waitUntil([&] { return there.folder() == QStringLiteral("/sdcard/DCIM") && !there.loading(); }));
    CHECK(panes.carryProblem(0) == QStringLiteral("both panes are showing the same folder"));
    CHECK_FALSE(panes.canCarry(0));
    CHECK_FALSE(panes.carryBetween(0, false));

    // Another phone is a destination too, and the same path on the two phones is not the same
    // folder: the carry goes through this computer instead of cp/mv on one phone.
    there.open(QStringLiteral("emulator-5557"));
    REQUIRE(waitUntil([&] { return !there.loading(); }));
    there.openFolder(QStringLiteral("/sdcard/DCIM"));
    REQUIRE(waitUntil([&] { return there.folder() == QStringLiteral("/sdcard/DCIM") && !there.loading(); }));
    REQUIRE(panes.carryProblem(0).isEmpty());
    CHECK(panes.canCarry(0));

    // Back on the same phone, the same selection goes through.
    there.open(QStringLiteral("emulator-5556"));
    REQUIRE(waitUntil([&] { return !there.loading(); }));
    there.openFolder(QStringLiteral("/sdcard/backup"));
    REQUIRE(waitUntil([&] { return there.folder() == QStringLiteral("/sdcard/backup") && !there.loading(); }));
    REQUIRE(panes.carryProblem(0).isEmpty());
    REQUIRE(panes.carryBetween(0, false));
    REQUIRE(waitUntil(settled));
    CHECK(storage.exists("/sdcard/backup/a.jpg"));
    // A carry copies: what it came from is still where it was.
    CHECK(storage.exists("/sdcard/DCIM/a.jpg"));
}

TEST_CASE("the reason a selection cannot be carried names the pane that is in the way")
{
    const FilesApplication application;
    FakeStorage storage;
    storage.addFile("/sdcard/DCIM/a.jpg", "first");
    storage.addFolder("/sdcard/backup");
    FakeAdbServer server([&storage](FakeConnection& c) { storage.serve(c); });
    FileTransfers transfers{AdbClient(server.port())};
    const bool online = true;
    const bool offline = false;
    const QTemporaryDir temp;
    PhoneFiles here(AdbClient(server.port()), transfers, onlinePhone(online), pathOf(temp) / L"whyhere");
    PhoneFiles gone(AdbClient(server.port()), transfers, onlinePhone(offline), pathOf(temp) / L"whygone");
    FileBookmarks memory(pathOf(temp) / L"why.json");
    FilePanes panes(memory);
    panes.setPanes(&here, &gone);

    // A closed split has no second pane at all.
    CHECK(panes.carryProblem(0) == QStringLiteral("there is no second pane"));
    panes.setSplit(true);
    // A pane number that is not on screen cannot be the one carrying or the one carried into.
    CHECK(panes.carryProblem(2) == QStringLiteral("this pane is not on screen"));
    CHECK(panes.carryProblem(-1) == QStringLiteral("this pane is not on screen"));

    here.open(QStringLiteral("emulator-5556"));
    REQUIRE(waitUntil([&] { return !here.loading(); }));
    here.enter(rowOf(here.model(), QStringLiteral("DCIM")));
    REQUIRE(waitUntil([&] { return here.folder() == QStringLiteral("/sdcard/DCIM") && !here.loading(); }));
    here.select(rowOf(here.model(), QStringLiteral("a.jpg")), 0);

    // The pane on the other side never connected, so there is nowhere for the files to land.
    CHECK(panes.carryProblem(0) == QStringLiteral("the other pane is not connected"));
    CHECK_FALSE(panes.carryBetween(0, false));
    // The same answer, seen from the side that is not connected.
    CHECK(panes.carryProblem(1) == QStringLiteral("this pane is not connected"));

    panes.setPanes(&here, nullptr);
    CHECK(panes.carryProblem(0) == QStringLiteral("the other pane is not open"));
}

TEST_CASE("phone files: the filter narrows the list without hiding what a Delete would reach")
{
    PhoneFileModel model;
    model.reset(QStringLiteral("/sdcard/DCIM"),
                {folder("Camera"), file("IMG_0001.jpg"), file("IMG_0002.jpg"), file("img_backup.JPG"),
                 file("notes.txt")});
    int filterChanges = 0;
    QObject::connect(&model, &PhoneFileModel::filterChanged, [&filterChanges] { ++filterChanges; });

    CHECK(model.totalCount() == 5);
    CHECK(model.rowCount() == 5);
    CHECK(model.filter().isEmpty());

    // Case is not part of the question people are asking, and the folder stays counted in full so the
    // page can say "3 of 5".
    model.setFilter(QStringLiteral("img"));
    const QStringList narrowed = shownNames(model);
    CHECK(narrowed.size() == 3);
    CHECK(narrowed.contains(QStringLiteral("IMG_0001.jpg")));
    CHECK(narrowed.contains(QStringLiteral("IMG_0002.jpg")));
    CHECK(narrowed.contains(QStringLiteral("img_backup.JPG")));
    CHECK_FALSE(narrowed.contains(QStringLiteral("notes.txt")));
    CHECK(model.totalCount() == 5);
    CHECK(filterChanges == 1);
    // The rows are the folder's, not a copy: a path still names the file it belongs to.
    CHECK(model.data(model.index(0), PhoneFileModel::PathRole).toString()
          == QStringLiteral("/sdcard/DCIM/") + narrowed.at(0));

    model.setFilter(QStringLiteral("img"));
    CHECK(filterChanges == 1);

    // Selecting all means all of what is on screen.
    model.selectAll();
    CHECK(model.selected().size() == 3);
    CHECK_FALSE(model.selectedNames().contains(QStringLiteral("notes.txt")));

    // New words drop the selection rather than leave rows selected where nobody can see them.
    model.setFilter(QStringLiteral("notes"));
    CHECK(model.selected().empty());
    CHECK(model.rowCount() == 1);
    REQUIRE(model.entry(0) != nullptr);
    CHECK(model.entry(0)->name == QStringLiteral("notes.txt"));
    model.select(0, Qt::NoModifier);
    CHECK(model.data(model.index(0), PhoneFileModel::SelectedRole).toBool());
    CHECK(model.selectedNames() == QStringList{QStringLiteral("notes.txt")});

    // Nor can a name the filter hides be selected behind the user's back.
    model.selectNames({QStringLiteral("IMG_0001.jpg")});
    CHECK(model.selected().empty());

    model.setFilter({});
    CHECK(model.rowCount() == 5);
    CHECK(model.filter().isEmpty());
    CHECK(model.totalCount() == 5);

    // A refresh of the same folder keeps the words; opening another folder drops them, because they
    // were typed about the folder that was on screen.
    model.setFilter(QStringLiteral("img"));
    model.reset(QStringLiteral("/sdcard/DCIM"), {file("IMG_0003.jpg"), file("a.txt")});
    CHECK(model.filter() == QStringLiteral("img"));
    CHECK(shownNames(model) == QStringList{QStringLiteral("IMG_0003.jpg")});
    model.reset(QStringLiteral("/sdcard/Download"), {file("report.pdf")});
    CHECK(model.filter().isEmpty());
    CHECK(model.rowCount() == 1);
    CHECK(shownNames(model) == QStringList{QStringLiteral("report.pdf")});
}

TEST_CASE("phone files: the filter reads alternatives, negation, phrases and Chinese punctuation")
{
    PhoneFileModel model;
    model.reset(QStringLiteral("/sdcard"),
                {file("年度报告.pdf"), file("报告草稿.pdf"), file("my file.txt"), file("video.mp4")});

    model.setFilter(QStringLiteral("报告 not 草稿"));
    CHECK(shownNames(model) == QStringList{QStringLiteral("年度报告.pdf")});

    model.setFilter(QStringLiteral("报告｜视频"));
    CHECK(shownNames(model).size() == 2);
    CHECK(shownNames(model).contains(QStringLiteral("报告草稿.pdf")));

    model.setFilter(QStringLiteral("“my file”"));
    CHECK(shownNames(model) == QStringList{QStringLiteral("my file.txt")});

    model.setFilter(QStringLiteral("报告 or video"));
    CHECK(shownNames(model).size() == 3);
}

TEST_CASE("phone files: a column head reorders the folder, and folders stay on top")
{
    PhoneFileModel model;
    const auto entry = [](const char* name, quint64 size, qint64 modified) {
        return PhoneEntry{.name = QString::fromUtf8(name), .directory = false, .size = size, .modified = modified};
    };
    model.reset(QStringLiteral("/sdcard/DCIM"),
                {entry("a.jpg", 900, 100), entry("b.jpg", 100, 300), entry("c.jpg", 500, 200),
                 folder("Zeta"), folder("alpha")});

    // Reading by name is what a folder starts with, and folders stay on top whatever the order is:
    // their size is not a size and their date is the date of the last thing put inside them.
    CHECK(model.sort().key == gs::app::FileSortKey::Name);
    CHECK_FALSE(model.sort().descending);
    CHECK(shownNames(model) == QStringList{QStringLiteral("alpha"), QStringLiteral("Zeta"),
                                           QStringLiteral("a.jpg"), QStringLiteral("b.jpg"),
                                           QStringLiteral("c.jpg")});

    model.setSort(gs::app::FileSortKey::Size, true);
    CHECK(shownNames(model) == QStringList{QStringLiteral("alpha"), QStringLiteral("Zeta"),
                                           QStringLiteral("a.jpg"), QStringLiteral("c.jpg"),
                                           QStringLiteral("b.jpg")});
    model.setSort(gs::app::FileSortKey::Size, false);
    CHECK(shownNames(model) == QStringList{QStringLiteral("alpha"), QStringLiteral("Zeta"),
                                           QStringLiteral("b.jpg"), QStringLiteral("c.jpg"),
                                           QStringLiteral("a.jpg")});

    model.setSort(gs::app::FileSortKey::Modified, true);
    CHECK(shownNames(model) == QStringList{QStringLiteral("alpha"), QStringLiteral("Zeta"),
                                           QStringLiteral("b.jpg"), QStringLiteral("c.jpg"),
                                           QStringLiteral("a.jpg")});
    model.setSort(gs::app::FileSortKey::Modified, false);
    CHECK(shownNames(model) == QStringList{QStringLiteral("alpha"), QStringLiteral("Zeta"),
                                           QStringLiteral("a.jpg"), QStringLiteral("c.jpg"),
                                           QStringLiteral("b.jpg")});

    // Z to A turns the folders around too, the way Explorer does; they are still above the files.
    model.setSort(gs::app::FileSortKey::Name, true);
    CHECK(shownNames(model) == QStringList{QStringLiteral("Zeta"), QStringLiteral("alpha"),
                                           QStringLiteral("c.jpg"), QStringLiteral("b.jpg"),
                                           QStringLiteral("a.jpg")});
    model.setSort(gs::app::FileSortKey::Name, false);
    CHECK(shownNames(model) == QStringList{QStringLiteral("alpha"), QStringLiteral("Zeta"),
                                           QStringLiteral("a.jpg"), QStringLiteral("b.jpg"),
                                           QStringLiteral("c.jpg")});

    // The rows are still the folder's: a path follows the row it is on after an ordering change.
    CHECK(model.data(model.index(0), PhoneFileModel::PathRole).toString() == QStringLiteral("/sdcard/DCIM/alpha"));
    CHECK(model.totalCount() == 5);
}

TEST_CASE("phone files: a tie keeps the name order, and the filter survives being reordered")
{
    PhoneFileModel model;
    const auto entry = [](const char* name, quint64 size, qint64 modified) {
        return PhoneEntry{.name = QString::fromUtf8(name), .directory = false, .size = size, .modified = modified};
    };
    model.reset(QStringLiteral("/sdcard/Music"),
                {entry("b.mp3", 400, 100), entry("a.mp3", 400, 100), entry("c.mp3", 400, 100),
                 entry("notes.txt", 400, 900)});

    // Three files the same size and the same second: the names decide, not the order they arrived in.
    model.setSort(gs::app::FileSortKey::Size, true);
    CHECK(shownNames(model) == QStringList{QStringLiteral("a.mp3"), QStringLiteral("b.mp3"),
                                           QStringLiteral("c.mp3"), QStringLiteral("notes.txt")});
    model.setSort(gs::app::FileSortKey::Modified, true);
    CHECK(shownNames(model) == QStringList{QStringLiteral("notes.txt"), QStringLiteral("a.mp3"),
                                           QStringLiteral("b.mp3"), QStringLiteral("c.mp3")});

    // A filter and an order are two layers over the same folder, and the count still says how many
    // rows are hidden rather than how many were thrown away.
    model.setFilter(QStringLiteral(".mp3"));
    CHECK(model.rowCount() == 3);
    CHECK(model.totalCount() == 4);
    model.setSort(gs::app::FileSortKey::Size, false);
    CHECK(shownNames(model) == QStringList{QStringLiteral("a.mp3"), QStringLiteral("b.mp3"),
                                           QStringLiteral("c.mp3")});
    model.setSort(gs::app::FileSortKey::Modified, true);
    CHECK(shownNames(model) == QStringList{QStringLiteral("a.mp3"), QStringLiteral("b.mp3"),
                                           QStringLiteral("c.mp3")});
    CHECK(model.data(model.index(0), PhoneFileModel::PathRole).toString() == QStringLiteral("/sdcard/Music/a.mp3"));
}

TEST_CASE("phone files: an order keeps what is selected and forgets where a range started")
{
    PhoneFileModel model;
    const auto entry = [](const char* name, quint64 size) {
        return PhoneEntry{.name = QString::fromUtf8(name), .directory = false, .size = size, .modified = 100};
    };
    model.reset(QStringLiteral("/sdcard/DCIM"), {entry("a.jpg", 900), entry("b.jpg", 100), entry("c.jpg", 500)});

    model.select(0, Qt::NoModifier);
    CHECK(model.selectedNames() == QStringList{QStringLiteral("a.jpg")});

    // The same file is still the one selected after the rows move: selection is stored per entry,
    // not per row, so sorting cannot quietly hand the Delete to another file.
    model.setSort(gs::app::FileSortKey::Size, true);
    CHECK(shownNames(model).first() == QStringLiteral("a.jpg"));
    CHECK(model.selectedNames() == QStringList{QStringLiteral("a.jpg")});
    CHECK(model.data(model.index(0), PhoneFileModel::SelectedRole).toBool());

    // The anchor was a row, and that row now names another file, so a shift click starts over
    // instead of selecting a run that reaches back to something nobody picked.
    model.select(2, Qt::ShiftModifier);
    CHECK(model.selectedNames() == QStringList{QStringLiteral("b.jpg")});
}

TEST_CASE("a write refused inside Android/data explains itself and stays on screen as a banner")
{
    // 8.4's third row: a single refused file used to be one toast and nothing else. The verdict is the
    // one a refused listing already uses, so the folder is remembered as blocked and the banner that
    // says why comes up instead of scrolling away with the toast.
    const FilesApplication application;
    FakeStorage storage;
    storage.addFolder("/sdcard/Android/data/com.example.game");
    storage.refuseWrites("/sdcard/Android/data",
                         "mkdir: '/sdcard/Android/data/com.example.game/saves': Permission denied");
    FakeAdbServer server([&storage](FakeConnection& c) { storage.serve(c); });
    FileTransfers transfers{AdbClient(server.port())};
    const QTemporaryDir temp;
    const bool online = true;
    PhoneFiles files(AdbClient(server.port()), transfers, onlinePhone(online), pathOf(temp) / L"drag");
    files.open(QStringLiteral("emulator-5556"));
    REQUIRE(waitUntil([&] { return !files.loading(); }));
    files.openFolder(QStringLiteral("/sdcard/Android/data/com.example.game"));
    REQUIRE(waitUntil([&] { return !files.loading(); }));

    QStringList said;
    QObject::connect(&files, &PhoneFiles::notice,
                     [&said](const QString& text, const QString&) { said.append(text); });

    files.makeFolder(QStringLiteral("saves"));
    REQUIRE(waitUntil([&] { return !files.busy(); }));

    // The toast still names the folder that could not be made ...
    REQUIRE_FALSE(said.isEmpty());
    CHECK(said.front().contains(QStringLiteral("saves")));
    CHECK(said.front().contains(QStringLiteral("denied")));
    // ... and the reason is now on the page rather than only in a toast that disappears.
    CHECK(files.alert().contains(QStringLiteral("Android/data")));
    CHECK(files.alert().contains(QStringLiteral("file manager")));
}

TEST_CASE("a write refused in an ordinary folder is not blamed on scoped storage")
{
    const FilesApplication application;
    FakeStorage storage;
    storage.addFolder("/sdcard/DCIM");
    storage.refuseWrites("/sdcard/DCIM", "mkdir: '/sdcard/DCIM/album': Permission denied");
    FakeAdbServer server([&storage](FakeConnection& c) { storage.serve(c); });
    FileTransfers transfers{AdbClient(server.port())};
    const QTemporaryDir temp;
    const bool online = true;
    PhoneFiles files(AdbClient(server.port()), transfers, onlinePhone(online), pathOf(temp) / L"drag");
    files.open(QStringLiteral("emulator-5556"));
    REQUIRE(waitUntil([&] { return !files.loading(); }));
    files.openFolder(QStringLiteral("/sdcard/DCIM"));
    REQUIRE(waitUntil([&] { return !files.loading(); }));

    QStringList said;
    QObject::connect(&files, &PhoneFiles::notice,
                     [&said](const QString& text, const QString&) { said.append(text); });
    files.makeFolder(QStringLiteral("album"));
    REQUIRE(waitUntil([&] { return !files.busy(); }));

    REQUIRE_FALSE(said.isEmpty());
    CHECK(said.front().contains(QStringLiteral("Permission denied")));
    // No banner: a permission error outside Android/data is not evidence of scoped storage.
    CHECK(files.alert().isEmpty());
}

TEST_CASE("phone files: a copy is named beside the original, never over it")
{
    using gs::app::duplicateName;

    CHECK(duplicateName(QStringLiteral("report.pdf"), false, QStringLiteral("copy"))
          == QStringLiteral("report - copy.pdf"));
    CHECK(duplicateName(QStringLiteral("photos"), true, QStringLiteral("copy"))
          == QStringLiteral("photos - copy"));
    CHECK(duplicateName(QStringLiteral("notes.txt"), false, QStringLiteral("copy"), 2)
          == QStringLiteral("notes - copy (2).txt"));
    // No dot at all, and a dot that only starts the name, both keep the whole name as the stem.
    CHECK(duplicateName(QStringLiteral("Makefile"), false, QStringLiteral("copy"))
          == QStringLiteral("Makefile - copy"));
    CHECK(duplicateName(QStringLiteral(".bashrc"), false, QStringLiteral("copy"))
          == QStringLiteral(".bashrc - copy"));
    // The extension is what follows the last dot, so only that moves to the end.
    CHECK(duplicateName(QStringLiteral("a.b.c"), false, QStringLiteral("copy"))
          == QStringLiteral("a.b - copy.c"));
}

TEST_CASE("phone files: a copy dropped on its own folder keeps the original and writes a named copy")
{
    const FilesApplication application;
    FakeStorage storage;
    storage.addFolder("/sdcard/DCIM");
    storage.addFile("/sdcard/DCIM/a.jpg", "aaa");
    FakeAdbServer server([&storage](FakeConnection& c) { storage.serve(c); });
    FileTransfers transfers{AdbClient(server.port())};
    const QTemporaryDir temp;
    const bool online = true;
    PhoneFiles files(AdbClient(server.port()), transfers, onlinePhone(online), pathOf(temp) / L"drag");

    files.open(QStringLiteral("emulator-5556"));
    REQUIRE(waitUntil([&] { return !files.loading(); }));
    files.openFolder(QStringLiteral("/sdcard/DCIM"));
    REQUIRE(waitUntil([&] { return !files.loading(); }));
    files.select(rowOf(files.model(), QStringLiteral("a.jpg")), Qt::NoModifier);
    const QStringList paths = files.selectedPaths();
    REQUIRE(paths.size() == 1);

    bool done = false;
    bool ok = false;
    REQUIRE(files.duplicateInto(paths, [&](bool landed) {
        ok = landed;
        done = true;
    }));
    REQUIRE(waitUntil([&] { return done; }));
    CHECK(ok);
    CHECK(storage.node("/sdcard/DCIM/a.jpg").has_value());
    // No translator is loaded here, so the word in the name is the English source one.
    CHECK(storage.node("/sdcard/DCIM/a - copy.jpg").has_value());
}

TEST_CASE("phone files: what one pane copies, the other pane can paste")
{
    const FilesApplication application;
    FakeStorage storage;
    storage.addFolder("/sdcard/DCIM");
    storage.addFile("/sdcard/DCIM/a.jpg", "aaa");
    storage.addFile("/sdcard/notes.txt", "hello");
    FakeAdbServer server([&storage](FakeConnection& c) { storage.serve(c); });

    FileTransfers transfers{AdbClient(server.port())};
    const QTemporaryDir temp;
    const bool online = true;
    PhoneFiles first(AdbClient(server.port()), transfers, onlinePhone(online), pathOf(temp) / L"drag1");
    PhoneFiles second(AdbClient(server.port()), transfers, onlinePhone(online), pathOf(temp) / L"drag2");
    for (PhoneFiles* pane : {&first, &second}) {
        pane->open(QStringLiteral("emulator-5556"));
        REQUIRE(waitUntil([&] { return !pane->loading(); }));
    }
    first.openFolder(QStringLiteral("/sdcard/DCIM"));
    REQUIRE(waitUntil([&] { return !first.loading(); }));
    first.select(rowOf(first.model(), QStringLiteral("a.jpg")), Qt::NoModifier);
    first.copySelection(false);
    CHECK(first.clipboardCount() == 1);
    CHECK(second.clipboardCount() == 0);

    QTemporaryDir folder;
    REQUIRE(folder.isValid());
    const std::filesystem::path memory = folder.filePath(QStringLiteral("files.json")).toStdWString();
    FileBookmarks bookmarks(memory);
    bookmarks.openDevice(QStringLiteral("emulator-5556"));
    FilePanes panes(bookmarks);
    panes.openDevice(QStringLiteral("emulator-5556"));
    panes.setSplit(true);
    panes.setPanes(&first, &second);

    // The clipboard belongs to the first pane's back end, and the second pane still sees it.
    CHECK(panes.pasteCount(1) == 1);
    CHECK(panes.canPaste(1));
    CHECK(panes.pasteIn(1, QString()));
    REQUIRE(waitUntil([&] { return storage.node("/sdcard/a.jpg").has_value(); }));
    CHECK(storage.node("/sdcard/DCIM/a.jpg").has_value());
}

TEST_CASE("a paste onto a name that is already there asks, then replaces or keeps both")
{
    const FilesApplication application;
    FakeStorage storage;
    storage.addFolder("/sdcard/DCIM");
    storage.addFile("/sdcard/DCIM/a.jpg", "new");
    storage.addFile("/sdcard/DCIM/b.jpg", "fresh");
    storage.addFolder("/sdcard/backup");
    storage.addFile("/sdcard/backup/a.jpg", "old");
    storage.addFile("/sdcard/backup/b.jpg", "stale");
    FakeAdbServer server([&storage](FakeConnection& c) { storage.serve(c); });
    FileTransfers transfers{AdbClient(server.port())};
    const QTemporaryDir temp;
    const bool online = true;
    PhoneFiles files(AdbClient(server.port()), transfers, onlinePhone(online), pathOf(temp) / L"drag");
    int asked = 0;
    QObject::connect(&files, &PhoneFiles::conflictAsked, [&asked] { ++asked; });
    const auto settled = [&] { return !files.busy() && !files.loading(); };
    files.open(QStringLiteral("emulator-5556"));
    REQUIRE(waitUntil([&] { return !files.loading(); }));
    files.enter(rowOf(files.model(), QStringLiteral("DCIM")));
    REQUIRE(waitUntil([&] { return files.folder() == QStringLiteral("/sdcard/DCIM") && !files.loading(); }));

    files.select(rowOf(files.model(), QStringLiteral("a.jpg")), 0);
    files.copySelection(false);
    files.openFolder(QStringLiteral("/sdcard/backup"));
    REQUIRE(waitUntil([&] { return files.folder() == QStringLiteral("/sdcard/backup") && !files.loading(); }));

    // The name is taken, so the paste is held and the page says which name is in the way. Nothing is
    // written before the answer, or a cancel would have replaced half the folder.
    REQUIRE(files.paste());
    REQUIRE(waitUntil([&] { return asked == 1; }));
    CHECK(files.conflictCount() == 1);
    CHECK(files.conflictNames().contains(QStringLiteral("a.jpg")));
    CHECK_FALSE(files.conflictIsCut());
    CHECK(storage.node("/sdcard/backup/a.jpg")->content == "old");

    files.answerConflict(2);
    REQUIRE(waitUntil(settled));
    CHECK(asked == 1);
    CHECK(files.conflictCount() == 0);
    CHECK(storage.node("/sdcard/backup/a.jpg")->content == "old");
    REQUIRE(storage.node("/sdcard/backup/a - copy.jpg").has_value());
    CHECK(storage.node("/sdcard/backup/a - copy.jpg")->content == "new");

    // The other answer: what is there goes, and the copy takes its place.
    files.openFolder(QStringLiteral("/sdcard/DCIM"));
    REQUIRE(waitUntil([&] { return files.folder() == QStringLiteral("/sdcard/DCIM") && !files.loading(); }));
    files.select(rowOf(files.model(), QStringLiteral("b.jpg")), 0);
    files.copySelection(false);
    files.openFolder(QStringLiteral("/sdcard/backup"));
    REQUIRE(waitUntil([&] { return files.folder() == QStringLiteral("/sdcard/backup") && !files.loading(); }));
    REQUIRE(files.paste());
    REQUIRE(waitUntil([&] { return asked == 2; }));
    files.answerConflict(1);
    REQUIRE(waitUntil(settled));
    CHECK(storage.node("/sdcard/backup/b.jpg")->content == "fresh");

    // Cancelling writes nothing, and the clipboard is left alone so the paste can be tried again.
    files.openFolder(QStringLiteral("/sdcard/DCIM"));
    REQUIRE(waitUntil([&] { return files.folder() == QStringLiteral("/sdcard/DCIM") && !files.loading(); }));
    files.select(rowOf(files.model(), QStringLiteral("a.jpg")), 0);
    files.copySelection(false);
    files.openFolder(QStringLiteral("/sdcard/backup"));
    REQUIRE(waitUntil([&] { return files.folder() == QStringLiteral("/sdcard/backup") && !files.loading(); }));
    REQUIRE(files.paste());
    REQUIRE(waitUntil([&] { return asked == 3; }));
    files.answerConflict(0);
    REQUIRE(waitUntil(settled));
    CHECK(files.conflictCount() == 0);
    CHECK(storage.node("/sdcard/backup/a.jpg")->content == "old");
    CHECK(files.clipboardCount() == 1);
}

TEST_CASE("a clipboard made in the other pane survives the split being closed")
{
    const FilesApplication application;
    FakeStorage storage;
    storage.addFolder("/sdcard/DCIM");
    storage.addFile("/sdcard/DCIM/a.jpg", "aaa");
    storage.addFolder("/sdcard/backup");
    FakeAdbServer server([&storage](FakeConnection& c) { storage.serve(c); });
    FileTransfers transfers{AdbClient(server.port())};
    const QTemporaryDir temp;
    const bool online = true;
    PhoneFiles first(AdbClient(server.port()), transfers, onlinePhone(online), pathOf(temp) / L"drag1");
    PhoneFiles second(AdbClient(server.port()), transfers, onlinePhone(online), pathOf(temp) / L"drag2");
    for (PhoneFiles* pane : {&first, &second}) {
        pane->open(QStringLiteral("emulator-5556"));
        REQUIRE(waitUntil([&] { return !pane->loading(); }));
    }
    QTemporaryDir folder;
    REQUIRE(folder.isValid());
    FileBookmarks bookmarks(folder.filePath(QStringLiteral("files.json")).toStdWString());
    bookmarks.openDevice(QStringLiteral("emulator-5556"));
    FilePanes panes(bookmarks);
    panes.openDevice(QStringLiteral("emulator-5556"));
    // No setSplit: only the first pane is on screen, and it still has to paste what the second one
    // copied -- turning the split off must not look like losing the clipboard.
    panes.setPanes(&first, &second);
    second.openFolder(QStringLiteral("/sdcard/DCIM"));
    REQUIRE(waitUntil([&] { return second.folder() == QStringLiteral("/sdcard/DCIM") && !second.loading(); }));
    second.select(rowOf(second.model(), QStringLiteral("a.jpg")), 0);
    second.copySelection(false);
    CHECK_FALSE(panes.split());
    CHECK(panes.canPaste(0));
    CHECK(panes.pasteCount(0) == 1);
    REQUIRE(panes.pasteIn(0, QString()));
    REQUIRE(waitUntil([&] { return storage.node("/sdcard/a.jpg").has_value(); }));
}

TEST_CASE("the keys held during a drag decide between copying and moving")
{
    const FilesApplication application;
    FakeStorage storage;
    storage.addFolder("/sdcard/DCIM");
    storage.addFile("/sdcard/DCIM/a.jpg", "aaa");
    storage.addFolder("/sdcard/backup");
    FakeAdbServer server([&storage](FakeConnection& c) { storage.serve(c); });
    FileTransfers transfers{AdbClient(server.port())};
    const QTemporaryDir temp;
    const bool online = true;
    PhoneFiles first(AdbClient(server.port()), transfers, onlinePhone(online), pathOf(temp) / L"drag1");
    PhoneFiles second(AdbClient(server.port()), transfers, onlinePhone(online), pathOf(temp) / L"drag2");
    for (PhoneFiles* pane : {&first, &second}) {
        pane->open(QStringLiteral("emulator-5556"));
        REQUIRE(waitUntil([&] { return !pane->loading(); }));
    }
    QTemporaryDir folder;
    REQUIRE(folder.isValid());
    FileBookmarks bookmarks(folder.filePath(QStringLiteral("files.json")).toStdWString());
    bookmarks.openDevice(QStringLiteral("emulator-5556"));
    FilePanes panes(bookmarks);
    panes.openDevice(QStringLiteral("emulator-5556"));
    panes.setSplit(true);
    panes.setPanes(&first, &second);
    panes.beginCarryPaths(0, QStringList{QStringLiteral("/sdcard/DCIM/a.jpg")});

    // No key: the pane it started from tidies up, the other one carries a copy there.
    panes.setDragModifiers(Qt::NoModifier);
    CHECK_FALSE(panes.dragCopies(0));
    CHECK(panes.dragCopies(1));
    // Ctrl asks for a copy wherever it lands; Shift for a move, even across the split.
    panes.setDragModifiers(Qt::ControlModifier);
    CHECK(panes.dragCopies(0));
    CHECK(panes.dragCopies(1));
    panes.setDragModifiers(Qt::ShiftModifier);
    CHECK_FALSE(panes.dragCopies(0));
    CHECK_FALSE(panes.dragCopies(1));
    panes.endCarry();
}

TEST_CASE("file names: the address query splits the folder typed from the name being typed")
{
    using gs::app::pathSuggestionQuery;
    const auto plain = pathSuggestionQuery(QStringLiteral("dcim"));
    CHECK(plain.parent.isEmpty());
    CHECK(plain.prefix == QStringLiteral("dcim"));
    const auto folder = pathSuggestionQuery(QStringLiteral("/sdcard/DC"));
    CHECK(folder.parent == QStringLiteral("/sdcard"));
    CHECK(folder.prefix == QStringLiteral("DC"));
    const auto root = pathSuggestionQuery(QStringLiteral("/sdcard/"));
    CHECK(root.parent == QStringLiteral("/sdcard"));
    CHECK(root.prefix.isEmpty());
    const auto trailing = pathSuggestionQuery(QStringLiteral("  /sdcard/DCIM/Cam "));
    CHECK(trailing.parent == QStringLiteral("/sdcard/DCIM"));
    CHECK(trailing.prefix == QStringLiteral("Cam"));
    // A folder outside the storage is not something the field can complete, so the whole text is
    // searched as a name and nothing matches.
    const auto outside = pathSuggestionQuery(QStringLiteral("/data/x"));
    CHECK(outside.parent.isEmpty());
    CHECK(outside.prefix == QStringLiteral("/data/x"));
    CHECK(pathSuggestionQuery(QString()).prefix.isEmpty());
}

TEST_CASE("file names: the address field ranks exact, prefix, substring and subsequence matches")
{
    using gs::app::suggestPhoneFolders;
    const QStringList known{QStringLiteral("/sdcard/DCIM"),   QStringLiteral("/sdcard/Download"),
                            QStringLiteral("/sdcard/Documents"), QStringLiteral("/sdcard/DCIM/Camera"),
                            QStringLiteral("/sdcard/DCIM/Camera2"), QStringLiteral("/sdcard/notes")};
    // A scattered subsequence still matches, below the folder that starts with the text.
    CHECK(suggestPhoneFolders(QStringLiteral("/sdcard/DC"), known) ==
          QStringList{QStringLiteral("/sdcard/DCIM"), QStringLiteral("/sdcard/Documents")});
    CHECK(suggestPhoneFolders(QStringLiteral("/sdcard/dcim"), known) == QStringList{QStringLiteral("/sdcard/DCIM")});
    // Exact beats prefix, prefix beats substring, substring beats a scattered subsequence.
    CHECK(suggestPhoneFolders(QStringLiteral("/sdcard/Do"), known) ==
          QStringList{QStringLiteral("/sdcard/Documents"), QStringLiteral("/sdcard/Download")});
    CHECK(suggestPhoneFolders(QStringLiteral("/sdcard/DCIM/"), known) ==
          QStringList{QStringLiteral("/sdcard/DCIM/Camera"), QStringLiteral("/sdcard/DCIM/Camera2")});
    CHECK(suggestPhoneFolders(QStringLiteral("/sdcard/DCIM/Cam"), known) ==
          QStringList{QStringLiteral("/sdcard/DCIM/Camera"), QStringLiteral("/sdcard/DCIM/Camera2")});
    CHECK(suggestPhoneFolders(QStringLiteral("/sdcard/DCM"), known) ==
          QStringList{QStringLiteral("/sdcard/DCIM"), QStringLiteral("/sdcard/Documents")});
    // Without a folder typed, any known folder whose own name matches is offered, wherever it is.
    const QStringList named = suggestPhoneFolders(QStringLiteral("cam"), known);
    REQUIRE(named.size() == 2);
    CHECK(named[0] == QStringLiteral("/sdcard/DCIM/Camera"));
    CHECK(named[1] == QStringLiteral("/sdcard/DCIM/Camera2"));
    // Nothing to do without text, nothing offered for a sibling that does not exist, and the limit
    // is what decides how many are returned.
    CHECK(suggestPhoneFolders(QString(), known).isEmpty());
    CHECK(suggestPhoneFolders(QStringLiteral("/sdcard/Cam"), known).isEmpty());
    CHECK(suggestPhoneFolders(QStringLiteral("/data/x"), known).isEmpty());
    CHECK(suggestPhoneFolders(QStringLiteral("/sdcard/"), known, 2) ==
          QStringList{QStringLiteral("/sdcard/DCIM"), QStringLiteral("/sdcard/Documents")});
}

TEST_CASE("phone files: the address field suggests listed folders and back retraces the way")
{
    const FilesApplication application;
    FakeStorage storage;
    storage.addFolder("/sdcard/DCIM/Camera");
    storage.addFolder("/sdcard/DCIM/Cloud");
    storage.addFolder("/sdcard/Download");
    FakeAdbServer server([&storage](FakeConnection& c) { storage.serve(c); });
    FileTransfers transfers{AdbClient(server.port())};
    const QTemporaryDir temp;
    bool online = true;
    PhoneFiles files(AdbClient(server.port()), transfers, onlinePhone(online), pathOf(temp) / L"drag");
    files.open(QStringLiteral("emulator-5556"));
    REQUIRE(waitUntil([&] { return !files.loading(); }));

    const QStringList atRoot = files.addressSuggestions(QStringLiteral("/sdcard/Do"));
    REQUIRE(atRoot.size() == 1);
    CHECK(atRoot[0] == QStringLiteral("/sdcard/Download"));
    CHECK(files.addressSuggestions(QStringLiteral("/sdcard/DCIM/Cam")).isEmpty());

    // A folder that was never listed is listed in the background; the page is told when its
    // children can be offered.
    int notified = 0;
    QObject::connect(&files, &PhoneFiles::suggestionsChanged, [&notified] { ++notified; });
    CHECK(files.addressSuggestions(QStringLiteral("/sdcard/DCIM/Cam")).isEmpty());
    REQUIRE(waitUntil([&] { return notified > 0; }));
    const QStringList deep = files.addressSuggestions(QStringLiteral("/sdcard/DCIM/Cam"));
    REQUIRE(deep.size() == 1);
    CHECK(deep[0] == QStringLiteral("/sdcard/DCIM/Camera"));

    // Back walks the folders visited, then steps up when the history runs out.
    files.openFolder(QStringLiteral("/sdcard/DCIM"));
    REQUIRE(waitUntil([&] { return files.folder() == QStringLiteral("/sdcard/DCIM") && !files.loading(); }));
    files.openFolder(QStringLiteral("/sdcard/DCIM/Camera"));
    REQUIRE(waitUntil([&] { return files.folder() == QStringLiteral("/sdcard/DCIM/Camera") && !files.loading(); }));
    files.openFolder(QStringLiteral("/sdcard/Download"));
    REQUIRE(waitUntil([&] { return files.folder() == QStringLiteral("/sdcard/Download") && !files.loading(); }));
    CHECK(files.canGoBack());
    REQUIRE(files.back());
    CHECK(files.folder() == QStringLiteral("/sdcard/DCIM/Camera"));
    REQUIRE(waitUntil([&] { return !files.loading(); }));
    REQUIRE(files.back());
    CHECK(files.folder() == QStringLiteral("/sdcard/DCIM"));
    REQUIRE(files.back());
    CHECK(files.folder() == QStringLiteral("/sdcard"));
    CHECK_FALSE(files.canGoUp());
    CHECK_FALSE(files.back());

    // Opened on a remembered folder with no history at all, back is one level up.
    PhoneFiles deepPhone(AdbClient(server.port()), transfers,
                         {.availability = [](const QString&) {
                              return FilesAvailability{.name = QStringLiteral("Pixel 8"), .online = true};
                          },
                          .lastFolder = [](const QString&) { return QStringLiteral("/sdcard/DCIM/Camera"); }},
                         pathOf(temp) / L"deep");
    deepPhone.open(QStringLiteral("emulator-5556"));
    REQUIRE(waitUntil([&] { return !deepPhone.loading(); }));
    CHECK(deepPhone.folder() == QStringLiteral("/sdcard/DCIM/Camera"));
    REQUIRE(deepPhone.back());
    CHECK(deepPhone.folder() == QStringLiteral("/sdcard/DCIM"));
}

TEST_CASE("the staging area collects items from different folders and copies or moves them together")
{
    const FilesApplication application;
    FakeStorage storage;
    storage.addFile("/sdcard/A/x.txt", "one");
    storage.addFile("/sdcard/B/y.txt", "two");
    storage.addFolder("/sdcard/Target");
    storage.addFolder("/sdcard/MoveTo");
    FakeAdbServer server([&storage](FakeConnection& c) { storage.serve(c); });
    FileTransfers transfers{AdbClient(server.port())};
    const QTemporaryDir temp;
    const bool online = true;
    PhoneFiles first(AdbClient(server.port()), transfers, onlinePhone(online), pathOf(temp) / L"s1");
    PhoneFiles second(AdbClient(server.port()), transfers, onlinePhone(online), pathOf(temp) / L"s2");
    FileBookmarks memory(pathOf(temp) / L"staging.json");
    FilePanes panes(memory);
    panes.setPanes(&first, &second);
    panes.setSplit(true);
    first.open(QStringLiteral("emulator-5556"));
    second.open(QStringLiteral("emulator-5556"));
    REQUIRE(waitUntil([&] { return !first.loading() && !second.loading(); }));

    first.enter(rowOf(first.model(), QStringLiteral("A")));
    REQUIRE(waitUntil([&] { return first.folder() == QStringLiteral("/sdcard/A") && !first.loading(); }));
    first.select(rowOf(first.model(), QStringLiteral("x.txt")), 0);
    CHECK(panes.stageSelected(0) == 1);
    CHECK(panes.stagingCount() == 1);
    // The same file twice is still one entry.
    CHECK(panes.stageSelected(0) == 0);
    CHECK(panes.stagingCount() == 1);

    second.openFolder(QStringLiteral("/sdcard/B"));
    REQUIRE(waitUntil([&] { return second.folder() == QStringLiteral("/sdcard/B") && !second.loading(); }));
    second.select(rowOf(second.model(), QStringLiteral("y.txt")), 0);
    CHECK(panes.stageSelected(1) == 1);
    REQUIRE(panes.stagingCount() == 2);
    const QVariantList staged = panes.staging();
    CHECK(staged[0].toMap().value(QStringLiteral("name")).toString() == QStringLiteral("x.txt"));
    CHECK(staged[0].toMap().value(QStringLiteral("path")).toString() == QStringLiteral("/sdcard/A/x.txt"));
    CHECK(staged[1].toMap().value(QStringLiteral("name")).toString() == QStringLiteral("y.txt"));

    panes.unstage(0);
    CHECK(panes.stagingCount() == 1);
    CHECK(panes.stageSelected(0) == 1);
    CHECK(panes.stagingCount() == 2);

    // Copy everything into the folder the first pane shows: the originals stay.
    first.openFolder(QStringLiteral("/sdcard/Target"));
    REQUIRE(waitUntil([&] { return first.folder() == QStringLiteral("/sdcard/Target") && !first.loading(); }));
    REQUIRE(panes.stagingToPane(0, false));
    REQUIRE(waitUntil([&] {
        return panes.stagingCount() == 0 && storage.exists("/sdcard/Target/x.txt")
               && storage.exists("/sdcard/Target/y.txt");
    }));
    CHECK(storage.node("/sdcard/Target/x.txt")->content == "one");
    CHECK(storage.node("/sdcard/Target/y.txt")->content == "two");
    CHECK(storage.exists("/sdcard/A/x.txt"));
    CHECK(storage.exists("/sdcard/B/y.txt"));

    // Stage again, from both folders, and move them together: the originals go.
    first.openFolder(QStringLiteral("/sdcard/A"));
    REQUIRE(waitUntil([&] { return first.folder() == QStringLiteral("/sdcard/A") && !first.loading(); }));
    first.select(rowOf(first.model(), QStringLiteral("x.txt")), 0);
    CHECK(panes.stageSelected(0) == 1);
    first.openFolder(QStringLiteral("/sdcard/B"));
    REQUIRE(waitUntil([&] { return first.folder() == QStringLiteral("/sdcard/B") && !first.loading(); }));
    first.select(rowOf(first.model(), QStringLiteral("y.txt")), 0);
    CHECK(panes.stageSelected(0) == 1);
    CHECK(panes.stagingCount() == 2);
    first.openFolder(QStringLiteral("/sdcard/MoveTo"));
    REQUIRE(waitUntil([&] { return first.folder() == QStringLiteral("/sdcard/MoveTo") && !first.loading(); }));
    REQUIRE(panes.stagingToPane(0, true));
    REQUIRE(waitUntil([&] {
        return panes.stagingCount() == 0 && storage.exists("/sdcard/MoveTo/x.txt")
               && storage.exists("/sdcard/MoveTo/y.txt");
    }));
    CHECK(storage.node("/sdcard/MoveTo/x.txt")->content == "one");
    CHECK(storage.node("/sdcard/MoveTo/y.txt")->content == "two");
    CHECK_FALSE(storage.exists("/sdcard/A/x.txt"));
    CHECK_FALSE(storage.exists("/sdcard/B/y.txt"));

    // An item already in the folder is copied beside itself under a new name, while a move into
    // the same folder has nowhere to go and is refused without dropping the entry.
    first.openFolder(QStringLiteral("/sdcard/Target"));
    REQUIRE(waitUntil([&] { return first.folder() == QStringLiteral("/sdcard/Target") && !first.loading(); }));
    first.select(rowOf(first.model(), QStringLiteral("x.txt")), 0);
    CHECK(panes.stageSelected(0) == 1);
    REQUIRE(panes.stagingToPane(0, false));
    REQUIRE(waitUntil([&] {
        return panes.stagingCount() == 0 && storage.exists("/sdcard/Target/x - copy.txt");
    }));
    CHECK(storage.node("/sdcard/Target/x - copy.txt")->content == "one");

    first.select(rowOf(first.model(), QStringLiteral("y.txt")), 0);
    CHECK(panes.stageSelected(0) == 1);
    CHECK_FALSE(panes.stagingToPane(0, true));
    CHECK(panes.stagingCount() == 1);
    panes.clearStaging();
    CHECK(panes.stagingCount() == 0);
}

TEST_CASE("files move and copy between two phones, and a move deletes the source only once it landed")
{
    const FilesApplication application;
    FakeCluster cluster;
    FakeStorage& source = cluster.device("emulator-5556");
    FakeStorage& target = cluster.add("emulator-5558");
    source.addFile("/sdcard/DCIM/a.jpg", "alpha");
    source.addFile("/sdcard/DCIM/c.jpg", "gamma");
    target.addFolder("/sdcard/backup");
    FakeAdbServer server([&cluster](FakeConnection& c) { cluster.serve(c); });
    FileTransfers transfers{AdbClient(server.port())};
    const QTemporaryDir temp;
    const bool online = true;
    PhoneFiles there(AdbClient(server.port()), transfers, onlinePhone(online), pathOf(temp) / L"t");
    there.open(QStringLiteral("emulator-5558"));
    REQUIRE(waitUntil([&] { return !there.loading(); }));
    there.openFolder(QStringLiteral("/sdcard/backup"));
    REQUIRE(waitUntil([&] { return there.folder() == QStringLiteral("/sdcard/backup") && !there.loading(); }));

    QStringList landed;
    bool finished = false;
    const auto copyDone = [&](const QStringList& keys) {
        landed = keys;
        finished = true;
    };
    REQUIRE(there.importFromPhones(
        {gs::app::PhoneImportItem{.serial = QStringLiteral("emulator-5556"), .path = QStringLiteral("/sdcard/DCIM/a.jpg")}},
        false, copyDone));
    REQUIRE(waitUntil([&] { return finished; }));
    CHECK(landed == QStringList{QStringLiteral("emulator-5556\n/sdcard/DCIM/a.jpg")});
    REQUIRE(target.node("/sdcard/backup/a.jpg").has_value());
    CHECK(target.node("/sdcard/backup/a.jpg")->content == "alpha");
    CHECK(source.exists("/sdcard/DCIM/a.jpg"));

    // A move: the copy lands first and only then the original is removed.
    landed.clear();
    finished = false;
    REQUIRE(there.importFromPhones(
        {gs::app::PhoneImportItem{.serial = QStringLiteral("emulator-5556"), .path = QStringLiteral("/sdcard/DCIM/c.jpg")}},
        true, copyDone));
    REQUIRE(waitUntil([&] { return finished; }));
    CHECK(landed == QStringList{QStringLiteral("emulator-5556\n/sdcard/DCIM/c.jpg")});
    REQUIRE(target.node("/sdcard/backup/c.jpg").has_value());
    CHECK(target.node("/sdcard/backup/c.jpg")->content == "gamma");
    REQUIRE(waitUntil([&] { return !source.exists("/sdcard/DCIM/c.jpg"); }));

    // A source that cannot be read changes nothing: the file that is there stays where it is.
    landed.clear();
    finished = false;
    REQUIRE(there.importFromPhones(
        {gs::app::PhoneImportItem{.serial = QStringLiteral("emulator-5556"), .path = QStringLiteral("/sdcard/DCIM/ghost.jpg")}},
        true, copyDone));
    REQUIRE(waitUntil([&] { return finished; }));
    CHECK(landed.isEmpty());
    CHECK(source.exists("/sdcard/DCIM/a.jpg"));
    CHECK_FALSE(target.exists("/sdcard/backup/ghost.jpg"));
}

TEST_CASE("the split view carries files from one phone to the other as a pull and a push")
{
    const FilesApplication application;
    FakeCluster cluster;
    FakeStorage& source = cluster.device("emulator-5556");
    FakeStorage& target = cluster.add("emulator-5558");
    source.addFile("/sdcard/DCIM/a.jpg", "alpha");
    target.addFolder("/sdcard/backup");
    FakeAdbServer server([&cluster](FakeConnection& c) { cluster.serve(c); });
    FileTransfers transfers{AdbClient(server.port())};
    const QTemporaryDir temp;
    const bool online = true;
    PhoneFiles here(AdbClient(server.port()), transfers, onlinePhone(online), pathOf(temp) / L"here");
    PhoneFiles there(AdbClient(server.port()), transfers, onlinePhone(online), pathOf(temp) / L"there");
    FileBookmarks memory(pathOf(temp) / L"phones.json");
    FilePanes panes(memory);
    panes.setPanes(&here, &there);
    panes.setSplit(true);
    here.open(QStringLiteral("emulator-5556"));
    there.open(QStringLiteral("emulator-5558"));
    REQUIRE(waitUntil([&] { return !here.loading() && !there.loading(); }));
    here.enter(rowOf(here.model(), QStringLiteral("DCIM")));
    REQUIRE(waitUntil([&] { return here.folder() == QStringLiteral("/sdcard/DCIM") && !here.loading(); }));
    there.openFolder(QStringLiteral("/sdcard/backup"));
    REQUIRE(waitUntil([&] { return there.folder() == QStringLiteral("/sdcard/backup") && !there.loading(); }));

    here.select(rowOf(here.model(), QStringLiteral("a.jpg")), 0);
    // Both panes on the same path, but on different phones: the path is not "the same folder".
    CHECK(panes.carryProblem(0).isEmpty());
    CHECK(panes.canCarry(0));
    panes.beginCarryPaths(0, QStringList{QStringLiteral("/sdcard/DCIM/a.jpg")});
    CHECK(panes.canDropCarryIn(1, QString(), false));
    CHECK_FALSE(panes.canDropCarryIn(1, QStringLiteral("/sdcard/DCIM/a.jpg"), false));
    panes.endCarry();

    REQUIRE(panes.carryBetween(0, true));
    REQUIRE(waitUntil([&] { return target.exists("/sdcard/backup/a.jpg") && !source.exists("/sdcard/DCIM/a.jpg"); }));
    CHECK(target.node("/sdcard/backup/a.jpg")->content == "alpha");
}

TEST_CASE("the files page sends a selection straight to another phone")
{
    const FilesApplication application;
    FakeCluster cluster;
    FakeStorage& source = cluster.device("emulator-5556");
    FakeStorage& target = cluster.add("emulator-5558");
    source.addFile("/sdcard/DCIM/a.jpg", "alpha");
    target.addFolder("/sdcard/backup");
    FakeAdbServer server([&cluster](FakeConnection& c) { cluster.serve(c); });
    FileTransfers transfers{AdbClient(server.port())};
    const QTemporaryDir temp;
    const bool online = true;
    PhoneFiles here(AdbClient(server.port()), transfers, onlinePhone(online), pathOf(temp) / L"here");
    PhoneFiles there(AdbClient(server.port()), transfers, onlinePhone(online), pathOf(temp) / L"there");
    FileBookmarks memory(pathOf(temp) / L"phones.json");
    memory.openDevice(QStringLiteral("emulator-5556"));
    memory.rememberFolder(QStringLiteral("emulator-5558"), QStringLiteral("/sdcard/backup"));
    FilePanes panes(memory);
    panes.setPanes(&here, &there);
    panes.openDevice(QStringLiteral("emulator-5556"));
    panes.setSplit(true);
    panes.setDeviceName([](const QString& serial) { return serial + QStringLiteral(" phone"); });
    CHECK(panes.activatePaneDevice(1, QStringLiteral("emulator-5558")) == QStringLiteral("/sdcard/backup"));
    CHECK(panes.activeDeviceIn(1) == QStringLiteral("emulator-5558"));

    here.open(QStringLiteral("emulator-5556"));
    there.open(QStringLiteral("emulator-5558"));
    REQUIRE(waitUntil([&] { return !here.loading() && !there.loading(); }));
    here.openFolder(QStringLiteral("/sdcard/DCIM"));
    REQUIRE(waitUntil([&] { return here.folder() == QStringLiteral("/sdcard/DCIM") && !here.loading(); }));
    here.select(rowOf(here.model(), QStringLiteral("a.jpg")), 0);

    QStringList landed;
    bool finished = false;
    panes.setDeviceImporter([&](const QString& targetSerial, const QString& folder,
                                const std::vector<gs::app::PhoneImportItem>& items, bool cut,
                                std::function<void(const QStringList&)> done) {
        CHECK(targetSerial == QStringLiteral("emulator-5558"));
        CHECK(folder == QStringLiteral("/sdcard/backup"));
        return there.importFromPhones(items, cut, [&](const QStringList& keys) {
            landed = keys;
            finished = true;
            if (done) {
                done(keys);
            }
        }, folder);
    });
    REQUIRE(panes.transferSelectionToDevice(0, QStringLiteral("emulator-5558"), true));
    REQUIRE(waitUntil([&] { return finished; }));
    CHECK(landed == QStringList{QStringLiteral("emulator-5556\n/sdcard/DCIM/a.jpg")});
    const bool targetThere = target.exists("/sdcard/backup/a.jpg");
    const bool sourceThere = source.exists("/sdcard/DCIM/a.jpg");
    CHECK(targetThere);
    CHECK_FALSE(sourceThere);
    if (targetThere) {
        CHECK(target.node("/sdcard/backup/a.jpg")->content == "alpha");
    }

    // Sending to the phone the list already shows is refused, with a reason.
    panes.setDeviceImporter({});
    CHECK_FALSE(panes.transferSelectionToDevice(0, QStringLiteral("emulator-5556"), false));
}
