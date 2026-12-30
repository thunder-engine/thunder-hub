#ifndef SETTINGSEXPORT_H
#define SETTINGSEXPORT_H

#include <QObject>
#include <QString>

class SettingsExport : public QObject {
    Q_OBJECT

public:
    explicit SettingsExport(QObject *parent = nullptr);

    // Exports Engine settings from QSettings to JSON format.
    // Returns true if export was performed, false if skipped or failed.
    bool exportEngineSettings();

    // Returns the path to the Engine settings JSON file.
    static QString engineSettingsFilePath();

    // Returns the directory where Engine settings are stored.
    static QString engineSettingsDirectory();

private:
    bool encodeValue(const QVariant &value, QJsonObject &encoded);
    bool encodeWindowGeometry(const QByteArray &data, QJsonObject &encoded);
    bool isProjectSettingsKey(const QString &key, const QVariant &value);
    bool exportProjectSettings(const QString &key, const QVariant &value);
    bool writeJsonFile(const QString &path, const QJsonObject &object);
};

#endif // SETTINGSEXPORT_H