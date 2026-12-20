// Native XDG / Lerp File Chooser Client (org.freedesktop.portal.FileChooser + lerp-chooser fallback).
#include "lerp/kit/LerpKit.hpp"

#include <QCoreApplication>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusPendingCall>
#include <QDBusPendingCallWatcher>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QUrl>

#include <atomic>
#include <memory>

namespace lerp::kit::detail {

struct PortalFilterRule {
  quint32 type = 0; // 0 = glob, 1 = MIME
  QString pattern;
};

struct PortalFilterEntry {
  QString name;
  QList<PortalFilterRule> rules;
};

QDBusArgument& operator<<(QDBusArgument& arg, const PortalFilterRule& r) {
  arg.beginStructure();
  arg << r.type << r.pattern;
  arg.endStructure();
  return arg;
}

const QDBusArgument& operator>>(const QDBusArgument& arg, PortalFilterRule& r) {
  arg.beginStructure();
  arg >> r.type >> r.pattern;
  arg.endStructure();
  return arg;
}

QDBusArgument& operator<<(QDBusArgument& arg, const PortalFilterEntry& f) {
  arg.beginStructure();
  arg << f.name << f.rules;
  arg.endStructure();
  return arg;
}

const QDBusArgument& operator>>(const QDBusArgument& arg, PortalFilterEntry& f) {
  arg.beginStructure();
  arg >> f.name >> f.rules;
  arg.endStructure();
  return arg;
}

} // namespace lerp::kit::detail

Q_DECLARE_METATYPE(lerp::kit::detail::PortalFilterRule)
Q_DECLARE_METATYPE(QList<lerp::kit::detail::PortalFilterRule>)
Q_DECLARE_METATYPE(lerp::kit::detail::PortalFilterEntry)
Q_DECLARE_METATYPE(QList<lerp::kit::detail::PortalFilterEntry>)

