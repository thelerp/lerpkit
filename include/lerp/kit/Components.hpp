#pragma once

#include "lerp/kit/LerpKit.hpp"

#include <QCoreApplication>
#include <QImage>
#include <QMetaObject>
#include <QObject>
#include <QPointer>
#include <QString>

#include <atomic>
#include <functional>
#include <memory>
#include <vector>

namespace lerp::kit {

// Thread-Safe Async UI Dispatcher (Replaces 8x copy-pasted SharedState)
template <typename Owner = QObject>
struct UiDispatcher {
  QPointer<Owner> owner;
  std::atomic<bool> alive{true};

  explicit UiDispatcher(Owner* o = nullptr) : owner(o) {}

  void shutdown() noexcept { alive.store(false, std::memory_order_release); }

  template <typename Fn>
  static void post(const std::shared_ptr<UiDispatcher>& self, Fn&& fn) {
    if (!self || !self->alive.load(std::memory_order_acquire)) return;
    QCoreApplication* app = QCoreApplication::instance();
    if (!app) return;
    QMetaObject::invokeMethod(
        app,
        [self, f = std::forward<Fn>(fn)]() mutable {
          if (!self->alive.load(std::memory_order_acquire) || !self->owner) return;
          f();
        },
        Qt::QueuedConnection);
  }
};

// Smart Filename Extension Offset (Stem Selection)
// Returns the character index where the filename extension starts (for regular
// files), handling dotfiles (".bashrc"), spaces in non-extensions, and compound
// archive extensions (".tar.gz", ".tar.xz", ".tar.zst", ".tar.bz2").
// Returns name.size() if there is no extension.
[[nodiscard]] int filenameExtensionOffset(const QString& name);

// Wraps a file/folder name to at most `maxLines` rows within `maxLineWidth` pixels.
// If it exceeds `maxLines`, keeps the first `maxLines - 1` lines intact and places
// an ellipsis (`…`) on the final line right before the trailing stem + extension.
[[nodiscard]] QString formatWrappedFilename(const QString& name, int fontPx,
                                            qreal maxLineWidth, int maxLines = 3,
                                            QFont::Weight weight = QFont::Normal);

// Unified FreeDesktop Icon Theme Lookup (Full-Color MIME/Folder/App Icons)
// Resolves full-color icons from the active icon pack following index.theme
// Directories= and Inherits= chains with a bounded LRU cache.
[[nodiscard]] QImage renderThemeColorIcon(const QStringList& candidateNames, int physPx);
void invalidateIconThemeCache();

// Reusable Tokenized UI Component Builders
Button* makeIconButton(IconId icon, std::function<void()> onClick,
                       qreal size = Tokens::ControlSize::Sm,
                       qreal iconPx = 15.0,
                       ButtonVariant variant = ButtonVariant::Ghost,
                       bool circular = false);

struct BadgeHandles {
  FlexItem* root = nullptr;
  Label* label = nullptr;
};

BadgeHandles makeBadge(const QString& text,
                       ColorRole bg = ColorRole::SurfaceHigh,
                       ColorRole fg = ColorRole::TextMuted,
                       qreal radius = Tokens::Radius::Pill);

struct EmptyStateSpec {
  IconId icon = IconId::Info;
  QString title;
  QString subtitle;
  QString ctaLabel;
  std::function<void()> onCta;
  bool framedCard = false;
};

FlexItem* makeEmptyState(const EmptyStateSpec& spec);

// Inner workspace surface sheet (rounded top-left corner when sidebar is shown).
FlexItem* makeWorkspaceSheet(FlexDirection dir = FlexDirection::Column, bool sidebarVisible = true);

// Canonical circular top-right chrome button (identical across windows, sheets, and popups).
Button* makeWindowControlButton(IconId icon, std::function<void()> onClick);

struct InputDialogSpec {
  QString title;
  QString subtitle;
  QString initialValue;
  QString placeholder;
  QString confirmLabel = QStringLiteral("OK");
  QString cancelLabel = QStringLiteral("Cancel");
  bool passwordMode = false;
  bool selectAllOnOpen = false;
  int selectRangeEnd = -1; // If >= 0, selects [0, selectRangeEnd) on open (e.g. stem rename).
  bool toggleStemOnF2 = false;
  qreal width = 380.0;
  std::function<QString(const QString&)> validate; // Return non-empty error text to block submit.
  std::function<void(const QString&)> onAccept;
  std::function<void()> onCancel;
};

void showInputDialog(Window* win, const InputDialogSpec& spec);

struct ConfirmDialogSpec {
  QString title;
  QString message;
  QString confirmLabel = QStringLiteral("Confirm");
  QString cancelLabel = QStringLiteral("Cancel");
  bool danger = false;
  qreal width = 360.0;
  std::function<void()> onConfirm;
  std::function<void()> onCancel;
};

void showConfirmDialog(Window* win, const ConfirmDialogSpec& spec);

// Native XDG / Lerp File Chooser Dialog (async, Landlock-safe via portal)
enum class FileChooserMode {
  OpenFile = 0,
  OpenFiles,
  OpenFolder,
  SaveFile,
};

struct FileChooserFilter {
  QString name;         // e.g. "PDF Documents"
  QStringList patterns; // Glob patterns, e.g. {"*.pdf"}
};

struct FileChooserSpec {
  FileChooserMode mode = FileChooserMode::OpenFile;
  QString title;
  QString acceptLabel;
  QString currentFolder;
  QString currentName; // Initial filename for SaveFile
  std::vector<FileChooserFilter> filters;
  std::function<void(const QStringList& paths)> onAccept;
  std::function<void()> onCancel;
};

void showFileChooser(Window* win, const FileChooserSpec& spec);

// Unified Sandboxed Thumbnail Pool (lerp-thumb-worker + XDG Cache + LRU)
// Shared across Files, FileChooser, and Settings Wallpaper Gallery.
class ThumbnailPool final : public QObject {
  Q_OBJECT
public:
  static ThumbnailPool& instance();
  ~ThumbnailPool() override;

  // Fast memory-cache lookup (returns true if cached image meets minDim or natural size).
  [[nodiscard]] bool tryGet(const QString& path, int minDim, QImage& out) const;
  [[nodiscard]] bool isKnownFailed(const QString& path) const;

  // Synchronous sandboxed decode with XDG disk cache + memory LRU (safe on worker threads).
  [[nodiscard]] QImage decodeSync(const QString& path, int maxDim);

  // Bounded 3-worker async decode with priority FIFO queue; callback fires on UI thread.
  // Pass `scope` to drop stale completions after navigation; concurrent requests for the
  // same (path, maxDim) are deduplicated while delivering `onReady` to every waiting caller.
  void request(QObject* scope, const QString& path, int maxDim, bool priority,
               std::function<void(const QImage&)> onReady);

  void invalidate(const QString& path);
  void cancelFor(QObject* scope);

private:
  ThumbnailPool();
  void pumpQueue();

  struct Impl;
  std::shared_ptr<Impl> m_impl;
};

} // namespace lerp::kit
