// SPDX-License-Identifier: GPL-3.0-or-later
#include <satip/version.h>

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QTextStream>

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("satip-cli"));
    QCoreApplication::setApplicationVersion(satip::version());

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("SAT>IP client tool"));
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addPositionalArgument(QStringLiteral("command"), QStringLiteral("Command to run."));
    parser.process(app);

    const QStringList args = parser.positionalArguments();
    if (args.isEmpty()) {
        parser.showHelp(1);
    }

    QTextStream(stderr) << "Unknown command: " << args.first() << '\n';
    return 1;
}
