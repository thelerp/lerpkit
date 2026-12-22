// LerpKit Theme Singleton, System Config Watcher & Semantic Color Palette.
#include "lerp/kit/LerpKit.hpp"
#include "lerp/kit/Components.hpp"
#include "IconThemeEngine.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QIcon>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTextStream>
#include <QTimer>

namespace lerp::kit {

namespace {

QString readGtkIconThemeSetting(const QString& filePath) {
  QFile f(filePath);
  if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return {};
  QTextStream in(&f);
  while (!in.atEnd()) {
    const QString line = in.readLine().trimmed();
    if (line.startsWith(QLatin1String("gtk-icon-theme-name"))) {
      const int eq = line.indexOf(QLatin1Char('='));
      if (eq > 0) {
        QString val = line.mid(eq + 1).trimmed();
        if (val.size() >= 2 && ((val.startsWith(QLatin1Char('"')) && val.endsWith(QLatin1Char('"'))) ||
                                (val.startsWith(QLatin1Char('\'')) && val.endsWith(QLatin1Char('\''))))) {
          val = val.mid(1, val.size() - 2);
        }
        if (!val.isEmpty()) return val;
      }
    }
  }
  return {};
}

} // namespace

// Theme
Theme& Theme::instance() {
  static Theme* s_theme = nullptr;
  if (!s_theme) {
    s_theme = new Theme();
    if (auto* app = QCoreApplication::instance()) {
      s_theme->setParent(app);
      QObject::connect(app, &QObject::destroyed, []() { s_theme = nullptr; });
    }
  }
  return *s_theme;
}

Theme::Theme() {
  const QString cfgHome = qEnvironmentVariableIsSet("XDG_CONFIG_HOME")
      ? qEnvironmentVariable("XDG_CONFIG_HOME")
      : (QDir::homePath() + QStringLiteral("/.config"));
  m_colorsPath = cfgHome + QStringLiteral("/lerp/theme/colors.json");
  m_configPath = cfgHome + QStringLiteral("/lerp/config.json");
  reloadFromSystemConfig();
  setupConfigWatcher();
}

void Theme::setupConfigWatcher() {
  if (m_colorsPath.isEmpty()) return;
  m_watcher = new QFileSystemWatcher(this);
  const QString colorsDir = QFileInfo(m_colorsPath).absolutePath();
  const QString configDir = QFileInfo(m_configPath).absolutePath();
  if (QDir(colorsDir).exists()) m_watcher->addPath(colorsDir);
  if (QDir(configDir).exists() && configDir != colorsDir) m_watcher->addPath(configDir);
  if (QFile::exists(m_colorsPath)) m_watcher->addPath(m_colorsPath);
  if (QFile::exists(m_configPath)) m_watcher->addPath(m_configPath);

  const QString cfgHome = qEnvironmentVariableIsSet("XDG_CONFIG_HOME")
      ? qEnvironmentVariable("XDG_CONFIG_HOME")
      : (QDir::homePath() + QStringLiteral("/.config"));
  const QString gtk4Ini = cfgHome + QStringLiteral("/gtk-4.0/settings.ini");
  const QString gtk3Ini = cfgHome + QStringLiteral("/gtk-3.0/settings.ini");
  if (QFile::exists(gtk4Ini)) m_watcher->addPath(gtk4Ini);
  if (QFile::exists(gtk3Ini)) m_watcher->addPath(gtk3Ini);

  m_reloadTimer = new QTimer(this);
  m_reloadTimer->setSingleShot(true);
  m_reloadTimer->setInterval(40);
  connect(m_reloadTimer, &QTimer::timeout, this, [this, gtk4Ini, gtk3Ini]() {
    if (m_watcher) {
      if (QFile::exists(m_colorsPath) && !m_watcher->files().contains(m_colorsPath)) {
        m_watcher->addPath(m_colorsPath);
      }
      if (QFile::exists(m_configPath) && !m_watcher->files().contains(m_configPath)) {
        m_watcher->addPath(m_configPath);
      }
      if (QFile::exists(gtk4Ini) && !m_watcher->files().contains(gtk4Ini)) {
        m_watcher->addPath(gtk4Ini);
      }
      if (QFile::exists(gtk3Ini) && !m_watcher->files().contains(gtk3Ini)) {
        m_watcher->addPath(gtk3Ini);
      }
    }
    reloadFromSystemConfig();
  });

  auto scheduleReload = [this]() {
    if (m_reloadTimer) m_reloadTimer->start();
  };
  connect(m_watcher, &QFileSystemWatcher::fileChanged, this, scheduleReload);
  connect(m_watcher, &QFileSystemWatcher::directoryChanged, this, scheduleReload);
}

void Theme::reloadFromSystemConfig() {
  bool nextDark = m_dark;
  bool nextReduceMotion = m_reduceMotion;
  QColor nextAccent;
  QString nextFont = m_fontFamily;
  QString nextSerif = m_serifFontFamily;
  QString nextMono = m_monoFontFamily;
  QString nextIconTheme = m_iconTheme;

  QFile f(m_colorsPath);
  if (f.open(QIODevice::ReadOnly)) {
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    if (doc.isObject()) {
      const QJsonObject obj = doc.object();
      if (obj.contains(QStringLiteral("dark"))) nextDark = obj.value(QStringLiteral("dark")).toBool(true);
      const QString acc = obj.value(QStringLiteral("accent")).toString();
      if (!acc.isEmpty() && QColor::isValidColorName(acc)) {
        nextAccent = QColor(acc);
      }
      const QString fam = obj.value(QStringLiteral("fontFamily")).toString().trimmed();
      if (!fam.isEmpty()) nextFont = fam;
      const QString serif = obj.value(QStringLiteral("serifFontFamily")).toString().trimmed();
      if (!serif.isEmpty()) nextSerif = serif;
      const QString mono = obj.value(QStringLiteral("monoFontFamily")).toString().trimmed();
      if (!mono.isEmpty()) nextMono = mono;
    }
  } else {
    nextAccent = m_accentOverride;
  }

  // Authoritative desktop appearance overrides from ~/.config/lerp/config.json ("bar"),
  // written by Lerp Settings and Control Center so dark/light, accent, fonts, and icon pack
  // stay 100% live-synced across every running Lerp app and standby worker.
  QFile cf(m_configPath);
  if (cf.open(QIODevice::ReadOnly)) {
    const QJsonDocument doc = QJsonDocument::fromJson(cf.readAll());
    if (doc.isObject()) {
      const QJsonObject bar = doc.object().value(QStringLiteral("bar")).toObject();
      if (bar.contains(QStringLiteral("darkMode"))) {
        nextDark = bar.value(QStringLiteral("darkMode")).toBool(nextDark);
      } else {
        const QString mode = bar.value(QStringLiteral("appearanceMode")).toString().trimmed();
        if (mode == QLatin1String("light")) nextDark = false;
        else if (mode == QLatin1String("dark")) nextDark = true;
      }
      if (bar.contains(QStringLiteral("accent"))) {
        const QString acc = bar.value(QStringLiteral("accent")).toString().trimmed();
        const bool isLegacyMacBlue = (acc.compare(QStringLiteral("#0a84ff"), Qt::CaseInsensitive) == 0);
        if (!acc.isEmpty() && !isLegacyMacBlue && QColor::isValidColorName(acc)) {
          nextAccent = QColor(acc);
        } else {
          nextAccent = QColor();
        }
      }
      const QString fam = bar.value(QStringLiteral("fontFamily")).toString().trimmed();
      if (!fam.isEmpty()) nextFont = fam;
      const QString serif = bar.value(QStringLiteral("serifFontFamily")).toString().trimmed();
      if (!serif.isEmpty()) nextSerif = serif;
      const QString mono = bar.value(QStringLiteral("monoFontFamily")).toString().trimmed();
      if (!mono.isEmpty()) nextMono = mono;
      const QString icTheme = bar.value(QStringLiteral("iconTheme")).toString().trimmed();
      if (!icTheme.isEmpty()) nextIconTheme = icTheme;
      if (bar.contains(QStringLiteral("reduceMotion"))) {
        nextReduceMotion = bar.value(QStringLiteral("reduceMotion")).toBool(false);
      }
    }
  }

  if (nextIconTheme.isEmpty()) {
    const QString cfgHome = qEnvironmentVariableIsSet("XDG_CONFIG_HOME")
        ? qEnvironmentVariable("XDG_CONFIG_HOME")
        : (QDir::homePath() + QStringLiteral("/.config"));
    nextIconTheme = readGtkIconThemeSetting(cfgHome + QStringLiteral("/gtk-4.0/settings.ini"));
    if (nextIconTheme.isEmpty()) nextIconTheme = readGtkIconThemeSetting(cfgHome + QStringLiteral("/gtk-3.0/settings.ini"));
    if (nextIconTheme.isEmpty()) nextIconTheme = QIcon::themeName().trimmed();
    if (nextIconTheme.isEmpty()) nextIconTheme = QStringLiteral("Lerp");
  }

  const bool iconThemeChanged = (nextIconTheme != m_iconTheme);
  const bool changedNow = (nextDark != m_dark || nextReduceMotion != m_reduceMotion ||
                           nextAccent != m_accentOverride ||
                           nextFont != m_fontFamily || nextSerif != m_serifFontFamily ||
                           nextMono != m_monoFontFamily || iconThemeChanged ||
                           !m_palette.windowBg.isValid());
  m_dark = nextDark;
  m_reduceMotion = nextReduceMotion;
  m_accentOverride = nextAccent;
  m_fontFamily = nextFont;
  m_serifFontFamily = nextSerif;
  m_monoFontFamily = nextMono;
  m_iconTheme = nextIconTheme;
  if (iconThemeChanged) invalidateIconThemeCache();
  rebuildPalette();
  if (changedNow) emit changed();
}

void Theme::setFontFamily(const QString& family) {
  const QString trimmed = family.trimmed();
  if (trimmed.isEmpty() || m_fontFamily == trimmed) return;
  m_fontFamily = trimmed;
  emit changed();
}

void Theme::setSerifFontFamily(const QString& family) {
  const QString trimmed = family.trimmed();
  if (trimmed.isEmpty() || m_serifFontFamily == trimmed) return;
  m_serifFontFamily = trimmed;
  emit changed();
}

void Theme::setMonoFontFamily(const QString& family) {
  const QString trimmed = family.trimmed();
  if (trimmed.isEmpty() || m_monoFontFamily == trimmed) return;
  m_monoFontFamily = trimmed;
  emit changed();
}

void Theme::configureUiFont(QFont& font) {
  font.setStyleStrategy(
      static_cast<QFont::StyleStrategy>(QFont::PreferAntialias | QFont::NoSubpixelAntialias));
  font.setHintingPreference(QFont::PreferVerticalHinting);
}

QFont Theme::uiFont(int pixelSize, QFont::Weight weight) const {
  QFont f(m_fontFamily);
  configureUiFont(f);
  f.setPixelSize(pixelSize);
  f.setWeight(weight);
  return f;
}

QFont Theme::monoFont(int pixelSize, QFont::Weight weight) const {
  QFont f(m_monoFontFamily);
  configureUiFont(f);
  f.setPixelSize(pixelSize);
  f.setWeight(weight);
  return f;
}

void Theme::setIconTheme(const QString& theme) {
  const QString trimmed = theme.trimmed();
  if (trimmed.isEmpty() || m_iconTheme == trimmed) return;
  m_iconTheme = trimmed;
  invalidateIconThemeCache();
  emit changed();
}

void Theme::setReduceMotion(bool reduce) {
  if (m_reduceMotion == reduce) return;
  m_reduceMotion = reduce;
  emit changed();
}

void Theme::setDark(bool dark) {
  if (m_dark == dark) return;
  m_dark = dark;
  rebuildPalette();
  emit changed();
}

void Theme::setAccent(const QColor& accent) {
  if (!accent.isValid() || m_accentOverride == accent) return;
  m_accentOverride = accent;
  rebuildPalette();
  emit changed();
}

void Theme::clearAccentOverride() {
  if (!m_accentOverride.isValid()) return;
  m_accentOverride = QColor();
  rebuildPalette();
  emit changed();
}

QColor Theme::readableOn(const QColor& bg) noexcept {
  const double l = 0.2126 * bg.redF() + 0.7152 * bg.greenF() + 0.0722 * bg.blueF();
  return l > 0.54 ? QColor("#090A0D") : QColor("#FFFFFF");
}

Palette Theme::paletteFor(bool dark, const QColor& accent) {
  const QColor defaultAccent = dark ? QColor("#FF402C") : QColor("#E03B20");
  const QColor effAccent = accent.isValid() ? accent : defaultAccent;
  QColor effAccentSubtle = effAccent;
  effAccentSubtle.setAlphaF(dark ? 0.18 : 0.12);
  QColor effFocusRing = effAccent;
  effFocusRing.setAlpha(180);

  if (dark) {
    // Pure achromatic neutral dark palette (R==G==B, zero blue/purple cast), gently lifted
    // off pitch black: #141414 canvas, #1A1A1A sidebar, #1E1E1E cards, #282828 controls.
    return Palette{
        .windowBg = QColor("#141414"),
        .sidebarBg = QColor("#1A1A1A"),
        .popoverBg = QColor("#202020"),
        .surface = QColor("#1E1E1E"),
        .surfaceLow = QColor("#181818"),
        .surfaceHigh = QColor("#282828"),
        .surfaceHighest = QColor("#333333"),
        .surfaceActive = QColor("#2A2A2A"),
        .surfaceSunken = QColor(0, 0, 0, 68),
        .border = QColor(255, 255, 255, 24),
        .borderStrong = QColor(255, 255, 255, 38),
        .keyRim = QColor(255, 255, 255, 26),
        .text = QColor("#FAFAFA"),
        .textSecondary = QColor("#D4D4D4"),
        .textMuted = QColor("#9E9E9E"),
        .textSubtle = QColor("#707070"),
        .accent = effAccent,
        .accentSubtle = effAccentSubtle,
        .accentText = readableOn(effAccent),
        .danger = QColor("#FF6467"),
        .dangerSoft = QColor(255, 100, 103, 36),
        .success = QColor("#34D399"),
        .warning = QColor("#F5B027"),
        .controlTrack = QColor("#303030"),
        .controlThumb = QColor("#FAFAFA"),
        .hoverOverlay = QColor(255, 255, 255, 18),
        .scrollThumb = QColor(255, 255, 255, 52),
        .scrim = QColor(0, 0, 0, 140),
        .focusRing = effFocusRing,
        .chromeButtonBg = QColor(255, 255, 255, 18),
        .chromeButtonFg = QColor(255, 255, 255, 208),
    };
  }
  return Palette{
      .windowBg = QColor("#FFFFFF"),
      .sidebarBg = QColor("#FAFAFA"),
      .popoverBg = QColor("#FFFFFF"),
      .surface = QColor("#FFFFFF"),
      .surfaceLow = QColor("#F5F5F5"),
      .surfaceHigh = QColor("#F5F5F5"),
      .surfaceHighest = QColor("#E5E5E5"),
      .surfaceActive = QColor("#F5F5F5"),
      .surfaceSunken = QColor(0, 0, 0, 8),
      .border = QColor(0, 0, 0, 22),
      .borderStrong = QColor(0, 0, 0, 36),
      .keyRim = QColor(0, 0, 0, 18),
      .text = QColor("#0A0A0A"),
      .textSecondary = QColor("#404040"),
      .textMuted = QColor("#737373"),
      .textSubtle = QColor("#A3A3A3"),
      .accent = effAccent,
      .accentSubtle = effAccentSubtle,
      .accentText = readableOn(effAccent),
      .danger = QColor("#DC2626"),
      .dangerSoft = QColor(220, 38, 38, 24),
      .success = QColor("#16A34A"),
      .warning = QColor("#CA8A04"),
      .controlTrack = QColor("#E5E5E5"),
      .controlThumb = QColor("#FFFFFF"),
      .hoverOverlay = QColor(0, 0, 0, 12),
      .scrollThumb = QColor(0, 0, 0, 44),
      .scrim = QColor(0, 0, 0, 96),
      .focusRing = effFocusRing,
      .chromeButtonBg = QColor(0, 0, 0, 10),
      .chromeButtonFg = QColor(0, 0, 0, 160),
  };
}

void Theme::rebuildPalette() {
  m_palette = paletteFor(m_dark, m_accentOverride);
}

QColor resolveColor(ColorRole role) {
  const Palette& p = Theme::instance().palette();
  switch (role) {
  case ColorRole::WindowBg: return p.windowBg;
  case ColorRole::SidebarBg: return p.sidebarBg;
  case ColorRole::PopoverBg: return p.popoverBg;
  case ColorRole::Surface: return p.surface;
  case ColorRole::SurfaceLow: return p.surfaceLow;
  case ColorRole::SurfaceHigh: return p.surfaceHigh;
  case ColorRole::SurfaceHighest: return p.surfaceHighest;
  case ColorRole::SurfaceActive: return p.surfaceActive;
  case ColorRole::SurfaceSunken: return p.surfaceSunken;
  case ColorRole::Border: return p.border;
  case ColorRole::BorderStrong: return p.borderStrong;
  case ColorRole::KeyRim: return p.keyRim;
  case ColorRole::Text: return p.text;
  case ColorRole::TextSecondary: return p.textSecondary;
  case ColorRole::TextMuted: return p.textMuted;
  case ColorRole::TextSubtle: return p.textSubtle;
  case ColorRole::Accent: return p.accent;
  case ColorRole::AccentSubtle: return p.accentSubtle;
  case ColorRole::AccentText: return p.accentText;
  case ColorRole::Danger: return p.danger;
  case ColorRole::DangerSoft: return p.dangerSoft;
  case ColorRole::Success: return p.success;
  case ColorRole::Warning: return p.warning;
  case ColorRole::ControlTrack: return p.controlTrack;
  case ColorRole::ControlThumb: return p.controlThumb;
  case ColorRole::HoverOverlay: return p.hoverOverlay;
  case ColorRole::ScrollThumb: return p.scrollThumb;
  case ColorRole::Scrim: return p.scrim;
  case ColorRole::FocusRing: return p.focusRing;
  case ColorRole::ChromeButtonBg: return p.chromeButtonBg;
  case ColorRole::ChromeButtonFg: return p.chromeButtonFg;
  case ColorRole::Transparent: return Qt::transparent;
  }
  return Qt::transparent;
}

QColor sidebarGlassColor() {
  QColor c = resolveColor(ColorRole::SidebarBg);
  c.setAlpha(Theme::instance().isDark()
                 ? Tokens::Opacity::SidebarGlassAlphaDark
                 : Tokens::Opacity::SidebarGlassAlphaLight);
  return c;
}


} // namespace lerp::kit
