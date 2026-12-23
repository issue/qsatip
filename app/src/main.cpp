// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
#include <satip/version.h>

#include <QCommandLineParser>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QLoggingCategory>
#include <QMutex>
#include <QSettings>
#include <QStandardPaths>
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
#include <QQuickWindow>
#include <QSurfaceFormat>
#include <QTimer>

#include <atomic>
#include <csignal>

#include <clocale>

#ifdef Q_OS_WIN
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <GL/gl.h>
#endif

namespace {

#ifdef Q_OS_WIN
// Without a GPU driver (virtual machines, Windows on ARM without the OpenGL
// compatibility pack) Windows only has its OpenGL 1.1, and Qt Quick shows a
// white window. Checks for at least OpenGL 2.1 with a throwaway context.
bool desktopOpenGLUsable()
{
    WNDCLASSW wc = {};
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"qsatip-gl-probe";
    RegisterClassW(&wc);
    HWND window = CreateWindowExW(0, wc.lpszClassName, L"", WS_OVERLAPPEDWINDOW, 0, 0, 1, 1, nullptr, nullptr,
                                  wc.hInstance, nullptr);
    if (!window)
        return true; // can't tell; let Qt try
    HDC dc = GetDC(window);
    PIXELFORMATDESCRIPTOR pfd = {};
    pfd.nSize = sizeof(pfd);
    pfd.nVersion = 1;
    pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    pfd.iPixelType = PFD_TYPE_RGBA;
    pfd.cColorBits = 32;
    bool usable = false;
    const int format = ChoosePixelFormat(dc, &pfd);
    if (format && SetPixelFormat(dc, format, &pfd)) {
        if (HGLRC context = wglCreateContext(dc)) {
            if (wglMakeCurrent(dc, context)) {
                // "major.minor[.release] [vendor text]"
                const QList<QByteArray> parts =
                    QByteArray(reinterpret_cast<const char *>(glGetString(GL_VERSION))).split(' ').value(0).split('.');
                const int major = parts.value(0).toInt();
                const int minor = parts.value(1).toInt();
                usable = major > 2 || (major == 2 && minor >= 1);
                wglMakeCurrent(nullptr, nullptr);
            }
            wglDeleteContext(context);
        }
    }
    ReleaseDC(window, dc);
    DestroyWindow(window);
    UnregisterClassW(wc.lpszClassName, wc.hInstance);
    return usable;
}
#endif

std::atomic<bool> quitRequested{false};

QFile *logFile = nullptr;
QtMessageHandler defaultHandler = nullptr;

void writeLog(QtMsgType type, const QMessageLogContext &context, const QString &message)
{
    static QMutex mutex;
    {
        QMutexLocker lock(&mutex);
        static const char *const names[] = {"debug", "warning", "critical", "fatal", "info"};
        const QString line = QStringLiteral("%1 %2 %3: %4\n")
                                 .arg(QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss.zzz")),
                                      QLatin1String(names[qBound(0, int(type), 4)]),
                                      QLatin1String(context.category ? context.category : "default"), message);
        logFile->write(line.toUtf8());
        logFile->flush();
    }
    defaultHandler(type, context, message);
}

// For bug reports: debug output of the satip and app categories, and a file.
void setUpLogging()
{
    QSettings settings;
    if (settings.value(QStringLiteral("log/debug")).toBool())
        QLoggingCategory::setFilterRules(QStringLiteral("satip.*.debug=true\nqsatip.*.debug=true"));
    if (!settings.value(QStringLiteral("log/file")).toBool())
        return;
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir().mkpath(dir);
    logFile = new QFile(dir + QStringLiteral("/qsatip.log"));
    if (!logFile->open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        delete logFile;
        logFile = nullptr;
        return;
    }
    defaultHandler = qInstallMessageHandler(writeLog);
}

void onQuitSignal(int)
{
    quitRequested = true;
}

}

int main(int argc, char *argv[])
{
    // mpv renders with OpenGL, so Qt Quick has to use it too.
    QQuickWindow::setGraphicsApi(QSGRendererInterface::OpenGL);
#ifdef Q_OS_WIN
    // Qt's software OpenGL (opengl32sw.dll) is slow, but better than nothing.
    const bool softwareGL = qEnvironmentVariableIsEmpty("QT_OPENGL") && !desktopOpenGLUsable();
    if (softwareGL)
        QCoreApplication::setAttribute(Qt::AA_UseSoftwareOpenGL);
#endif
#ifdef Q_OS_MACOS
    // Without this macOS hands out a legacy 2.1 context.
    QSurfaceFormat format = QSurfaceFormat::defaultFormat();
    format.setVersion(4, 1);
    format.setProfile(QSurfaceFormat::CoreProfile);
    QSurfaceFormat::setDefaultFormat(format);
#endif

#ifdef QSATIP_WIDGETS
    QApplication app(argc, argv);
#else
    QGuiApplication app(argc, argv);
#endif
    QGuiApplication::setWindowIcon(QIcon(QStringLiteral(":/icons/qsatip-256.png")));
    QGuiApplication::setApplicationName(QStringLiteral("qsatip"));
    QGuiApplication::setOrganizationName(QStringLiteral("qsatip"));
    QGuiApplication::setApplicationVersion(satip::version());
    setUpLogging();
#ifdef Q_OS_WIN
    if (softwareGL)
        qInfo("No usable OpenGL driver, using software rendering");
#endif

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
    // libmpv needs the C locale for numbers.
    std::setlocale(LC_NUMERIC, "C");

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
        QQuickStyle::setStyle(QStringLiteral("Fusion"));

    QQmlApplicationEngine engine;
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app,
                     [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    engine.loadFromModule("QSatip", "Main");

    return app.exec();
}
