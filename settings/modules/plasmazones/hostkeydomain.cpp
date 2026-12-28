// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "hostkeydomain.h"

#include "common/watchpath.h"
#include "phosphor_i18n.h"

#include <PhosphorConfig/IBackend.h>
#include <PhosphorControl/ApplicationController.h>
#include <PhosphorEngineRuntime/ConfigBackends.h>

#include <QFile>

#include <memory>
#include <utility>

namespace PlasmaZones {

namespace {

/// The value of @p key in @p group, as the type of its default, or the
/// default when the group does not hold the key.
QVariant readTyped(const PhosphorConfig::IGroup& group, const HostKeyDomain::Key& key)
{
    if (!group.hasKey(key.key)) {
        return key.defaultValue;
    }
    switch (key.defaultValue.typeId()) {
    case QMetaType::Bool:
        return group.readBool(key.key, key.defaultValue.toBool());
    case QMetaType::Int:
        return group.readInt(key.key, key.defaultValue.toInt());
    case QMetaType::Double:
        return group.readDouble(key.key, key.defaultValue.toDouble());
    default:
        return group.readString(key.key, key.defaultValue.toString());
    }
}

void writeTyped(PhosphorConfig::IGroup& group, const HostKeyDomain::Key& key, const QVariant& value)
{
    switch (key.defaultValue.typeId()) {
    case QMetaType::Bool:
        group.writeBool(key.key, value.toBool());
        break;
    case QMetaType::Int:
        group.writeInt(key.key, value.toInt());
        break;
    case QMetaType::Double:
        group.writeDouble(key.key, value.toDouble());
        break;
    default:
        group.writeString(key.key, value.toString());
        break;
    }
}

} // namespace

HostKeyDomain::HostKeyDomain(PhosphorConfig::IBackend& backend, QString configPath, QList<Key> keys,
                             PhosphorControl::ApplicationController* app, QObject* parent)
    : StagingDomain(parent)
    , m_backend(&backend)
    , m_configPath(std::move(configPath))
    , m_keys(std::move(keys))
{
    // A file that does not read gives the defaults as the baseline until it
    // reads again.
    for (const Key& key : std::as_const(m_keys)) {
        m_saved.insert(key.name, normalized(key, key.defaultValue));
    }
    m_saved = readFile().value_or(m_saved);
    m_values = readDocument();
    for (const Key& key : std::as_const(m_keys)) {
        m_dirty = m_dirty || m_values.value(key.name) != m_saved.value(key.name);
    }

    if (app != nullptr) {
        // The backend belongs to the application. It emits destroyed()
        // before it destroys the backend, so the domain stops in time.
        connect(app, &QObject::destroyed, this, [this] {
            m_backend = nullptr;
            m_watcher.disconnect(this);
        });
        // An Apply or a Discard of another module saves or reloads the
        // document. The application reports this as the end of a batch or as
        // a change of its dirty state. The file is read again then.
        const auto reread = [this] {
            refresh(true);
        };
        connect(app, &PhosphorControl::ApplicationController::dirtyChanged, this, reread);
        connect(app, &PhosphorControl::ApplicationController::applyAllComplete, this, reread);
        connect(app, &PhosphorControl::ApplicationController::discardAllComplete, this, reread);
        // An edit of another module on the same document changes only the
        // document.
        connect(app, &PhosphorControl::ApplicationController::dirtyPagesChanged, this, [this] {
            refresh(false);
        });
    }

    // The file changes when a process saves it. A save renames a new file
    // over the old one, which drops the watch, so each change arms it again.
    // While the file does not exist, the nearest of its folders that exists
    // is watched, to see it appear.
    const auto onTouched = [this] {
        armWatch();
        refresh(true);
    };
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, onTouched);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, onTouched);
    armWatch();
}

HostKeyDomain::~HostKeyDomain() = default;

QVariantMap HostKeyDomain::values() const
{
    return m_values;
}

QVariant HostKeyDomain::value(const QString& name) const
{
    return m_values.value(name);
}

QVariant HostKeyDomain::savedValue(const QString& name) const
{
    return m_saved.value(name);
}

bool HostKeyDomain::isDirty() const
{
    return m_dirty;
}

void HostKeyDomain::setValue(const QString& name, const QVariant& value)
{
    const Key* key = find(name);
    if (key == nullptr || m_backend == nullptr || !acceptsChange(*key)) {
        return;
    }
    const QVariant next = normalized(*key, value);
    if (next == m_values.value(name)) {
        return;
    }
    writeDocument(*key, next);
    refresh(false);
}

void HostKeyDomain::apply()
{
    // The backend refuses to write over a file that did not read, so the
    // file is not lost. Only a new read of the shared document clears that.
    // In an Apply of all modules, the placement module saves first when one
    // of its pages has a change, because the host tracks the domain of a
    // section only after the page that shows it. That save reads the file
    // again and keeps the staged edits. This domain has
    // no such read, so after a repair the user opens the settings again.
    if (m_backend != nullptr && m_backend->loadFailed()) {
        refresh(true);
        const auto* const json = dynamic_cast<const PhosphorConfig::JsonBackend*>(m_backend);
        Q_EMIT applyResult(
            false,
            json != nullptr && json->waitsForConversion()
                ? PhosphorI18n::tr(
                      "Your old settings could not be converted yet. Log out and log in again to try again.")
                : PhosphorI18n::tr("The settings file cannot be read. Repair it, then open the "
                                   "settings again."));
        return;
    }
    const QByteArray before = readFileBytes();
    const bool ok = m_backend != nullptr && m_backend->commit();
    refresh(true);
    if (ok && readFileBytes() != before) {
        Q_EMIT fileWritten();
    }
    Q_EMIT applyResult(ok, ok ? QString() : PhosphorI18n::tr("The settings file cannot be written."));
}

