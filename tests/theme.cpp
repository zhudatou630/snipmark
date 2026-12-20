// SPDX-FileCopyrightText: 2026 zhudatou630
// SPDX-License-Identifier: GPL-3.0-only

#include "theme.h"

#include <QTest>

class ThemeTest : public QObject {
  Q_OBJECT

private slots:
  void readsColors() {
    Theme theme;
    theme.load("# comment\nbackground = \"#1E1E1E\"\nforeground = \"#E5E5E7\"\n"
               "accent = \"#A1A1A6\"\n",
               false);
    QVERIFY(theme.dark());
    QCOMPARE(theme.background(), QColor("#1e1e1e"));
    QCOMPARE(theme.foreground(), QColor("#e5e5e7"));
  }

  void shellSurfacesWin() {
    Theme theme;
    theme.load("background = \"#1E1E1E\"\nforeground = \"#E5E5E7\"\n", false,
               "background = \"#2C2C2E\"\ntext = \"#E5E5E7\"\nborder = \"#48484A\"\n",
               "[menu]\nselected-background = \"#5A5A5E\"\nselected-text = \"#FFFFFF\"\n");
    QCOMPARE(theme.background(), QColor("#2c2c2e"));
    QCOMPARE(theme.border(), QColor("#48484a"));
    QCOMPARE(theme.selected(), QColor("#5a5a5e"));
    QCOMPARE(theme.selectedText(), QColor("#ffffff"));
    // Without the shell's files they are blends of colors.toml.
    theme.load("background = \"#000000\"\nforeground = \"#ffffff\"\n", false);
    QCOMPARE(theme.background(), QColor("#000000"));
    QCOMPARE(theme.border().name(), QColor::fromRgbF(0.2, 0.2, 0.2).name());
    QCOMPARE(theme.selectedText(), QColor("#ffffff"));
  }

  void detectsLightOrDark() {
    Theme theme;
    theme.load("background = \"#fafafa\"", false);
    QVERIFY(!theme.dark());
    theme.load("background = \"#101010\"", true);
    QVERIFY(!theme.dark());
    theme.load("theme_type = \"dark\"\nbackground = \"#fafafa\"", true);
    QVERIFY(theme.dark());
    // `mode` wins over the legacy key.
    theme.load("mode = \"light\"\ntheme_type = \"dark\"", false);
    QVERIFY(!theme.dark());
  }

  void fallsBackWithoutTheme() {
    Theme theme;
    theme.load({}, false);
    QVERIFY(theme.dark());
    QCOMPARE(theme.background(), QColor("#222b36"));
    theme.load("mode = \"light\"", false);
    QCOMPARE(theme.background(), QColor("#ffffff"));
    QCOMPARE(theme.foreground(), QColor("#26313d"));
  }
};

QTEST_GUILESS_MAIN(ThemeTest)
#include "theme.moc"
