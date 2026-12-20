// SPDX-FileCopyrightText: 2026 Andy Stewart
// SPDX-FileCopyrightText: 2026 zhudatou630
// SPDX-License-Identifier: GPL-3.0-only

#include "app.h"
#include "countdown.h"
#include "instancesocket.h"

#include <QCommandLineParser>
#include <QGuiApplication>
#include <QQmlExtensionPlugin>

Q_IMPORT_QML_PLUGIN(SnipmarkPlugin)

int main(int argc, char **argv) {
  // A running process takes later launches: it closes its overlay or
  // hides its pins from the new capture. Asking costs no Qt start-up.
  if (argc == 1 && forwardCaptureRequest(instanceSocketPath()))
    return 0;
  // fcitx's Qt module talks to fcitx5 over D-Bus and shows its own candidate
  // window, which a layer-shell overlay cannot host: typed keys vanish. The
  // compositor's text-input protocol reaches fcitx5 too, candidates included.
  if (qEnvironmentVariable("QT_IM_MODULE") == QStringLiteral("fcitx"))
    qputenv("QT_IM_MODULE", "wayland");
  // Some platform themes translate Qt's own --help text at startup.
  const QByteArray language = qgetenv("LANGUAGE");
  qputenv("LANGUAGE", "en");
  QGuiApplication app(argc, argv);
  if (language.isNull())
    qunsetenv("LANGUAGE");
  else
    qputenv("LANGUAGE", language);
  app.setQuitOnLastWindowClosed(false);
  app.setApplicationName(QStringLiteral("snipmark"));
  app.setOrganizationName(QStringLiteral("snipmark"));

  QCommandLineParser parser;
  parser.setApplicationDescription(QStringLiteral(
      "Capture and annotate screenshots on Hyprland."));
  parser.addHelpOption();
  const QCommandLineOption delayOption(
      QStringLiteral("delay"),
      QStringLiteral("Show a countdown before capturing (0-60 seconds)."),
      QStringLiteral("seconds"), QStringLiteral("0"));
  parser.addOption(delayOption);
  parser.process(app);
  bool delayValid = false;
  const int delay = parser.value(delayOption).toInt(&delayValid);
  if (!delayValid || delay < 0 || delay > 60) {
    qCritical() << "--delay must be an integer between 0 and 60 seconds.";
    return 1;
  }

  if (qEnvironmentVariable("XDG_SESSION_TYPE") != QStringLiteral("wayland") ||
      qEnvironmentVariableIsEmpty("HYPRLAND_INSTANCE_SIGNATURE")) {
    qCritical().noquote() << QStringLiteral(
        "Run this application in a Hyprland Wayland session.");
    return 1;
  }
  QString error;
  if (delay > 0 && !showCaptureCountdown(delay, &error)) {
    qCritical().noquote() << error;
    return 1;
  }
  // Plain launches asked above; one with options asks once they are valid.
  if (argc > 1 && forwardCaptureRequest(instanceSocketPath()))
    return 0;

  App snipmark;
  if (!snipmark.start())
    return 1;
  return app.exec();
}
