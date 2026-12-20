// SPDX-FileCopyrightText: 2026 zhudatou630
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include <QColor>
#include <QObject>

// The toolbar shares the Omarchy shell's popup and menu colors and Hyprland's
// corner rounding.
class Theme final : public QObject {
  Q_OBJECT
  Q_PROPERTY(QColor background READ background NOTIFY changed)
  Q_PROPERTY(QColor foreground READ foreground NOTIFY changed)
  Q_PROPERTY(QColor border READ border NOTIFY changed)
  Q_PROPERTY(QColor selected READ selected NOTIFY changed)
  Q_PROPERTY(QColor selectedText READ selectedText NOTIFY changed)
  Q_PROPERTY(qreal hoverAlpha READ hoverAlpha NOTIFY changed)
  Q_PROPERTY(int radius READ radius NOTIFY changed)

public:
  explicit Theme(QObject *parent = nullptr);
  // Reads ~/.local/state/omarchy/current/theme, ~/.config/omarchy/shell.toml
  // and Hyprland's decoration:rounding again.
  void reload();
  // The files' text; lightModeFile is whether light.mode exists. Later files
  // win: colors.toml, the legacy shell.popups.toml and shell.menu.toml, the
  // theme's shell.toml, then the user's shell.toml.
  void load(const QByteArray &colorsToml, bool lightModeFile,
            const QByteArray &popupsToml = {}, const QByteArray &menuToml = {},
            const QByteArray &shellToml = {}, const QByteArray &userShellToml = {});
  QColor background() const { return m_background; }
  QColor foreground() const { return m_foreground; }
  QColor border() const { return m_border; }
  QColor selected() const { return m_selected; }
  QColor selectedText() const { return m_selectedText; }
  // The shell's hover fill opacity over the foreground.
  qreal hoverAlpha() const { return m_hoverAlpha; }
  int radius() const { return m_radius; }
  bool dark() const { return m_dark; }

signals:
  void changed();

private:
  QColor m_background, m_foreground, m_border, m_selected, m_selectedText;
  qreal m_hoverAlpha = 0.08;
  // Outside Hyprland the toolbar keeps its own rounding.
  int m_radius = 6;
  bool m_dark = true;
};
