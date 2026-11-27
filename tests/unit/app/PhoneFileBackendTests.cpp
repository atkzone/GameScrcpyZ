#include "PhoneFileBackend.h"

#include <QString>

#include <doctest/doctest.h>

namespace {

using gs::app::AdbFileBackend;
using gs::app::chooseFileBackend;
using gs::app::classifyListing;
using gs::app::FileAccessMemo;
using gs::app::FileBackendAvailability;
using gs::app::FileBackendKind;
using gs::app::fileBackendName;
using gs::app::FolderAccess;
using gs::app::isProtectedFolder;

int kindOf(FileBackendKind kind)
{
    return static_cast<int>(kind);
}

int accessOf(FolderAccess access)
{
    return static_cast<int>(access);
}

}

TEST_CASE("adb wins over shizuku, and no transport is a third answer")
{
    CHECK(kindOf(chooseFileBackend({.adb = true, .shizuku = true})) == kindOf(FileBackendKind::Adb));
    CHECK(kindOf(chooseFileBackend({.adb = true, .shizuku = false})) == kindOf(FileBackendKind::Adb));
    CHECK(kindOf(chooseFileBackend({.adb = false, .shizuku = true})) == kindOf(FileBackendKind::Shizuku));
    CHECK(kindOf(chooseFileBackend({.adb = false, .shizuku = false})) == kindOf(FileBackendKind::None));
    // The default-constructed value says "nothing works", not "adb".
    CHECK(kindOf(chooseFileBackend({})) == kindOf(FileBackendKind::None));

    CHECK(fileBackendName(FileBackendKind::Adb) == QStringLiteral("adb"));
    CHECK(fileBackendName(FileBackendKind::Shizuku) == QStringLiteral("shizuku"));
    CHECK(fileBackendName(FileBackendKind::None) == QStringLiteral("none"));
    CHECK(AdbFileBackend::name() == QStringLiteral("adb"));
    // The name is for logs; an unknown value must not invent one.
    CHECK(fileBackendName(static_cast<FileBackendKind>(200)) == QStringLiteral("none"));
}

TEST_CASE("only the two folders scoped storage hides count as protected")
{
    CHECK(isProtectedFolder(QStringLiteral("/sdcard/Android/data")));
    CHECK(isProtectedFolder(QStringLiteral("/sdcard/Android/obb")));
    CHECK(isProtectedFolder(QStringLiteral("/sdcard/Android/data/")));
    CHECK(isProtectedFolder(QStringLiteral("/sdcard/Android/data/com.example.game")));
    CHECK(isProtectedFolder(QStringLiteral("/sdcard/Android/obb/com.example.game")));

    CHECK_FALSE(isProtectedFolder(QStringLiteral("/sdcard/Android")));
    CHECK_FALSE(isProtectedFolder(QStringLiteral("/sdcard/Android/media")));
    CHECK_FALSE(isProtectedFolder(QStringLiteral("/sdcard/Android/data2")));
    CHECK_FALSE(isProtectedFolder(QStringLiteral("/sdcard/DCIM")));
    CHECK_FALSE(isProtectedFolder(QStringLiteral("/sdcard")));
    CHECK_FALSE(isProtectedFolder(QString()));
    // The phone's paths are case sensitive; a made-up spelling must not be treated as the real one.
    CHECK_FALSE(isProtectedFolder(QStringLiteral("/sdcard/android/data")));
}

TEST_CASE("the phone's own words decide whether a folder was refused or is gone")
{
    CHECK(accessOf(classifyListing(QStringLiteral("/sdcard/Android/data"), true, QString())) ==
          accessOf(FolderAccess::Allowed));
    // A list that worked is allowed even for an ordinary folder.
    CHECK(accessOf(classifyListing(QStringLiteral("/sdcard/DCIM"), true, QString())) ==
          accessOf(FolderAccess::Allowed));
    // A success with no folder name is not a success.
    CHECK(accessOf(classifyListing(QString(), true, QString())) == accessOf(FolderAccess::Failed));

    CHECK(accessOf(classifyListing(QStringLiteral("/sdcard/Android/data"), false,
                                   QStringLiteral("Permission denied"))) == accessOf(FolderAccess::Blocked));
    CHECK(accessOf(classifyListing(QStringLiteral("/sdcard/Android/data"), false,
                                   QStringLiteral("ls: /sdcard/Android/data: permission denied"))) ==
          accessOf(FolderAccess::Blocked));
    CHECK(accessOf(classifyListing(QStringLiteral("/sdcard/Android/obb"), false, QStringLiteral("EACCES"))) ==
          accessOf(FolderAccess::Blocked));
    CHECK(accessOf(classifyListing(QStringLiteral("/sdcard/Android/data"), false,
                                   QStringLiteral("Operation not permitted"))) == accessOf(FolderAccess::Blocked));

    CHECK(accessOf(classifyListing(QStringLiteral("/sdcard/Android/data/x"), false,
                                   QStringLiteral("No such file or directory"))) == accessOf(FolderAccess::Missing));
    CHECK(accessOf(classifyListing(QStringLiteral("/sdcard/Android/data/x"), false,
                                   QStringLiteral("Not a directory"))) == accessOf(FolderAccess::Missing));
    CHECK(accessOf(classifyListing(QStringLiteral("/sdcard/Android/data/x"), false, QStringLiteral("ENOENT"))) ==
          accessOf(FolderAccess::Missing));

    // Anything else is not dressed up as a refusal: the generic problem line stays.
    CHECK(accessOf(classifyListing(QStringLiteral("/sdcard/Android/data"), false, QString())) ==
          accessOf(FolderAccess::Failed));
    CHECK(accessOf(classifyListing(QStringLiteral("/sdcard/Android/data"), false,
                                   QStringLiteral("device offline"))) == accessOf(FolderAccess::Failed));
}