void HostKeyDomain::discard()
{
    if (m_backend != nullptr) {
        const QVariantMap saved = readFile().value_or(m_saved);
        const QVariantMap document = readDocument();
        for (const Key& key : std::as_const(m_keys)) {
            if (document.value(key.name) != saved.value(key.name)) {
                writeDocument(key, saved.value(key.name));
            }
        }
    }
    refresh(true);
    Q_EMIT discardResult(true, QString());
}

bool HostKeyDomain::supportsReset() const
{
    return true;
}

void HostKeyDomain::resetToDefaults()
{
    if (m_backend == nullptr) {
        return;
    }
    for (const Key& key : std::as_const(m_keys)) {
        if (acceptsChange(key)) {
            writeDocument(key, normalized(key, key.defaultValue));
        }
    }
    refresh(false);
}

bool HostKeyDomain::acceptsChange(const Key& key) const
{
    Q_UNUSED(key)
    return true;
}

void HostKeyDomain::refresh(bool rereadFile)
{
    if (m_backend == nullptr) {
        return;
    }
    const QVariantMap oldValues = m_values;
    const QVariantMap oldSaved = m_saved;
    QVariantMap values = readDocument();
    const std::optional<QVariantMap> file = rereadFile ? readFile() : std::nullopt;
    const QVariantMap saved = file.value_or(m_saved);
    if (file) {
        // A key with no staged change takes a new value of the file, unless
        // another writer staged a value for it since the last read.
        for (const Key& key : std::as_const(m_keys)) {
            const QVariant before = oldValues.value(key.name);
            const QVariant now = saved.value(key.name);
            if (before == oldSaved.value(key.name) && now != oldSaved.value(key.name)
                && values.value(key.name) == before) {
                writeDocument(key, now);
                values.insert(key.name, now);
            }
        }
    }
    bool dirty = false;
    for (const Key& key : std::as_const(m_keys)) {
        dirty = dirty || values.value(key.name) != saved.value(key.name);
    }
    const bool valuesMoved = values != m_values;
    const bool savedMoved = saved != m_saved;
    const bool dirtyMoved = dirty != m_dirty;
    m_values = values;
    m_saved = saved;
    m_dirty = dirty;
    if (valuesMoved) {
        Q_EMIT valuesChanged();
    }
    if (savedMoved) {
        Q_EMIT savedValuesChanged();
    }
    if (dirtyMoved) {
        Q_EMIT dirtyChanged();
    }
    if (valuesMoved || savedMoved) {
        onRefreshed();
    }
}

void HostKeyDomain::onRefreshed()
{
}

const HostKeyDomain::Key* HostKeyDomain::find(const QString& name) const
{
    for (const Key& key : m_keys) {
        if (key.name == name) {
            return &key;
        }
    }
    return nullptr;
}

QVariant HostKeyDomain::normalized(const Key& key, const QVariant& value) const
{
    QVariant typed = value;
    if (!typed.convert(key.defaultValue.metaType())) {
        typed = key.defaultValue;
    }
    return key.normalize ? key.normalize(typed) : typed;
}

QVariantMap HostKeyDomain::readDocument() const
{
    QVariantMap values;
    if (m_backend == nullptr) {
        return values;
    }
    for (const Key& key : m_keys) {
        // A shared JsonBackend has one live group at a time. So each group
        // goes before the code opens the next one.
        const std::unique_ptr<PhosphorConfig::IGroup> group = m_backend->group(key.group);
        values.insert(key.name, normalized(key, readTyped(*group, key)));
    }
    return values;
}

std::optional<QVariantMap> HostKeyDomain::readFile() const
{
    // A backend of its own over the file, with the shape of the shared one,
    // which reads the file and is never written.
    const std::unique_ptr<PhosphorConfig::IBackend> file = PhosphorEngineRuntime::createConfigBackend(m_configPath);
    if (file->loadFailed()) {
        return std::nullopt;
    }
    QVariantMap values;
    for (const Key& key : m_keys) {
        const std::unique_ptr<PhosphorConfig::IGroup> group = file->persistedGroup(key.group);
        values.insert(key.name, normalized(key, readTyped(*group, key)));
    }
    return values;
}

QByteArray HostKeyDomain::readFileBytes() const
{
    QFile file(m_configPath);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

void HostKeyDomain::writeDocument(const Key& key, const QVariant& value)
{
    // A key that the settings schema does not declare has no default. Its
    // stored value stays as it is.
    if (!key.defaultValue.isValid()) {
        return;
    }
    const std::unique_ptr<PhosphorConfig::IGroup> group = m_backend->group(key.group);
    if (value == normalized(key, key.defaultValue)) {
        if (group->hasKey(key.key)) {
            group->deleteKey(key.key);
        }
        return;
    }
    writeTyped(*group, key, value);
}

void HostKeyDomain::armWatch()
{
    watchFileOrNearestFolder(m_watcher, m_configPath);
}

} // namespace PlasmaZones
