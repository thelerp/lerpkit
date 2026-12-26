// LerpKit Theme Singleton, Read-Only D-Bus Appearance Push & Semantic Color Palette.
#include "lerp/kit/LerpKit.hpp"
#include "lerp/kit/Components.hpp"
#include "lerp/kit/Glass.hpp"
#include "IconThemeEngine.hpp"

#include <QCoreApplication>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDBusPendingCallWatcher>
#include <QDBusServiceWatcher>
#include <QDBusVariant>
#include <QDir>
#include <QFile>
#include <QIcon>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTextStream>

#include <algorithm>
#include <cmath>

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

QString resolveFallbackIconTheme() {
  const QString cfgHome = qEnvironmentVariableIsSet("XDG_CONFIG_HOME")
      ? qEnvironmentVariable("XDG_CONFIG_HOME")
      : (QDir::homePath() + QStringLiteral("/.config"));
  QString icon = readGtkIconThemeSetting(cfgHome + QStringLiteral("/gtk-4.0/settings.ini"));
  if (icon.isEmpty()) icon = readGtkIconThemeSetting(cfgHome + QStringLiteral("/gtk-3.0/settings.ini"));
  if (icon.isEmpty()) icon = QIcon::themeName().trimmed();
  return icon.isEmpty() ? QStringLiteral("Lerp") : icon;
}

// Parse GTK/GNOME font-name strings such as "Adwaita Sans 11" or "Inter Medium 10.5"
// into the bare font family name ("Adwaita Sans", "Inter").
QString parsePortalFontFamily(const QString& raw) {
  QString s = raw.trimmed();
  if (s.isEmpty()) return {};
  QStringList parts = s.split(QLatin1Char(' '), Qt::SkipEmptyParts);
  // Strip trailing point/pixel size token (e.g. "11", "10.5", "11px").
  if (!parts.isEmpty()) {
    QString last = parts.last();
    if (last.endsWith(QLatin1String("px"), Qt::CaseInsensitive) ||
        last.endsWith(QLatin1String("pt"), Qt::CaseInsensitive)) {
      last.chop(2);
    }
    bool ok = false;
    last.toDouble(&ok);
    if (ok) parts.removeLast();
  }
  static const QStringList kStyleWords = {
      QStringLiteral("Regular"), QStringLiteral("Medium"),   QStringLiteral("SemiBold"),
      QStringLiteral("DemiBold"), QStringLiteral("Bold"),    QStringLiteral("Light"),
      QStringLiteral("Thin"),    QStringLiteral("Black"),    QStringLiteral("Italic"),
      QStringLiteral("Oblique"), QStringLiteral("Condensed"), QStringLiteral("Book"),
  };
  while (parts.size() > 1 && kStyleWords.contains(parts.last(), Qt::CaseInsensitive)) {
    parts.removeLast();
  }
  return parts.join(QLatin1Char(' ')).trimmed();
}

// Unwrap a QDBusVariant (potentially nested) into its underlying QVariant.
QVariant unwrapDBusVariant(const QVariant& v) {
  QVariant cur = v;
  for (int i = 0; i < 4 && cur.userType() == qMetaTypeId<QDBusVariant>(); ++i) {
    cur = cur.value<QDBusVariant>().variant();
  }
  return cur;
}

// Decode Freedesktop org.freedesktop.appearance accent-color "(ddd)" struct into QColor.
QColor parsePortalAccentColor(const QVariant& raw) {
  const QVariant v = unwrapDBusVariant(raw);
  if (v.userType() != qMetaTypeId<QDBusArgument>()) return {};
  const auto arg = v.value<QDBusArgument>();
  if (arg.currentType() != QDBusArgument::StructureType) return {};
  double r = -1.0;
  double g = -1.0;
  double b = -1.0;
  arg.beginStructure();
  if (!arg.atEnd()) arg >> r;
  if (!arg.atEnd()) arg >> g;
  if (!arg.atEnd()) arg >> b;
  arg.endStructure();
  if (!std::isfinite(r) || !std::isfinite(g) || !std::isfinite(b)) return {};
  if (r < 0.0 || r > 1.0 || g < 0.0 || g > 1.0 || b < 0.0 || b > 1.0) return {};
  return QColor::fromRgbF(static_cast<float>(r), static_cast<float>(g), static_cast<float>(b));
}

