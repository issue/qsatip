// SPDX-License-Identifier: GPL-3.0-or-later
#include "commands.h"

#include <satip/version.h>

#include <QCoreApplication>
#include <QTextStream>

namespace {

void usage(QTextStream &out)
{
    out << "Usage: satip-cli <command> [options]\n\n"
           "Commands:\n"
           "  discover   Find SAT>IP servers\n"
           "  tune       Tune a server and record the stream\n"
           "  si         Show the PSI/SI tables of a recording\n\n"
           "Run 'satip-cli <command> --help' for the options of a command.\n";
}

}

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("satip-cli"));
    QCoreApplication::setApplicationVersion(satip::version());

    QStringList args = app.arguments();
    const QString command = args.value(1);
    QTextStream out(stdout);
    QTextStream err(stderr);

    if (command.isEmpty() || command == u"-h" || command == u"--help" || command == u"help") {
        usage(command.isEmpty() ? err : out);
        return command.isEmpty() ? 2 : 0;
    }
    if (command == u"-v" || command == u"--version") {
        out << "satip-cli " << satip::version() << '\n';
        return 0;
    }

    // Leave the program name in front so QCommandLineParser sees a normal argv.
    args.removeAt(1);
    args[0] = QStringLiteral("satip-cli ") + command;

    if (command == u"discover")
        return runDiscover(app, args);
    if (command == u"tune")
        return runTune(app, args);
    if (command == u"si")
        return runSi(app, args);

    err << "Unknown command: " << command << "\n\n";
    usage(err);
    return 2;
}