TEST_CASE("a refusal is remembered per phone and per folder")
{
    FileAccessMemo memo;

    CHECK(accessOf(memo.get(QStringLiteral("A"), QStringLiteral("/sdcard/Android/data"))) ==
          accessOf(FolderAccess::Unknown));
    CHECK(memo.size() == 0);

    memo.put(QStringLiteral("A"), QStringLiteral("/sdcard/Android/data"), FolderAccess::Blocked);
    CHECK(accessOf(memo.get(QStringLiteral("A"), QStringLiteral("/sdcard/Android/data"))) ==
          accessOf(FolderAccess::Blocked));
    CHECK(memo.size() == 1);

    // The trailing slash is the same folder, not a second one.
    memo.put(QStringLiteral("A"), QStringLiteral("/sdcard/Android/data/"), FolderAccess::Blocked);
    CHECK(memo.size() == 1);
    CHECK(accessOf(memo.get(QStringLiteral("A"), QStringLiteral("/sdcard/Android/data/"))) ==
          accessOf(FolderAccess::Blocked));

    // Another phone, another answer.
    CHECK(accessOf(memo.get(QStringLiteral("B"), QStringLiteral("/sdcard/Android/data"))) ==
          accessOf(FolderAccess::Unknown));
    memo.put(QStringLiteral("B"), QStringLiteral("/sdcard/Android/data"), FolderAccess::Allowed);
    CHECK(memo.size() == 2);
    CHECK(accessOf(memo.get(QStringLiteral("A"), QStringLiteral("/sdcard/Android/data"))) ==
          accessOf(FolderAccess::Blocked));
    CHECK(accessOf(memo.get(QStringLiteral("B"), QStringLiteral("/sdcard/Android/data"))) ==
          accessOf(FolderAccess::Allowed));

    // A later answer replaces the earlier one: the user may have fixed the phone.
    memo.put(QStringLiteral("A"), QStringLiteral("/sdcard/Android/data"), FolderAccess::Allowed);
    CHECK(memo.size() == 2);
    CHECK(accessOf(memo.get(QStringLiteral("A"), QStringLiteral("/sdcard/Android/data"))) ==
          accessOf(FolderAccess::Allowed));

    // The two protected folders are told apart.
    memo.put(QStringLiteral("A"), QStringLiteral("/sdcard/Android/obb"), FolderAccess::Missing);
    CHECK(memo.size() == 3);
    CHECK(accessOf(memo.get(QStringLiteral("A"), QStringLiteral("/sdcard/Android/obb"))) ==
          accessOf(FolderAccess::Missing));

    memo.clear();
    CHECK(memo.size() == 0);
    CHECK(accessOf(memo.get(QStringLiteral("A"), QStringLiteral("/sdcard/Android/data"))) ==
          accessOf(FolderAccess::Unknown));
}

TEST_CASE("the memo ignores what it was never asked about")
{
    FileAccessMemo memo;

    // Ordinary folders are not the memo's business.
    memo.put(QStringLiteral("A"), QStringLiteral("/sdcard/DCIM"), FolderAccess::Blocked);
    CHECK(memo.size() == 0);
    CHECK(accessOf(memo.get(QStringLiteral("A"), QStringLiteral("/sdcard/DCIM"))) ==
          accessOf(FolderAccess::Unknown));

    // "Never asked" is not an answer worth keeping.
    memo.put(QStringLiteral("A"), QStringLiteral("/sdcard/Android/data"), FolderAccess::Unknown);
    CHECK(memo.size() == 0);

    // No phone, no memory.
    memo.put(QString(), QStringLiteral("/sdcard/Android/data"), FolderAccess::Blocked);
    CHECK(memo.size() == 0);
    CHECK(accessOf(memo.get(QString(), QStringLiteral("/sdcard/Android/data"))) ==
          accessOf(FolderAccess::Unknown));
}
