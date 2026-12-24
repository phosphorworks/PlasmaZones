// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QString>
#include <QStringList>

class QCoreApplication;

namespace PlasmaZones {

/// Parsed launch options for plasmazones-editor, shared by initial CLI startup
/// and forwarded single-instance activations.
struct EditorLaunchOptions
{
    QString screenId;
    QString layoutId;
    bool createNew = false;
    bool preview = false;
    QString templateId;
    bool newTemplate = false;

    bool operator==(const EditorLaunchOptions& other) const = default;
};

/// Resolves conflicting flag combinations with the editor's documented
/// precedence: newTemplate, then templateId, then createNew, then layoutId.
/// Preview applies only to layout launches.
[[nodiscard]] EditorLaunchOptions normalizeEditorLaunchOptions(const EditorLaunchOptions& raw);

/// Command-line parser for plasmazones-editor. Initial startup calls process()
/// so --help, --version, and unknown options exit as QCommandLineParser
/// defines. Forwarded activations call parse() so invalid arguments are logged
/// and ignored without stopping the running editor.
class EditorCommandLine
{
public:
    EditorCommandLine();

    EditorCommandLine(const EditorCommandLine&) = delete;
    EditorCommandLine& operator=(const EditorCommandLine&) = delete;

    /// Parses the arguments of @p app. Exits on --help, --version, or an
    /// unknown option.
    void process(const QCoreApplication& app);

    /// Parses @p arguments without exiting. Returns false when an option is
    /// unknown or malformed. An empty list parses with no options.
    [[nodiscard]] bool parse(const QStringList& arguments);

    /// Describes the parse error from the last parse() call.
    [[nodiscard]] QString errorText() const;

    /// Returns true when the parsed arguments include --help, -h, --version,
    /// or -v.
    [[nodiscard]] bool isHelpOrVersion() const;

    /// Returns the normalized launch options from the parsed arguments and
    /// logs warnings for mutually exclusive flags.
    [[nodiscard]] EditorLaunchOptions options() const;

private:
    QCommandLineParser m_parser;
    QCommandLineOption m_helpOption;
    QCommandLineOption m_versionOption;
    QCommandLineOption m_layoutIdOption;
    QCommandLineOption m_screenOption;
    QCommandLineOption m_newLayoutOption;
    QCommandLineOption m_previewOption;
    QCommandLineOption m_templateIdOption;
    QCommandLineOption m_newTemplateOption;
};

} // namespace PlasmaZones