namespace lerp::kit {

// Native XDG / Lerp File Chooser (org.freedesktop.portal.FileChooser)
namespace {

using detail::PortalFilterRule;
using detail::PortalFilterEntry;

void registerPortalMetaTypes() {
  static bool registered = false;
  if (registered) return;
  registered = true;
  qDBusRegisterMetaType<PortalFilterRule>();
  qDBusRegisterMetaType<QList<PortalFilterRule>>();
  qDBusRegisterMetaType<PortalFilterEntry>();
  qDBusRegisterMetaType<QList<PortalFilterEntry>>();
}

QVariantMap unpackDBusVariantMap(const QVariant& value) {
  if (value.metaType().id() == QMetaType::QVariantMap) return value.toMap();
  if (value.canConvert<QDBusArgument>()) {
    QVariantMap out;
    const auto arg = value.value<QDBusArgument>();
    arg.beginMap();
    while (!arg.atEnd()) {
      QString key;
      QDBusVariant val;
      arg.beginMapEntry();
      arg >> key >> val;
      arg.endMapEntry();
      out.insert(key, val.variant());
    }
    arg.endMap();
    return out;
  }
  return {};
}

QStringList unpackDBusStringList(const QVariant& value) {
  if (value.metaType().id() == QMetaType::QStringList) return value.toStringList();
  if (value.canConvert<QDBusArgument>()) {
    QStringList out;
    const auto arg = value.value<QDBusArgument>();
    arg.beginArray();
    while (!arg.atEnd()) {
      QString s;
      arg >> s;
      out.append(s);
    }
    arg.endArray();
    return out;
  }
  return value.toStringList();
}

QStringList urisToLocalPaths(const QStringList& uris) {
  QStringList paths;
  for (const QString& raw : uris) {
    const QUrl url(raw);
    QString p = url.isLocalFile() ? url.toLocalFile() : raw;
    if (!p.isEmpty()) paths.append(p);
  }
  return paths;
}

QString expectedPortalRequestPath(const QDBusConnection& bus, const QString& token) {
  QString sender = bus.baseService();
  if (sender.startsWith(QLatin1Char(':'))) sender.remove(0, 1);
  sender.replace(QLatin1Char('.'), QLatin1Char('_'));
  if (sender.isEmpty()) return {};
  return QStringLiteral("/org/freedesktop/portal/desktop/request/%1/%2").arg(sender, token);
}

void launchDirectLerpChooserFallback(Window* win, FileChooserSpec spec) {
  const QString bin = QDir::homePath() + QStringLiteral("/.local/bin/lerp-chooser");
  if (!QFileInfo::exists(bin)) {
    if (spec.onCancel) spec.onCancel();
    return;
  }
  QJsonObject obj;
  obj.insert(QStringLiteral("mode"), spec.mode == FileChooserMode::SaveFile ? QStringLiteral("save") : QStringLiteral("open"));
  if (!spec.title.isEmpty()) obj.insert(QStringLiteral("title"), spec.title);
  if (!spec.acceptLabel.isEmpty()) obj.insert(QStringLiteral("accept_label"), spec.acceptLabel);
  obj.insert(QStringLiteral("multiple"), spec.mode == FileChooserMode::OpenFiles);
  obj.insert(QStringLiteral("directory"), spec.mode == FileChooserMode::OpenFolder);
  if (!spec.currentFolder.isEmpty()) obj.insert(QStringLiteral("current_folder"), spec.currentFolder);
  if (!spec.currentName.isEmpty()) obj.insert(QStringLiteral("current_name"), spec.currentName);
  if (!spec.filters.empty()) {
    QJsonArray farr;
    for (const auto& f : spec.filters) {
      QJsonObject fo;
      fo.insert(QStringLiteral("name"), f.name);
      QJsonArray parr;
      for (const QString& pat : f.patterns) {
        QJsonObject po;
        po.insert(QStringLiteral("type"), 0);
        po.insert(QStringLiteral("value"), pat);
        parr.append(po);
      }
      fo.insert(QStringLiteral("patterns"), parr);
      farr.append(fo);
    }
    obj.insert(QStringLiteral("filters"), farr);
  }

  auto* proc = new QProcess(win);
  QPointer<Window> safeWin(win);
  auto done = std::make_shared<bool>(false);
  auto onAccept = std::move(spec.onAccept);
  auto onCancel = std::move(spec.onCancel);
  QObject::connect(proc, &QProcess::errorOccurred, proc,
                   [proc, safeWin, done, onCancel](QProcess::ProcessError err) {
                     if (err != QProcess::FailedToStart || *done) return;
                     *done = true;
                     proc->deleteLater();
                     if (safeWin && onCancel) onCancel();
                   });
  QObject::connect(proc, &QProcess::finished, proc,
                   [proc, safeWin, done, onAccept, onCancel](int exitCode, QProcess::ExitStatus status) {
                     if (*done) return;
                     *done = true;
                     const QByteArray out = proc->readAllStandardOutput().trimmed();
                     proc->deleteLater();
                     if (!safeWin) return;
                     if (status == QProcess::NormalExit && exitCode == 0 && !out.isEmpty()) {
                       const QJsonObject res = QJsonDocument::fromJson(out).object();
                       QStringList uris;
                       for (const QJsonValue& v : res.value(QStringLiteral("uris")).toArray()) {
                         uris.append(v.toString());
                       }
                       const QStringList paths = urisToLocalPaths(uris);
                       if (!paths.isEmpty() && onAccept) {
                         onAccept(paths);
                         return;
                       }
                     }
                     if (onCancel) onCancel();
                   });
  proc->start(bin, {QStringLiteral("--wait"), QStringLiteral("--spec"),
                    QString::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Compact))});
}

class PortalFileChooserSession final : public QObject {
  Q_OBJECT
public:
  PortalFileChooserSession(Window* win, FileChooserSpec spec)
      : QObject(win), m_win(win), m_spec(std::move(spec)) {
    registerPortalMetaTypes();
    startPortal();
  }

private Q_SLOTS:
  void onPortalResponse(const QDBusMessage& msg) {
    if (m_finished) return;
    m_finished = true;
    unsubscribe();
    const QList<QVariant> args = msg.arguments();
    bool ok = false;
    const quint32 code = args.value(0).toUInt(&ok);
    if (ok && code == 0) {
      const QVariantMap results = unpackDBusVariantMap(args.value(1));
      const QStringList paths = urisToLocalPaths(unpackDBusStringList(results.value(QStringLiteral("uris"))));
      if (!paths.isEmpty() && m_spec.onAccept && m_win) {
        m_spec.onAccept(paths);
        deleteLater();
        return;
      }
    }
    if (m_spec.onCancel && m_win) m_spec.onCancel();
    deleteLater();
  }

private:
  void unsubscribe() {
    if (!m_handlePath.isEmpty()) {
      QDBusConnection::sessionBus().disconnect(
          QStringLiteral("org.freedesktop.portal.Desktop"),
          m_handlePath,
          QStringLiteral("org.freedesktop.portal.Request"),
          QStringLiteral("Response"),
          this,
          SLOT(onPortalResponse(QDBusMessage)));
      m_handlePath.clear();
    }
  }

  void startPortal() {
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
      m_finished = true;
      launchDirectLerpChooserFallback(m_win, std::move(m_spec));
      deleteLater();
      return;
    }

