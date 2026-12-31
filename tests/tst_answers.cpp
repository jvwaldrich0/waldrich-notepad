// SPDX-License-Identifier: GPL-3.0-or-later
// The search of the desktop finds the recent files with the window closed: the real program, started by a bus of its own.
#include "answers.h"

#include <KRunner/ResultsModel>
#include <KRunner/RunnerManager>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusReply>
#include <QDBusMetaType>
#include <QDir>
#include <QGuiApplication>
#include <QProcess>
#include <QSettings>
#include <QTemporaryDir>
#include <QTest>
#include <signal.h>

using namespace Qt::StringLiterals;

static const QString App = u"lu.waldrich.Notepad"_s, Search = App + u".Search"_s;

static QDBusMessage ask(const QString &interface, const QString &method, const QVariantList &arguments = {})
{
    auto message = QDBusMessage::createMethodCall(Search, u"/runner"_s, interface, method);
    message.setArguments(arguments);
    return QDBusConnection::sessionBus().call(message);
}
static auto match(const QString &query) { return QDBusReply<QList<RemoteMatch>>(ask(u"org.kde.krunner1"_s, u"Match"_s, {query})).value(); }
static auto recent(int limit) { return QDBusReply<QList<RemoteRecent>>(ask(u"lu.waldrich.App1"_s, u"Recent"_s, {limit})).value(); }
static void run(const QString &id) { ask(u"org.kde.krunner1"_s, u"Run"_s, {id, QString()}); }
static bool there(const QString &name) { return QDBusConnection::sessionBus().interface()->isServiceRegistered(name); }

class TestAnswers : public QObject
{
    Q_OBJECT
    const QString m_home = QDir::homePath();

    static void keep(const QStringList &paths, const QStringList &times)
    {
        QSettings settings(u"waldrich-notepad"_s, u"waldrich-notepad"_s);
        settings.setValue("recent"_L1, paths);
        settings.setValue("recentTimes"_L1, times);
    }

private Q_SLOTS:
    void initTestCase()
    {
        qDBusRegisterMetaType<RemoteMatch>();
        qDBusRegisterMetaType<QList<RemoteMatch>>();
        qDBusRegisterMetaType<RemoteRecent>();
        qDBusRegisterMetaType<QList<RemoteRecent>>();
        keep({u"/gone/My invoices.md"_s, m_home + u"/Papers/invoice 7.txt"_s, u"/srv/other.txt"_s}, {u"300"_s, u"200"_s});
    }
    void krunner()
    {
        KRunner::ResultsModel model;
        model.runnerManager()->setAllowedRunners({App});
        const auto find = [&](const QString &query) {
            model.setQueryString(query);
            return QTest::qWaitFor([&] { return !model.querying(); });
        };
        QVERIFY(find(u"i"_s));
        QCOMPARE(model.rowCount(), 0);
        QVERIFY(!there(Search)); // nothing runs before there is something to answer
        QVERIFY(find(u"inv"_s));
        QCOMPARE(model.rowCount(), 2);
        const auto best = model.getQueryMatch(model.index(0, 0));
        QCOMPARE(best.text(), u"invoice 7.txt"_s);
        QCOMPARE(best.subtext(), u"~/Papers"_s);
        QCOMPARE(best.matchCategory(), u"Notepad"_s);
        QCOMPARE(best.iconName(), App);
        QVERIFY(there(Search));
        model.clear(); // the search is over
        QTRY_VERIFY_WITH_TIMEOUT(!there(Search), 3000);
    }
    void byName()
    {
        QCOMPARE(match(u"INVOICE txt"_s).size(), 1);
        QCOMPARE(match(u"Papers"_s).size(), 0);
        QCOMPARE(match(u" o "_s).size(), 0);
        QCOMPARE(std::get<3>(match(u"other"_s).value(0)), 50);
        QCOMPARE(std::get<3>(match(u"ther"_s).value(0)), 30);
    }
    void recents()
    {
        const auto all = recent(10);
        QCOMPARE(all.size(), 3);
        QCOMPARE(all[0], RemoteRecent(u"/gone/My invoices.md"_s, u"My invoices.md"_s, u"/gone"_s, App, 300));
        QCOMPARE(std::get<4>(all[2]), 0); // from before the times were kept
        QCOMPARE(recent(1).size(), 1);
        QCOMPARE(recent(-1).size(), 0);
    }
    void open()
    {
        const QString path = m_home + u"/note.txt"_s;
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly) && file.write("x") == 1);
        file.close();
        run(path); // not one of the recent files
        QTest::qWait(500);
        QVERIFY(!there(App));
        keep({u"/srv/other.txt"_s, path}, {});
        run(path);
        QTRY_VERIFY_WITH_TIMEOUT(there(App), 20'000);
        QTRY_COMPARE(std::get<0>(recent(1).value(0)), path); // the window has it now
        QVERIFY(std::get<4>(recent(1).value(0)) > 0);
        ::kill(QDBusConnection::sessionBus().interface()->servicePid(App), SIGTERM);
        QTRY_VERIFY(!there(App));
    }
    void forgotten()
    {
        QSettings settings(u"waldrich-notepad"_s, u"waldrich-notepad"_s);
        settings.remove("recent"_L1);
        settings.sync();
        QCOMPARE(recent(10).size(), 0);
        QCOMPARE(match(u"note"_s).size(), 0);
    }
    void cleanupTestCase()
    {
        ask(u"org.kde.krunner1"_s, u"Teardown"_s);
        QTRY_VERIFY(!there(Search));
    }
};

int main(int argc, char *argv[])
{
    if (!qEnvironmentVariableIsSet("ANSWERS_HOME")) {
        QTemporaryDir home; // nothing of the person who runs this is read or written
        const auto put = [&](const QString &from, const QString &folder) {
            QFile in(from), out(home.filePath(folder) + from.section(u'/', -1));
            if (!QDir(home.path()).mkpath(folder) || !in.open(QIODevice::ReadOnly) || !out.open(QIODevice::WriteOnly))
                qFatal("%s can't be copied", qPrintable(from));
            out.write(in.readAll().replace(BIN_DIR "/", BUILD_DIR "/")); // the program that was just built
        };
        put(QStringLiteral(BUILD_DIR "/lu.waldrich.Notepad.Search.service"), u"data/dbus-1/services/"_s);
        put(QStringLiteral(BUILD_DIR "/krunner/lu.waldrich.Notepad.desktop"), u"data/krunner/dbusplugins/"_s);
        QDir(home.path()).mkdir(u"run"_s, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        for (const auto &[name, folder] : {std::pair("HOME", ""), {"XDG_CONFIG_HOME", "/config"}, {"XDG_DATA_HOME", "/data"}, {"XDG_STATE_HOME", "/state"}, {"XDG_CACHE_HOME", "/cache"}, {"XDG_RUNTIME_DIR", "/run"}, {"XDG_DATA_DIRS", "/none"}, {"ANSWERS_HOME", ""}})
            qputenv(name, home.path().toUtf8() + folder);
        qputenv("DBUS_SYSTEM_BUS_ADDRESS", "unix:path=/nonexistent");
        qputenv("QT_QPA_PLATFORM", "offscreen");
        QStringList arguments{u"--"_s};
        for (int i = 0; i < argc; ++i)
            arguments << QString::fromLocal8Bit(argv[i]);
        return QProcess::execute(u"dbus-run-session"_s, arguments);
    }
    QGuiApplication app(argc, argv);
    TestAnswers test;
    return QTest::qExec(&test, argc, argv);
}

#include "tst_answers.moc"
