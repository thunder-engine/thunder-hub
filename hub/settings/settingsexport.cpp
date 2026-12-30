#include "settingsexport.h"

#include <QCoreApplication>
#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRect>
#include <QSettings>
#include <QStandardPaths>

namespace {
    const char *gType("type");
    const char *gValue("value");

    // Engine company name (must match Thunder.qbs COMPANY_NAME).
    const char *gEngineCompany("ThunderEngine");

    // Legacy editor name (must match Thunder.qbs EDITOR_NAME).
    const char *gLegacyEditor("WorldEditor");

    // New editor name (must match Thunder.qbs STUDIO_NAME).
    const char *gStudioEditor("Studio");

    QString engineConfigLocation() {
        // Use AppConfigLocation to match StandardPaths::ConfigLocation in Thunder Engine
        // QStandardPaths::AppConfigLocation returns LocalAppData/<OrgName>/<AppName>
        // We just need to remove <AppName>
        QString configPath = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
        // Remove the application name from the path (ThunderHub)
        int lastSlash = configPath.lastIndexOf('/');
        if(lastSlash > 0) {
            configPath = configPath.left(lastSlash);
        }
        return configPath;
    }

    bool decodeQtWindowGeometry(const QByteArray &data, QJsonObject &geometry) {
        if(data.size() < static_cast<int>(sizeof(quint32))) {
            return false;
        }

        QDataStream stream(data);
        stream.setVersion(QDataStream::Qt_4_0);

        quint32 magic = 0;
        quint16 majorVersion = 0;
        quint16 minorVersion = 0;
        stream >> magic >> majorVersion >> minorVersion;
        if(magic != 0x1D9D0CB || majorVersion < 1 || majorVersion > 3) {
            return false;
        }

        QRect frameGeometry;
        QRect normalGeometry;
        qint32 screenNumber = -1;
        quint8 maximized = 0;
        quint8 fullScreen = 0;
        qint32 screenWidth = 0;
        QRect savedGeometry;

        stream >> frameGeometry
               >> normalGeometry
               >> screenNumber
               >> maximized
               >> fullScreen;
        if(majorVersion > 1) {
            stream >> screenWidth;
        }
        if(majorVersion > 2) {
            stream >> savedGeometry;
        }
        if(stream.status() != QDataStream::Ok) {
            return false;
        }

        QRect restoredGeometry = (maximized || fullScreen || majorVersion <= 2) ?
                    normalGeometry : savedGeometry;
        if(!restoredGeometry.isValid() && frameGeometry.isValid()) {
            restoredGeometry = frameGeometry;
        }
        if(!restoredGeometry.isValid()) {
            return false;
        }

        geometry["x"] = restoredGeometry.x();
        geometry["y"] = restoredGeometry.y();
        geometry["width"] = restoredGeometry.width();
        geometry["height"] = restoredGeometry.height();
        geometry["maximized"] = maximized != 0;
        geometry["fullScreen"] = fullScreen != 0;
        return true;
    }

    bool decodeSplitterState(const QByteArray &data, QJsonObject &state) {
        if(data.isEmpty()) {
            return false;
        }

        QDataStream stream(data);
        stream.setVersion(QDataStream::Qt_4_0);

        // Try to decode as a simple splitter state (orientation + sizes)
        // This is a best-effort attempt; the actual format may vary
        QJsonArray items;
        QJsonArray sizes;

        // Try to read as a list of items with sizes
        qint32 count = 0;
        stream >> count;
        if(stream.status() != QDataStream::Ok || count < 0 || count > 100) {
            return false;
        }

        for(qint32 i = 0; i < count; ++i) {
            QJsonObject item;
            QString name;
            stream >> name;
            if(stream.status() != QDataStream::Ok) {
                return false;
            }
            item["name"] = name;
            items.append(item);

            qint32 size = 0;
            stream >> size;
            if(stream.status() != QDataStream::Ok) {
                return false;
            }
            sizes.append(size);
        }

        if(!items.isEmpty()) {
            state["type"] = "splitter";
            state["items"] = items;
            state["sizes"] = sizes;
            return true;
        }

        return false;
    }

