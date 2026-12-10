#include "RunRecord.h"

#include <gs/base/BuildInfo.h>

#include <QDateTime>
#include <QFile>
#include <QString>

#include <format>
#include <string_view>
#include <utility>

namespace gs::app {

namespace {

constexpr qsizetype kMostRecordBytes = 4096;

QString stamp()
{
    return QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"));
}

}

RunRecord::RunRecord(std::filesystem::path file) : m_file(std::move(file))
{
    QFile input(QString::fromStdWString(m_file.wstring()));
    if (input.open(QIODevice::ReadOnly)) {
        const QString previous = QString::fromUtf8(input.read(kMostRecordBytes));
        input.close();
        // Only a run that said where it started and never said it was done counts: a half-written or
        // foreign file is not a crash, and saying it was would send the user looking for nothing.
        const qsizetype started = previous.indexOf(QStringLiteral("started "));
        if (started >= 0 && !previous.contains(QStringLiteral("ended cleanly"))) {
            const qsizetype end = previous.indexOf(u'\n', started);
            m_unclean = previous.mid(started, end < 0 ? -1 : end - started).toStdString();
        }
    }
    write(std::format("started {}\nversion {}\n", stamp().toStdString(), buildInfo().version));
}

void RunRecord::close()
{
    if (m_closed) {
        return;
    }
    m_closed = true;
    write(std::format("ended cleanly {}\n", stamp().toStdString()));
}

void RunRecord::write(std::string_view text) const
{
    QFile output(QString::fromStdWString(m_file.wstring()));
    if (!output.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return;
    }
    output.write(text.data(), static_cast<qint64>(text.size()));
}

}
