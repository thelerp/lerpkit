#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QTimer>

namespace lerp::kit {

// Landlock-safe per-app atomic JSON preferences store.
// Persists strictly inside $XDG_CONFIG_HOME/lerp/apps/<appId>/prefs.json
// (each sandboxed app receives Landlock RW access ONLY to its own subdirectory).
class AppSettings final : public QObject {
  Q_OBJECT
public:
  explicit AppSettings(QString appId, QObject* parent = nullptr);
  ~AppSettings() override;

  [[nodiscard]] const QString& appId() const noexcept { return m_appId; }
  [[nodiscard]] const QString& filePath() const noexcept { return m_path; }
  [[nodiscard]] bool hasParseError() const noexcept { return m_parseError; }
  [[nodiscard]] bool contains(const QString& key) const;

  [[nodiscard]] bool getBool(const QString& key, bool fallback = false) const;
  [[nodiscard]] int getInt(const QString& key, int fallback = 0) const;
  [[nodiscard]] double getDouble(const QString& key, double fallback = 0.0) const;
  [[nodiscard]] QString getString(const QString& key, const QString& fallback = {}) const;
  [[nodiscard]] QJsonArray getArray(const QString& key) const;
  [[nodiscard]] QJsonObject getObject(const QString& key) const;
  [[nodiscard]] QJsonObject root() const { return m_root; }

  void set(const QString& key, const QJsonValue& value);
  void setRoot(const QJsonObject& obj);
  void remove(const QString& key);
  bool flush();

private:
  void loadFromDisk();
  void scheduleSave();

  QString m_appId;
  QString m_path;
  QJsonObject m_root;
  QTimer m_debounce;
  bool m_dirty = false;
  bool m_parseError = false;
};

} // namespace lerp::kit
