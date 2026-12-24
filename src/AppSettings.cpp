#include "lerp/kit/AppSettings.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QRandomGenerator>

#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace lerp::kit {

namespace {

constexpr qint64 kMaxAppPrefsBytes = 2 * 1024 * 1024;

QString sanitizeAppId(const QString& raw) {
  QString out;
  out.reserve(raw.size());
  for (QChar c : raw) {
    if (c.isLetterOrNumber() || c == QLatin1Char('-') || c == QLatin1Char('_')
        || c == QLatin1Char('.')) {
      out.append(c);
    }
  }
  while (out.contains(QStringLiteral("..")))
    out.remove(QStringLiteral(".."));
  while (out.startsWith(QLatin1Char('.')))
    out.remove(0, 1);
  while (out.endsWith(QLatin1Char('.')))
    out.chop(1);
  return out.isEmpty() ? QStringLiteral("app") : out;
}

QString resolveAppPrefsPath(const QString& sanitizedAppId) {
  const QString cfgHome = qEnvironmentVariableIsSet("XDG_CONFIG_HOME")
                              ? qEnvironmentVariable("XDG_CONFIG_HOME")
                              : (QDir::homePath() + QStringLiteral("/.config"));
  return cfgHome + QStringLiteral("/lerp/apps/") + sanitizedAppId
         + QStringLiteral("/prefs.json");
}

bool writeFileAtomicNoFollow(const QString& path, const QByteArray& bytes) {
  if (bytes.size() > kMaxAppPrefsBytes) return false;
  const QFileInfo fi(path);
  const QString dirPath = fi.absolutePath();
  const QByteArray baseName = QFile::encodeName(fi.fileName());
  if (baseName.isEmpty() || !QDir().mkpath(dirPath)) return false;

  const int dirFd =
      ::open(QFile::encodeName(dirPath).constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
  if (dirFd < 0) return false;

  struct stat st{};
  if (::fstatat(dirFd, baseName.constData(), &st, AT_SYMLINK_NOFOLLOW) == 0 && !S_ISREG(st.st_mode)) {
    ::close(dirFd);
    return false;
  }

  int fd = -1;
  QByteArray tmpName;
  for (int attempt = 0; attempt < 16; ++attempt) {
    tmpName = QByteArrayLiteral(".") + baseName + QByteArrayLiteral(".tmp.")
              + QByteArray::number(static_cast<qulonglong>(QRandomGenerator::system()->generate64()), 16);
    fd = ::openat(dirFd, tmpName.constData(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (fd >= 0 || errno != EEXIST) break;
  }
  if (fd < 0) {
    ::close(dirFd);
    return false;
  }

  bool ok = (::fchmod(fd, 0600) == 0);
  qsizetype written = 0;
  while (ok && written < bytes.size()) {
    const ssize_t n =
        ::write(fd, bytes.constData() + written, static_cast<size_t>(bytes.size() - written));
    if (n < 0) {
      if (errno == EINTR) continue;
      ok = false;
      break;
    }
    written += static_cast<qsizetype>(n);
  }
  if (ok && ::fsync(fd) != 0) ok = false;
  if (::close(fd) != 0) ok = false;

  if (!ok || ::renameat(dirFd, tmpName.constData(), dirFd, baseName.constData()) != 0) {
    ::unlinkat(dirFd, tmpName.constData(), 0);
    ::close(dirFd);
    return false;
  }
  (void)::fsync(dirFd);
  ::close(dirFd);
  return true;
}

} // namespace

AppSettings::AppSettings(QString appId, QObject* parent)
    : QObject(parent),
      m_appId(sanitizeAppId(appId)),
      m_path(resolveAppPrefsPath(m_appId)) {
  m_debounce.setSingleShot(true);
  m_debounce.setInterval(150);
  connect(&m_debounce, &QTimer::timeout, this, [this]() { (void)flush(); });
  loadFromDisk();
}

AppSettings::~AppSettings() {
  m_debounce.stop();
  if (m_dirty) (void)flush();
}

bool AppSettings::contains(const QString& key) const { return m_root.contains(key); }

bool AppSettings::getBool(const QString& key, bool fallback) const {
  const QJsonValue v = m_root.value(key);
  return v.isBool() ? v.toBool() : fallback;
}

int AppSettings::getInt(const QString& key, int fallback) const {
  const QJsonValue v = m_root.value(key);
  return v.isDouble() ? v.toInt(fallback) : fallback;
}

double AppSettings::getDouble(const QString& key, double fallback) const {
  const QJsonValue v = m_root.value(key);
  return v.isDouble() ? v.toDouble(fallback) : fallback;
}

QString AppSettings::getString(const QString& key, const QString& fallback) const {
  const QJsonValue v = m_root.value(key);
  return v.isString() ? v.toString() : fallback;
}

QJsonArray AppSettings::getArray(const QString& key) const {
  const QJsonValue v = m_root.value(key);
  return v.isArray() ? v.toArray() : QJsonArray{};
}

QJsonObject AppSettings::getObject(const QString& key) const {
  const QJsonValue v = m_root.value(key);
  return v.isObject() ? v.toObject() : QJsonObject{};
}

void AppSettings::set(const QString& key, const QJsonValue& value) {
  if (key.isEmpty()) return;
  if (m_root.contains(key) && m_root.value(key) == value) return;
  m_root.insert(key, value);
  scheduleSave();
}

void AppSettings::setRoot(const QJsonObject& obj) {
  QJsonObject normalized = obj;
  if (!normalized.contains(QStringLiteral("_version"))) {
    normalized.insert(QStringLiteral("_version"),
                      m_root.contains(QStringLiteral("_version"))
                          ? m_root.value(QStringLiteral("_version"))
                          : QJsonValue(1));
  }
  if (m_root == normalized) return;
  m_root = std::move(normalized);
  scheduleSave();
}

void AppSettings::remove(const QString& key) {
  if (!m_root.contains(key)) return;
  m_root.remove(key);
  scheduleSave();
}

void AppSettings::scheduleSave() {
  m_dirty = true;
  m_debounce.start();
}

void AppSettings::loadFromDisk() {
  m_parseError = false;
  const int fd = ::open(QFile::encodeName(m_path).constData(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
  if (fd < 0) {
    if (errno != ENOENT) m_parseError = true;
    return;
  }
  struct stat st{};
  if (::fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size > kMaxAppPrefsBytes) {
    ::close(fd);
    m_parseError = true;
    return;
  }
  QFile f;
  if (!f.open(fd, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle)) {
    ::close(fd);
    m_parseError = true;
    return;
  }
  const QByteArray bytes = f.read(kMaxAppPrefsBytes + 1);
  if (bytes.size() > kMaxAppPrefsBytes) {
    m_parseError = true;
    return;
  }
  QJsonParseError pe;
  const QJsonDocument doc = QJsonDocument::fromJson(bytes, &pe);
  if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
    m_parseError = true;
    return;
  }
  const QJsonObject obj = doc.object();
  if (obj.value(QStringLiteral("_version")).toInt(1) > 1) {
    m_parseError = true;
    m_root = obj;
    return;
  }
  m_root = obj;
}

bool AppSettings::flush() {
  if (!m_dirty) return true;
  if (m_parseError) return false;
  m_debounce.stop();

  if (!m_root.contains(QStringLiteral("_version")))
    m_root.insert(QStringLiteral("_version"), 1);

  const QByteArray bytes = QJsonDocument(m_root).toJson(QJsonDocument::Indented);
  if (!writeFileAtomicNoFollow(m_path, bytes)) return false;
  m_dirty = false;
  return true;
}

} // namespace lerp::kit