// Map a single Freedesktop XDG Settings Portal key into Theme's appearance map keys.
void insertPortalEntry(const QString& ns, const QString& key, const QVariant& raw, QVariantMap& out) {
  const QVariant v = unwrapDBusVariant(raw);
  if (ns == QLatin1String("org.freedesktop.appearance")) {
    if (key == QLatin1String("color-scheme")) {
      const uint scheme = v.toUInt();
      if (scheme == 1) out.insert(QStringLiteral("dark"), true);
      else if (scheme == 2) out.insert(QStringLiteral("dark"), false);
    } else if (key == QLatin1String("accent-color")) {
      const QColor acc = parsePortalAccentColor(v);
      out.insert(QStringLiteral("accent"), acc.isValid() ? acc.name(QColor::HexRgb) : QString());
    } else if (key == QLatin1String("contrast")) {
      out.insert(QStringLiteral("highContrast"), v.toUInt() == 1);
    }
  } else if (ns == QLatin1String("org.gnome.desktop.interface")) {
    if (key == QLatin1String("color-scheme") && !out.contains(QStringLiteral("dark"))) {
      const QString s = v.toString().trimmed();
      if (s == QLatin1String("prefer-dark")) out.insert(QStringLiteral("dark"), true);
      else if (s == QLatin1String("prefer-light") || s == QLatin1String("default"))
        out.insert(QStringLiteral("dark"), false);
    } else if (key == QLatin1String("font-name")) {
      const QString fam = parsePortalFontFamily(v.toString());
      if (!fam.isEmpty()) out.insert(QStringLiteral("fontSans"), fam);
    } else if (key == QLatin1String("monospace-font-name")) {
      const QString fam = parsePortalFontFamily(v.toString());
      if (!fam.isEmpty()) out.insert(QStringLiteral("fontMono"), fam);
    } else if (key == QLatin1String("icon-theme")) {
      const QString icon = v.toString().trimmed();
      if (!icon.isEmpty()) out.insert(QStringLiteral("iconTheme"), icon);
    } else if (key == QLatin1String("enable-animations")) {
      if (v.typeId() == QMetaType::Bool) out.insert(QStringLiteral("reduceMotion"), !v.toBool());
    }
  }
}

// Non-Lerp desktop fallback: subscribes to org.freedesktop.portal.Settings so LerpKit
// apps automatically match GNOME / KDE / Cosmic dark mode, accent color, contrast,
// animations, fonts, and icon theme whenever org.lerp.Settings is not running.
class PortalThemeWatcher final : public QObject {
  Q_OBJECT
public:
  using ApplyFn = std::function<void(const QVariantMap&)>;

  PortalThemeWatcher(ApplyFn onDelta, QObject* parent)
      : QObject(parent), m_onDelta(std::move(onDelta)) {
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) return;
    bus.connect(QStringLiteral("org.freedesktop.portal.Desktop"),
                QStringLiteral("/org/freedesktop/portal/desktop"),
                QStringLiteral("org.freedesktop.portal.Settings"),
                QStringLiteral("SettingChanged"),
                this,
                SLOT(onSettingChanged(QString, QString, QDBusVariant)));
  }

  void setLerpDaemonActive(bool active) noexcept { m_lerpDaemonActive = active; }

  void hydrateAsync() {
    if (m_lerpDaemonActive) return;
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) return;
    QDBusMessage msg = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.portal.Desktop"),
        QStringLiteral("/org/freedesktop/portal/desktop"),
        QStringLiteral("org.freedesktop.portal.Settings"),
        QStringLiteral("ReadAll"));
    msg << QStringList{QStringLiteral("org.freedesktop.appearance"),
                       QStringLiteral("org.gnome.desktop.interface")};
    auto* w = new QDBusPendingCallWatcher(bus.asyncCall(msg, 1500), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher* call) {
      call->deleteLater();
      if (m_lerpDaemonActive) return;
      const QDBusMessage reply = call->reply();
      if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty()) return;
      const QVariant first = reply.arguments().at(0);
      if (first.userType() != qMetaTypeId<QDBusArgument>()) return;

      // Reply signature is a{sa{sv}} (namespace -> key -> variant).
      QVariantMap delta;
      const auto outer = first.value<QDBusArgument>();
      outer.beginMap();
      while (!outer.atEnd()) {
        QString ns;
        QVariantMap entries;
        outer.beginMapEntry();
        outer >> ns;
        outer >> entries;
        outer.endMapEntry();
        for (auto it = entries.cbegin(); it != entries.cend(); ++it) {
          insertPortalEntry(ns, it.key(), it.value(), delta);
        }
      }
      outer.endMap();
      if (!delta.isEmpty() && m_onDelta) m_onDelta(delta);
    });
  }

