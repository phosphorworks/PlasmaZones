// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file test_search_catalog_tiers.cpp
 * @brief Keeps the search catalogue's advanced-only flags in step with the QML.
 *
 * A row's advanced-mode tier is declared in QML (`advancedOnly: true`, or a
 * `visible:` binding gated on `advancedMode`). The global search index is built
 * from the metadata of the modules (settings/modules/<module>.json) before any
 * page is instantiated, so it cannot read that declaration at runtime — the QML anchor registry is per-page and
 * only populates once a page is built. The flag therefore has to be mirrored
 * into the catalogue by hand, and a hand-mirrored fact drifts.
 *
 * This test removes the drift: it parses the QML for anchors that sit inside an
 * advanced-gated block, reads the catalogue for the entries carrying
 * `"AdvancedOnly": true`, and fails when the two disagree in either direction. Getting
 * it wrong is user-visible both ways: a missing flag skips the search UI's
 * automatic switch to advanced mode, so a simple-mode activation reveals a
 * collapsed row; a spurious one badges the result Advanced and needlessly
 * flips a simple-mode user into advanced mode for a row simple mode shows.
 *
 * Scope limit, stated honestly: attribution is per FILE. An anchor declared
 * inside a shared card component (WindowFilterCard's `windowFiltering`) whose
 * tier is set by the HOST page is invisible to this parse, because the
 * declaration and the anchor live in different files. Those pairs are listed in
 * kCrossFileAdvanced below and asserted from that list instead. Adding a shared
 * card with a host-set tier means adding it there too.
 */

#include <QTest>

#include <algorithm>

#include <QDebug>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QRegularExpression>
#include <QSet>
#include <QString>
#include <QTextStream>

namespace {

/// (pageId, anchor) pairs whose anchor is declared in a shared card component
/// but whose advanced-only tier is set by the hosting page. See the file
/// comment — the per-file parse cannot see these.
const QSet<QString>& crossFileAdvanced()
{
    // window-appearance hosts WindowFilterCard with `advancedOnly: true`;
    // general hosts the same card untiered, so only the former is listed.
    static const QSet<QString> kSet{
        QStringLiteral("window-appearance/windowFiltering"),
        QStringLiteral("window-appearance/excludeTransient"),
        QStringLiteral("window-appearance/minimumWindowWidth"),
        QStringLiteral("window-appearance/minimumWindowHeight"),
    };
    return kSet;
}

QString readAll(const QString& path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return {};
    }
    return QString::fromUtf8(f.readAll());
}

/// Basename -> absolute path for every .qml under @p qmlDir. The settings QML
/// tree is nested (pages/<family>/, components/, dialogs/) while this test's
/// whole scraping model is keyed on unique basenames; this index bridges the
/// two. LATENT ASSUMPTION: basenames are unique across subdirectories (true
/// today) — a duplicate would silently overwrite here and vanish the loser's
/// anchors from every check in this file. The index also caches on first
/// call and ignores @p qmlDir thereafter (harmless with one call site).
const QHash<QString, QString>& qmlFileIndex(const QString& qmlDir)
{
    static QHash<QString, QString> index;
    if (index.isEmpty()) {
        QDirIterator it(qmlDir, {QStringLiteral("*.qml")}, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            it.next();
            index.insert(it.fileName(), it.filePath());
        }
    }
    return index;
}

/// Strip line comments only. Block comments are deliberately KEPT: the
/// catalogue marks the flag with an argument annotation (`/*advancedOnly=*/`),
/// so removing block comments would erase the very marker this test reads.
QString stripLineComments(const QString& src)
{
    QString out;
    const QStringList lines = src.split(QLatin1Char('\n'));
    for (const QString& line : lines) {
        // String-aware: a naive indexOf("//") truncates at the "//" inside a
        // URL literal. AboutPage.qml has `u.startsWith("https://") ... ) {`,
        // where that would delete the line's opening brace and leave the
        // caller's brace stack off by one for the entire rest of the file.
        // Escapes are honoured so a literal \" cannot end the span early.
        //
        // Backticks are NOT quotes here. No file under qml/settings holds a
        // JS template literal, and the backticks that do appear (well over a
        // hundred files carry them) are markdown code spans inside doc comments, always after
        // the comment marker that already ends the scan. Treating one as a
        // quote would only ever misfire: a code line whose backtick count is
        // odd before a trailing `//` would keep its comment.
        int cut = -1;
        QChar quote;
        for (int i = 0; i < line.size(); ++i) {
            const QChar c = line.at(i);
            if (!quote.isNull()) {
                if (c == QLatin1Char('\\')) {
                    ++i;
                } else if (c == quote) {
                    quote = QChar();
                }
                continue;
            }
            if (c == QLatin1Char('"') || c == QLatin1Char('\'')) {
                quote = c;
            } else if (c == QLatin1Char('/') && i + 1 < line.size() && line.at(i + 1) == QLatin1Char('/')) {
                cut = i;
                break;
            }
        }
        out += (cut >= 0 ? line.left(cut) : line);
        out += QLatin1Char('\n');
    }
    return out;
}

/// Line AND block comments — for the QML side, where a commented-out
/// `advancedOnly:` must not count as a live declaration.
QString stripComments(const QString& src)
{
    QString out = stripLineComments(src);
    out.remove(QRegularExpression(QStringLiteral("/\\*.*?\\*/"), QRegularExpression::DotMatchesEverythingOption));
    return out;
}

struct Block
{
    int start = 0;
    int end = 0;
    QList<int> childStarts;
    QList<int> childEnds;
};

/// Every brace-delimited block, each carrying its direct children's spans so
/// the caller can look at a block's OWN body. Without excluding nested blocks a
/// parent inherits any `advancedOnly` its children declare, which would mark
/// every anchor on the page.
///
/// LIMITATION: braces are counted lexically, including any inside string
/// literals and JS expression bodies. One unbalanced brace in a QML string
/// would shift every block boundary after it and silently mis-attribute
/// anchors in either direction. everyAdvancedGatedPageIsInTheMap points this
/// parser at every file in qml/settings, so the exposure is the whole
/// directory, not a hand-picked pair. No file there contains an unbalanced
/// brace in a literal today, and theParserFindsAdvancedAnchors' per-file
/// assertions fail loudly if a shift ever collapses a mapped file's parse. The
/// robust fix is to skip quoted spans here rather than to narrow the input.
QList<Block> parseBlocks(const QString& src)
{
    QList<Block> all;
    QList<Block> stack;
    for (int i = 0; i < src.size(); ++i) {
        const QChar ch = src.at(i);
        if (ch == QLatin1Char('{')) {
            Block b;
            b.start = i;
            stack.append(b);
        } else if (ch == QLatin1Char('}') && !stack.isEmpty()) {
            Block b = stack.takeLast();
            b.end = i;
            if (!stack.isEmpty()) {
                stack.last().childStarts.append(b.start);
                stack.last().childEnds.append(b.end);
            }
            all.append(b);
        }
    }
    return all;
}

QString ownBody(const QString& src, const Block& b)
{
    QString out;
    int prev = b.start;
    for (int i = 0; i < b.childStarts.size(); ++i) {
        out += src.mid(prev, b.childStarts.at(i) - prev);
        prev = b.childEnds.at(i) + 1;
    }
    out += src.mid(prev, b.end - prev);
    return out;
}

bool declaresAdvancedGate(const QString& body)
{
    static const QRegularExpression kProp(QStringLiteral("\\badvancedOnly\\s*:\\s*true"));
    // The reference to advancedMode must be POSITIVE. `visible:
    // !settingsController.advancedMode` is a simple-mode-only row, the exact
    // opposite tier, and a loose match would classify it as advanced and then
    // demand the wrong catalogue flag. The lookbehinds reject a match whose
    // dotted path starts right after `!` or `!(`, and force the match to begin
    // at the head of that path so `!foo.advancedMode` cannot be re-matched from
    // `advancedMode` alone.
    static const QRegularExpression kBinding(
        QStringLiteral("\\bvisible\\s*:[^\\n]*?(?<![.\\w])(?<!!)(?<!!\\()(?:\\w+\\.)*advancedMode\\b"));
    return body.contains(kProp) || body.contains(kBinding);
}

/// Anchors in @p qmlPath that sit inside an advanced-gated block.
QSet<QString> advancedAnchorsIn(const QString& qmlPath)
{
    const QString src = stripComments(readAll(qmlPath));
    const QList<Block> blocks = parseBlocks(src);

    QList<QPair<int, int>> gated;
    for (const Block& b : blocks) {
        if (declaresAdvancedGate(ownBody(src, b))) {
            gated.append({b.start, b.end});
        }
    }

    QSet<QString> out;
    static const QRegularExpression kAnchor(QStringLiteral("\\bsearchAnchor\\s*:\\s*\"([^\"]+)\""));
    auto it = kAnchor.globalMatch(src);
    while (it.hasNext()) {
        const auto m = it.next();
        const int pos = m.capturedStart();
        for (const auto& g : gated) {
            if (pos > g.first && pos < g.second) {
                out.insert(m.captured(1));
                break;
            }
        }
    }
    return out;
}

/// Map a QML file to the page id whose entries the catalogue registers for it.
/// Only the pages that host advanced-gated anchors need an entry, and
/// everyAdvancedGatedPageIsInTheMap asserts the converse so a third page
/// growing a gate cannot escape catalogueTiersMatchTheQml silently.
const QHash<QString, QString>& qmlFileToPageId()
{
    static const QHash<QString, QString> kMap{
        {QStringLiteral("GeneralPage.qml"), QStringLiteral("general")},
        {QStringLiteral("WindowAppearancePage.qml"), QStringLiteral("window-appearance")},
    };
    return kMap;
}

/// The QML files in @p qmlDir that instantiate @p component, matched on its
/// declaration form (`Component {`). Comments are stripped first so a
/// commented-out instantiation is not a host.
QStringList directHostsOf(const QString& qmlDir, const QString& component)
{
    const QRegularExpression kUse(QStringLiteral("\\b") + QRegularExpression::escape(component)
                                  + QStringLiteral("\\s*\\{"));
    QStringList out;
    const QHash<QString, QString>& index = qmlFileIndex(qmlDir);
    for (auto it = index.cbegin(); it != index.cend(); ++it) {
        if (it.key() == component + QStringLiteral(".qml")) {
            continue;
        }
        if (stripComments(readAll(it.value())).contains(kUse)) {
            out << it.key();
        }
    }
    return out;
}

/// The *Page.qml files that ultimately host @p component, walking through any
/// intermediate shared components (AnimationWindowFilterCard wraps
/// WindowFilterCard, and only the wrapper's own hosts are pages).
///
/// @p unresolved collects every step the walk could not carry to a page. It is
/// the whole point of this function: an anchor whose hosting pages are not
/// fully known cannot be checked against crossFileAdvanced() at all, and the
/// caller fails rather than assuming coverage.
QSet<QString> hostingPageFilesOf(const QString& qmlDir, const QString& component, QStringList& unresolved)
{
    QSet<QString> pages;
    QSet<QString> visited{component};
    QStringList queue{component};
    while (!queue.isEmpty()) {
        const QString current = queue.takeFirst();
        const QStringList hosts = directHostsOf(qmlDir, current);
        if (hosts.isEmpty()) {
            unresolved << current + QStringLiteral(".qml (instantiated by no other file)");
            continue;
        }
        for (const QString& host : hosts) {
            if (host.endsWith(QLatin1String("Page.qml"))) {
                pages.insert(host);
                continue;
            }
            const QString base = host.chopped(4);
            if (!visited.contains(base)) {
                visited.insert(base);
                queue << base;
            }
        }
    }
    return pages;
}

/// Every anchor literal declared in @p qmlPath, gated or not. The tier walk
/// above only wants the advanced-gated subset; the catalogue↔QML existence
/// check wants all of them.
///
/// Matches any `<something>Anchor:` property, not just `searchAnchor:`: the
/// motion-set and decoration-set pages hand their anchors to a shared list
/// component through `saveAnchor` / `importAnchor` / `savedAnchor`, and those
/// rows are as real as a locally-declared one.
QSet<QString> allAnchorsIn(const QString& qmlPath)
{
    QSet<QString> out;
    const QString src = stripComments(readAll(qmlPath));
    static const QRegularExpression kAnchor(QStringLiteral("\\b\\w*[Aa]nchor\\s*:\\s*\"([^\"]+)\""));
    auto it = kAnchor.globalMatch(src);
    while (it.hasNext()) {
        out.insert(it.next().captured(1));
    }
    return out;
}

/// Every page id inside validPageNames()'s body, or an
/// empty set with @p why set when the slice could not be taken.
///
/// Sliced to the FUNCTION BODY rather than scanned whole-file: the same file
/// also holds the category-id tables and reveal-target maps, so non-navigable
/// ids (placement, snapping, animations, the *-cat headers) would count as
/// known — and a catalogue entry addressed at a category also passes hasPage()
/// at runtime, then navigates into an empty page body, which is the exact dead
/// result class the callers catch. Comments are stripped BEFORE the slice, so a
/// commented-out id cannot count as navigable.
///
/// One helper rather than the two verbatim copies the two slots below used to
/// carry, because a fix applied to one copy and not the other is the way this
/// kind of parse rots.
QSet<QString> validPageIds(QString* why)
{
    const QString topology =
        stripLineComments(readAll(QStringLiteral(P_SOURCE_DIR "/settings/src/pages/pagetopology.cpp")));
    if (topology.isEmpty()) {
        *why = QStringLiteral("pagetopology.cpp unreadable");
        return {};
    }
    const int bodyStart = topology.indexOf(QStringLiteral("validPageNames()"));
    const int braceStart = bodyStart >= 0 ? topology.indexOf(QLatin1Char('{'), bodyStart) : -1;
    const int bodyEnd = braceStart >= 0 ? topology.indexOf(QStringLiteral("};"), braceStart) : -1;
    if (bodyEnd <= braceStart) {
        *why = QStringLiteral("could not slice validPageNames() body");
        return {};
    }
    QSet<QString> out;
    static const QRegularExpression kValid(QStringLiteral("QStringLiteral\\(\"([a-z0-9-]+)\"\\)"));
    auto it = kValid.globalMatch(topology.mid(braceStart, bodyEnd - braceStart));
    while (it.hasNext()) {
        out.insert(it.next().captured(1));
    }
    // Guard against the slice silently collapsing: validPageNames has about 50
    // entries, so a near-zero count means the parse broke, not that the
    // catalogue is clean.
    if (out.size() <= 20) {
        *why = QStringLiteral("validPageNames slice yielded only %1 ids").arg(out.size());
        return {};
    }
    return out;
}

/// Top-level argument list of every `name(...)` call in @p src. Quote- and
/// nesting-aware, because the registration calls this reads carry both
/// (`PhosphorI18n::tr("Scrolling", "tiling mode name")` is ONE argument, and
/// `m_page.get()` holds parens of its own). When @p positions is given it
/// receives each call's offset in @p src, index-aligned with the result, so a
/// caller can interleave the calls of two names in source order.
QList<QStringList> callArgLists(const QString& src, const QString& name, QList<int>* positions = nullptr)
{
    QList<QStringList> out;
    const QRegularExpression kCall(QStringLiteral("\\b") + QRegularExpression::escape(name) + QStringLiteral("\\("));
    auto it = kCall.globalMatch(src);
    while (it.hasNext()) {
        const auto match = it.next();
        const int open = match.capturedEnd() - 1;
        if (positions) {
            positions->append(match.capturedStart());
        }
        int depth = 0;
        QStringList args;
        QString current;
        QChar quote;
        for (int i = open; i < src.size(); ++i) {
            const QChar c = src.at(i);
            if (!quote.isNull()) {
                current += c;
                if (c == QLatin1Char('\\') && i + 1 < src.size()) {
                    current += src.at(++i);
                } else if (c == quote) {
                    quote = QChar();
                }
                continue;
            }
            if (c == QLatin1Char('"') || c == QLatin1Char('\'')) {
                quote = c;
                current += c;
                continue;
            }
            if (c == QLatin1Char('(')) {
                ++depth;
                if (depth > 1) {
                    current += c;
                }
                continue;
            }
            if (c == QLatin1Char(')')) {
                --depth;
                if (depth == 0) {
                    args << current.trimmed();
                    break;
                }
                current += c;
                continue;
            }
            if (c == QLatin1Char(',') && depth == 1) {
                args << current.trimmed();
                current.clear();
                continue;
            }
            current += c;
        }
        out.append(args);
    }
    return out;
}

/// The string inside the first `QStringLiteral("...")` of @p expr, or empty.
QString stringLiteralIn(const QString& expr)
{
    static const QRegularExpression kLit(QStringLiteral("QStringLiteral\\(\"([^\"]+)\"\\)"));
    const auto m = kLit.match(expr);
    return m.hasMatch() ? m.captured(1) : QString();
}

/// The `regPage` registrations name their page through a PageController
/// member, whose id lives in that controller's constructor rather than in the
/// registration call. Mirrored here so the (pageId, anchor) walk can resolve
/// them; catalogueAnchorsExistOnTheirPage asserts every regPage call in the
/// registration file is covered, so a new one forces an entry.
const QHash<QString, QString>& regPageMemberToPageId()
{
    static const QHash<QString, QString> kMap{
        {QStringLiteral("m_profilesConfigPage"), QStringLiteral("profiles")},
        {QStringLiteral("m_overviewPage"), QStringLiteral("overview")},
        {QStringLiteral("m_generalPage"), QStringLiteral("general")},
        {QStringLiteral("m_rulesPage"), QStringLiteral("rules")},
        {QStringLiteral("m_snappingLayoutsPage"), QStringLiteral("snapping-layouts")},
        {QStringLiteral("m_tilingLibraryPage"), QStringLiteral("tiling-library")},
        {QStringLiteral("m_scrollingTemplatesPage"), QStringLiteral("scrolling-templates")},
        {QStringLiteral("m_editorPage"), QStringLiteral("editor")},
        {QStringLiteral("m_scrollingColumnsPage"), QStringLiteral("scrolling-columns")},
        {QStringLiteral("m_scrollingTabsPage"), QStringLiteral("scrolling-tabs")},
        {QStringLiteral("m_overlaysAppearancePage"), QStringLiteral("overlays-appearance")},
        {QStringLiteral("m_workspacesBehaviorPage"), QStringLiteral("workspaces-behavior")},
        {QStringLiteral("m_workspacesNamedPage"), QStringLiteral("workspaces-named")},
        {QStringLiteral("m_virtualScreensPage"), QStringLiteral("virtualscreens")},
        {QStringLiteral("m_workspacesShortcutsPage"), QStringLiteral("workspaces-shortcuts")},
        {QStringLiteral("m_animationsSimplePage"), QStringLiteral("animations-simple")},
        {QStringLiteral("m_animationsGeneralPage"), QStringLiteral("animations-general")},
        {QStringLiteral("m_animationsSetsPage"), QStringLiteral("animations-motionsets")},
        {QStringLiteral("m_animationsShadersPage"), QStringLiteral("animations-shaders")},
        {QStringLiteral("m_decorationSetsPage"), QStringLiteral("decorations-sets")},
        {QStringLiteral("m_decorationShadersPage"), QStringLiteral("decorations-shaders")},
        {QStringLiteral("m_overlaysSetsPage"), QStringLiteral("overlays-sets")},
        {QStringLiteral("m_overlaysAssignmentsPage"), QStringLiteral("overlays-assignments")},
        {QStringLiteral("m_snappingSimplePage"), QStringLiteral("snapping-simple")},
        {QStringLiteral("m_snappingOverlayBehaviorPage"), QStringLiteral("snapping-overlay-behavior")},
        {QStringLiteral("m_snappingWindowBehaviorPage"), QStringLiteral("snapping-window-behavior")},
        {QStringLiteral("m_scrollingWindowPage"), QStringLiteral("scrolling-window")},
        {QStringLiteral("m_scrollingZoneSelectorPage"), QStringLiteral("scrolling-zoneselector")},
        {QStringLiteral("m_snappingZoneSelectorPage"), QStringLiteral("snapping-zoneselector")},
        {QStringLiteral("m_scrollingSimplePage"), QStringLiteral("scrolling-simple")},
        {QStringLiteral("m_snappingShortcutsPage"), QStringLiteral("snapping-shortcuts")},
        {QStringLiteral("m_tilingShortcutsPage"), QStringLiteral("tiling-shortcuts")},
        {QStringLiteral("m_scrollingShortcutsPage"), QStringLiteral("scrolling-shortcuts")},
        {QStringLiteral("m_snappingOrderingPage"), QStringLiteral("snapping-ordering")},
        {QStringLiteral("m_tilingOrderingPage"), QStringLiteral("tiling-ordering")},
        {QStringLiteral("m_scrollingOrderingPage"), QStringLiteral("scrolling-ordering")},
        {QStringLiteral("m_overlaysShadersPage"), QStringLiteral("overlays-shaders")},
        {QStringLiteral("m_tilingBehaviorPage"), QStringLiteral("tiling-behavior")},
        {QStringLiteral("m_tilingSimplePage"), QStringLiteral("tiling-simple")},
        {QStringLiteral("m_tilingAlgorithmPage"), QStringLiteral("tiling-algorithm")},
        {QStringLiteral("m_windowAppearancePage"), QStringLiteral("window-appearance")},
    };
    return kMap;
}

/// The page id of a regPage call from its first argument: the string literal
/// in it (a page taken from a hash by its id, for example
/// `m_animationControllerPages.value(QStringLiteral("animations-windows"))`),
/// else the id of its member in regPageMemberToPageId(). Empty when neither
/// resolves.
QString regPageId(const QString& firstArg)
{
    const QString literal = stringLiteralIn(firstArg);
    if (!literal.isEmpty()) {
        return literal;
    }
    static const QRegularExpression kMember(QStringLiteral("\\b(m_\\w+)"));
    const auto m = kMember.match(firstArg);
    return regPageMemberToPageId().value(m.hasMatch() ? m.captured(1) : QString());
}

/// One registration call in buildApplicationController, resolved to the
/// arguments the topology checks need. Both helpers share the same positional
/// shape (page, parent, qmlFile, icon, collapsible, divider, visibility,
/// counterpartId), and regPage alone takes a trailing passesContext.
struct Registration
{
    int pos = 0;
    QString id; ///< empty when the first argument did not resolve
    QStringList args;
};

/// Every regPage / regVirtual call in @p regSrc (comments already stripped),
/// in source order, which is the order buildApplicationController registers
/// them in.
QList<Registration> registrationsInOrder(const QString& regSrc)
{
    QList<Registration> out;
    QList<int> virtualPos;
    const QList<QStringList> virtualCalls = callArgLists(regSrc, QStringLiteral("regVirtual"), &virtualPos);
    for (int i = 0; i < virtualCalls.size(); ++i) {
        out.append({virtualPos.at(i),
                    virtualCalls.at(i).isEmpty() ? QString() : stringLiteralIn(virtualCalls.at(i).at(0)),
                    virtualCalls.at(i)});
    }
    QList<int> pagePos;
    const QList<QStringList> pageCalls = callArgLists(regSrc, QStringLiteral("regPage"), &pagePos);
    for (int i = 0; i < pageCalls.size(); ++i) {
        out.append(
            {pagePos.at(i), pageCalls.at(i).isEmpty() ? QString() : regPageId(pageCalls.at(i).at(0)), pageCalls.at(i)});
    }
    std::sort(out.begin(), out.end(), [](const Registration& a, const Registration& b) {
        return a.pos < b.pos;
    });
    return out;
}

/// True when the ROOT object of the QML in @p src (comments stripped) declares
/// `required property <Type> controller` in its own body. Nested objects are
/// excluded: a card or dialog requiring its own `controller` says nothing
/// about how PageHost must create the page. @p ok is false when no root
/// object could be found, so a broken parse fails instead of reading as "no".
///
/// A property that the root TYPE declares in its own file (a page rooted in a
/// shared component, such as OrderingPage) is not seen here. The caller reads
/// that file too, through rootTypeSource().
bool rootRequiresController(const QString& src, bool* ok)
{
    const int rootOpen = src.indexOf(QLatin1Char('{'));
    *ok = false;
    if (rootOpen < 0) {
        return false;
    }
    for (const Block& b : parseBlocks(src)) {
        if (b.start == rootOpen) {
            *ok = true;
            static const QRegularExpression kRequired(
                QStringLiteral("\\brequired\\s+property\\s+[\\w.<>]+\\s+controller\\b"));
            return ownBody(src, b).contains(kRequired);
        }
    }
    return false;
}

/// True when the ROOT object of the QML in @p src (comments stripped) declares
/// a `settingsApp` property in its own body, required or not. PageHost creates
/// a passing-context page with `controller` AND `settingsApp` as initial
/// properties, and Qt cannot set an initial property the root does not
/// declare. Same root-only scope and LIMITATION as rootRequiresController.
bool rootDeclaresSettingsApp(const QString& src)
{
    const int rootOpen = src.indexOf(QLatin1Char('{'));
    if (rootOpen < 0) {
        return false;
    }
    for (const Block& b : parseBlocks(src)) {
        if (b.start == rootOpen) {
            static const QRegularExpression kDeclared(QStringLiteral("\\bproperty\\s+[\\w.<>]+\\s+settingsApp\\b"));
            return ownBody(src, b).contains(kDeclared);
        }
    }
    return false;
}

/// The QML (comments stripped) of the type of the ROOT object of @p src when
/// that type is a component of the app: a file `<Type>.qml` under @p qmlDir.
/// Empty for a type from a module (SettingsFlickable is a file of the app, so
/// it is read too, and declares neither property).
QString rootTypeSource(const QString& src, const QString& qmlDir)
{
    static const QRegularExpression kRootType(QStringLiteral("(?:^|\\n)\\s*([A-Z][\\w.]*)\\s*\\{"));
    const QRegularExpressionMatch m = kRootType.match(src);
    if (!m.hasMatch()) {
        return QString();
    }
    const QString fileName = m.captured(1) + QLatin1String(".qml");
    QDirIterator it(qmlDir, {fileName}, QDir::Files, QDirIterator::Subdirectories);
    return it.hasNext() ? stripComments(readAll(it.next())) : QString();
}

/// One search entry of the modules, on the page that it lands on.
struct CatalogueEntry
{
    QString page;
    QString anchor;
    bool advancedOnly = false;
};

/// The metadata of each module of the app (settings/modules/*.json).
QList<QJsonObject> moduleMetadata()
{
    QList<QJsonObject> modules;
    QDirIterator it(QStringLiteral(P_SOURCE_DIR "/settings/modules"), {QStringLiteral("*.json")}, QDir::Files);
    while (it.hasNext()) {
        modules.append(QJsonDocument::fromJson(readAll(it.next()).toUtf8()).object());
    }
    return modules;
}

/// The local page id of @p reference, `<module>:<page>`.
QString localPage(const QString& reference)
{
    return reference.section(QLatin1Char(':'), -1);
}

/// Every search entry of the modules, as ModuleLabels seeds it: an entry on
/// a page of its module, a row of a section that a module adds to the page
/// of another module (on that page), and each such section itself, at the
/// anchor that is its id.
QList<CatalogueEntry> catalogueEntries()
{
    QList<CatalogueEntry> entries;
    for (const QJsonObject& module : moduleMetadata()) {
        QHash<QString, QString> targetOf;
        for (const QJsonValue& value : module.value(QLatin1String("Extensions")).toArray()) {
            const QJsonObject section = value.toObject();
            const QString id = section.value(QLatin1String("Id")).toString();
            targetOf.insert(id, localPage(section.value(QLatin1String("Target")).toString()));
            entries.append({targetOf.value(id), id, false});
        }
        for (const QJsonValue& value : module.value(QLatin1String("Search")).toArray()) {
            const QJsonObject item = value.toObject();
            const QString extension = item.value(QLatin1String("Extension")).toString();
            entries.append(
                {extension.isEmpty() ? item.value(QLatin1String("Page")).toString() : targetOf.value(extension),
                 item.value(QLatin1String("Anchor")).toString(), item.value(QLatin1String("AdvancedOnly")).toBool()});
        }
    }
    return entries;
}

/// The ids of the pages that the modules give search keywords.
QStringList keywordPageIds()
{
    QStringList ids;
    for (const QJsonObject& module : moduleMetadata()) {
        for (const QJsonValue& value : module.value(QLatin1String("Pages")).toArray()) {
            const QJsonObject page = value.toObject();
            if (!page.value(QLatin1String("Keywords")).toArray().isEmpty()) {
                ids.append(page.value(QLatin1String("Id")).toString());
            }
        }
    }
    return ids;
}

} // namespace

