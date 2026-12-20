// SPDX-FileCopyrightText: 2026 Andy Stewart
// SPDX-FileCopyrightText: 2026 zhudatou630
// SPDX-License-Identifier: GPL-3.0-only

#include "theme.h"

#include <QDir>
#include <QFile>
#include <QHash>
#include <QJsonDocument>
#include <QJsonValue>
#include <QProcess>
#include <QRegularExpression>

namespace {
QByteArray readFile(const QString &path) {
  QFile file(path);
  return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

// `key = value` lines as "section.key", where keys before any [section]
// header use `section`; comments are skipped.
QHash<QString, QString> parse(const QByteArray &toml, QString section = {}) {
  static const QRegularExpression header(QStringLiteral("^\\[([A-Za-z0-9_-]+)\\]"));
  static const QRegularExpression comment(QStringLiteral("\\s+#.*$"));
  QHash<QString, QString> values;
  for (const QByteArray &raw : toml.split('\n')) {
    const QString line = QString::fromUtf8(raw).trimmed();
    if (const auto match = header.match(line); match.hasMatch()) {
      section = match.captured(1);
      continue;
    }
    const qsizetype equals = line.indexOf(QLatin1Char('='));
    if (equals <= 0 || line.startsWith(QLatin1Char('#')))
      continue;
    QString value = line.mid(equals + 1).trimmed();
    if (value.startsWith(QLatin1Char('"')) || value.startsWith(QLatin1Char('\'')))
      value = value.mid(1, value.indexOf(value.front(), 1) - 1);
    else
      value.remove(comment);
    const QString key = line.left(equals).trimmed();
    values.insert(section.isEmpty() ? key : section + QLatin1Char('.') + key, value);
  }
  return values;
}

// Omarchy writes #RRGGBBAA with the alpha last, and Hyprland's rgba(RRGGBBAA).
// shortcut: no decimal rgb(r,g,b) form, add it if a theme ships one.
QColor parseColor(QString value) {
  static const QRegularExpression hyprland(
      QStringLiteral("^rgba?\\(([0-9a-fA-F]{6}(?:[0-9a-fA-F]{2})?)\\)$"));
  if (const auto match = hyprland.match(value); match.hasMatch())
    value = QLatin1Char('#') + match.captured(1);
  if (value.size() == 9 && value.startsWith(QLatin1Char('#')))
    value = QLatin1Char('#') + value.right(2) + value.mid(1, 6);
  return QColor(value);
}

QColor mix(const QColor &base, const QColor &over, qreal amount) {
  return QColor::fromRgbF(base.redF() + (over.redF() - base.redF()) * amount,
                          base.greenF() + (over.greenF() - base.greenF()) * amount,
                          base.blueF() + (over.blueF() - base.blueF()) * amount);
}

// The shell's decoration:rounding; a missing Hyprland or a stuck hyprctl
// keeps the previous radius without holding up startup.
int hyprlandRounding(int fallback) {
  if (qEnvironmentVariableIsEmpty("HYPRLAND_INSTANCE_SIGNATURE"))
    return fallback;
  QProcess hyprctl;
  hyprctl.start(QStringLiteral("hyprctl"),
                {QStringLiteral("-j"), QStringLiteral("getoption"),
                 QStringLiteral("decoration:rounding")});
  if (!hyprctl.waitForFinished(250)) {
    hyprctl.kill();
    hyprctl.waitForFinished(1000);
    return fallback;
  }
  const QJsonValue rounding =
      QJsonDocument::fromJson(hyprctl.readAllStandardOutput())[QStringLiteral("int")];
  return rounding.isDouble() && rounding.toInt() >= 0 ? rounding.toInt() : fallback;
}
} // namespace

Theme::Theme(QObject *parent) : QObject(parent) { reload(); }

void Theme::reload() {
  const QString theme =
      QDir::homePath() + QStringLiteral("/.local/state/omarchy/current/theme/");
  m_radius = hyprlandRounding(m_radius);
  load(readFile(theme + QStringLiteral("colors.toml")),
       QFile::exists(theme + QStringLiteral("light.mode")),
       readFile(theme + QStringLiteral("shell.popups.toml")),
       readFile(theme + QStringLiteral("shell.menu.toml")),
       readFile(theme + QStringLiteral("shell.toml")),
       readFile(QDir::homePath() + QStringLiteral("/.config/omarchy/shell.toml")));
}

void Theme::load(const QByteArray &colorsToml, bool lightModeFile,
                 const QByteArray &popupsToml, const QByteArray &menuToml,
                 const QByteArray &shellToml, const QByteArray &userShellToml) {
  const auto values = parse(colorsToml);
  // Light or dark follows omarchy-theme-color's order: `mode`, legacy
  // `theme_type`, a light.mode file, then the background's lightness.
  // Without a theme the toolbar is dark.
  const QColor background(values.value(QStringLiteral("background")));
  m_dark = !background.isValid() || background.lightnessF() < 0.5;
  if (lightModeFile)
    m_dark = false;
  for (const QString &key : {QStringLiteral("theme_type"), QStringLiteral("mode")}) {
    const QString mode = values.value(key);
    if (mode == QStringLiteral("dark") || mode == QStringLiteral("light"))
      m_dark = mode == QStringLiteral("dark");
  }
  const auto paletteColor = [&values](const QString &key, const QColor &fallback) {
    const QColor value(values.value(key));
    return value.isValid() ? value : fallback;
  };
  const QColor paletteBackground =
      paletteColor(QStringLiteral("background"), QColor(m_dark ? "#222b36" : "#ffffff"));
  const QColor paletteForeground =
      paletteColor(QStringLiteral("foreground"), QColor(m_dark ? "#e9f0f6" : "#26313d"));
  const QHash<QString, QColor> roles{
      {QStringLiteral("background"), paletteBackground},
      {QStringLiteral("foreground"), paletteForeground},
      {QStringLiteral("text"), paletteForeground},
      {QStringLiteral("accent"),
       paletteColor(QStringLiteral("accent"),
                    paletteColor(QStringLiteral("color4"), paletteForeground))},
      {QStringLiteral("transparent"), QColor(Qt::transparent)}};

  // As the shell merges them, the user's shell.toml over the theme's.
  auto shell = parse(popupsToml, QStringLiteral("popups"));
  shell.insert(parse(menuToml, QStringLiteral("menu")));
  shell.insert(parse(shellToml));
  shell.insert(parse(userShellToml));
  // The shell's flatColor: a gradient's first stop, following references
  // such as `hyprland.active-border` to other keys or palette roles. An
  // `-alpha` companion sets the opacity.
  const auto color = [&](const QString &key, const QColor &fallback) {
    QColor result = fallback;
    QString token = shell.value(key);
    for (int hop = 0; !token.isEmpty() && hop < 8; ++hop) {
      token = token.section(QLatin1Char(' '), 0, 0, QString::SectionSkipEmpty);
      const QString role = token.toLower();
      if (shell.contains(role) && role.contains(QLatin1Char('.'))) {
        token = shell.value(role);
        continue;
      }
      const QColor value = roles.contains(role) ? roles.value(role) : parseColor(token);
      if (value.isValid())
        result = value;
      break;
    }
    bool number = false;
    const qreal alpha = shell.value(key + QStringLiteral("-alpha")).toDouble(&number);
    if (number)
      result.setAlphaF(qBound(0.0, alpha, 1.0));
    return result;
  };
  m_background = color(QStringLiteral("popups.background"), paletteBackground);
  m_foreground = color(QStringLiteral("popups.text"), paletteForeground);
  m_border = color(QStringLiteral("popups.border"), mix(m_background, m_foreground, 0.2));
  m_selected = color(QStringLiteral("menu.selected-background"),
                     mix(m_background, m_foreground, 0.25));
  m_selectedText = color(QStringLiteral("menu.selected-text"), m_foreground);
  // [style] is the shell's legacy name for [controls].
  bool number = false;
  const qreal hover =
      shell.value(QStringLiteral("controls.hover-cursor-fill-alpha"),
                  shell.value(QStringLiteral("style.hover-cursor-fill-alpha")))
          .toDouble(&number);
  m_hoverAlpha = number ? qBound(0.0, hover, 1.0) : 0.08;
  emit changed();
}