private slots:
  void onSettingChanged(const QString& ns, const QString& key, const QDBusVariant& value) {
    if (m_lerpDaemonActive) return;
    QVariantMap delta;
    insertPortalEntry(ns, key, value.variant(), delta);
    if (!delta.isEmpty() && m_onDelta) m_onDelta(delta);
  }

private:
  ApplyFn m_onDelta;
  bool m_lerpDaemonActive = false;
};

} // namespace

// Theme
Theme& Theme::instance() {
  static Theme* s_theme = nullptr;
  if (!s_theme) {
    s_theme = new Theme();
    if (auto* app = QCoreApplication::instance()) {
      s_theme->setParent(app);
      QObject::connect(app, &QObject::destroyed, app, []() { s_theme = nullptr; });
    }
  }
  return *s_theme;
}

Theme::Theme() {
  const QString cacheHome = qEnvironmentVariableIsSet("XDG_CACHE_HOME")
      ? qEnvironmentVariable("XDG_CACHE_HOME")
      : (QDir::homePath() + QStringLiteral("/.cache"));
  m_themeCachePath = cacheHome + QStringLiteral("/lerp/theme.json");
  // Seed initial tokens from the derived theme cache, then subscribe to live D-Bus updates.
  reloadFromSystemConfig();
  connectSettingsDBus();
}

void Theme::connectSettingsDBus() {
  QDBusConnection bus = QDBusConnection::sessionBus();
  if (!bus.isConnected()) return;

  const QString svc = QStringLiteral("org.lerp.Settings");
  const QString path = QStringLiteral("/org/lerp/Settings");
  const QString iface = QStringLiteral("org.lerp.Settings");

  bus.connect(svc, path, iface, QStringLiteral("AppearanceChanged"),
              this, SLOT(onDBusAppearanceChanged(QVariantMap)));

  auto* portal = new PortalThemeWatcher(
      [this](const QVariantMap& delta) { applyAppearanceMap(delta, true); }, this);

  auto* watcher = new QDBusServiceWatcher(
      svc, bus,
      QDBusServiceWatcher::WatchForOwnerChange,
      this);
  connect(watcher, &QDBusServiceWatcher::serviceOwnerChanged, this,
          [this, portal](const QString&, const QString& oldOwner, const QString& newOwner) {
            if (!newOwner.isEmpty() && newOwner != oldOwner) {
              portal->setLerpDaemonActive(true);
              hydrateFromDaemonAsync();
            } else if (newOwner.isEmpty()) {
              portal->setLerpDaemonActive(false);
              portal->hydrateAsync();
            }
          });

  if (bus.interface() && bus.interface()->isServiceRegistered(svc)) {
    portal->setLerpDaemonActive(true);
    hydrateFromDaemonAsync();
  } else {
    portal->setLerpDaemonActive(false);
    portal->hydrateAsync();
  }
}

void Theme::hydrateFromDaemonAsync() {
  QDBusConnection bus = QDBusConnection::sessionBus();
  if (!bus.isConnected()) return;

  QDBusMessage msg = QDBusMessage::createMethodCall(
      QStringLiteral("org.lerp.Settings"),
      QStringLiteral("/org/lerp/Settings"),
      QStringLiteral("org.lerp.Settings"),
      QStringLiteral("GetTheme"));
  auto* w = new QDBusPendingCallWatcher(bus.asyncCall(msg, 1500), this);
  connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher* call) {
    call->deleteLater();
    const QDBusMessage reply = call->reply();
    if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty())
      return;
    const QJsonDocument doc =
        QJsonDocument::fromJson(reply.arguments().at(0).toString().toUtf8());
    if (doc.isObject())
      applyAppearanceMap(doc.object().toVariantMap(), true);
  });
}

void Theme::onDBusAppearanceChanged(const QVariantMap& delta) {
  applyAppearanceMap(delta, true);
}

