// SPDX-License-Identifier: GPL-3.0-or-later
#include <satip/version.h>

#include <QCommandLineParser>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSurfaceFormat>
#include <QTimer>

#include <atomic>
#include <csignal>

#include <clocale>

namespace {

std::atomic<bool> quitRequested{false};

void onQuitSignal(int)
{
    quitRequested = true;
}

}

int main(int argc, char *argv[])
{
    // mpv renders with OpenGL, so Qt Quick has to use it too.
    QQuickWindow::setGraphicsApi(QSGRendererInterface::OpenGL);
#ifdef Q_OS_MACOS
    // Without this macOS hands out a legacy 2.1 context.
    QSurfaceFormat format = QSurfaceFormat::defaultFormat();
    format.setVersion(4, 1);
    format.setProfile(QSurfaceFormat::CoreProfile);
    QSurfaceFormat::setDefaultFormat(format);
#endif

    QGuiApplication app(argc, argv);
    QGuiApplication::setApplicationName(QStringLiteral("qsatip"));
    QGuiApplication::setOrganizationName(QStringLiteral("qsatip"));
    QGuiApplication::setApplicationVersion(satip::version());
    // libmpv needs the C locale for numbers.
    std::setlocale(LC_NUMERIC, "C");

    QCommandLineParser parser;
    parser.addHelpOption();
    parser.addVersionOption();
    const QCommandLineOption server(QStringLiteral("server"),
                                    QStringLiteral("Add a server by address (IP, host:port or desc.xml URL)."),
                                    QStringLiteral("address"));
    parser.addOption(server);
    parser.process(app);
    app.setProperty("extraServers", parser.values(server));

    // Ctrl+C and SIGTERM end the app normally, so the stream gets its TEARDOWN.
    std::signal(SIGINT, onQuitSignal);
    std::signal(SIGTERM, onQuitSignal);
    QTimer quitCheck;
    QObject::connect(&quitCheck, &QTimer::timeout, &app, [] {
        if (quitRequested)
            QCoreApplication::quit();
    });
    quitCheck.start(200);

    QQmlApplicationEngine engine;
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app,
                     [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    engine.loadFromModule("QSatip", "Main");

    return app.exec();
}
