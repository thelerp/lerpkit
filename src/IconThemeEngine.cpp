#include "IconThemeEngine.hpp"
#include "lerp/kit/Components.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QPainter>
#include <QStringList>
#include <QTextStream>

#include <unistd.h>

#include <algorithm>
#include <cstdint>
#include <list>
#include <mutex>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

namespace lerp::kit {

namespace {

// Maps every LerpKit IconId to ordered FreeDesktop symbolic icon names.
std::vector<const char*> symbolicCandidatesFor(IconId id) {
  switch (id) {
  case IconId::None:           return {};
  case IconId::Accessibility:  return {"preferences-desktop-accessibility-symbolic", "accessibility-symbolic"};
  case IconId::Activity:       return {"utilities-system-monitor-symbolic", "network-transmit-receive-symbolic", "pulse-symbolic"};
  case IconId::Archive:        return {"package-x-generic-symbolic", "application-x-archive-symbolic", "folder-tar-symbolic"};
  case IconId::ArrowDown:      return {"go-down-symbolic", "arrow-down-symbolic"};
  case IconId::ArrowLeft:      return {"go-previous-symbolic", "arrow-left-symbolic"};
  case IconId::ArrowRight:     return {"go-next-symbolic", "arrow-right-symbolic"};
  case IconId::ArrowUp:        return {"go-up-symbolic", "arrow-up-symbolic"};
  case IconId::ArrowUpDown:    return {"view-sort-ascending-symbolic", "object-flip-vertical-symbolic"};
  case IconId::Battery:        return {"battery-level-80-symbolic", "battery-good-symbolic", "battery-symbolic"};
  case IconId::BatteryCharge:  return {"battery-level-80-charging-symbolic", "battery-good-charging-symbolic", "battery-charging-symbolic"};
  case IconId::Bell:           return {"preferences-system-notifications-symbolic", "notifications-symbolic", "alarm-symbolic"};
  case IconId::BellOff:        return {"notifications-disabled-symbolic"};
  case IconId::Bluetooth:      return {"bluetooth-active-symbolic", "bluetooth-symbolic"};
  case IconId::BookOpen:       return {"accessories-dictionary-symbolic", "help-contents-symbolic", "x-office-document-symbolic"};
  case IconId::Bookmark:       return {"user-bookmarks-symbolic", "bookmark-new-symbolic"};
  case IconId::Calculator:     return {"accessories-calculator-symbolic"};
  case IconId::Calendar:       return {"x-office-calendar-symbolic", "office-calendar-symbolic"};
  case IconId::Camera:         return {"camera-photo-symbolic", "camera-web-symbolic"};
  case IconId::Check:          return {"object-select-symbolic", "emblem-ok-symbolic", "checkmark-symbolic"};
  case IconId::ChevD:          return {"pan-down-symbolic", "go-down-symbolic"};
  case IconId::ChevL:          return {"pan-start-symbolic", "go-previous-symbolic"};
  case IconId::ChevR:          return {"pan-end-symbolic", "go-next-symbolic"};
  case IconId::ChevUD:         return {"pan-down-symbolic", "go-down-symbolic"};
  case IconId::CircleCheck:    return {"emblem-ok-symbolic", "checkbox-checked-symbolic", "object-select-symbolic"};
  case IconId::Clock:          return {"preferences-system-time-symbolic", "document-open-recent-symbolic", "alarm-symbolic"};
  case IconId::Close:          return {"window-close-symbolic", "process-stop-symbolic"};
  case IconId::Columns2:       return {"view-dual-symbolic", "view-split-left-right-symbolic"};
  case IconId::Columns3:       return {"view-column-symbolic", "view-list-tree-symbolic", "view-paged-symbolic"};
  case IconId::Command:        return {"preferences-desktop-keyboard-shortcuts-symbolic", "input-keyboard-symbolic"};
  case IconId::Contrast:       return {"display-brightness-symbolic", "color-select-symbolic"};
  case IconId::Copy:           return {"edit-copy-symbolic"};
  case IconId::Cpu:            return {"cpu-symbolic", "computer-symbolic", "utilities-system-monitor-symbolic"};
  case IconId::Database:       return {"network-server-database-symbolic", "drive-harddisk-symbolic"};
  case IconId::Delete:         return {"edit-clear-symbolic", "edit-clear-all-symbolic", "go-previous-symbolic"};
  case IconId::Dock:           return {"preferences-desktop-display-symbolic", "video-display-symbolic", "user-desktop-symbolic"};
  case IconId::Download:       return {"folder-download-symbolic", "document-save-symbolic"};
  case IconId::Eye:            return {"view-reveal-symbolic", "view-preview-symbolic", "quickopen-symbolic"};
  case IconId::FileText:       return {"folder-documents-symbolic", "text-x-generic-symbolic", "x-office-document-symbolic"};
  case IconId::Film:           return {"folder-videos-symbolic", "video-x-generic-symbolic"};
  case IconId::Fingerprint:    return {"auth-fingerprint-symbolic", "fingerprint-symbolic"};
  case IconId::FlipH:          return {"object-flip-horizontal-symbolic"};
  case IconId::Folder:         return {"folder-symbolic"};
  case IconId::FolderCode:     return {"folder-code-symbolic", "folder-development-symbolic", "folder-script-symbolic", "folder-symbolic"};
  case IconId::FolderPlus:     return {"folder-new-symbolic"};
  case IconId::Gallery:        return {"folder-pictures-symbolic", "image-x-generic-symbolic"};
  case IconId::Gamepad:        return {"input-gaming-symbolic"};
  case IconId::Globe:          return {"network-workgroup-symbolic", "preferences-desktop-locale-symbolic", "globe-symbolic"};
  case IconId::Grid:           return {"view-grid-symbolic"};
  case IconId::HardDrive:      return {"drive-harddisk-symbolic", "drive-harddisk-solidstate-symbolic", "drive-harddisk-system-symbolic"};
  case IconId::Hash:           return {"format-text-bold-symbolic", "accessories-calculator-symbolic"};
  case IconId::Headphones:     return {"audio-headphones-symbolic", "audio-headset-symbolic"};
  case IconId::History:        return {"document-open-recent-symbolic", "folder-open-recent-symbolic"};
  case IconId::Home:           return {"user-home-symbolic", "go-home-symbolic"};
  case IconId::Info:           return {"dialog-information-symbolic", "info-symbolic", "help-about-symbolic"};
  case IconId::Key:            return {"dialog-password-symbolic", "channel-secure-symbolic", "changes-prevent-symbolic"};
  case IconId::Keyboard:       return {"input-keyboard-symbolic", "preferences-desktop-keyboard-symbolic"};
  case IconId::Layers:         return {"view-paged-symbolic", "preferences-desktop-apps-symbolic", "view-app-grid-symbolic"};
  case IconId::LayoutTemplate: return {"folder-templates-symbolic", "document-page-setup-symbolic"};
  case IconId::ListMusic:      return {"playlist-symbolic", "view-list-symbolic", "audio-x-generic-symbolic"};
  case IconId::ListView:       return {"view-list-symbolic", "view-list-bullet-symbolic", "view-list-details-symbolic"};
  case IconId::Location:       return {"find-location-symbolic", "mark-location-symbolic"};
  case IconId::Lock:           return {"system-lock-screen-symbolic", "changes-prevent-symbolic", "channel-secure-symbolic"};
  case IconId::Maximize:       return {"window-maximize-symbolic"};
  case IconId::Maximize2:      return {"view-fullscreen-symbolic", "window-maximize-symbolic"};
  case IconId::Menubar:        return {"open-menu-symbolic", "preferences-desktop-display-symbolic"};
  case IconId::Mic:            return {"audio-input-microphone-symbolic"};
  case IconId::Minimize:       return {"window-minimize-symbolic"};
  case IconId::Minus:          return {"list-remove-symbolic", "window-minimize-symbolic"};
  case IconId::Monitor:        return {"user-desktop-symbolic", "video-display-symbolic", "computer-symbolic"};
  case IconId::Moon:           return {"weather-clear-night-symbolic", "night-light-symbolic"};
  case IconId::MoreHorizontal: return {"view-more-horizontal-symbolic", "view-more-symbolic", "open-menu-symbolic"};
  case IconId::MoreVertical:   return {"view-more-symbolic", "open-menu-symbolic"};
  case IconId::Mouse:          return {"input-mouse-symbolic"};
  case IconId::Music:          return {"folder-music-symbolic", "audio-x-generic-symbolic"};
  case IconId::Palette:        return {"applications-graphics-symbolic", "preferences-desktop-appearance-symbolic", "preferences-desktop-theme-symbolic"};
  case IconId::PanelLeft:      return {"sidebar-show-symbolic", "view-left-pane-symbolic"};
  case IconId::PanelRight:     return {"sidebar-show-right-symbolic", "view-right-pane-symbolic"};
  case IconId::Pause:          return {"media-playback-pause-symbolic"};
  case IconId::Play:           return {"media-playback-start-symbolic"};
  case IconId::Plugins:        return {"application-x-addon-symbolic", "preferences-other-symbolic", "system-software-install-symbolic"};
  case IconId::Plus:           return {"list-add-symbolic", "tab-new-symbolic"};
  case IconId::Power:          return {"system-shutdown-symbolic"};
  case IconId::Printer:        return {"printer-symbolic", "document-print-symbolic"};
  case IconId::Refresh:        return {"view-refresh-symbolic"};
  case IconId::Repeat:         return {"media-playlist-repeat-symbolic"};
  case IconId::Reset:          return {"edit-undo-symbolic", "view-refresh-symbolic"};
  case IconId::Restore:        return {"window-restore-symbolic", "edit-undo-symbolic"};
  case IconId::RotateCcw:      return {"object-rotate-left-symbolic"};
  case IconId::RotateCw:       return {"object-rotate-right-symbolic"};
  case IconId::Save:           return {"document-save-symbolic"};
  case IconId::Search:         return {"system-search-symbolic", "edit-find-symbolic"};
  case IconId::Settings:       return {"emblem-system-symbolic", "preferences-system-symbolic"};
  case IconId::Share:          return {"emblem-shared-symbolic", "send-to-symbolic"};
  case IconId::Shield:         return {"security-high-symbolic", "preferences-system-privacy-symbolic"};
  case IconId::ShieldLock:     return {"security-high-symbolic", "channel-secure-symbolic"};
  case IconId::SkipBack:       return {"media-skip-backward-symbolic"};
  case IconId::SkipForward:    return {"media-skip-forward-symbolic"};
  case IconId::Sliders:        return {"preferences-other-symbolic", "emblem-system-symbolic"};
  case IconId::Sparkles:       return {"starred-symbolic", "preferences-desktop-effects-symbolic"};
  case IconId::Speaker:        return {"audio-speakers-symbolic", "audio-volume-high-symbolic"};
  case IconId::Square:         return {"window-maximize-symbolic", "media-playback-stop-symbolic"};
  case IconId::Star:           return {"starred-symbolic", "non-starred-symbolic"};
  case IconId::Sun:            return {"weather-clear-symbolic", "display-brightness-symbolic"};
  case IconId::Terminal:       return {"utilities-terminal-symbolic"};
  case IconId::Thermometer:    return {"sensors-temperature-symbolic", "weather-overcast-symbolic"};
  case IconId::Trackpad:       return {"input-touchpad-symbolic"};
  case IconId::Trash:          return {"user-trash-symbolic", "edit-delete-symbolic"};
  case IconId::Type:           return {"preferences-desktop-font-symbolic", "font-x-generic-symbolic"};
  case IconId::Upload:         return {"document-send-symbolic", "go-up-symbolic"};
  case IconId::User:           return {"avatar-default-symbolic", "system-users-symbolic"};
  case IconId::Users:          return {"folder-publicshare-symbolic", "system-users-symbolic"};
  case IconId::Video:          return {"folder-videos-symbolic", "video-x-generic-symbolic"};
  case IconId::Volume:         return {"audio-volume-high-symbolic"};
  case IconId::VolumeMute:     return {"audio-volume-muted-symbolic"};
  case IconId::Wallpaper:      return {"folder-pictures-symbolic", "preferences-desktop-wallpaper-symbolic", "image-x-generic-symbolic"};
  case IconId::Wifi:           return {"network-wireless-signal-excellent-symbolic", "network-wireless-symbolic"};
  case IconId::Wifi1:          return {"network-wireless-signal-weak-symbolic", "network-wireless-symbolic"};
  case IconId::Wifi2:          return {"network-wireless-signal-good-symbolic", "network-wireless-symbolic"};
  case IconId::WifiOff:        return {"network-wireless-offline-symbolic", "network-wireless-disabled-symbolic"};
  case IconId::Window:         return {"preferences-system-windows-symbolic", "focus-windows-symbolic"};
  case IconId::X:              return {"window-close-symbolic", "process-stop-symbolic"};
  case IconId::XCircle:        return {"process-stop-symbolic", "dialog-error-symbolic", "window-close-symbolic"};
  case IconId::Zap:            return {"power-profile-performance-symbolic", "battery-level-100-charged-symbolic"};
  case IconId::ZoomIn:         return {"zoom-in-symbolic"};
  case IconId::ZoomOut:        return {"zoom-out-symbolic"};
  case IconId::Eject:          return {"media-eject-symbolic"};
  case IconId::Heart:          return {"emblem-favorite-symbolic", "starred-symbolic"};
  }
  return {};
}

struct DirSpec {
  QString relPath;
  int size = 0;
  int scale = 1;
  bool scalable = false;
  bool isSymbolic = false;
  QString context;
};

struct ThemeIndexFile {
  QStringList inherits;
  std::vector<DirSpec> dirs;
};

// FreeDesktop Icon Theme Spec parser for index.theme (Inherits=, Directories=, ScaledDirectories=, [dir] sections).
ThemeIndexFile parseIndexTheme(const QString& themeRoot) {
  ThemeIndexFile out;
  QFile f(themeRoot + QStringLiteral("/index.theme"));
  if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return out;

  QStringList declaredDirs;
  std::unordered_map<std::string, DirSpec> specs;
  QString curSection;

  QTextStream in(&f);
  while (!in.atEnd()) {
    const QString line = in.readLine().trimmed();
    if (line.isEmpty() || line.startsWith(QLatin1Char('#'))) continue;
    if (line.startsWith(QLatin1Char('[')) && line.endsWith(QLatin1Char(']'))) {
      curSection = line.mid(1, line.size() - 2).trimmed();
      continue;
    }
    const int eq = line.indexOf(QLatin1Char('='));
    if (eq <= 0) continue;
    const QString key = line.left(eq).trimmed();
    const QString val = line.mid(eq + 1).trimmed();

    if (curSection == QLatin1String("Icon Theme")) {
      if (key == QLatin1String("Inherits")) {
        for (const QString& p : val.split(QLatin1Char(','), Qt::SkipEmptyParts)) {
          const QString t = p.trimmed();
          if (!t.isEmpty()) out.inherits << t;
        }
      } else if (key == QLatin1String("Directories") || key == QLatin1String("ScaledDirectories")) {
        for (const QString& d : val.split(QLatin1Char(','), Qt::SkipEmptyParts)) {
          const QString t = d.trimmed();
          if (!t.isEmpty()) declaredDirs << t;
        }
      }
    } else if (!curSection.isEmpty()) {
      auto& sp = specs[curSection.toStdString()];
      sp.relPath = curSection;
      if (key == QLatin1String("Size")) {
        sp.size = val.toInt();
      } else if (key == QLatin1String("Scale")) {
        sp.scale = std::max(1, val.toInt());
      } else if (key == QLatin1String("Type")) {
        sp.scalable = (val.compare(QLatin1String("Scalable"), Qt::CaseInsensitive) == 0);
      } else if (key == QLatin1String("Context")) {
        sp.context = val;
      }
    }
  }

  std::set<std::string> seen;
  for (const QString& rel : declaredDirs) {
    const std::string key = rel.toStdString();
    if (!seen.insert(key).second) continue;
    DirSpec sp;
    if (auto it = specs.find(key); it != specs.end()) {
      sp = it->second;
    } else {
      sp.relPath = rel;
    }
    const QString lower = rel.toLower();
    sp.isSymbolic = lower.contains(QLatin1String("symbolic"));
    if (!sp.scalable && lower.contains(QLatin1String("scalable"))) sp.scalable = true;
    out.dirs.push_back(std::move(sp));
  }
  return out;
}

QStringList iconSearchRoots() {
  QStringList roots;
  const QString home = QDir::homePath();
  const QString xdgDataHome = qEnvironmentVariableIsSet("XDG_DATA_HOME")
      ? qEnvironmentVariable("XDG_DATA_HOME")
      : (home + QStringLiteral("/.local/share"));
  roots << (xdgDataHome + QStringLiteral("/icons"))
        << (home + QStringLiteral("/.icons"));

  const QString xdgDataDirs = qEnvironmentVariableIsSet("XDG_DATA_DIRS")
      ? qEnvironmentVariable("XDG_DATA_DIRS")
      : QStringLiteral("/usr/local/share:/usr/share");
  for (const QString& base : xdgDataDirs.split(QLatin1Char(':'), Qt::SkipEmptyParts)) {
    const QString p = QDir::cleanPath(base) + QStringLiteral("/icons");
    if (!roots.contains(p)) roots << p;
  }
  if (!roots.contains(QStringLiteral("/usr/share/icons"))) {
    roots << QStringLiteral("/usr/share/icons");
  }
  return roots;
}

// Per-theme directory probe tables (built from index.theme without crawling 50k+ icon files).
struct ThemeCatalog {
  struct ProbeDir {
    std::string absDir; // UTF-8 directory path without trailing slash
    int priority = 0;
    bool isSvg = false;
  };
  // Symbolic search order: symbolic dirs first (SVG before PNG), then fallback dirs for *-symbolic stems.
  std::vector<ProbeDir> symbolicDirs;
  // Color search order: sorted descending by priority (scalable SVG > large PNG > small PNG).
  std::vector<ProbeDir> colorDirs;
};

int colorDirPriority(const DirSpec& sp, bool isSvg) {
  // Prefer scalable SVGs (10000+), then high-res PNGs (effectivePx = size * scale).
  const int effPx = sp.size * sp.scale;
  int ctxBonus = 0;
  const QString ctx = sp.context.toLower();
  if (ctx == QLatin1String("places") || ctx == QLatin1String("mimetypes") || ctx == QLatin1String("devices")) {
    ctxBonus = 200;
  } else if (ctx == QLatin1String("applications") || ctx == QLatin1String("categories")) {
    ctxBonus = 100;
  }
  if (isSvg) {
    return (sp.scalable ? 10000 : 8000) + std::min(effPx, 512) + ctxBonus;
  }
  return std::min(effPx, 512) * 10 + ctxBonus;
}

int symbolicDirPriority(const DirSpec& sp, bool isSvg) {
  int base = sp.isSymbolic ? 20000 : 0;
  if (isSvg) base += (sp.scalable ? 4000 : 2000);
  else base += std::min(sp.size * sp.scale, 512);
  return base;
}

void addDirectoryToCatalog(ThemeCatalog& cat, const QString& absDirQ, const DirSpec& sp, bool allowSvg,
                           std::set<std::string>& seenAbsDirs) {
  const std::string absDir = QFile::encodeName(absDirQ).toStdString();
  if (absDir.empty() || !seenAbsDirs.insert(absDir).second) return;
  if (::access(absDir.c_str(), F_OK | X_OK) != 0) return;

  // Skip @2x scaled duplicate directories for resolution-independent SVGs.
  const bool isScaledDup = (sp.scale > 1);
  if (allowSvg && !isScaledDup) {
    cat.symbolicDirs.push_back({absDir, symbolicDirPriority(sp, true), true});
  }
  if (!sp.scalable) {
    cat.symbolicDirs.push_back({absDir, symbolicDirPriority(sp, false), false});
  }

  if (!sp.isSymbolic) {
    if (allowSvg && !isScaledDup) {
      cat.colorDirs.push_back({absDir, colorDirPriority(sp, true), true});
    }
    if (!sp.scalable || sp.size > 0) {
      cat.colorDirs.push_back({absDir, colorDirPriority(sp, false), false});
    }
  }
}

void finalizeCatalog(ThemeCatalog& cat) {
  auto byPrioDesc = [](const ThemeCatalog::ProbeDir& a, const ThemeCatalog::ProbeDir& b) {
    return a.priority > b.priority;
  };
  std::stable_sort(cat.symbolicDirs.begin(), cat.symbolicDirs.end(), byPrioDesc);
  std::stable_sort(cat.colorDirs.begin(), cat.colorDirs.end(), byPrioDesc);
}

QString probeSymbolicInCatalog(const ThemeCatalog& cat, const char* stem) {
  if (!stem || !*stem) return {};
  const std::string stemStr(stem);
  std::string probe;
  for (const auto& d : cat.symbolicDirs) {
    probe.clear();
    probe.reserve(d.absDir.size() + 1 + stemStr.size() + 4);
    probe.append(d.absDir);
    probe.push_back('/');
    probe.append(stemStr);
    probe.append(d.isSvg ? ".svg" : ".png");
    if (::access(probe.c_str(), R_OK) == 0) {
      return QFile::decodeName(QByteArray(probe.data(), static_cast<qsizetype>(probe.size())));
    }
  }
  return {};
}

QString probeColorInCatalog(const ThemeCatalog& cat, const std::string& stemStr) {
  if (stemStr.empty()) return {};
  std::string probe;
  for (const auto& d : cat.colorDirs) {
    probe.clear();
    probe.reserve(d.absDir.size() + 1 + stemStr.size() + 4);
    probe.append(d.absDir);
    probe.push_back('/');
    probe.append(stemStr);
    probe.append(d.isSvg ? ".svg" : ".png");
    if (::access(probe.c_str(), R_OK) == 0) {
      return QFile::decodeName(QByteArray(probe.data(), static_cast<qsizetype>(probe.size())));
    }
  }
  return {};
}

struct ThemeEngineState {
  std::mutex mu;
  QString activeTheme;
  std::uint32_t generation = 0;
  bool dirty = true;
  bool svgSupported = false;
  bool svgChecked = false;
  std::vector<ThemeCatalog> catalogs; // inheritance order: primary theme first
  // Per-generation on-demand resolved path caches (stores both hits and empty negative misses).
  std::unordered_map<std::uint16_t, QString> symPathCache;
  std::unordered_map<std::string, QString> colorPathCache;