void Theme::applyAppearanceMap(const QVariantMap& map, bool emitSignal) {
  bool nextDark = m_dark;
  bool nextReduceMotion = m_reduceMotion;
  bool nextHighContrast = m_highContrast;
  bool nextReduceTransparency = m_reduceTransparency;
  bool nextGlassEnabled = m_glassEnabled;
  QString nextGlassStyle = m_glassStyle;
  double nextGlassBlurPx = m_glassBlurPx;
  double nextUiScale = m_uiScale;
  QColor nextAccent = m_accentOverride;
  QString nextFont = m_fontFamily;
  QString nextSerif = m_serifFontFamily;
  QString nextMono = m_monoFontFamily;
  QString nextIconTheme = m_iconTheme;

  if (map.contains(QStringLiteral("dark")))
    nextDark = map.value(QStringLiteral("dark")).toBool();
  if (map.contains(QStringLiteral("reduceMotion")))
    nextReduceMotion = map.value(QStringLiteral("reduceMotion")).toBool();
  if (map.contains(QStringLiteral("highContrast")))
    nextHighContrast = map.value(QStringLiteral("highContrast")).toBool();
  if (map.contains(QStringLiteral("reduceTransparency")))
    nextReduceTransparency = map.value(QStringLiteral("reduceTransparency")).toBool();
  if (map.contains(QStringLiteral("glassEnabled")))
    nextGlassEnabled = map.value(QStringLiteral("glassEnabled")).toBool();
  if (map.contains(QStringLiteral("glassStyle"))) {
    const QString st = map.value(QStringLiteral("glassStyle")).toString().trimmed();
    if (!st.isEmpty()) nextGlassStyle = st;
  }
  if (map.contains(QStringLiteral("glassBlurPx")))
    nextGlassBlurPx = map.value(QStringLiteral("glassBlurPx")).toDouble();
  bool nextUiScaleAuto = m_uiScaleAuto;
  double nextUiScaleManual = m_uiScaleManual;
  if (map.contains(QStringLiteral("uiScaleAuto")))
    nextUiScaleAuto = map.value(QStringLiteral("uiScaleAuto")).toBool();
  if (map.contains(QStringLiteral("uiScale"))) {
    const double sc = map.value(QStringLiteral("uiScale")).toDouble();
    if (sc >= 0.5 && sc <= 2.0) nextUiScaleManual = sc;
  }
  nextUiScale = nextUiScaleAuto ? 1.0 : nextUiScaleManual;
  if (map.contains(QStringLiteral("accent"))) {
    const QString acc = map.value(QStringLiteral("accent")).toString().trimmed();
    if (!acc.isEmpty() && QColor::isValidColorName(acc))
      nextAccent = QColor(acc);
    else
      nextAccent = QColor();
  }
  if (map.contains(QStringLiteral("fontSans"))) {
    const QString fam = map.value(QStringLiteral("fontSans")).toString().trimmed();
    if (!fam.isEmpty()) nextFont = fam;
  }
  if (map.contains(QStringLiteral("fontSerif"))) {
    const QString serif = map.value(QStringLiteral("fontSerif")).toString().trimmed();
    if (!serif.isEmpty()) nextSerif = serif;
  }
  if (map.contains(QStringLiteral("fontMono"))) {
    const QString mono = map.value(QStringLiteral("fontMono")).toString().trimmed();
    if (!mono.isEmpty()) nextMono = mono;
  }
  bool nextIconThemeExplicit = m_iconThemeExplicit;
  if (map.contains(QStringLiteral("iconTheme"))) {
    const QString incoming = map.value(QStringLiteral("iconTheme")).toString().trimmed();
    if (!incoming.isEmpty()) {
      nextIconTheme = incoming;
      nextIconThemeExplicit = true;
    } else if (m_iconThemeExplicit || nextIconTheme.isEmpty()) {
      // Reset from an explicit override (or unset state) back to system/GTK default.
      nextIconTheme = resolveFallbackIconTheme();
      nextIconThemeExplicit = false;
    }
  }
  if (nextIconTheme.isEmpty()) {
    nextIconTheme = resolveFallbackIconTheme();
  }

  const bool iconThemeChanged = (nextIconTheme != m_iconTheme);
  const bool changedNow =
      (nextDark != m_dark || nextReduceMotion != m_reduceMotion
       || nextHighContrast != m_highContrast
       || nextReduceTransparency != m_reduceTransparency
       || nextGlassEnabled != m_glassEnabled || nextGlassStyle != m_glassStyle
       || std::abs(nextGlassBlurPx - m_glassBlurPx) > 1e-3
       || std::abs(nextUiScale - m_uiScale) > 1e-3
       || nextAccent != m_accentOverride || nextFont != m_fontFamily
       || nextSerif != m_serifFontFamily || nextMono != m_monoFontFamily
       || iconThemeChanged || !m_palette.windowBg.isValid());

  m_dark = nextDark;
  m_reduceMotion = nextReduceMotion;
  m_highContrast = nextHighContrast;
  m_reduceTransparency = nextReduceTransparency;
  m_glassEnabled = nextGlassEnabled;
  m_glassStyle = nextGlassStyle;
  m_glassBlurPx = nextGlassBlurPx;
  m_uiScaleAuto = nextUiScaleAuto;
  m_uiScaleManual = nextUiScaleManual;
  m_uiScale = nextUiScale;
  m_accentOverride = nextAccent;
  m_fontFamily = nextFont;
  m_serifFontFamily = nextSerif;
  m_monoFontFamily = nextMono;
  m_iconTheme = nextIconTheme;
  m_iconThemeExplicit = nextIconThemeExplicit;
  if (iconThemeChanged) invalidateIconThemeCache();
  rebuildPalette();
  if (changedNow && emitSignal) emit changed();
}

