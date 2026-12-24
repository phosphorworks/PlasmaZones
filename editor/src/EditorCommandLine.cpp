// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "EditorCommandLine.h"

#include "common/plasmazoneslogging.h"
#include "phosphor_i18n.h"

#include <QCoreApplication>

namespace PlasmaZones {

EditorLaunchOptions normalizeEditorLaunchOptions(const EditorLaunchOptions& raw)
{
    EditorLaunchOptions result;
    result.screenId = raw.screenId;
    result.newTemplate = raw.newTemplate;
    result.templateId = result.newTemplate ? QString() : raw.templateId;
    const bool templateLaunch = result.newTemplate || !result.templateId.isEmpty();
    result.createNew = !templateLaunch && raw.createNew;
    result.layoutId = (templateLaunch || result.createNew) ? QString() : raw.layoutId;
    result.preview = raw.preview && !result.createNew && !templateLaunch;
    return result;
}

EditorCommandLine::EditorCommandLine()
    : m_helpOption(m_parser.addHelpOption())
    , m_versionOption(m_parser.addVersionOption())
    , m_layoutIdOption(QStringList{QStringLiteral("l"), QStringLiteral("layout")},
                       PhosphorI18n::tr("Layout ID to edit"), QStringLiteral("uuid"))
    , m_screenOption(QStringList{QStringLiteral("s"), QStringLiteral("screen")}, PhosphorI18n::tr("Target screen name"),
                     QStringLiteral("name"))
    , m_newLayoutOption(QStringList{QStringLiteral("n"), QStringLiteral("new")}, PhosphorI18n::tr("Create new layout"))
    , m_previewOption(QStringLiteral("preview"), PhosphorI18n::tr("Open in read-only preview mode"))
    , m_templateIdOption(QStringList{QStringLiteral("t"), QStringLiteral("scrolling-template")},
                         PhosphorI18n::tr("Scrolling template ID to edit"), QStringLiteral("uuid"))
    , m_newTemplateOption(QStringLiteral("new-scrolling-template"), PhosphorI18n::tr("Create new scrolling template"))
{
    m_parser.setApplicationDescription(PhosphorI18n::tr("Visual layout editor for PlasmaZones"));
    m_parser.addOptions({m_layoutIdOption, m_screenOption, m_newLayoutOption, m_previewOption, m_templateIdOption,
                         m_newTemplateOption});
}

void EditorCommandLine::process(const QCoreApplication& app)
{
    m_parser.process(app);
}

bool EditorCommandLine::parse(const QStringList& arguments)
{
    if (arguments.isEmpty()) {
        return m_parser.parse({QStringLiteral("plasmazones-editor")});
    }
    return m_parser.parse(arguments);
}

QString EditorCommandLine::errorText() const
{
    return m_parser.errorText();
}

bool EditorCommandLine::isHelpOrVersion() const
{
    return m_parser.isSet(m_helpOption) || m_parser.isSet(m_versionOption);
}

EditorLaunchOptions EditorCommandLine::options() const
{
    const bool hasPreview = m_parser.isSet(m_previewOption);
    const bool hasNewLayout = m_parser.isSet(m_newLayoutOption);
    const bool hasLayoutId = m_parser.isSet(m_layoutIdOption);
    const bool hasTemplateId = m_parser.isSet(m_templateIdOption);
    const bool hasNewTemplate = m_parser.isSet(m_newTemplateOption);

    if (hasPreview && hasNewLayout) {
        qCWarning(lcEditor) << "--preview and --new are mutually exclusive. Ignoring --preview.";
    }
    if (hasPreview && (hasTemplateId || hasNewTemplate)) {
        qCWarning(lcEditor) << "--preview does not apply to scrolling-template launches. Ignoring --preview.";
    }
    if (hasNewLayout && hasLayoutId) {
        qCWarning(lcEditor) << "--new and --layout are mutually exclusive. Ignoring --layout.";
    }
    if ((hasTemplateId || hasNewTemplate) && (hasLayoutId || hasNewLayout)) {
        qCWarning(lcEditor) << "The scrolling-template flags are mutually exclusive with --layout and --new. Ignoring "
                               "the layout flags.";
    }
    if (hasNewTemplate && hasTemplateId) {
        qCWarning(lcEditor) << "--new-scrolling-template and --scrolling-template are mutually exclusive. Ignoring "
                               "--scrolling-template.";
    }

    EditorLaunchOptions raw;
    if (m_parser.isSet(m_screenOption)) {
        raw.screenId = m_parser.value(m_screenOption);
    }
    if (hasLayoutId) {
        raw.layoutId = m_parser.value(m_layoutIdOption);
    }
    raw.createNew = hasNewLayout;
    raw.preview = hasPreview;
    if (hasTemplateId) {
        raw.templateId = m_parser.value(m_templateIdOption);
    }
    raw.newTemplate = hasNewTemplate;
    return normalizeEditorLaunchOptions(raw);
}

} // namespace PlasmaZones