  struct SymKey {
    std::uint32_t gen;
    std::uint16_t id;
    std::uint16_t px;
    std::uint32_t rgba;
    bool operator==(const SymKey&) const = default;
  };
  struct SymHash {
    std::size_t operator()(const SymKey& k) const noexcept {
      std::size_t h = k.gen;
      h = h * 31u + k.id;
      h = h * 31u + k.px;
      h = h * 31u + k.rgba;
      return h;
    }
  };
  std::list<std::pair<SymKey, QImage>> symLruOrder;
  std::unordered_map<SymKey, std::list<std::pair<SymKey, QImage>>::iterator, SymHash> symLruMap;

  struct ColorKey {
    std::uint32_t gen;
    std::uint16_t px;
    std::string names;
    bool operator==(const ColorKey&) const = default;
  };
  struct ColorHash {
    std::size_t operator()(const ColorKey& k) const noexcept {
      std::size_t h = k.gen * 31u + k.px;
      h ^= std::hash<std::string>{}(k.names) + 0x9e3779b9u + (h << 6) + (h >> 2);
      return h;
    }
  };
  std::list<std::pair<ColorKey, QImage>> colorLruOrder;
  std::unordered_map<ColorKey, std::list<std::pair<ColorKey, QImage>>::iterator, ColorHash> colorLruMap;
};

ThemeEngineState& engineState() {
  static ThemeEngineState s;
  return s;
}

void rebuildCatalogsLocked(ThemeEngineState& st, const QString& themeName) {
  st.activeTheme = themeName;
  st.dirty = false;
  ++st.generation;
  st.catalogs.clear();
  st.symPathCache.clear();
  st.colorPathCache.clear();
  st.symLruOrder.clear();
  st.symLruMap.clear();
  st.colorLruOrder.clear();
  st.colorLruMap.clear();

  if (!st.svgChecked) {
    st.svgChecked = true;
    const auto fmts = QImageReader::supportedImageFormats();
    st.svgSupported = fmts.contains("svg") || fmts.contains("svgz");
  }

  const QStringList roots = iconSearchRoots();
  QStringList queue;
  queue << themeName;
  std::set<QString> visited;

  auto indexThemeName = [&](const QString& name, QStringList* inheritsOut) {
    ThemeCatalog cat;
    std::set<std::string> seenAbsDirs;
    bool foundAny = false;
    for (const QString& base : roots) {
      const QString themeRoot = base + QLatin1Char('/') + name;
      if (!QFileInfo::exists(themeRoot)) continue;
      foundAny = true;
      const ThemeIndexFile idx = parseIndexTheme(themeRoot);
      if (inheritsOut && inheritsOut->isEmpty()) *inheritsOut = idx.inherits;
      for (const DirSpec& sp : idx.dirs) {
        addDirectoryToCatalog(cat, themeRoot + QLatin1Char('/') + sp.relPath, sp, st.svgSupported, seenAbsDirs);
      }
    }
    if (foundAny && (!cat.symbolicDirs.empty() || !cat.colorDirs.empty())) {
      finalizeCatalog(cat);
      st.catalogs.push_back(std::move(cat));
    }
  };

  while (!queue.isEmpty()) {
    const QString cur = queue.takeFirst();
    if (cur.isEmpty() || !visited.insert(cur).second) continue;
    QStringList inherited;
    indexThemeName(cur, &inherited);
    for (const QString& parent : inherited) {
      if (!visited.count(parent)) queue << parent;
    }
  }

  for (const QString& fb : {QStringLiteral("Adwaita"), QStringLiteral("hicolor")}) {
    if (visited.insert(fb).second) indexThemeName(fb, nullptr);
  }
}

QImage loadAndTintSymbolic(const QString& path, int physPx, const QColor& color) {
  if (path.isEmpty() || physPx <= 0) return {};
  const bool isSvg = path.endsWith(QLatin1String(".svg"), Qt::CaseInsensitive);
  QImageReader reader(path);
  reader.setAutoTransform(true);
  const QSize nat = reader.size();
  // Never upscale tiny raster PNGs - return null so Icon falls back to infinite-res vector Lucide.
  if (!isSvg && nat.isValid() && (nat.width() < physPx || nat.height() < physPx)) {
    return {};
  }
  const QSize target = isSvg
      ? QSize(physPx, physPx)
      : (nat.isValid() ? nat.scaled(physPx, physPx, Qt::KeepAspectRatio) : QSize(physPx, physPx));
  reader.setScaledSize(target);
  QImage src = reader.read();
  if (src.isNull()) return {};

  QImage canvas(physPx, physPx, QImage::Format_ARGB32_Premultiplied);
  canvas.fill(Qt::transparent);
  {
    QPainter p(&canvas);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
    p.drawImage((physPx - src.width()) / 2, (physPx - src.height()) / 2, src);
    p.setCompositionMode(QPainter::CompositionMode_SourceIn);
    p.fillRect(canvas.rect(), color);
  }
  return canvas;
}

QImage loadColorIcon(const QString& path, int physPx) {
  if (path.isEmpty() || physPx <= 0) return {};
  const bool isSvg = path.endsWith(QLatin1String(".svg"), Qt::CaseInsensitive);
  QImageReader reader(path);
  reader.setAutoTransform(true);
  const QSize nat = reader.size();
  const QSize target = isSvg
      ? QSize(physPx, physPx)
      : (nat.isValid() ? nat.scaled(physPx, physPx, Qt::KeepAspectRatio) : QSize(physPx, physPx));
  reader.setScaledSize(target);
  QImage img = reader.read();
  if (img.isNull()) return {};
  if (img.width() != physPx || img.height() != physPx || img.format() != QImage::Format_ARGB32_Premultiplied) {
    QImage canvas(physPx, physPx, QImage::Format_ARGB32_Premultiplied);
    canvas.fill(Qt::transparent);
    const QImage scaled = (img.width() == physPx && img.height() == physPx)
        ? img
        : img.scaled(physPx, physPx, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    QPainter p(&canvas);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
    p.drawImage((physPx - scaled.width()) / 2, (physPx - scaled.height()) / 2, scaled);
    return canvas;
  }
  return img;
}

} // namespace

void invalidateIconThemeCache() {
  auto& st = engineState();
  std::lock_guard<std::mutex> lk(st.mu);
  st.dirty = true;
}

QImage renderThemeColorIcon(const QStringList& candidateNames, int physPx) {
  if (candidateNames.isEmpty() || physPx <= 0) return {};
  const QString desiredTheme = Theme::instance().iconTheme().isEmpty()
      ? QStringLiteral("Lerp")
      : Theme::instance().iconTheme();
  const int clampedPx = std::clamp(physPx, 1, 512);
  const std::string joinedKey = candidateNames.join(QLatin1Char('|')).toStdString();

  auto& st = engineState();
  std::uint32_t gen = 0;
  QString hitPath;
  {
    std::lock_guard<std::mutex> lk(st.mu);
    if (st.dirty || st.activeTheme != desiredTheme || st.generation == 0) {
      rebuildCatalogsLocked(st, desiredTheme);
    }
    gen = st.generation;
    const ThemeEngineState::ColorKey ck{gen, static_cast<std::uint16_t>(clampedPx), joinedKey};
    if (auto it = st.colorLruMap.find(ck); it != st.colorLruMap.end()) {
      st.colorLruOrder.splice(st.colorLruOrder.begin(), st.colorLruOrder, it->second);
      return it->second->second;
    }
    // Primary theme wins over inherited themes; within a theme, earlier candidates win.
    if (auto pit = st.colorPathCache.find(joinedKey); pit != st.colorPathCache.end()) {
      hitPath = pit->second;
    } else {
      for (const auto& cat : st.catalogs) {
        for (const QString& cand : candidateNames) {
          if (cand.isEmpty()) continue;
          hitPath = probeColorInCatalog(cat, cand.toStdString());
          if (!hitPath.isEmpty()) break;
        }
        if (!hitPath.isEmpty()) break;
      }
      st.colorPathCache.emplace(joinedKey, hitPath);
    }
  }

  QImage img = hitPath.isEmpty() ? QImage() : loadColorIcon(hitPath, clampedPx);
  {
    std::lock_guard<std::mutex> lk(st.mu);
    if (st.generation == gen) {
      constexpr std::size_t kCap = 512;
      const ThemeEngineState::ColorKey ck{gen, static_cast<std::uint16_t>(clampedPx), joinedKey};
      if (st.colorLruMap.find(ck) == st.colorLruMap.end()) {
        st.colorLruOrder.emplace_front(ck, img);
        st.colorLruMap[ck] = st.colorLruOrder.begin();
        while (st.colorLruOrder.size() > kCap) {
          st.colorLruMap.erase(st.colorLruOrder.back().first);
          st.colorLruOrder.pop_back();
        }
      }
    }
  }
  return img;
}

namespace detail {

QImage renderThemedIcon(IconId id, int physPx, const QColor& color) {
  if (id == IconId::None || physPx <= 0) return {};

  const QString desiredTheme = Theme::instance().iconTheme().isEmpty()
      ? QStringLiteral("Lerp")
      : Theme::instance().iconTheme();
  const int clampedPx = std::clamp(physPx, 1, 512);

  auto& st = engineState();
  std::uint32_t gen = 0;
  QString hitPath;
  {
    std::lock_guard<std::mutex> lk(st.mu);
    if (st.dirty || st.activeTheme != desiredTheme || st.generation == 0) {
      rebuildCatalogsLocked(st, desiredTheme);
    }
    gen = st.generation;
    const ThemeEngineState::SymKey sk{
        gen,
        static_cast<std::uint16_t>(id),
        static_cast<std::uint16_t>(clampedPx),
        static_cast<std::uint32_t>(color.rgba()),
    };
    if (auto it = st.symLruMap.find(sk); it != st.symLruMap.end()) {
      st.symLruOrder.splice(st.symLruOrder.begin(), st.symLruOrder, it->second);
      return it->second->second;
    }
    // Strictly match symbolic icons only (never tint full-color icons into flat blobs).
    const auto idKey = static_cast<std::uint16_t>(id);
    if (auto pit = st.symPathCache.find(idKey); pit != st.symPathCache.end()) {
      hitPath = pit->second;
    } else {
      const auto candidates = symbolicCandidatesFor(id);
      for (const auto& cat : st.catalogs) {
        for (const char* c : candidates) {
          hitPath = probeSymbolicInCatalog(cat, c);
          if (!hitPath.isEmpty()) break;
        }
        if (!hitPath.isEmpty()) break;
      }
      st.symPathCache.emplace(idKey, hitPath);
    }
  }

  if (hitPath.isEmpty()) return {};
  QImage img = loadAndTintSymbolic(hitPath, clampedPx, color);
  if (img.isNull()) return {};

  {
    std::lock_guard<std::mutex> lk(st.mu);
    if (st.generation == gen) {
      constexpr std::size_t kCap = 512;
      const ThemeEngineState::SymKey sk{
          gen,
          static_cast<std::uint16_t>(id),
          static_cast<std::uint16_t>(clampedPx),
          static_cast<std::uint32_t>(color.rgba()),
      };
      if (st.symLruMap.find(sk) == st.symLruMap.end()) {
        st.symLruOrder.emplace_front(sk, img);
        st.symLruMap[sk] = st.symLruOrder.begin();
        while (st.symLruOrder.size() > kCap) {
          st.symLruMap.erase(st.symLruOrder.back().first);
          st.symLruOrder.pop_back();
        }
      }
    }
  }
  return img;
}

} // namespace detail
} // namespace lerp::kit