void Theme::reloadFromSystemConfig() {
  // Prefer the derived $XDG_CACHE_HOME/lerp/theme.json cache (Landlock-safe).
  QFile cf(m_themeCachePath);
  if (cf.open(QIODevice::ReadOnly)) {
    const QJsonDocument doc = QJsonDocument::fromJson(cf.read(256 * 1024));
    if (doc.isObject()) {
      applyAppearanceMap(doc.object().toVariantMap(), true);
      return;
    }
  }

  // Fallback for pre-daemon cold boot: translate config.json into an appearance map.
  QVariantMap map;
  const QString cfgHome = qEnvironmentVariableIsSet("XDG_CONFIG_HOME")
      ? qEnvironmentVariable("XDG_CONFIG_HOME")
      : (QDir::homePath() + QStringLiteral("/.config"));
  QFile af(cfgHome + QStringLiteral("/lerp/config.json"));
  if (af.open(QIODevice::ReadOnly)) {
    const QJsonDocument doc = QJsonDocument::fromJson(af.read(256 * 1024));
    if (doc.isObject()) {
      const QJsonObject app = doc.object().value(QStringLiteral("appearance")).toObject();
      const QJsonObject glass = doc.object().value(QStringLiteral("glass")).toObject();
      if (app.contains(QStringLiteral("darkMode")))
        map.insert(QStringLiteral("dark"), app.value(QStringLiteral("darkMode")).toBool(true));
      map.insert(QStringLiteral("accent"), app.value(QStringLiteral("accent")).toString());
      if (const QString fam = app.value(QStringLiteral("fontFamily")).toString().trimmed(); !fam.isEmpty())
        map.insert(QStringLiteral("fontSans"), fam);
      if (const QString serif = app.value(QStringLiteral("serifFontFamily")).toString().trimmed(); !serif.isEmpty())
        map.insert(QStringLiteral("fontSerif"), serif);
      if (const QString mono = app.value(QStringLiteral("monoFontFamily")).toString().trimmed(); !mono.isEmpty())
        map.insert(QStringLiteral("fontMono"), mono);
      if (app.contains(QStringLiteral("iconTheme")))
        map.insert(QStringLiteral("iconTheme"), app.value(QStringLiteral("iconTheme")).toString());
      if (app.contains(QStringLiteral("reduceMotion")))
        map.insert(QStringLiteral("reduceMotion"), app.value(QStringLiteral("reduceMotion")).toBool());
      if (app.contains(QStringLiteral("highContrast")))
        map.insert(QStringLiteral("highContrast"), app.value(QStringLiteral("highContrast")).toBool());
      if (app.contains(QStringLiteral("uiScaleAuto")))
        map.insert(QStringLiteral("uiScaleAuto"), app.value(QStringLiteral("uiScaleAuto")).toBool(true));
      if (app.contains(QStringLiteral("uiScaleManual")))
        map.insert(QStringLiteral("uiScale"), app.value(QStringLiteral("uiScaleManual")).toDouble(1.0));

      if (!glass.isEmpty()) {
        map.insert(QStringLiteral("glassEnabled"), glass.value(QStringLiteral("enabled")).toBool(true));
        map.insert(QStringLiteral("reduceTransparency"), glass.value(QStringLiteral("reduceTransparency")).toBool(false));
        if (const QString st = glass.value(QStringLiteral("style")).toString().trimmed(); !st.isEmpty())
          map.insert(QStringLiteral("glassStyle"), st);
        map.insert(QStringLiteral("glassBlurPx"), glass.value(QStringLiteral("blur")).toDouble(5.0));
      }
    }
  }

  applyAppearanceMap(map, true);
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
  m_iconThemeExplicit = true;
  invalidateIconThemeCache();
  emit changed();
}