    QJsonObject processNestedByteArrays(const QVariantMap &map) {
        QJsonObject result;
        for(auto it = map.cbegin(); it != map.cend(); ++it) {
            const QString key = it.key();
            const QVariant value = it.value();

            if(value.typeId() == QMetaType::QByteArray) {
                // Try to decode as window geometry
                QJsonObject encoded;
                if(decodeQtWindowGeometry(value.toByteArray(), encoded)) {
                    result[key] = encoded;
                    continue;
                }
                // Skip if cannot decode
                continue;
            }

            if(value.typeId() == QMetaType::QVariantMap) {
                // Recursively process nested maps
                QJsonObject nested = processNestedByteArrays(value.toMap());
                if(!nested.isEmpty()) {
                    result[key] = nested;
                }
                continue;
            }

            if(value.typeId() == QMetaType::QVariantList) {
                // Process lists
                QJsonArray array;
                for(const QVariant &item : value.toList()) {
                    if(item.typeId() == QMetaType::QVariantMap) {
                        QJsonObject nested = processNestedByteArrays(item.toMap());
                        if(!nested.isEmpty()) {
                            array.append(nested);
                        }
                    }
                }
                if(!array.isEmpty()) {
                    result[key] = array;
                }
                continue;
            }

            // Keep other values as-is (simplified format)
            result[key] = QJsonValue::fromVariant(value);
        }
        return result;
    }
}

SettingsExport::SettingsExport(QObject *parent) :
    QObject(parent) {
}

QString SettingsExport::engineSettingsDirectory() {
    return engineConfigLocation() + "/" + gStudioEditor;
}

QString SettingsExport::engineSettingsFilePath() {
    return engineSettingsDirectory() + "/settings.json";
}

bool SettingsExport::exportEngineSettings() {
    const QString settingsPath = engineSettingsFilePath();

    // Skip if the JSON file already exists.
    if(QFileInfo::exists(settingsPath)) {
        return false;
    }

    // Read legacy settings from QSettings.
    QSettings legacy(gEngineCompany, gLegacyEditor);
    const QStringList keys = legacy.allKeys();
    if(keys.isEmpty() && legacy.status() != QSettings::NoError) {
        return false;
    }

    QJsonObject settings;
    QJsonObject editorSection;
    QJsonObject launcherSection;
    QJsonObject windowSection;

    for(const QString &key : keys) {
        const QVariant value = legacy.value(key);

        // Handle .Settings key (contains editor settings as JSON).
        if(key == ".Settings") {
            if(value.typeId() == QMetaType::QString) {
                const QString str = value.toString();
                QJsonParseError error;
                const QJsonDocument doc = QJsonDocument::fromJson(str.toUtf8(), &error);
                if(error.error == QJsonParseError::NoError && doc.isObject()) {
                    const QJsonObject settingsObj = doc.object();
                    for(auto it = settingsObj.constBegin(); it != settingsObj.constEnd(); ++it) {
                        editorSection[it.key()] = it.value();
                    }
                }
            }
            continue;
        }

        // Handle project settings keys (JSON data stored as string).
        if(isProjectSettingsKey(key, value)) {
            if(!exportProjectSettings(key, value)) {
                return false;
            }
            continue;
        }

        // Handle launcher settings.
        if(key.startsWith("launcher.")) {
            const QString simpleKey = key.mid(9); // Remove "launcher." prefix
            launcherSection[simpleKey] = QJsonValue::fromVariant(value);
            continue;
        }

        // Handle main.windows (tool window state).
        if(key == "main.windows") {
            if(value.typeId() == QMetaType::QVariantMap) {
                // Recursively process the map to decode nested byteArray values
                QJsonObject processed = processNestedByteArrays(value.toMap());
                if(!processed.isEmpty()) {
                    windowSection["windows"] = processed;
                }
            }
            continue;
        }

        // Skip all *.geometry settings (legacy Qt widgets, not important)
        if(key.endsWith(".geometry")) {
            continue;
        }

        // Skip settings that are not important (like timeline.splitter, Installs, etc.)
        if(key == "timeline.splitter" || key == "Installs" || key == "main.workspace" ||
           key == "projectsDir" || key == "sdkDir" || key == "tempDir") {
            continue;
        }

        // All other settings go to editor section (simplified format).
        editorSection[key] = QJsonValue::fromVariant(value);
    }

    if(legacy.status() != QSettings::NoError) {
        return false;
    }

    // Build final settings object with sections (simplified format).
    if(!editorSection.isEmpty()) {
        settings["editor"] = editorSection;
    }

    if(!launcherSection.isEmpty()) {
        settings["launcher"] = launcherSection;
    }

    if(!windowSection.isEmpty()) {
        settings["window"] = windowSection;
    }

    return writeJsonFile(settingsPath, settings);
}

