// Unified Sandboxed ThumbnailPool (LRU cache + XDG thumbnail cache + lerp-thumb-worker).
#include "lerp/kit/LerpKit.hpp"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QMetaObject>
#include <QProcess>
#include <QStandardPaths>
#include <QUrl>

#include <algorithm>
#include <atomic>
#include <deque>
#include <list>
#include <mutex>
#include <thread>
#include <unordered_map>

namespace lerp::kit {

// Unified Sandboxed ThumbnailPool
namespace {

QString findThumbWorkerPath() {
  static const QString cached = []() -> QString {
    const QString env = qEnvironmentVariable("LERP_THUMB_WORKER");
    if (!env.isEmpty() && QFileInfo(env).isExecutable()) return env;
    const QString appDir = QCoreApplication::applicationDirPath();
    const QStringList candidates = {
        appDir + QStringLiteral("/lerp-thumb-worker"),
        QDir::homePath() + QStringLiteral("/.local/bin/lerp-thumb-worker"),
        QStringLiteral("/usr/local/bin/lerp-thumb-worker"),
        QStringLiteral("/usr/bin/lerp-thumb-worker"),
    };
    for (const QString& c : candidates) {
      if (QFileInfo(c).isExecutable()) return c;
    }
    return QStandardPaths::findExecutable(QStringLiteral("lerp-thumb-worker"));
  }();
  return cached;
}

QString xdgThumbCachePath(const QString& canonicalPath) {
  const QByteArray uri = QUrl::fromLocalFile(canonicalPath).toEncoded();
  const QString md5 = QString::fromLatin1(QCryptographicHash::hash(uri, QCryptographicHash::Md5).toHex());
  return QDir::homePath() + QStringLiteral("/.cache/thumbnails/normal/") + md5 + QStringLiteral(".png");
}

} // namespace

struct ThumbnailPool::Impl {
  static constexpr std::size_t kLruCap = 256;
  static constexpr int kMaxWorkers = 3;

  struct CacheEntry {
    QImage image;
    qint64 mtimeSec = 0;
    int requestedDim = 0; // Requested maxDim when decoded (handles naturally <128px images without infinite retry)
    bool failed = false;  // Negative cache for corrupt/unreadable files
  };

  struct CallbackEntry {
    QPointer<QObject> scope;
    std::function<void(const QImage&)> onReady;
  };

  struct Job {
    std::string key;
    QString path;
    int maxDim = 256;
  };

  mutable std::mutex cacheMu;
  std::list<std::pair<QString, CacheEntry>> lruOrder;
  std::unordered_map<QString, decltype(lruOrder)::iterator> lruMap;

  std::deque<Job> priorityQueue;
  std::deque<Job> normalQueue;
  std::unordered_map<std::string, std::vector<CallbackEntry>> waiters;
  int activeWorkers = 0;
  std::atomic<bool> shuttingDown{false};