void Theme::setReduceMotion(bool reduce) {
  if (m_reduceMotion == reduce) return;
  m_reduceMotion = reduce;
  emit changed();
}

void Theme::setHighContrast(bool enabled) {
  if (m_highContrast == enabled) return;
  m_highContrast = enabled;
  rebuildPalette();
  emit changed();
}

void Theme::setReduceTransparency(bool reduce) {
  if (m_reduceTransparency == reduce) return;
  m_reduceTransparency = reduce;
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
  // Pure achromatic neutral light palette (R==G==B, zero tint): #FFFFFF window canvas,
  // #F3F3F3 sidebar, #F7F7F7 grouped cards, #EAEAEA pill controls, #EFEFEF / #D6D6D6 tracks.
  return Palette{
      .windowBg = QColor("#FFFFFF"),
      .sidebarBg = QColor("#F3F3F3"),
      .popoverBg = QColor("#FFFFFF"),
      .surface = QColor("#F7F7F7"),
      .surfaceLow = QColor("#EFEFEF"),
      .surfaceHigh = QColor("#EAEAEA"),
      .surfaceHighest = QColor("#D6D6D6"),
      .surfaceActive = QColor("#E2E2E2"),
      .surfaceSunken = QColor(0, 0, 0, 9),
      .border = QColor(0, 0, 0, 20),
      .borderStrong = QColor(0, 0, 0, 36),
      .keyRim = QColor(0, 0, 0, 16),
      .text = QColor("#0A0A0A"),
      .textSecondary = QColor("#404040"),
      .textMuted = QColor("#6E6E6E"),
      .textSubtle = QColor("#9A9A9A"),
      .accent = effAccent,
      .accentSubtle = effAccentSubtle,
      .accentText = readableOn(effAccent),
      .danger = QColor("#DC2626"),
      .dangerSoft = QColor(220, 38, 38, 24),
      .success = QColor("#16A34A"),
      .warning = QColor("#CA8A04"),
      .controlTrack = QColor("#D4D4D4"),
      .controlThumb = QColor("#FFFFFF"),
      .hoverOverlay = QColor(0, 0, 0, 12),
      .scrollThumb = QColor(0, 0, 0, 44),
      .scrim = QColor(0, 0, 0, 96),
      .focusRing = effFocusRing,
      .chromeButtonBg = QColor(0, 0, 0, 12),
      .chromeButtonFg = QColor(0, 0, 0, 180),
  };
}

void Theme::rebuildPalette() {
  m_palette = paletteFor(m_dark, m_accentOverride);
  if (m_highContrast) {
    if (m_dark) {
      m_palette.text = QColor("#FFFFFF");
      m_palette.textSecondary = QColor("#EDEDED");
      m_palette.textMuted = QColor("#C7C7C7");
      m_palette.textSubtle = QColor("#9E9E9E");
      m_palette.border = QColor(255, 255, 255, 72);
      m_palette.borderStrong = QColor(255, 255, 255, 118);
    } else {
      m_palette.text = QColor("#000000");
      m_palette.textSecondary = QColor("#1F1F1F");
      m_palette.textMuted = QColor("#4A4A4A");
      m_palette.textSubtle = QColor("#666666");
      m_palette.border = QColor(0, 0, 0, 68);
      m_palette.borderStrong = QColor(0, 0, 0, 112);
    }
    m_palette.focusRing = m_palette.accent;
  }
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
  const Theme& t = Theme::instance();
  if (!t.glassEnabled() || t.reduceTransparency() || !BackdropBlur::protocolAvailable()) {
    // Solid tonal sidebar when compositor blur is unavailable (e.g. GNOME/KDE/Sway)
    // or when transparency is disabled.
    c.setAlpha(255);
    return c;
  }
  c.setAlpha(t.isDark()
                 ? Tokens::Opacity::SidebarGlassAlphaDark
                 : Tokens::Opacity::SidebarGlassAlphaLight);
  return c;
}

} // namespace lerp::kit

#include "Theme.moc"