bool SettingsExport::encodeValue(const QVariant &value, QJsonObject &encoded) {
    QString type;
    QJsonValue payload;

    switch(value.typeId()) {
        case QMetaType::QByteArray: {
            type = "byteArray";
            const QByteArray bytes = value.toByteArray();
            QJsonArray array;
            for(char byte : bytes) {
                array.append(static_cast<qint8>(byte));
            }
            payload = array;
        } break;
        case QMetaType::QString:
            type = "string";
            payload = value.toString();
            break;
        case QMetaType::QStringList: {
            type = "stringList";
            QJsonArray array;
            for(const QString &entry : value.toStringList()) {
                array.append(entry);
            }
            payload = array;
        } break;
        case QMetaType::Bool:
            type = "bool";
            payload = value.toBool();
            break;
        case QMetaType::Int:
            type = "int";
            payload = value.toInt();
            break;
        case QMetaType::UInt:
            type = "uint";
            payload = QString::number(value.toUInt());
            break;
        case QMetaType::LongLong:
            type = "longLong";
            payload = QString::number(value.toLongLong());
            break;
        case QMetaType::ULongLong:
            type = "ulongLong";
            payload = QString::number(value.toULongLong());
            break;
        case QMetaType::Double:
            type = "double";
            payload = QString::number(value.toDouble(), 'g', 17);
            break;
        case QMetaType::QVariantList: {
            type = "list";
            QJsonArray array;
            for(const QVariant &entry : value.toList()) {
                QJsonObject item;
                if(!encodeValue(entry, item)) {
                    return false;
                }
                array.append(item);
            }
            payload = array;
        } break;
        case QMetaType::QVariantMap: {
            type = "map";
            QJsonObject object;
            const QVariantMap source = value.toMap();
            for(auto it = source.cbegin(); it != source.cend(); ++it) {
                QJsonObject item;
                if(!encodeValue(it.value(), item)) {
                    return false;
                }
                object[it.key()] = item;
            }
            payload = object;
        } break;
        default:
            return false;
    }

    encoded[gType] = type;
    encoded[gValue] = payload;
    return true;
}

bool SettingsExport::encodeWindowGeometry(const QByteArray &data, QJsonObject &encoded) {
    QJsonObject geometry;
    if(!decodeQtWindowGeometry(data, geometry)) {
        return false;
    }
    encoded[gType] = "windowGeometry";
    encoded[gValue] = geometry;
    return true;
}

bool SettingsExport::isProjectSettingsKey(const QString &key, const QVariant &value) {
    // Project settings keys are typically GUIDs or project identifiers.
    // They store JSON data as strings.
    if(value.typeId() != QMetaType::QString) {
        return false;
    }

    const QString str = value.toString();
    if(!str.startsWith('{') && !str.startsWith('[')) {
        return false;
    }

    // Try to parse as JSON to confirm it's project data.
    QJsonParseError error;
    QJsonDocument::fromJson(str.toUtf8(), &error);
    return error.error == QJsonParseError::NoError;
}

bool SettingsExport::exportProjectSettings(const QString &key, const QVariant &value) {
    const QString projectPath = engineSettingsDirectory() + "/" + key + ".json";

    // Skip if project file already exists.
    if(QFileInfo::exists(projectPath)) {
        return true;
    }

    // Parse the JSON string and write it directly.
    QJsonParseError error;
    const QJsonDocument doc = QJsonDocument::fromJson(value.toString().toUtf8(), &error);
    if(error.error != QJsonParseError::NoError) {
        return false;
    }

    if(!doc.isObject() && !doc.isArray()) {
        return false;
    }

    return writeJsonFile(projectPath, doc.object());
}

bool SettingsExport::writeJsonFile(const QString &path, const QJsonObject &object) {
    // Ensure the directory exists.
    const QFileInfo fileInfo(path);
    QDir().mkpath(fileInfo.absolutePath());

    QFile file(path);
    if(!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return false;
    }

    const QJsonDocument doc(object);
    const QByteArray data = doc.toJson(QJsonDocument::Indented);
    const qint64 written = file.write(data);
    file.close();

    return written == data.size();
}
