// SPDX-FileCopyrightText: 2026 zhudatou630
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include <QColor>
#include <QObject>

// The toolbar shares the Omarchy shell's popup and menu colors.
class Theme final : public QObject {
  Q_OBJECT
  Q_PROPERTY(QColor background READ background NOTIFY changed)
  Q_PROPERTY(QColor foreground READ foreground NOTIFY changed)
  Q_PROPERTY(QColor border READ border NOTIFY changed)
  Q_PROPERTY(QColor selected READ selected NOTIFY changed)
  Q_PROPERTY(QColor selectedText READ selectedText NOTIFY changed)
  Q_PROPERTY(int radius READ radius CONSTANT)

public:
  explicit Theme(QObject *parent = nullptr);
  // Reads ~/.local/state/omarchy/current/theme again.
  void reload();
  // The files' text; lightModeFile is whether light.mode exists. The shell's
  // shell.popups.toml and shell.menu.toml win over colors.toml.
  void load(const QByteArray &colorsToml, bool lightModeFile,
            const QByteArray &popupsToml = {}, const QByteArray &menuToml = {});
  QColor background() const { return m_background; }
  QColor foreground() const { return m_foreground; }
  QColor border() const { return m_border; }
  QColor selected() const { return m_selected; }
  QColor selectedText() const { return m_selectedText; }
  int radius() const { return 6; }
  bool dark() const { return m_dark; }

signals:
  void changed();

private:
  QColor m_background, m_foreground, m_border, m_selected, m_selectedText;
  bool m_dark = true;
};
