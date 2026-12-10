#include "PictureDrag.h"

#include <doctest/doctest.h>

#include <QColor>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QImage>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <system_error>

using gs::app::dragFileName;
using gs::app::pictureOf;
using gs::app::sweepDrags;

namespace {

class TemporaryFolder
{
public:
    TemporaryFolder()
        : m_path(std::filesystem::temp_directory_path() /
                 ("gs-picture-drag-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) +
                  "-" + std::to_string(s_next++)))
    {
        std::filesystem::create_directories(m_path);
    }
    ~TemporaryFolder()
    {
        std::error_code ignored;
        std::filesystem::remove_all(m_path, ignored);
    }
    TemporaryFolder(const TemporaryFolder&) = delete;
    TemporaryFolder& operator=(const TemporaryFolder&) = delete;

    [[nodiscard]] QString path() const { return QString::fromStdWString(m_path.wstring()); }

private:
    static inline std::atomic<int> s_next = 0;
    std::filesystem::path m_path;
};

// A grab whose pixels say which column and row they came from, so a crop can be checked against more
// than its size.
QImage marked(int width, int height)
{
    QImage image(width, height, QImage::Format_ARGB32);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            image.setPixel(x, y, qRgb(x % 256, y % 256, 0));
        }
    }
    return image;
}

}

TEST_CASE("a dragged picture is the picture and not the window around it")
{
    const QImage grab = marked(800, 600);
    const QImage picture = pictureOf(grab, QRectF(10.0, 50.0, 400.0, 300.0), 1.0);
    REQUIRE_FALSE(picture.isNull());
    CHECK(picture.size() == QSize(400, 300));
    // The top left pixel comes from where the picture starts in the window, not from its corner.
    CHECK(picture.pixel(0, 0) == qRgb(10, 50, 0));
    CHECK(picture.pixel(399, 299) == qRgb(409 % 256, 349 % 256, 0));
}

TEST_CASE("a picture is cropped in the pixels the window was drawn in")
{
    const QImage grab = marked(1600, 1200);
    const QImage picture = pictureOf(grab, QRectF(10.0, 50.0, 400.0, 300.0), 2.0);
    REQUIRE_FALSE(picture.isNull());
    CHECK(picture.size() == QSize(800, 600));
    CHECK(picture.pixel(0, 0) == qRgb(20, 100, 0));
}

TEST_CASE("a picture that reaches past the grab is cut at its edge")
{
    const QImage grab = marked(200, 200);
    const QImage picture = pictureOf(grab, QRectF(150.0, 150.0, 100.0, 100.0), 1.0);
    REQUIRE_FALSE(picture.isNull());
    CHECK(picture.size() == QSize(50, 50));
}

TEST_CASE("a picture that is not there yet is not dragged")
{
    CHECK(pictureOf(QImage(), QRectF(0.0, 0.0, 100.0, 100.0), 1.0).isNull());
    CHECK(pictureOf(marked(100, 100), QRectF(0.0, 0.0, 0.0, 0.0), 1.0).isNull());
    // Entirely outside the grab: an empty drag would still make a file, so it must be empty instead.
    CHECK(pictureOf(marked(100, 100), QRectF(300.0, 300.0, 50.0, 50.0), 1.0).isNull());
}

TEST_CASE("a dragged file's name is a name Windows can write")
{
    const QString name = dragFileName(QStringLiteral("192.168.1.5:5555"), 1700000000000LL);
    CHECK(name == QStringLiteral("192.168.1.5_5555-1700000000000.png"));
    CHECK_FALSE(name.contains(QLatin1Char(':')));
    CHECK_FALSE(name.contains(QLatin1Char('/')));
    CHECK(dragFileName(QStringLiteral("adb#1/2"), 7).endsWith(QStringLiteral(".png")));
    CHECK(dragFileName(QString(), 7) == QStringLiteral("phone-7.png"));
}

TEST_CASE("earlier drags are swept and a fresh one is left alone")
{
    const TemporaryFolder folder;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const auto write = [&folder](const QString& name, qint64 when) {
        const QString path = folder.path() + QLatin1Char('/') + name;
        QFile file(path);
        CHECK(file.open(QIODevice::WriteOnly));
        if (file.isOpen()) {
            file.write("png");
            CHECK(file.setFileTime(QDateTime::fromMSecsSinceEpoch(when), QFileDevice::FileModificationTime));
            file.close();
        }
        return path;
    };
    const QString old = write(QStringLiteral("old.png"), now - 2 * 60 * 60 * 1000);
    const QString fresh = write(QStringLiteral("fresh.png"), now - 60 * 1000);

    CHECK(sweepDrags(folder.path(), now, 60 * 60 * 1000) == 1);
    CHECK_FALSE(QFile::exists(old));
    CHECK(QFile::exists(fresh));
}

TEST_CASE("sweeping a folder that was never made is not an error")
{
    CHECK(sweepDrags(QStringLiteral("Z:/no-such-drag-folder"), QDateTime::currentMSecsSinceEpoch(), 1000) == 0);
}
