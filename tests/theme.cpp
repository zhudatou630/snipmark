// SPDX-FileCopyrightText: 2026 zhudatou630
// SPDX-License-Identifier: GPL-3.0-only

#include "theme.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

namespace {
bool write(const QString &path, const QByteArray &data) {
  QDir().mkpath(QFileInfo(path).path());
  QFile file(path);
  return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
}
} // namespace

class ThemeTest : public QObject {
  Q_OBJECT
  QTemporaryDir m_dir;

private slots:
  // A fake home and hyprctl keep the tests off the desktop's theme.
  void initTestCase() {
    QVERIFY(m_dir.isValid());
    QVERIFY(write(m_dir.filePath("hyprctl"),
                  "#!/bin/sh\n"
                  "[ \"$*\" = \"-j getoption decoration:rounding\" ] || exit 1\n"
                  "[ -e \"$HOME/slow\" ] && exec /usr/bin/sleep 5\n"
                  "exec /usr/bin/cat \"$HOME/rounding.json\"\n"));
    QVERIFY(QFile::setPermissions(m_dir.filePath("hyprctl"),
                                  QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
    qputenv("HOME", QFile::encodeName(m_dir.path()));
    qputenv("PATH", QFile::encodeName(m_dir.path()) + ":/usr/bin");
    qputenv("HYPRLAND_INSTANCE_SIGNATURE", "test");
  }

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

  void followsShellToml() {
    Theme theme;
    theme.load("background = \"#000000\"\nforeground = \"#ffffff\"\naccent = \"#ff0000\"\n",
               false, "text = \"#111111\"\nborder = \"#222222\"\n", {},
               "[hyprland]\nactive-border = \"rgba(33ccffee) rgba(00ff99ee) 45deg\"\n"
               "[popups]\nbackground = \"#123456\"\nbackground-alpha = 0.5 # half\n"
               "border = \"hyprland.active-border\"\n"
               "[menu]\nselected-background = \"foreground\"\n"
               "selected-background-alpha = 0.08\nselected-text = \"accent\"\n"
               "[controls]\nhover-cursor-fill-alpha = 0.12\n",
               "[popups]\nbackground = \"#abcdef\"\n");
    // The user's file wins over the theme's, which wins over the legacy files.
    QCOMPARE(theme.background().name(), QStringLiteral("#abcdef"));
    QVERIFY(qAbs(theme.background().alphaF() - 0.5) < 0.01);
    QCOMPARE(theme.foreground(), QColor("#111111"));
    QCOMPARE(theme.border().name(QColor::HexArgb), QStringLiteral("#ee33ccff"));
    QCOMPARE(theme.selected().name(), QStringLiteral("#ffffff"));
    QVERIFY(qAbs(theme.selected().alphaF() - 0.08) < 0.01);
    QCOMPARE(theme.selectedText(), QColor("#ff0000"));
    QCOMPARE(theme.hoverAlpha(), 0.12);
    // A dangling reference falls back; [style] is the legacy [controls].
    theme.load({}, false, {}, {},
               "[popups]\nborder = \"hyprland.missing\"\n"
               "[style]\nhover-cursor-fill-alpha = 0.2\n");
    Theme plain;
    plain.load({}, false);
    QCOMPARE(theme.border(), plain.border());
    QCOMPARE(theme.hoverAlpha(), 0.2);
    theme.load({}, false);
    QCOMPARE(theme.hoverAlpha(), 0.08);
  }

  void reloadsFilesAndRounding() {
    const QString theme = m_dir.filePath(".local/state/omarchy/current/theme/");
    QVERIFY(write(theme + "colors.toml", "background = \"#000000\"\n"));
    QVERIFY(write(theme + "shell.popups.toml", "border = \"#222222\"\n"));
    QVERIFY(write(theme + "shell.toml", "[popups]\nbackground = \"#101010\"\n"));
    QVERIFY(write(m_dir.filePath(".config/omarchy/shell.toml"),
                  "[menu]\nselected-text = \"#303030\"\n"));
    QVERIFY(write(m_dir.filePath("rounding.json"),
                  R"({"option": "decoration:rounding", "int": 0, "set": true })"));
    Theme loaded;
    QCOMPARE(loaded.radius(), 0);
    QCOMPARE(loaded.background(), QColor("#101010"));
    QCOMPARE(loaded.border(), QColor("#222222"));
    QCOMPARE(loaded.selectedText(), QColor("#303030"));

    QVERIFY(write(m_dir.filePath("rounding.json"), R"({"int": 10})"));
    loaded.reload();
    QCOMPARE(loaded.radius(), 10);
    // A broken or stuck hyprctl keeps the last radius, without a long wait.
    QVERIFY(write(m_dir.filePath("rounding.json"), "[]"));
    loaded.reload();
    QCOMPARE(loaded.radius(), 10);
    QVERIFY(write(m_dir.filePath("slow"), {}));
    QElapsedTimer timer;
    timer.start();
    loaded.reload();
    QVERIFY(timer.elapsed() < 2000);
    QCOMPARE(loaded.radius(), 10);
    QVERIFY(QFile::remove(m_dir.filePath("slow")));
    // Outside Hyprland the toolbar keeps its own rounding.
    qunsetenv("HYPRLAND_INSTANCE_SIGNATURE");
    QCOMPARE(Theme().radius(), 6);
    qputenv("HYPRLAND_INSTANCE_SIGNATURE", "test");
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
