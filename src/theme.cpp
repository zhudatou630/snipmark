// SPDX-FileCopyrightText: 2026 Andy Stewart
// SPDX-FileCopyrightText: 2026 zhudatou630
// SPDX-License-Identifier: GPL-3.0-only

#include "theme.h"

#include <QDir>
#include <QFile>
#include <QHash>

namespace {
QByteArray readFile(const QString &path) {
  QFile file(path);
  return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

// Flat `key = "value"` lines; sections and comments are skipped.
QHash<QString, QString> parse(const QByteArray &toml) {
  QHash<QString, QString> values;
  for (const QByteArray &raw : toml.split('\n')) {
    const QString line = QString::fromUtf8(raw).trimmed();
    const qsizetype equals = line.indexOf(QLatin1Char('='));
    if (equals > 0 && !line.startsWith(QLatin1Char('#')))
      values.insert(line.left(equals).trimmed(),
                    line.mid(equals + 1).trimmed().remove(QLatin1Char('"')));
  }
  return values;
}

QColor mix(const QColor &base, const QColor &over, qreal amount) {
  return QColor::fromRgbF(base.redF() + (over.redF() - base.redF()) * amount,
                          base.greenF() + (over.greenF() - base.greenF()) * amount,
                          base.blueF() + (over.blueF() - base.blueF()) * amount);
}
} // namespace

Theme::Theme(QObject *parent) : QObject(parent) { reload(); }

void Theme::reload() {
  const QString theme =
      QDir::homePath() + QStringLiteral("/.local/state/omarchy/current/theme/");
  load(readFile(theme + QStringLiteral("colors.toml")),
       QFile::exists(theme + QStringLiteral("light.mode")),
       readFile(theme + QStringLiteral("shell.popups.toml")),
       readFile(theme + QStringLiteral("shell.menu.toml")));
}

void Theme::load(const QByteArray &colorsToml, bool lightModeFile,
                 const QByteArray &popupsToml, const QByteArray &menuToml) {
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
  const auto popups = parse(popupsToml);
  const auto menu = parse(menuToml);
  const auto color = [](const QHash<QString, QString> &from, const QString &key,
                        const QColor &fallback) {
    const QColor value(from.value(key));
    return value.isValid() ? value : fallback;
  };
  m_background = color(popups, QStringLiteral("background"),
                       color(values, QStringLiteral("background"),
                             QColor(m_dark ? "#222b36" : "#ffffff")));
  m_foreground = color(popups, QStringLiteral("text"),
                       color(values, QStringLiteral("foreground"),
                             QColor(m_dark ? "#e9f0f6" : "#26313d")));
  m_border = color(popups, QStringLiteral("border"), mix(m_background, m_foreground, 0.2));
  m_selected = color(menu, QStringLiteral("selected-background"),
                     mix(m_background, m_foreground, 0.25));
  m_selectedText = color(menu, QStringLiteral("selected-text"), m_foreground);
  emit changed();
}
