// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include "logfile.h"

#include <satip/version.h>

#include <QCommandLineParser>
#include <QLoggingCategory>
#include <QSettings>
#include <QGuiApplication>
#include <QIcon>
#ifdef QSATIP_WIDGETS
#include <QApplication>
#endif
#include <QLibraryInfo>
#include <QLocale>
#include <QTranslator>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QtQml/qqmlextensionplugin.h>
#include <QQuickWindow>
#include <QTimer>

#include <atomic>
#include <csignal>

Q_IMPORT_QML_PLUGIN(QSatipStylePlugin)


namespace {

std::atomic<bool> quitRequested{false};

// For bug reports: debug output of the satip and app categories, and a file.
void setUpLogging()
{
    QSettings settings;
    if (settings.value(QStringLiteral("log/debug")).toBool())
        QLoggingCategory::setFilterRules(QStringLiteral("satip.*.debug=true\nqsatip.*.debug=true"));
    if (settings.value(QStringLiteral("log/file")).toBool())
        writeLogFile(true);
}

void onQuitSignal(int)
{
    quitRequested = true;
}

}

int main(int argc, char *argv[])
{
#ifdef QSATIP_WIDGETS
    QApplication app(argc, argv);
#else
    QGuiApplication app(argc, argv);
#endif
    QGuiApplication::setWindowIcon(QIcon(QStringLiteral(":/icons/qsatip-256.png")));
    QGuiApplication::setApplicationName(QStringLiteral("qsatip"));
    QGuiApplication::setOrganizationName(QStringLiteral("qsatip"));
    QGuiApplication::setApplicationDisplayName(QStringLiteral("QSatIP"));
    QGuiApplication::setApplicationVersion(satip::version());
    setUpLogging();

    // Language: the setting, else the system's. English needs no file.
    const QString language = QSettings().value(QStringLiteral("ui/language")).toString();
    const QLocale locale = language.isEmpty() ? QLocale::system() : QLocale(language);
    QTranslator appTranslator;
    QTranslator qtTranslator;
    if (appTranslator.load(locale, QStringLiteral("qsatip"), QStringLiteral("_"), QStringLiteral(":/i18n"))) {
        QGuiApplication::installTranslator(&appTranslator);
        // Qt's own texts (standard buttons, file dialogs): built in, else Qt's folder.
        if (qtTranslator.load(locale, QStringLiteral("qtbase"), QStringLiteral("_"), QStringLiteral(":/i18n"))
            || qtTranslator.load(locale, QStringLiteral("qt"), QStringLiteral("_"), QLibraryInfo::path(QLibraryInfo::TranslationsPath)))
            QGuiApplication::installTranslator(&qtTranslator);
    }
    if (!language.isEmpty())
        QLocale::setDefault(locale);

    QCommandLineParser parser;
    parser.addHelpOption();
    parser.addVersionOption();
    const QCommandLineOption server(QStringLiteral("server"),
                                    QStringLiteral("Add a server by address (IP, host:port or desc.xml URL)."),
                                    QStringLiteral("address"));
    parser.addOption(server);
    const QCommandLineOption tv(QStringLiteral("tv"), QStringLiteral("Start in TV mode: full screen, for a remote."));
    parser.addOption(tv);
    const QCommandLineOption hidden(QStringLiteral("hidden"),
                                    QStringLiteral("Start in the tray without a window, e.g. to record at login."));
    parser.addOption(hidden);
    parser.process(app);
    app.setProperty("startHidden", parser.isSet(hidden));
    app.setProperty("extraServers", parser.values(server));
    app.setProperty("tvMode", parser.isSet(tv));

    // Ctrl+C and SIGTERM end the app normally, so the stream gets its TEARDOWN.
    std::signal(SIGINT, onQuitSignal);
    std::signal(SIGTERM, onQuitSignal);
    QTimer quitCheck;
    QObject::connect(&quitCheck, &QTimer::timeout, &app, [] {
        if (quitRequested)
            QCoreApplication::exit(0);
    });
    quitCheck.start(200);

    // One style everywhere, with the app's own light and dark palettes.
    if (qEnvironmentVariableIsEmpty("QT_QUICK_CONTROLS_STYLE"))
        QQuickStyle::setStyle(QStringLiteral("QSatipStyle"));

    QQmlApplicationEngine engine;
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app,
                     [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    engine.loadFromModule("QSatip", "Main");

    return app.exec();
}