  QImage decodeInto(const QString& path, int maxDim) {
    if (shuttingDown.load(std::memory_order_acquire) || path.isEmpty()) return {};
    const QFileInfo fi(path);
    if (!fi.exists() || !fi.isFile()) return {};
    const qint64 mtime = fi.lastModified().toSecsSinceEpoch();
    const int dim = std::clamp(maxDim, 48, 1024);

    {
      std::lock_guard<std::mutex> lk(cacheMu);
      auto it = lruMap.find(path);
      if (it != lruMap.end() && it->second->second.mtimeSec == mtime) {
        const auto& entry = it->second->second;
        if (entry.failed) return {};
        const QImage& img = entry.image;
        const int maxSide = std::max(img.width(), img.height());
        if (!img.isNull() && (maxSide >= std::min(dim, 256) || entry.requestedDim >= dim)) {
          lruOrder.splice(lruOrder.begin(), lruOrder, it->second);
          return img;
        }
      }
    }

    QImage decoded;
    const QString canonical = fi.canonicalFilePath();
    if (!canonical.isEmpty() && dim <= 256) {
      const QString cachePath = xdgThumbCachePath(canonical);
      const QFileInfo cfi(cachePath);
      if (cfi.exists() && cfi.lastModified().toSecsSinceEpoch() >= mtime) {
        QImage diskImg(cachePath);
        if (!diskImg.isNull() && std::max(diskImg.width(), diskImg.height()) >= std::min(dim, 160)) {
          decoded = diskImg;
        }
      }
    }

    if (decoded.isNull() && !shuttingDown.load(std::memory_order_acquire)) {
      const QString worker = findThumbWorkerPath();
      if (!worker.isEmpty()) {
        QProcess proc;
        proc.start(worker, {path, QString::number(dim), QString::number(dim)});
        if (proc.waitForStarted(1500) && proc.waitForFinished(6000) &&
            proc.exitStatus() == QProcess::NormalExit && proc.exitCode() == 0) {
          const QByteArray bytes = proc.readAllStandardOutput();
          decoded.loadFromData(bytes, "PNG");
        } else {
          proc.kill();
          proc.waitForFinished(300);
        }
      }
    }

    if (shuttingDown.load(std::memory_order_acquire)) return {};

    std::lock_guard<std::mutex> lk(cacheMu);
    if (auto it = lruMap.find(path); it != lruMap.end()) {
      lruOrder.erase(it->second);
      lruMap.erase(it);
    }
    if (!decoded.isNull()) {
      decoded = decoded.hasAlphaChannel() ? decoded.convertToFormat(QImage::Format_ARGB32_Premultiplied)
                                          : decoded.convertToFormat(QImage::Format_RGB32);
      lruOrder.emplace_front(path, CacheEntry{decoded, mtime, dim, false});
    } else {
      // Negative cache entry prevents infinite subprocess retries for corrupt/unsupported files.
      lruOrder.emplace_front(path, CacheEntry{QImage{}, mtime, dim, true});
    }
    lruMap[path] = lruOrder.begin();
    if (lruOrder.size() > kLruCap) {
      lruMap.erase(lruOrder.back().first);
      lruOrder.pop_back();
    }
    return decoded;
  }
};

ThumbnailPool& ThumbnailPool::instance() {
  static ThumbnailPool* s_pool = nullptr;
  if (!s_pool) {
    s_pool = new ThumbnailPool();
    if (auto* app = QCoreApplication::instance()) {
      s_pool->setParent(app);
      QObject::connect(app, &QObject::destroyed, app, []() { s_pool = nullptr; });
    }
  }
  return *s_pool;
}

ThumbnailPool::ThumbnailPool() : m_impl(std::make_shared<Impl>()) {}
ThumbnailPool::~ThumbnailPool() {
  if (m_impl) {
    m_impl->shuttingDown.store(true, std::memory_order_release);
  }
}

bool ThumbnailPool::tryGet(const QString& path, int minDim, QImage& out) const {
  if (path.isEmpty() || !m_impl) return false;
  std::lock_guard<std::mutex> lk(m_impl->cacheMu);
  auto it = m_impl->lruMap.find(path);
  if (it == m_impl->lruMap.end()) return false;
  const auto& entry = it->second->second;
  if (entry.failed || entry.image.isNull()) return false;
  const int maxSide = std::max(entry.image.width(), entry.image.height());
  // Accept if cached thumbnail meets minDim, is at least 128px, OR was already decoded at >= minDim
  // (naturally small images <128px must hit cache instead of infinitely re-forking lerp-thumb-worker!).
  if (maxSide < minDim && maxSide < 128 && entry.requestedDim < minDim) {
    return false;
  }
  m_impl->lruOrder.splice(m_impl->lruOrder.begin(), m_impl->lruOrder, it->second);
  out = entry.image;
  return true;
}

bool ThumbnailPool::isKnownFailed(const QString& path) const {
  if (path.isEmpty() || !m_impl) return false;
  std::lock_guard<std::mutex> lk(m_impl->cacheMu);
  auto it = m_impl->lruMap.find(path);
  return (it != m_impl->lruMap.end() && it->second->second.failed);
}

QImage ThumbnailPool::decodeSync(const QString& path, int maxDim) {
  return m_impl ? m_impl->decodeInto(path, maxDim) : QImage{};
}

void ThumbnailPool::request(QObject* scope, const QString& path, int maxDim, bool priority,
                            std::function<void(const QImage&)> onReady) {
  if (path.isEmpty() || !onReady || !m_impl || m_impl->shuttingDown.load(std::memory_order_acquire)) return;
  QImage cached;
  if (tryGet(path, std::min(maxDim, 256), cached)) {
    onReady(cached);
    return;
  }
  if (isKnownFailed(path)) {
    onReady(QImage{});
    return;
  }
  const int dim = std::clamp(maxDim, 48, 1024);
  const std::string key = path.toStdString() + "#" + std::to_string(dim);
  auto it = m_impl->waiters.find(key);
  if (it != m_impl->waiters.end()) {
    // Deduplicate decode work while still delivering onReady to every waiting caller.
    it->second.push_back(Impl::CallbackEntry{QPointer<QObject>(scope), std::move(onReady)});
    return;
  }
  m_impl->waiters[key].push_back(Impl::CallbackEntry{QPointer<QObject>(scope), std::move(onReady)});

  Impl::Job job{key, path, dim};
  if (priority) {
    m_impl->priorityQueue.push_back(std::move(job));
  } else {
    if (m_impl->normalQueue.size() > 160) {
      const auto& dropped = m_impl->normalQueue.front();
      m_impl->waiters.erase(dropped.key);
      m_impl->normalQueue.pop_front();
    }
    m_impl->normalQueue.push_back(std::move(job));
  }
  pumpQueue();
}

void ThumbnailPool::invalidate(const QString& path) {
  if (!m_impl) return;
  std::lock_guard<std::mutex> lk(m_impl->cacheMu);
  if (auto it = m_impl->lruMap.find(path); it != m_impl->lruMap.end()) {
    m_impl->lruOrder.erase(it->second);
    m_impl->lruMap.erase(it);
  }
}

void ThumbnailPool::cancelFor(QObject* scope) {
  if (!m_impl) return;
  for (auto it = m_impl->waiters.begin(); it != m_impl->waiters.end(); ) {
    auto& vec = it->second;
    vec.erase(std::remove_if(vec.begin(), vec.end(), [scope](const Impl::CallbackEntry& cb) {
      return cb.scope.isNull() || cb.scope.data() == scope;
    }), vec.end());
    if (vec.empty()) it = m_impl->waiters.erase(it);
    else ++it;
  }
  auto purge = [this](std::deque<Impl::Job>& q) {
    q.erase(std::remove_if(q.begin(), q.end(), [this](const Impl::Job& j) {
              return !m_impl->waiters.contains(j.key);
            }),
            q.end());
  };
  purge(m_impl->priorityQueue);
  purge(m_impl->normalQueue);
}

void ThumbnailPool::pumpQueue() {
  if (!m_impl || m_impl->shuttingDown.load(std::memory_order_acquire)) return;
  while (m_impl->activeWorkers < Impl::kMaxWorkers) {
    Impl::Job job;
    if (!m_impl->priorityQueue.empty()) {
      job = std::move(m_impl->priorityQueue.front());
      m_impl->priorityQueue.pop_front();
    } else if (!m_impl->normalQueue.empty()) {
      job = std::move(m_impl->normalQueue.front());
      m_impl->normalQueue.pop_front();
    } else {
      break;
    }

    if (!m_impl->waiters.contains(job.key)) {
      continue;
    }

    ++m_impl->activeWorkers;
    auto impl = m_impl;
    QPointer<ThumbnailPool> self(this);
    std::thread([impl, self, job = std::move(job)]() mutable {
      if (impl->shuttingDown.load(std::memory_order_acquire)) return;
      QImage img = impl->decodeInto(job.path, job.maxDim);
      if (impl->shuttingDown.load(std::memory_order_acquire)) return;
      QCoreApplication* app = QCoreApplication::instance();
      if (!app) return;
      QMetaObject::invokeMethod(
          app,
          [impl, self, key = std::move(job.key), img = std::move(img)]() mutable {
            if (impl->shuttingDown.load(std::memory_order_acquire) || !self) return;
            impl->activeWorkers = std::max(0, impl->activeWorkers - 1);
            std::vector<Impl::CallbackEntry> cbs;
            if (auto it = impl->waiters.find(key); it != impl->waiters.end()) {
              cbs = std::move(it->second);
              impl->waiters.erase(it);
            }
            for (auto& cb : cbs) {
              if (!cb.scope.isNull() && cb.onReady) {
                cb.onReady(img);
              }
            }
            self->pumpQueue();
          },
          Qt::QueuedConnection);
    }).detach();
  }
}


} // namespace lerp::kit
