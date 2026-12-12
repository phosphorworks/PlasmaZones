// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <PhosphorControl/StagingDomain.h>

#include <QFileSystemWatcher>
#include <QList>
#include <QString>
#include <QVariant>
#include <QVariantMap>

#include <functional>
#include <optional>

namespace PhosphorConfig {
class IBackend;
}
namespace PhosphorControl {
class ApplicationController;
}

namespace PlasmaZones {

/**
 * The staging domain of a section of the plasmazones module. It holds a few
 * HostSettings keys in the config file that the module shares with the
 * placement module (ModuleContext::configBackend).
 *
 * The staged values are the values in the shared in-memory document of the
 * backend. Thus one Apply writes the keys of both modules, whichever domain
 * applies. The baseline is what the config file holds, read through a
 * backend of its own. IBackend::persistedGroup() is the in-memory document,
 * which holds every staged write. It cannot tell a staged value from a
 * saved one.
 *
 *  - dirty: a key whose value in the document differs from the file.
 *  - apply(): commits the document, then reads the file again. It emits
 *    fileWritten() when the commit changed the file.
 *  - discard(): writes the values of the file back into the document.
 *  - resetToDefaults(): writes the defaults into the document, except for
 *    a key that acceptsChange() refuses.
 *
 * A value written as its default is removed from the document, as the
 * engine's settings store keeps the file sparse.
 *
 * The backend has no change signal. The domain reads the document again
 * when the application reports a change of its dirty pages, which is an
 * edit of another module. It reads the document and the file again in these
 * cases:
 *
 *  - The dirty state of the application changes, at the end of an Apply or
 *    a Discard of all modules.
 *  - The file changes on disk. Another process can write it, such as the
 *    daemon that clears the consent latch.
 *
 * A key that has no staged change takes the new value of the file into the
 * document. A later Apply of another module then does not write the old
 * value back. A file that does not parse keeps the last values that did read
 * as the baseline.
 */
class HostKeyDomain : public PhosphorControl::StagingDomain
{
    Q_OBJECT
    /// The value of each key, by its local name.
    Q_PROPERTY(QVariantMap values READ values NOTIFY valuesChanged)

public:
    /// One key of the domain.
    struct Key
    {
        /// The name that QML and values() use.
        QString name;
        QString group;
        QString key;
        /// Invalid when the settings schema does not declare the key. Then the
        /// domain never writes the key.
        QVariant defaultValue;
        /// Coerces a value that is read or written. Null: the value as it is.
        std::function<QVariant(const QVariant&)> normalize;
    };

    /// @p backend is the shared backend of the config file at @p configPath.
    /// The application owns it, and it outlives this domain only while the
    /// application lives (ModuleContext::configBackend). So the domain stops
    /// reading it when the application goes. @p app is null in a test of the
    /// domain alone.
    HostKeyDomain(PhosphorConfig::IBackend& backend, QString configPath, QList<Key> keys,
                  PhosphorControl::ApplicationController* app, QObject* parent = nullptr);
    ~HostKeyDomain() override;

    QVariantMap values() const;
    /// The value of the key @p name, or an invalid QVariant for a name the
    /// domain does not have.
    QVariant value(const QString& name) const;
    /// Stage @p value for the key @p name, unless acceptsChange() refuses
    /// the key now.
    Q_INVOKABLE void setValue(const QString& name, const QVariant& value);
    /// The value of the key @p name in the config file.
    QVariant savedValue(const QString& name) const;

    bool isDirty() const override;
    /// True: resetToDefaults() stages the default of each key that
    /// acceptsChange() takes now.
    bool supportsReset() const override;

public Q_SLOTS:
    void apply() override;
    void discard() override;
    void resetToDefaults() override;
    /// Read the document again, and the file when @p rereadFile is set.
    void refresh(bool rereadFile = false);

Q_SIGNALS:
    void valuesChanged();
    /// The values of the config file changed.
    void savedValuesChanged();
    /// The config file changed between the start and the end of apply().
    /// An Apply that finds its values in the file already, because another
    /// module saved them, does not emit it.
    void fileWritten();

protected:
    /// Called after the values or the saved values changed.
    virtual void onRefreshed();
    /// Whether the key @p key can take a new value now. setValue() and
    /// resetToDefaults() leave a refused key as it is. All keys by default.
    virtual bool acceptsChange(const Key& key) const;

private:
    const Key* find(const QString& name) const;
    QVariant normalized(const Key& key, const QVariant& value) const;
    QVariantMap readDocument() const;
    /// The values of the config file, or nothing when the file exists but
    /// does not parse. Then the last values that did read stay the baseline.
    std::optional<QVariantMap> readFile() const;
    /// The bytes of the config file, or nothing when it does not read.
    QByteArray readFileBytes() const;
    void writeDocument(const Key& key, const QVariant& value);
    void armWatch();

    PhosphorConfig::IBackend* m_backend;
    QString m_configPath;
    QList<Key> m_keys;
    QFileSystemWatcher m_watcher;
    QVariantMap m_values;
    QVariantMap m_saved;
    bool m_dirty = false;
};

} // namespace PlasmaZones