class TestSearchCatalogTiers : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase()
    {
        m_qmlDir = QStringLiteral(P_SOURCE_DIR "/settings/qml");
        // Every check below reads the entries of all modules.
        QVERIFY2(moduleMetadata().size() >= 2, "settings/modules/*.json unreadable");
        QVERIFY2(QDir(m_qmlDir).exists(), qPrintable(m_qmlDir));
    }

    /// SettingsCard, SettingsRow and SettingsSeparator read no context
    /// property: they hide an advancedOnly element by their own
    /// `advancedMode`, which the host binds from its `view` slice. An element
    /// that sets `advancedOnly: true` and binds no `advancedMode:` stays
    /// hidden in advanced mode, so each one must bind it.
    void everyAdvancedOnlyElementBindsTheMode()
    {
        static const QRegularExpression kAdvancedOnly(QStringLiteral("^(\\s*)advancedOnly\\s*:\\s*true\\s*$"));
        QStringList unbound;
        int sites = 0;
        for (const QString& path : qmlFileIndex(m_qmlDir)) {
            const QStringList lines = stripComments(readAll(path)).split(QLatin1Char('\n'));
            for (int i = 0; i < lines.size(); ++i) {
                const QRegularExpressionMatch m = kAdvancedOnly.match(lines.at(i));
                if (!m.hasMatch()) {
                    continue;
                }
                ++sites;
                // The element's own properties are the lines at this indent
                // between the nearest shallower lines above and below.
                const QString indent = m.captured(1);
                const auto ownLine = [&indent](const QString& line) {
                    return line.startsWith(indent) && line.size() > indent.size() && !line.at(indent.size()).isSpace();
                };
                const auto shallower = [&indent](const QString& line) {
                    return !line.trimmed().isEmpty() && !line.startsWith(indent);
                };
                bool bound = false;
                for (int j = i - 1; j >= 0 && !shallower(lines.at(j)) && !bound; --j) {
                    bound = ownLine(lines.at(j)) && lines.at(j).trimmed().startsWith(QLatin1String("advancedMode:"));
                }
                for (int j = i + 1; j < lines.size() && !shallower(lines.at(j)) && !bound; ++j) {
                    bound = ownLine(lines.at(j)) && lines.at(j).trimmed().startsWith(QLatin1String("advancedMode:"));
                }
                if (!bound) {
                    unbound << QStringLiteral("%1:%2").arg(QFileInfo(path).fileName()).arg(i + 1);
                }
            }
        }
        QVERIFY2(sites >= 10, qPrintable(QStringLiteral("found only %1 advancedOnly sites").arg(sites)));
        QVERIFY2(unbound.isEmpty(), qPrintable(unbound.join(QLatin1String(", "))));
        for (const char* component : {"SettingsCard.qml", "SettingsRow.qml", "SettingsSeparator.qml"}) {
            const QString text = stripComments(readAll(qmlFileIndex(m_qmlDir).value(QLatin1String(component))));
            QVERIFY2(text.contains(QStringLiteral("property bool advancedMode: false")), component);
            QVERIFY2(!text.contains(QStringLiteral("settingsController")), component);
        }
    }

    /// The parser must actually find something. Without this a regex that
    /// silently stops matching turns the whole test into a vacuous pass.
    void theParserFindsAdvancedAnchors()
    {
        // Per-file rather than a global floor. `total >= 20` stayed green when
        // one file's parse collapsed and another's grew — exactly the
        // half-broken-regex case this exists to catch. Every file in the map is
        // in the map BECAUSE it carries advanced anchors, so each must
        // contribute at least one; that is a derived invariant, not a magic
        // number, and it localises the failure to the file that broke.
        //
        // Deliberately NOT cross-checked against the catalogue's
        // advancedOnly=true row count: those two sets are not in a containment
        // relation. A catalogue row is also advanced-only when it sits on an
        // AdvancedOnly PAGE or comes from crossFileAdvanced(), neither of which
        // shows up as a per-row `advancedOnly` in these two QML files.
        for (auto it = qmlFileToPageId().cbegin(); it != qmlFileToPageId().cend(); ++it) {
            const int n = advancedAnchorsIn(qmlFileIndex(m_qmlDir).value(it.key())).size();
            QVERIFY2(n > 0,
                     qPrintable(QStringLiteral("no advanced anchors parsed from %1 — the regex or the file's "
                                               "advancedOnly usage changed")
                                    .arg(it.key())));
        }
    }

    void everyAdvancedGatedPageIsInTheMap()
    {
        // qmlFileToPageId is hand-maintained, and catalogueTiersMatchTheQml
        // only compares the files IN it. A third page growing an advanced gate
        // would therefore be skipped entirely, in the "missing" direction,
        // silently. Glob the QML and assert the converse of the map's own
        // comment, so the invariant is checked rather than described.
        //
        // The glob is *.qml, not *Page.qml: a couple dozen non-page files in
        // this directory declare `searchAnchor:`, and an `advancedOnly: true`
        // written inline beside one of those anchors is a real gate that a
        // page-only glob never sees.
        const QStringList files = qmlFileIndex(m_qmlDir).keys();
        // Well over 160 files today (re-measure with a find|wc before
        // touching the floor). The floor sits well under that: this glob is the
        // test's whole input, so a directory move or a filter typo that halved
        // it must fail rather than quietly narrow the sweep.
        QVERIFY2(files.size() > 140,
                 qPrintable(QStringLiteral("only %1 QML files globbed from %2").arg(files.size()).arg(m_qmlDir)));
        // A mapped file that was renamed away would otherwise leave both this
        // test and catalogueTiersMatchTheQml parsing an empty string.
        for (auto it = qmlFileToPageId().cbegin(); it != qmlFileToPageId().cend(); ++it) {
            QVERIFY2(files.contains(it.key()),
                     qPrintable(QStringLiteral("qmlFileToPageId names %1, which no longer exists").arg(it.key())));
        }

        QStringList missing;
        // A shared component declares its gate in one file and is rendered from
        // several, so the per-file parse cannot name its page on its own. Its
        // hosts are resolved below instead, and the skip is only legal when
        // crossFileAdvanced() carries the anchor under EVERY hosting page id.
        // Anything the resolution cannot pin down fails below rather than
        // passing as covered.
        QStringList sharedSkipped;
        QStringList unaccounted;
        for (const QString& file : files) {
            if (qmlFileToPageId().contains(file)) {
                continue;
            }
            const QSet<QString> anchors = advancedAnchorsIn(qmlFileIndex(m_qmlDir).value(file));
            if (anchors.isEmpty()) {
                continue;
            }
            if (file.endsWith(QLatin1String("Page.qml"))) {
                missing << file;
                continue;
            }
            // Resolve the pages that ACTUALLY instantiate this component and
            // require an exact pageId/anchor entry for each of them. A bare
            // name-suffix match against crossFileAdvanced() used to accept any
            // page's entry, so a shared card hosted by a SECOND page was fully
            // accounted for by the FIRST page's pair — and catalogueTiersMatchTheQml,
            // whose `expected` is seeded from this same set, then never learned
            // about the second page at all. That is the drift this test exists
            // to catch, so the match has to name the page.
            QStringList unresolvedHosts;
            const QSet<QString> hostPages = hostingPageFilesOf(m_qmlDir, file.chopped(4), unresolvedHosts);
            QStringList hostPageIds;
            for (const QString& page : hostPages) {
                if (qmlFileToPageId().contains(page)) {
                    hostPageIds << qmlFileToPageId().value(page);
                } else {
                    unresolvedHosts << page + QStringLiteral(" (no qmlFileToPageId entry)");
                }
            }

            bool covered = true;
            if (!unresolvedHosts.isEmpty() || hostPageIds.isEmpty()) {
                // Cannot attribute the anchor to a page id, so cannot certify
                // it either. Report rather than assume, listing what blocked
                // the walk so the fix is obvious.
                covered = false;
                for (const QString& a : anchors) {
                    unaccounted << QStringLiteral("%1 declares %2 but its hosting pages are unresolved: %3")
                                       .arg(file, a,
                                            unresolvedHosts.isEmpty() ? QStringLiteral("no page instantiates it")
                                                                      : unresolvedHosts.join(QStringLiteral(", ")));
                }
            } else {
                for (const QString& a : anchors) {
                    for (const QString& pageId : hostPageIds) {
                        const QString pair = pageId + QLatin1Char('/') + a;
                        if (!crossFileAdvanced().contains(pair)) {
                            covered = false;
                            unaccounted << QStringLiteral("%1 (declared in %2)").arg(pair, file);
                        }
                    }
                }
            }
            if (covered) {
                sharedSkipped << file;
            }
        }
        if (!sharedSkipped.isEmpty()) {
            qInfo() << "shared components skipped (tier attributed via crossFileAdvanced):" << sharedSkipped.size()
                    << sharedSkipped;
        }
        QVERIFY2(missing.isEmpty(),
                 qPrintable(QStringLiteral("pages with advanced gates but no qmlFileToPageId entry: %1")
                                .arg(missing.join(QStringLiteral(", ")))));
        QVERIFY2(unaccounted.isEmpty(),
                 qPrintable(QStringLiteral("shared components declaring an advanced gate that crossFileAdvanced() "
                                           "does not account for: %1")
                                .arg(unaccounted.join(QStringLiteral(", ")))));
    }

    void crossFileAdvancedGatesAreStillPresentInTheHostQml()
    {
        // crossFileAdvanced() is hand-maintained: it asserts certain shared-card
        // anchors are advanced because the HOSTING page tiers the card (the
        // anchor lives in the card, the `advancedOnly: true` on the host's
        // instantiation of it), a gate the per-file parser cannot see. Nothing
        // else ties that claim back to the QML, so deleting the gate from the
        // host would silently let the catalogue keep hiding a now-simple-
        // reachable setting with the suite still green. Pin it: every hosting
        // instantiation named in the map must still carry the gate.
        //
        // Today the sole cross-file case is WindowAppearancePage hosting
        // WindowFilterCard. Host PAGES are derived from the map; the shared
        // CARD name below is still hardcoded to WindowFilterCard, so a future
        // cross-file entry for a different card needs this loop extended (it
        // would fail loudly on the wrong card, not pass silently).
        QVERIFY(!crossFileAdvanced().isEmpty());
        const QString sharedCard = QStringLiteral("WindowFilterCard");

        QSet<QString> hostPageIds;
        for (const QString& pair : crossFileAdvanced())
            hostPageIds.insert(pair.section(QLatin1Char('/'), 0, 0));

        for (const QString& pageId : hostPageIds) {
            QString hostFile;
            for (auto it = qmlFileToPageId().cbegin(); it != qmlFileToPageId().cend(); ++it) {
                if (it.value() == pageId) {
                    hostFile = it.key();
                    break;
                }
            }
            QVERIFY2(!hostFile.isEmpty(),
                     qPrintable(QStringLiteral("no QML file maps to cross-file host page %1").arg(pageId)));

            const QString src = stripComments(readAll(qmlFileIndex(m_qmlDir).value(hostFile)));
            // Brace-match the shared-card instantiation and assert THAT block
            // carries advancedOnly: true. A bare contains() on the whole file is
            // insufficient — the host declares many other advanced gates that
            // would mask this one's removal.
            const int cardAt = src.indexOf(sharedCard + QLatin1String(" {"));
            QVERIFY2(cardAt >= 0, qPrintable(QStringLiteral("%1 no longer instantiates %2").arg(hostFile, sharedCard)));
            int depth = 0;
            int blockEnd = -1;
            for (int i = src.indexOf(QLatin1Char('{'), cardAt); i >= 0 && i < src.size(); ++i) {
                if (src.at(i) == QLatin1Char('{')) {
                    ++depth;
                } else if (src.at(i) == QLatin1Char('}') && --depth == 0) {
                    blockEnd = i;
                    break;
                }
            }
            QVERIFY2(blockEnd > cardAt,
                     qPrintable(QStringLiteral("unbalanced %1 block in %2").arg(sharedCard, hostFile)));
            const QString block = src.mid(cardAt, blockEnd - cardAt);
            // Whitespace-tolerant like declaresAdvancedGate, so a reformat
            // (`advancedOnly:  true`) doesn't spuriously fail only this check.
            static const QRegularExpression kGate(QStringLiteral("\\badvancedOnly\\s*:\\s*true"));
            QVERIFY2(block.contains(kGate),
                     qPrintable(QStringLiteral("%1 hosts %2 but no longer gates it advancedOnly — "
                                               "crossFileAdvanced() would silently over-hide its anchors")
                                    .arg(hostFile, sharedCard)));
        }
    }

    void catalogueTiersMatchTheQml()
    {
        // Every (page, anchor) the catalogue marks advanced-only.
        const QList<CatalogueEntry> entries = catalogueEntries();
        QSet<QString> flagged;
        for (const CatalogueEntry& entry : entries) {
            if (entry.advancedOnly) {
                flagged.insert(entry.page + QLatin1Char('/') + entry.anchor);
            }
        }

        // Every (page, anchor) the QML gates behind advanced mode.
        QSet<QString> expected = crossFileAdvanced();
        for (auto pit = qmlFileToPageId().cbegin(); pit != qmlFileToPageId().cend(); ++pit) {
            const QSet<QString> anchors = advancedAnchorsIn(qmlFileIndex(m_qmlDir).value(pit.key()));
            for (const QString& a : anchors) {
                expected.insert(pit.value() + QLatin1Char('/') + a);
            }
        }

        // A catalogue entry may legitimately not exist for a given anchor, so
        // only compare against anchors the catalogue actually registers.
        QSet<QString> registered;
        for (const CatalogueEntry& entry : entries) {
            registered.insert(entry.page + QLatin1Char('/') + entry.anchor);
        }
        // Vacuity guard: `registered` is the intersection basis, so if the
        // catalogue stops being read it comes back empty, the intersect empties
        // `expected`, and both assertions below pass having compared nothing.
        // Floor at 200 against a measured count well past 250, far enough
        // below it that an ordinary catalogue prune cannot trip it.
        QVERIFY2(
            registered.size() > 200,
            qPrintable(
                QStringLiteral("catalog read yielded only %1 unique (page, anchor) pairs").arg(registered.size())));
        // The intersect below is what makes "a catalogue entry may legitimately
        // not exist for a given anchor" safe, but it is also a silent drop: an
        // advanced-gated QML anchor the catalogue forgot entirely disappears
        // from `missing` instead of being reported. Pin the drop set so the
        // exemption is a decision on the record rather than a side effect, and
        // guard it in both directions so it cannot rot.
        static const QSet<QString> kAnchorsWithNoCatalogueEntry = {};
        const QSet<QString> unregisteredAdvanced = expected - registered;
        for (const QString& k : unregisteredAdvanced) {
            if (!kAnchorsWithNoCatalogueEntry.contains(k)) {
                qWarning() << "advanced in QML but the catalog registers no entry for it:" << k;
            }
        }
        QVERIFY2(
            (unregisteredAdvanced - kAnchorsWithNoCatalogueEntry).isEmpty(),
            qPrintable(QStringLiteral("%1 advanced-gated QML anchors have no catalog entry at all — add the entry, "
                                      "or list the anchor in kAnchorsWithNoCatalogueEntry with a reason")
                           .arg((unregisteredAdvanced - kAnchorsWithNoCatalogueEntry).size())));
        for (const QString& k : kAnchorsWithNoCatalogueEntry) {
            QVERIFY2(!registered.contains(k),
                     qPrintable(QStringLiteral("stale exemption: %1 is registered in the catalog now").arg(k)));
        }

        expected.intersect(registered);

        const QSet<QString> missing = expected - flagged;
        const QSet<QString> spurious = flagged - expected;

        for (const QString& k : missing) {
            qWarning() << "advanced in QML but NOT flagged in the catalog:" << k;
        }
        for (const QString& k : spurious) {
            qWarning() << "flagged in the catalog but NOT advanced in QML:" << k;
        }

        QVERIFY2(missing.isEmpty(),
                 qPrintable(QStringLiteral("%1 catalog entries missing advancedOnly").arg(missing.size())));
        QVERIFY2(spurious.isEmpty(),
                 qPrintable(QStringLiteral("%1 catalog entries flagged in error").arg(spurious.size())));
    }

    /// The catalogue↔QML invariant, in the direction nothing else checks.
    /// catalogueTiersMatchTheQml compares TIERS for pairs that exist on both
    /// sides; everyCataloguePageIdIsRegistered checks the page id alone. Neither
    /// asks whether a catalogue entry's ANCHOR actually exists on the page it
    /// names. A stale or mistyped anchor still produces a search hit that
    /// navigates to the right page and then highlights nothing, with no warning
    /// anywhere — and the anchor sets move every time a card is split or a row
    /// moves between pages.
    void catalogueAnchorsExistOnTheirPage()
    {
        const QString registration =
            readAll(QStringLiteral(P_SOURCE_DIR "/settings/src/app/compositionroot_pages.cpp"));
        QVERIFY2(!registration.isEmpty(), "app/compositionroot_pages.cpp unreadable");
        const QString regSrc = stripLineComments(registration);

        // pageId → the QML file that page renders. Both registration shapes
        // put the id first (directly, or via the controller member) and the
        // QML file third.
        QHash<QString, QString> pageIdToFile;
        const QList<QStringList> virtualCalls = callArgLists(regSrc, QStringLiteral("regVirtual"));
        for (const QStringList& args : virtualCalls) {
            if (args.size() < 3) {
                continue;
            }
            const QString id = stringLiteralIn(args.at(0));
            const QString file = stringLiteralIn(args.at(2));
            if (!id.isEmpty() && !file.isEmpty()) {
                pageIdToFile.insert(id, QFileInfo(file).fileName());
            }
        }
        QStringList uncoveredMembers;
        const QList<QStringList> pageCalls = callArgLists(regSrc, QStringLiteral("regPage"));
        for (const QStringList& args : pageCalls) {
            if (args.size() < 3) {
                continue;
            }
            const QString id = regPageId(args.at(0));
            if (id.isEmpty()) {
                uncoveredMembers << args.at(0);
                continue;
            }
            const QString file = stringLiteralIn(args.at(2));
            if (!file.isEmpty()) {
                pageIdToFile.insert(id, QFileInfo(file).fileName());
            }
        }
        QVERIFY2(uncoveredMembers.isEmpty(),
                 qPrintable(QStringLiteral("regPage registrations with no regPageMemberToPageId() entry: %1")
                                .arg(uncoveredMembers.join(QStringLiteral(", ")))));
        // Vacuity guard: the registration file declares dozens of pages, so a
        // parse that collapses must fail here rather than validate nothing.
        QVERIFY2(
            pageIdToFile.size() > 30,
            qPrintable(
                QStringLiteral("registration parse yielded only %1 (pageId, qml) pairs").arg(pageIdToFile.size())));

        // anchor → the page ids on which it is reachable. A page contributes
        // its own anchors; a shared component contributes to every page that
        // (transitively) instantiates it, which is exactly the hostingPageFilesOf
        // walk the cross-file tier check already relies on.
        QMultiHash<QString, QString> pageFileToIds;
        for (auto it = pageIdToFile.cbegin(); it != pageIdToFile.cend(); ++it) {
            pageFileToIds.insert(it.value(), it.key());
        }
        QHash<QString, QSet<QString>> anchorToPageIds;
        QSet<QString> declaredAnywhere;
        QStringList unhostedComponents;
        const QHash<QString, QString>& index = qmlFileIndex(m_qmlDir);
        for (auto it = index.cbegin(); it != index.cend(); ++it) {
            const QSet<QString> anchors = allAnchorsIn(it.value());
            if (anchors.isEmpty()) {
                continue;
            }
            declaredAnywhere.unite(anchors);
            QSet<QString> hostFiles;
            if (it.key().endsWith(QLatin1String("Page.qml"))) {
                hostFiles.insert(it.key());
            } else {
                QStringList unresolved;
                hostFiles = hostingPageFilesOf(m_qmlDir, it.key().chopped(4), unresolved);
                if (!unresolved.isEmpty()) {
                    unhostedComponents << unresolved;
                }
            }
            for (const QString& host : hostFiles) {
                for (const QString& id : pageFileToIds.values(host)) {
                    for (const QString& a : anchors) {
                        anchorToPageIds[a].insert(id);
                    }
                }
            }
        }
        QVERIFY2(anchorToPageIds.size() > 150,
                 qPrintable(QStringLiteral("QML anchor scrape yielded only %1 anchors").arg(anchorToPageIds.size())));
        if (!unhostedComponents.isEmpty()) {
            // Informational: a component reached only through a Loader url is
            // not a failure on its own, it just cannot contribute anchors.
            qInfo() << "anchor-bearing components with no static host:" << unhostedComponents;
        }

        // Every (pageId, anchor) the catalogue registers.
        QStringList unknownAnchor;
        QStringList wrongPage;
        int pairs = 0;
        for (const CatalogueEntry& entry : catalogueEntries()) {
            const QString& pageId = entry.page;
            const QString& anchor = entry.anchor;
            ++pairs;
            const auto found = anchorToPageIds.constFind(anchor);
            if (found == anchorToPageIds.cend()) {
                // A dotted anchor is an event path composed at runtime from
                // model data (AnimationEventCardList binds searchAnchor to
                // modelData.eventPath), so no literal for it exists to find.
                // Anything else must at least be declared SOMEWHERE: that
                // still catches a typo or a deleted row, which is what this
                // check is for. Page reachability is only asserted below, for
                // the anchors whose host resolves statically — a component
                // reached solely through a Loader url has no static host and
                // is reported informationally above, not failed here.
                if (!anchor.contains(QLatin1Char('.')) && !declaredAnywhere.contains(anchor)) {
                    unknownAnchor << (pageId + QLatin1Char('/') + anchor);
                }
            } else if (!found->contains(pageId)) {
                wrongPage << QStringLiteral("%1/%2 (declared on: %3)")
                                 .arg(pageId, anchor,
                                      QStringList(found->cbegin(), found->cend()).join(QLatin1String(", ")));
            }
        }
        QVERIFY2(pairs > 200, qPrintable(QStringLiteral("catalog read yielded only %1 pairs").arg(pairs)));

        // Reported separately: a missing anchor is a typo or a deleted row,
        // a wrong page is a row that moved. Both land the user on a page with
        // nothing highlighted, but the fix differs.
        QVERIFY2(unknownAnchor.isEmpty(),
                 qPrintable(QStringLiteral("catalog entries whose anchor exists in no QML file: %1")
                                .arg(unknownAnchor.join(QStringLiteral(", ")))));
        QVERIFY2(wrongPage.isEmpty(),
                 qPrintable(QStringLiteral("catalog entries whose anchor is not reachable from the page they "
                                           "name: %1")
                                .arg(wrongPage.join(QStringLiteral("; ")))));
    }

    /// Every pageId the catalogue registers must be a page the app registers.
    /// SearchController::classifyMode now DROPS entries whose pageId is unknown
    /// to the registry (they produced results that navigated nowhere), so a
    /// stale id here is no longer a dead link — it is a setting that silently
    /// cannot be found at all, with only a runtime warning as evidence. The
    /// static allowlist that used to bound this set was deleted with the
    /// simple/advanced rework and nothing replaced it.
    void everyCataloguePageIdIsRegistered()
    {
        QString why;
        const QSet<QString> known = validPageIds(&why);
        QVERIFY2(!known.isEmpty(), qPrintable(why));

        QSet<QString> unregistered;
        // A page keyword list takes the page id directly. A stale id there
        // costs the page its entire synonym list SILENTLY: the list never
        // reaches classifyMode, so nothing warns and the page just stops
        // answering to its synonyms.
        const QStringList keywordIds = keywordPageIds();
        for (const QString& pageId : keywordIds) {
            if (!known.contains(pageId)) {
                unregistered.insert(pageId);
            }
        }
        // Vacuity guard: a catalogue that stops being read must fail loudly
        // rather than validate nothing.
        QVERIFY2(keywordIds.size() > 20, // vacuity guard
                 qPrintable(QStringLiteral("page keywords read for only %1 ids").arg(keywordIds.size())));

        for (const CatalogueEntry& entry : catalogueEntries()) {
            if (!entry.page.isEmpty() && !known.contains(entry.page)) {
                unregistered.insert(entry.page);
            }
        }

        QVERIFY2(
            unregistered.isEmpty(),
            qPrintable(QStringLiteral("catalog registers entries for unregistered page id(s): %1")
                           .arg(QStringList(unregistered.cbegin(), unregistered.cend()).join(QLatin1String(", ")))));
    }

    /// The OTHER direction of the registration/validPageNames contract: every
    /// registration that renders a QML page (a regVirtual with a non-empty
    /// qmlFile, or a regPage) must have its id in validPageNames(). Both
    /// files spell the two-way sync rule out in prose and nothing else
    /// enforces it — a page registered but missing from the set is
    /// UNREACHABLE (setActivePage rejects it at debug level and the sidebar
    /// snap-back undoes the click), which is exactly how the strip-selector
    /// page shipped invisible.
    void everyRegisteredLeafPageIsNavigable()
    {
        const QString registration =
            stripLineComments(readAll(QStringLiteral(P_SOURCE_DIR "/settings/src/app/compositionroot_pages.cpp")));
        QVERIFY2(!registration.isEmpty(), "app/compositionroot_pages.cpp unreadable");
        QString why;
        const QSet<QString> valid = validPageIds(&why);
        QVERIFY2(!valid.isEmpty(), qPrintable(why));

        QStringList unreachable;
        int leafCount = 0;
        const QList<QStringList> virtualCalls = callArgLists(registration, QStringLiteral("regVirtual"));
        for (const QStringList& args : virtualCalls) {
            if (args.size() < 3) {
                continue;
            }
            const QString id = stringLiteralIn(args.at(0));
            const QString file = stringLiteralIn(args.at(2));
            if (id.isEmpty() || file.isEmpty()) {
                continue; // category header, not a rendered leaf
            }
            ++leafCount;
            if (!valid.contains(id)) {
                unreachable << id;
            }
        }
        const QList<QStringList> pageCalls = callArgLists(registration, QStringLiteral("regPage"));
        for (const QStringList& args : pageCalls) {
            if (args.size() < 3) {
                continue;
            }
            const QString id = regPageId(args.at(0));
            if (id.isEmpty()) {
                continue; // the coverage of that map is pinned elsewhere
            }
            ++leafCount;
            if (!valid.contains(id)) {
                unreachable << id;
            }
        }
        // Vacuity guard, same rationale as the sibling slots.
        QVERIFY2(leafCount > 30,
                 qPrintable(QStringLiteral("registration parse yielded only %1 leaf pages").arg(leafCount)));
        unreachable.sort();
        QVERIFY2(unreachable.isEmpty(),
                 qPrintable(QStringLiteral("registered pages missing from validPageNames(): %1")
                                .arg(unreachable.join(QLatin1String(", ")))));
    }

    /// The MISSING DIRECTION. Every other slot here walks catalogue → app:
    /// each registered entry must name a page that exists, and each anchor
    /// must exist on its page. Nothing walked app → catalogue, so a page could
    /// be registered, navigable, and rendered while contributing nothing to
    /// search — unreachable by typing its own subject, with every existing
    /// assertion still green. That is exactly how the overlay assignments page
    /// shipped: registered, reachable by clicking, and invisible to search.
    ///
    /// Deliberately NOT a count floor. A floor is the vacuity shape that let
    /// this through in the first place: the catalogue has hundreds of entries,
    /// so one page contributing zero moves no total anyone would notice.
    void everyNavigableLeafPageHasCatalogueContent()
    {
        const QString registration =
            stripLineComments(readAll(QStringLiteral(P_SOURCE_DIR "/settings/src/app/compositionroot_pages.cpp")));
        QVERIFY2(!registration.isEmpty(), "app/compositionroot_pages.cpp unreadable");

        // Pages whose search content is not in the metadata of a module. Each
        // entry should carry its reason, and an entry that stops being a
        // registered leaf FAILS below rather than silently exempting nothing,
        // so a rename cannot quietly widen the exemption. Category headers
        // need no entry here — they have no qmlFile and are filtered out
        // above.
        // about: the page of the app shell, in no module. Its keywords are
        // in searchcatalog.cpp.
        const QSet<QString> exempt{QStringLiteral("about")};

        // Every id the catalogue mentions in any of its three registration
        // forms. A page needs only one to be findable.
        QSet<QString> covered;
        for (const CatalogueEntry& entry : catalogueEntries()) {
            covered.insert(entry.page);
        }
        for (const QString& pageId : keywordPageIds()) {
            covered.insert(pageId);
        }
        QVERIFY2(covered.size() > 20,
                 qPrintable(QStringLiteral("catalog read yielded only %1 page ids").arg(covered.size())));

        QStringList silent;
        QStringList staleExemptions;
        QSet<QString> leaves;
        const QList<QStringList> virtualCalls = callArgLists(registration, QStringLiteral("regVirtual"));
        for (const QStringList& args : virtualCalls) {
            if (args.size() < 3) {
                continue;
            }
            const QString id = stringLiteralIn(args.at(0));
            const QString file = stringLiteralIn(args.at(2));
            if (id.isEmpty() || file.isEmpty()) {
                continue; // category header, not a rendered leaf
            }
            leaves.insert(id);
        }
        const QList<QStringList> pageCalls = callArgLists(registration, QStringLiteral("regPage"));
        for (const QStringList& args : pageCalls) {
            if (args.size() < 3) {
                continue;
            }
            const QString id = regPageId(args.at(0));
            if (!id.isEmpty()) {
                leaves.insert(id);
            }
        }
        QVERIFY2(leaves.size() > 30,
                 qPrintable(QStringLiteral("registration parse yielded only %1 leaf pages").arg(leaves.size())));

        for (const QString& id : std::as_const(leaves)) {
            if (!covered.contains(id) && !exempt.contains(id)) {
                silent << id;
            }
        }
        for (const QString& id : exempt) {
            if (!leaves.contains(id)) {
                staleExemptions << id;
            }
        }
        silent.sort();
        staleExemptions.sort();
        QVERIFY2(staleExemptions.isEmpty(),
                 qPrintable(QStringLiteral("exempt ids that are no longer registered leaves: %1")
                                .arg(staleExemptions.join(QLatin1String(", ")))));
        QVERIFY2(silent.isEmpty(),
                 qPrintable(QStringLiteral("navigable pages with no search catalog entry: %1")
                                .arg(silent.join(QLatin1String(", ")))));
    }

    /// The registry refuses a malformed registration with nothing but a log
    /// warning (PageRegistry::registerPage: duplicate id, unknown parent), and
    /// the page then just is not in the sidebar. validateCounterparts covers
    /// counterparts only at runtime, as another warning. No test builds the
    /// real catalogue, so pin its shape from the registration source:
    ///   * every parent is QString() or an id registered by an EARLIER call
    ///     (the registry has no forward references);
    ///   * no id is registered twice;
    ///   * every counterpart names a registered page that points back, and
    ///     the pair is one SimpleOnly and one AdvancedOnly page.
    void registrationTopologyIsConsistent()
    {
        const QString regSrc =
            stripLineComments(readAll(QStringLiteral(P_SOURCE_DIR "/settings/src/app/compositionroot_pages.cpp")));
        QVERIFY2(!regSrc.isEmpty(), "app/compositionroot_pages.cpp unreadable");

        enum class Tier {
            Always,
            SimpleOnly,
            AdvancedOnly,
            Unparsed
        };
        const auto tierOf = [](const QStringList& args) {
            if (args.size() <= 6) {
                return Tier::Always;
            }
            const QString v = args.at(6);
            if (v.contains(QLatin1String("SimpleOnly"))) {
                return Tier::SimpleOnly;
            }
            if (v.contains(QLatin1String("AdvancedOnly"))) {
                return Tier::AdvancedOnly;
            }
            return v.contains(QLatin1String("Always")) ? Tier::Always : Tier::Unparsed;
        };

        const QList<Registration> regs = registrationsInOrder(regSrc);
        QVERIFY2(regs.size() > 30,
                 qPrintable(QStringLiteral("registration parse yielded only %1 calls").arg(regs.size())));

        QStringList problems;
        QSet<QString> registered;
        QHash<QString, QString> counterpartOf;
        QHash<QString, Tier> tierById;
        for (const Registration& r : regs) {
            if (r.id.isEmpty() || r.args.size() < 4) {
                problems << QStringLiteral("unparsable registration: %1").arg(r.args.join(QLatin1String(", ")));
                continue;
            }
            if (registered.contains(r.id)) {
                problems << QStringLiteral("%1 is registered twice").arg(r.id);
            }
            const QString parentExpr = r.args.at(1);
            if (parentExpr != QLatin1String("QString()")) {
                const QString parent = stringLiteralIn(parentExpr);
                if (parent.isEmpty()) {
                    problems << QStringLiteral("%1: unparsable parent %2").arg(r.id, parentExpr);
                } else if (!registered.contains(parent)) {
                    problems << QStringLiteral("%1: parent %2 is not registered before it").arg(r.id, parent);
                }
            }
            registered.insert(r.id);

            const Tier tier = tierOf(r.args);
            if (tier == Tier::Unparsed) {
                problems << QStringLiteral("%1: unparsable visibility %2").arg(r.id, r.args.at(6));
            }
            tierById.insert(r.id, tier);
            if (r.args.size() > 7 && !r.args.at(7).endsWith(QLatin1String("QString()"))) {
                const QString counterpart = stringLiteralIn(r.args.at(7));
                if (counterpart.isEmpty()) {
                    problems << QStringLiteral("%1: unparsable counterpart %2").arg(r.id, r.args.at(7));
                } else {
                    counterpartOf.insert(r.id, counterpart);
                }
            }
        }
        // Vacuity guard: the counterpart checks below compare nothing if the
        // argument parse stops seeing the counterpart position.
        QVERIFY2(!counterpartOf.isEmpty(), "registration parse found no counterpart declarations");

        for (auto it = counterpartOf.cbegin(); it != counterpartOf.cend(); ++it) {
            const QString& id = it.key();
            const QString& other = it.value();
            if (!registered.contains(other)) {
                problems << QStringLiteral("%1: counterpart %2 is not registered").arg(id, other);
                continue;
            }
            if (counterpartOf.value(other) != id) {
                problems << QStringLiteral("%1: counterpart %2 points at %3, not back")
                                .arg(id, other,
                                     counterpartOf.value(other).isEmpty() ? QStringLiteral("nothing")
                                                                          : counterpartOf.value(other));
            }
            const Tier mine = tierById.value(id);
            const Tier theirs = tierById.value(other);
            const bool opposite = (mine == Tier::SimpleOnly && theirs == Tier::AdvancedOnly)
                || (mine == Tier::AdvancedOnly && theirs == Tier::SimpleOnly);
            if (!opposite) {
                problems << QStringLiteral("%1 and its counterpart %2 are not one SimpleOnly and one AdvancedOnly page")
                                .arg(id, other);
            }
        }

        QVERIFY2(problems.isEmpty(), qPrintable(problems.join(QLatin1String("; "))));
    }

    /// PageHost creates a passesContext page with `controller` and
    /// `settingsApp` already set, and any other page with neither, assigning
    /// them only after creation. A page whose root declares `required property
    /// <Type> controller` therefore fails to instantiate unless its
    /// registration passes context, and one that passes context to a root
    /// with no such property is created with initial properties its root does
    /// not declare. Each regPage
    /// call declares the flag; this pins it against the QML in both
    /// directions. regVirtual pages cannot pass context (the adapter is no
    /// controller a page could use), so a regVirtual page whose root requires
    /// `controller` fails here too.
    void passesContextMatchesRequiredControllerPages()
    {
        const QString regSrc =
            stripLineComments(readAll(QStringLiteral(P_SOURCE_DIR "/settings/src/app/compositionroot_pages.cpp")));
        QVERIFY2(!regSrc.isEmpty(), "app/compositionroot_pages.cpp unreadable");

        const QList<Registration> regs = registrationsInOrder(regSrc);
        QSet<QString> passing;
        QSet<QString> requiring;
        QSet<QString> declaringSettingsApp;
        QStringList problems;
        int qmlPages = 0;
        for (const Registration& r : regs) {
            if (r.id.isEmpty() || r.args.size() < 3) {
                problems << QStringLiteral("unparsable registration: %1").arg(r.args.join(QLatin1String(", ")));
                continue;
            }
            if (r.args.size() > 8) {
                // Only regPage takes a ninth argument. Anything but a literal
                // bool there (a variable, a reordered call) is unreadable to
                // this check and must fail rather than read as false.
                const QString flag = r.args.at(8);
                if (flag.endsWith(QLatin1String("true"))) {
                    passing.insert(r.id);
                } else if (!flag.endsWith(QLatin1String("false"))) {
                    problems << QStringLiteral("%1: unparsable passesContext %2").arg(r.id, flag);
                }
            }
            const QString file = stringLiteralIn(r.args.at(2));
            if (file.isEmpty()) {
                continue; // category header, no QML of its own
            }
            const QString qml = stripComments(readAll(m_qmlDir + QLatin1Char('/') + file));
            if (qml.isEmpty()) {
                problems << QStringLiteral("%1: QML %2 unreadable").arg(r.id, file);
                continue;
            }
            ++qmlPages;
            bool ok = false;
            // The root type, when it is a component of the app, declares the
            // properties for every page rooted in it.
            const QString base = rootTypeSource(qml, m_qmlDir);
            bool baseOk = false;
            if (rootRequiresController(qml, &ok) || (!base.isEmpty() && rootRequiresController(base, &baseOk))) {
                requiring.insert(r.id);
            }
            if (rootDeclaresSettingsApp(qml) || (!base.isEmpty() && rootDeclaresSettingsApp(base))) {
                declaringSettingsApp.insert(r.id);
            }
            if (!ok) {
                problems << QStringLiteral("%1: no root object parsed in %2").arg(r.id, file);
            }
        }
        QVERIFY2(qmlPages > 30,
                 qPrintable(QStringLiteral("registration parse yielded only %1 QML pages").arg(qmlPages)));
        // Vacuity guards, one per side: an argument parse that stops seeing
        // the flag, or a regex that stops seeing the declaration, would make
        // both sets empty and the comparison below agree on nothing.
        QVERIFY2(!passing.isEmpty(), "no regPage call parsed as passing context");
        QVERIFY2(!requiring.isEmpty(), "no registered page parsed as requiring controller");

        const QSet<QString> notPassedSet = requiring - passing;
        const QSet<QString> notRequiredSet = passing - requiring;
        QStringList notPassed(notPassedSet.cbegin(), notPassedSet.cend());
        QStringList notRequired(notRequiredSet.cbegin(), notRequiredSet.cend());
        notPassed.sort();
        notRequired.sort();
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join(QLatin1String("; "))));
        QVERIFY2(notPassed.isEmpty(),
                 qPrintable(QStringLiteral("pages whose QML root requires `controller` but whose registration does "
                                           "not pass context: %1")
                                .arg(notPassed.join(QLatin1String(", ")))));
        QVERIFY2(notRequired.isEmpty(),
                 qPrintable(QStringLiteral("pages registered with passesContext whose QML root declares no required "
                                           "`controller`: %1")
                                .arg(notRequired.join(QLatin1String(", ")))));
        // PageHost hands a passing page `settingsApp` as well, so its root must
        // declare it too. A regex that stops matching fails here rather than
        // passing vacuously, since `passing` is already known non-empty.
        const QSet<QString> noSettingsAppSet = passing - declaringSettingsApp;
        QStringList noSettingsApp(noSettingsAppSet.cbegin(), noSettingsAppSet.cend());
        noSettingsApp.sort();
        QVERIFY2(noSettingsApp.isEmpty(),
                 qPrintable(QStringLiteral("pages registered with passesContext whose QML root declares no "
                                           "`settingsApp` property: %1")
                                .arg(noSettingsApp.join(QLatin1String(", ")))));
    }

private:
    QString m_qmlDir;
};

QTEST_MAIN(TestSearchCatalogTiers)
#include "test_search_catalog_tiers.moc"