    static std::atomic<quint64> s_seq{1};
    const QString token = QStringLiteral("lerpkit_fc_%1_%2")
                              .arg(QCoreApplication::applicationPid())
                              .arg(s_seq.fetch_add(1));

    const QString predicted = expectedPortalRequestPath(bus, token);
    if (!predicted.isEmpty()) {
      m_handlePath = predicted;
      bus.connect(QStringLiteral("org.freedesktop.portal.Desktop"),
                  m_handlePath,
                  QStringLiteral("org.freedesktop.portal.Request"),
                  QStringLiteral("Response"),
                  this,
                  SLOT(onPortalResponse(QDBusMessage)));
    }

    QVariantMap options;
    options.insert(QStringLiteral("handle_token"), token);
    options.insert(QStringLiteral("modal"), true);
    if (!m_spec.acceptLabel.isEmpty()) options.insert(QStringLiteral("accept_label"), m_spec.acceptLabel);
    if (m_spec.mode == FileChooserMode::OpenFiles) options.insert(QStringLiteral("multiple"), true);
    if (m_spec.mode == FileChooserMode::OpenFolder) options.insert(QStringLiteral("directory"), true);

    if (!m_spec.currentFolder.isEmpty()) {
      QString folder = QDir::cleanPath(m_spec.currentFolder);
      if (!QFileInfo(folder).isDir()) folder = QFileInfo(folder).absolutePath();
      QByteArray encoded = QFile::encodeName(folder);
      if (!encoded.isEmpty()) {
        encoded.append('\0'); // XDG portal requires NUL-terminated byte array
        options.insert(QStringLiteral("current_folder"), encoded);
      }
    }
    if (m_spec.mode == FileChooserMode::SaveFile && !m_spec.currentName.isEmpty()) {
      options.insert(QStringLiteral("current_name"), m_spec.currentName);
    }
    if (!m_spec.filters.empty()) {
      QList<PortalFilterEntry> portalFilters;
      for (const auto& f : m_spec.filters) {
        PortalFilterEntry entry;
        entry.name = f.name;
        for (const QString& pat : f.patterns) {
          if (!pat.isEmpty()) entry.rules.append(PortalFilterRule{0u, pat});
        }
        if (!entry.rules.isEmpty()) portalFilters.append(std::move(entry));
      }
      if (!portalFilters.isEmpty()) {
        options.insert(QStringLiteral("filters"), QVariant::fromValue(portalFilters));
        options.insert(QStringLiteral("current_filter"), QVariant::fromValue(portalFilters.first()));
      }
    }

    QString title = m_spec.title;
    if (title.isEmpty()) {
      switch (m_spec.mode) {
        case FileChooserMode::OpenFile:   title = QStringLiteral("Open File"); break;
        case FileChooserMode::OpenFiles:  title = QStringLiteral("Open Files"); break;
        case FileChooserMode::OpenFolder: title = QStringLiteral("Select Folder"); break;
        case FileChooserMode::SaveFile:   title = QStringLiteral("Save File"); break;
      }
    }

    const QString method = (m_spec.mode == FileChooserMode::SaveFile)
        ? QStringLiteral("SaveFile")
        : QStringLiteral("OpenFile");

    QDBusMessage call = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.portal.Desktop"),
        QStringLiteral("/org/freedesktop/portal/desktop"),
        QStringLiteral("org.freedesktop.portal.FileChooser"),
        method);
    call << QString() << title << options;

    auto* watcher = new QDBusPendingCallWatcher(bus.asyncCall(call, 10000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher* w) {
      w->deleteLater();
      if (m_finished) return;
      const QDBusMessage reply = w->reply();
      if (reply.type() != QDBusMessage::ReplyMessage) {
        m_finished = true;
        unsubscribe();
        launchDirectLerpChooserFallback(m_win, std::move(m_spec));
        deleteLater();
        return;
      }
      const QString actualPath = reply.arguments().value(0).value<QDBusObjectPath>().path();
      if (!actualPath.isEmpty() && actualPath != m_handlePath) {
        unsubscribe();
        m_handlePath = actualPath;
        QDBusConnection::sessionBus().connect(
            QStringLiteral("org.freedesktop.portal.Desktop"),
            m_handlePath,
            QStringLiteral("org.freedesktop.portal.Request"),
            QStringLiteral("Response"),
            this,
            SLOT(onPortalResponse(QDBusMessage)));
      }
    });
  }

  QPointer<Window> m_win;
  FileChooserSpec m_spec;
  QString m_handlePath;
  bool m_finished = false;
};

} // namespace

void showFileChooser(Window* win, const FileChooserSpec& spec) {
  if (!win) return;
  new PortalFileChooserSession(win, spec);
}


} // namespace lerp::kit

#include "FileChooserClient.moc"
