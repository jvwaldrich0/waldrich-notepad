// SPDX-License-Identifier: GPL-3.0-or-later
#include "recent.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QSettings>
#include <algorithm>

using namespace Qt::StringLiterals;

QList<Found> RecentFiles::recent(int most) const
{
    const QSettings settings;
    const QStringList paths = settings.value("recent"_L1).toStringList(), times = settings.value("recentTimes"_L1).toStringList();
    const QString home = QDir::homePath() + u'/';
    QList<Found> out;
    for (int i = 0; i < qMin<qsizetype>(most, paths.size()); ++i) {
        const QFileInfo file(paths[i]);
        const QString folder = file.path() + u'/';
        out << Found{.id = paths[i], .title = file.fileName(), .subtitle = QDir::cleanPath(folder.startsWith(home) ? u"~/"_s + folder.sliced(home.size()) : folder), .time = times.value(i).toLongLong()};
    }
    return out;
}

QList<Found> RecentFiles::match(const QString &words, int most) const
{
    const QStringList all = words.split(u' ');
    QList<Found> out = recent(INT_MAX);
    out.removeIf([&](const Found &one) { return !std::ranges::all_of(all, [&](const QString &word) { return one.title.contains(word, Qt::CaseInsensitive); }); });
    for (Found &one : out)
        one.close = one.title.startsWith(words, Qt::CaseInsensitive);
    std::ranges::stable_partition(out, &Found::close);
    return out.first(qMin<qsizetype>(most, out.size()));
}

void RecentFiles::run(const QString &id, const QString &, const QString &token)
{
    if (!QSettings().value("recent"_L1).toStringList().contains(id))
        return;
    QProcess app; // the window that runs takes the file, or this one stays
    app.setProgram(QCoreApplication::applicationFilePath());
    app.setArguments({id});
    if (!token.isEmpty()) {
        auto environment = QProcessEnvironment::systemEnvironment();
        environment.insert(u"XDG_ACTIVATION_TOKEN"_s, token);
        app.setProcessEnvironment(environment);
    }
    app.startDetached();
}
