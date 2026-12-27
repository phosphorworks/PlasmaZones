// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

/**
 * @file SettingsFetchScraper.h
 * @brief Scrapes every setting key the KWin effect fetches over D-Bus or
 *        placement IPC, from its sources on disk.
 *
 * The assertions live in test_settings_registry_contract.cpp.
 *
 * The contract this exists to enforce, and why it is worth this much machinery, is written
 * out in full above keysFetchedByEffect below. The short version: SettingsService resolves
 * keys through a HAND-MAINTAINED registry, so a fetch of an unregistered key compiles,
 * links, runs, and silently keeps its built-in default. This scrape is the only thing that
 * notices — and it has been broken, silently, EIGHT times, each time in a way that left it
 * green while a real key went unchecked. If you change it, make the unrecognized case LOUD.
 */

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QList>
#include <QRegularExpression>
#include <QSet>
#include <QString>
#include <QStringList>

#include <algorithm>
#include <memory>
#include <utility>

namespace PlasmaZones::TestHelpers {

/// Source with its COMMENTS REMOVED.
///
/// The scrape works on raw text, so a comment that merely mentions `loadSettingAsync(`
/// inflates the call-site tally and fails the test pointing at prose. That is the safe
/// direction, but a tripwire that cries wolf is a tripwire someone eventually loosens —
/// and loosening this one is how it came to be broken repeatedly. Strip the comments and
/// it counts only code. String literals are left alone: a key IS a string literal, so they
/// are the one thing the scrape must still be able to see.
inline QString withoutComments(const QString& src)
{
    QString out;
    out.reserve(src.size());
    bool inLine = false;
    bool inBlock = false;
    bool inString = false;
    for (qsizetype i = 0; i < src.size(); ++i) {
        const QChar c = src.at(i);
        const QChar next = (i + 1 < src.size()) ? src.at(i + 1) : QChar();
        if (inLine) {
            if (c == QLatin1Char('\n')) {
                inLine = false;
                out.append(c);
            }
            continue;
        }
        if (inBlock) {
            if (c == QLatin1Char('*') && next == QLatin1Char('/')) {
                inBlock = false;
                ++i;
            }
            continue;
        }
        // STRING LITERALS ARE NOT COMMENTS, and this has to know the difference. A literal
        // containing "//" — a URL, a path, a glob, a snippet of GLSL — would otherwise look
        // like the start of a comment, and everything after it on the line (a real fetch,
        // say) would be silently deleted from what the scrape sees. Silently. No effect
        // source contains such a literal today; relying on that is exactly the kind of
        // luck this file has already run out of, repeatedly.
        if (inString) {
            if (c == QLatin1Char('\\')) {
                out.append(c);
                if (i + 1 < src.size()) {
                    out.append(src.at(i + 1)); // an escaped quote does not end the literal
                    ++i;
                }
                continue;
            }
            if (c == QLatin1Char('"')) {
                inString = false;
            }
            out.append(c);
            continue;
        }
        // A CHAR literal. '"' would otherwise open a phantom string that runs to the next
        // quote anywhere in the file, swallowing everything in between — including a real
        // fetch — from what the scrape sees.
        if (c == QLatin1Char('\'')) {
            out.append(c);
            for (++i; i < src.size(); ++i) {
                const QChar q = src.at(i);
                out.append(q);
                if (q == QLatin1Char('\\') && i + 1 < src.size()) {
                    out.append(src.at(++i));
                    continue;
                }
                if (q == QLatin1Char('\'')) {
                    break;
                }
            }
            continue;
        }
        // A RAW string, R"delim(...)delim". Its body may contain quotes, backslashes and
        // "//" freely, none of which mean anything — treating it as an ordinary string ends
        // it at the first inner quote, and everything after that on the line reads as a
        // comment and is deleted. The effect embeds GLSL, which is exactly where a raw
        // string shows up.
        if (c == QLatin1Char('R') && next == QLatin1Char('"')) {
            const qsizetype open = src.indexOf(QLatin1Char('('), i + 2);
            if (open > 0) {
                const QString delim = src.mid(i + 2, open - (i + 2));
                const QString close = QLatin1Char(')') + delim + QLatin1Char('"');
                const qsizetype end = src.indexOf(close, open + 1);
                if (end > 0) {
                    out.append(src.mid(i, end + close.size() - i));
                    i = end + close.size() - 1;
                    continue;
                }
            }
        }
        if (c == QLatin1Char('"')) {
            inString = true;
            out.append(c);
            continue;
        }
        if (c == QLatin1Char('/') && next == QLatin1Char('/')) {
            inLine = true;
            continue;
        }
        if (c == QLatin1Char('/') && next == QLatin1Char('*')) {
            inBlock = true;
            ++i;
            continue;
        }
        out.append(c);
    }
    return out;
}

inline QString readSource(const QString& path, QString* whyFailed)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        *whyFailed = QStringLiteral("cannot open %1").arg(path);
        return {};
    }
    const QString stripped = withoutComments(QString::fromUtf8(f.readAll()));
    if (stripped.isEmpty()) {
        // Check what we RETURN, not what we read. Every caller treats {} as failure and
        // prints *whyFailed, and a file that is entirely comments (a license header and
        // nothing else) reads non-empty but strips to nothing — so guarding the raw text
        // left the caller bailing out with a blank explanation.
        *whyFailed = QStringLiteral("%1 has no code in it").arg(path);
    }
    return stripped;
}

/// ── Source-shape helpers ────────────────────────────────────────────────────
///
/// The scrape identifies PLUMBING (a call that forwards a key it was handed, rather than
/// naming one) by WHERE THE CALL IS: inside the brace-matched body of a function that is
/// itself a fetcher. It used to identify plumbing by what the argument was CALLED, which
/// is not a property of plumbing at all — it is a property of an identifier. The exempt
/// set came out to the single token `name`, so any real fetch that happened to spell its
/// key variable `name` was waved through, the tally balanced, and the key went unchecked.
/// That was the eighth time this file was broken in exactly that shape. Position is a fact
/// about the code; a name is a coincidence.

/// Index of the brace/paren matching the one at @p open, or -1. String and char literals
/// are skipped so a brace inside GLSL or a quote inside a literal cannot throw off the count.
///
/// It does NOT skip comments, and it does not need to: every caller passes source that came
/// through readSource, which runs withoutComments first. That is load-bearing rather than
/// incidental. Handed raw source, the char-literal skip below would open on an apostrophe in
/// an ordinary prose comment ("the daemon's overlay") and run to the next quote character
/// anywhere in the file, swallowing every brace between and landing the match in the wrong
/// place, which reads as a passing test. Feed this raw source and it will lie to you.
inline qsizetype matchDelimiter(const QString& s, qsizetype open, QChar closeCh)
{
    const QChar openCh = s.at(open);
    int depth = 0;
    for (qsizetype i = open; i < s.size(); ++i) {
        const QChar c = s.at(i);
        if (c == QLatin1Char('"') || c == QLatin1Char('\'')) {
            const QChar quote = c;
            for (++i; i < s.size(); ++i) {
                if (s.at(i) == QLatin1Char('\\')) {
                    ++i;
                    continue;
                }
                if (s.at(i) == quote) {
                    break;
                }
            }
            continue;
        }
        if (c == openCh) {
            ++depth;
        } else if (c == closeCh && --depth == 0) {
            return i;
        }
    }
    return -1;
}

/// Split an argument or parameter list on its TOP-LEVEL commas (a nested call, template
/// argument list, or braced initializer keeps its own commas).
///
/// Angle brackets are counted only where they can be a TEMPLATE argument list, meaning the
/// `<` sits directly against the identifier before it with no space, the way `QMap<K, V>`
/// is written and the way clang-format guarantees a comparison is not. Counting every `<`
/// and `>` drove the depth negative on any argument carrying a comparison or an arrow, and
/// from there every top-level comma after it failed to split: the argument list came back
/// as one blob, the key never matched, and the check passed having compared nothing.
inline QStringList splitTopLevel(const QString& args)
{
    const auto isIdentChar = [](QChar ch) {
        return ch.isLetterOrNumber() || ch == QLatin1Char('_');
    };
    QStringList out;
    int depth = 0;
    qsizetype start = 0;
    for (qsizetype i = 0; i < args.size(); ++i) {
        const QChar c = args.at(i);
        if (c == QLatin1Char('<') && i > 0 && isIdentChar(args.at(i - 1))) {
            ++depth;
        } else if (c == QLatin1Char('>') && depth > 0 && !(i > 0 && args.at(i - 1) == QLatin1Char('-'))) {
            --depth;
        } else if (c == QLatin1Char('(') || c == QLatin1Char('[') || c == QLatin1Char('{')) {
            ++depth;
        } else if (c == QLatin1Char(')') || c == QLatin1Char(']') || c == QLatin1Char('}')) {
            depth = std::max(0, depth - 1);
        } else if (c == QLatin1Char(',') && depth == 0) {
            out << args.mid(start, i - start).trimmed();
            start = i + 1;
        }
    }
    const QString last = args.mid(start).trimmed();
    if (!last.isEmpty()) {
        out << last;
    }
    return out;
}

/// A function or lambda found in the source, with its body located exactly.
struct SourceFn
{
    QString name;
    QStringList keyParams; ///< parameters whose type is a QString (however spelled)
    /// Parameters a key or a LIST of keys can arrive through: keyParams plus QStringList and
    /// QVariantList. What a bus call inside this function may forward without naming a key.
    QStringList carrierParams;
    qsizetype bodyStart = -1;
    qsizetype bodyEnd = -1;
};

/// Parameters of @p params whose TYPE is a QString in any spelling — `const QString&`,
/// `QString` by value, `const QString &` with the reference on the name, `QStringView`.
/// Pinning one spelling is how a wrapper escapes discovery entirely: undiscovered, its call
/// sites land in neither the numerator nor the denominator, and its keys simply vanish.
inline QStringList keyParamsOf(const QString& params)
{
    static const QRegularExpression paramRe(
        QLatin1String("(?:^|\\s)(?:const\\s+)?(QString|QStringView)\\s*&?\\s*([A-Za-z0-9_]+)\\s*$"));
    QStringList out;
    for (const QString& param : splitTopLevel(params)) {
        const auto m = paramRe.match(param);
        if (m.hasMatch()) {
            out << m.captured(2);
        }
    }
    return out;
}

/// Parameters of @p params that can carry a setting key or a list of them: every spelling
/// keyParamsOf accepts, plus QStringList, QVariantList and QJsonArray. Kept apart from
/// keyParamsOf because wrapper discovery must stay on single keys, while a bus call that
/// forwards a whole key list is forwarding just as much as one that forwards a QString.
inline QStringList carrierParamsOf(const QString& params)
{
    static const QRegularExpression paramRe(
        QLatin1String("(?:^|\\s)(?:const\\s+)?(QString|QStringView|QStringList|QVariantList|QJsonArray)\\s*&?\\s*([A-"
                      "Za-z0-9_]+)\\s*$"));
    QStringList out;
    for (const QString& param : splitTopLevel(params)) {
        const auto m = paramRe.match(param);
        if (m.hasMatch()) {
            out << m.captured(2);
        }
    }
    return out;
}

/// Every function and named lambda in @p src, with brace-matched bodies.
inline QList<SourceFn> functionsIn(const QString& src)
{
    QList<SourceFn> fns;
    // A named lambda: `const auto f = [this](const QString& name, …) { … }`.
    static const QRegularExpression lambdaRe(QLatin1String("auto\\s+([A-Za-z0-9_]+)\\s*=\\s*\\[[^\\]]*\\]\\s*\\("));
    // A function definition, qualified or not. Deliberately loose: it over-matches call
    // sites too, which is harmless — a call has no body, so it is dropped below.
    static const QRegularExpression fnRe(QLatin1String("(?<![A-Za-z0-9_])(?:[A-Za-z0-9_]+::)?([A-Za-z0-9_]+)\\s*\\("));
    static const QSet<QString> keywords{QStringLiteral("if"),     QStringLiteral("for"),   QStringLiteral("while"),
                                        QStringLiteral("switch"), QStringLiteral("catch"), QStringLiteral("return")};

    for (const QRegularExpression* re : {&lambdaRe, &fnRe}) {
        auto it = re->globalMatch(src);
        while (it.hasNext()) {
            const auto m = it.next();
            const QString name = m.captured(1);
            if (keywords.contains(name)) {
                continue;
            }
            const qsizetype paren = m.capturedEnd(0) - 1; // the '(' the regex ended on
            const qsizetype close = matchDelimiter(src, paren, QLatin1Char(')'));
            if (close < 0) {
                continue;
            }
            // A BODY follows, not a `;`. What sits between is `const`, `override`, `-> T`,
            // `noexcept` — never a '(' (that would be a constructor's init list, which is
            // not a fetcher).
            qsizetype i = close + 1;
            bool body = false;
            for (; i < src.size(); ++i) {
                const QChar c = src.at(i);
                if (c == QLatin1Char('{')) {
                    body = true;
                    break;
                }
                if (c == QLatin1Char(';') || c == QLatin1Char('(') || c == QLatin1Char(')')) {
                    break;
                }
            }
            if (!body) {
                continue;
            }
            const qsizetype bodyEnd = matchDelimiter(src, i, QLatin1Char('}'));
            if (bodyEnd < 0) {
                continue;
            }
            const QString params = src.mid(paren + 1, close - paren - 1);
            fns << SourceFn{name, keyParamsOf(params), carrierParamsOf(params), i, bodyEnd};
        }
    }
    return fns;
}

/// The key a call NAMES, read from its argument list: a literal, or a SettingProperty
/// constant resolved through @p constants. Scans the WHOLE list rather than the first
/// argument, so a wrapper that takes its key second is still read. Empty when the call
/// names no key at all.
///
/// @p unresolved is set when the call names a SettingProperty the constants scrape could
/// not resolve — that is LOUD, never silent: the call has the right SHAPE, so the tally
/// balances perfectly while the key it fetches is never compared against the registry.
inline QStringList keysNamedBy(const QString& args, const QHash<QString, QString>& constants, QString* unresolved)
{
    static const QRegularExpression keyRe(
        QLatin1String("QStringLiteral\\(\"([A-Za-z0-9_]+)\"\\)"
                      "|PhosphorProtocol::Service::SettingProperty::([A-Za-z0-9_]+)"));
    // EVERY key the call names, not just the first. A ternary choosing between two keys —
    // loadSettingAsync(hdr ? QStringLiteral("colorHdr") : QStringLiteral("color"), cb) —
    // contributed only the first, so the second was never compared against the registry. A
    // call that names N keys can really fetch any of them, so all N get checked.
    QStringList out;
    auto it = keyRe.globalMatch(args);
    while (it.hasNext()) {
        const auto m = it.next();
        if (!m.captured(1).isEmpty()) {
            out << m.captured(1);
            continue;
        }
        const QString resolved = constants.value(m.captured(2));
        if (resolved.isEmpty()) {
            *unresolved = m.captured(2);
            return out;
        }
        out << resolved;
    }
    return out;
}

/// The D-Bus methods that READ a setting. Wherever one of these is named, a setting is being
/// fetched — whatever the function doing it is called. keysFetchedByEffect() seeds from this,
/// because "who issues the read call" is a property of the fetch and "what is the function
/// called" is not.
inline QLatin1String dbusReadPattern()
{
    return QLatin1String("QStringLiteral\\(\"(getSetting|getSettings)\"\\)");
}

/// Is @p offset inside the body of a function that is BOTH a known fetcher AND actually
/// takes a key parameter?
///
/// The key-parameter requirement is not decoration. Matching on the name alone lets an
/// unrelated OVERLOAD launder a real fetch: once a wrapper `load(const QString&)` joins the
/// set, every fetch inside any function named `load` in that file — including a `load()`
/// that takes no key at all — is exempted as plumbing. Plumbing is a call that forwards a
/// key it was HANDED, so a function with no key to hand cannot be doing it.
inline bool insideBodyOf(const QList<SourceFn>& fns, const QSet<QString>& names, qsizetype offset)
{
    for (const SourceFn& fn : fns) {
        if (names.contains(fn.name) && !fn.keyParams.isEmpty() && offset > fn.bodyStart && offset < fn.bodyEnd) {
            return true;
        }
    }
    return false;
}

/// Does a bus call at @p offset, whose argument list is @p callArgs, FORWARD a key it was
/// handed? True when one of the call's identifiers is a key-carrying parameter (carrierParams)
/// of a function whose body encloses the call, such as a batch helper forwarding its key list.
///
/// This is what lets a bus call that names no key go unreported, and it has to be checked
/// rather than assumed. Being inside SOME function is not enough: a `refresh()` that takes no
/// key and fetches `{QString(Key::X)}` through an alias is inside a function too, and its own
/// call sites name nothing (they pass no arguments at all), so the key would reach neither the
/// scrape nor the unaccounted list. String literals are dropped first, so a method name such
/// as "getSetting" cannot pass for a parameter of the same name.
inline bool forwardsEnclosingParam(const QList<SourceFn>& fns, qsizetype offset, const QString& callArgs)
{
    static const QRegularExpression stringRe(QLatin1String("\"(?:[^\"\\\\]|\\\\.)*\""));
    static const QRegularExpression identRe(QLatin1String("[A-Za-z_][A-Za-z0-9_]*"));
    QString code = callArgs;
    code.replace(stringRe, QStringLiteral("\"\""));
    QSet<QString> idents;
    auto it = identRe.globalMatch(code);
    while (it.hasNext()) {
        idents.insert(it.next().captured(0));
    }
    for (const SourceFn& fn : fns) {
        if (offset <= fn.bodyStart || offset >= fn.bodyEnd) {
            continue;
        }
        for (const QString& param : fn.carrierParams) {
            if (idents.contains(param)) {
                return true;
            }
        }
    }
    return false;
}

/// SettingProperty::Name -> "actualKey", scraped from ServiceConstants.h so
/// keysFetchedByEffect() resolves every named constant consistently. Empty, with
/// @p whyFailed set, when the scrape cannot account for every constant in the block.
inline QHash<QString, QString> settingPropertyConstants(QString* whyFailed)
{
    const QString constantsSrc =
        readSource(QStringLiteral(PLASMAZONES_PROTOCOL_INC_DIR "/PhosphorProtocol/ServiceConstants.h"), whyFailed);
    if (constantsSrc.isEmpty()) {
        return {};
    }

    // SettingProperty::Name -> "actualKey", from ServiceConstants.h — scoped to THAT
    // namespace block. The map is keyed on the bare identifier, and the header already has
    // identifiers that repeat across namespaces (ServiceName, ObjectPath, Interface). A
    // header-wide scrape would let a future SettingProperty member that shares a name with
    // any of them bind a fetch to the WRONG key, silently.
    const qsizetype nsStart = constantsSrc.indexOf(QLatin1String("namespace SettingProperty {"));
    if (nsStart < 0) {
        *whyFailed = QStringLiteral("ServiceConstants.h has no SettingProperty namespace — did it move?");
        return {};
    }
    // Brace-MATCHED, not "the first `\n}`": the moment anyone nests anything in the
    // namespace, the naive scan stops at the inner brace and silently truncates the slice.
    const qsizetype nsOpen = constantsSrc.indexOf(QLatin1Char('{'), nsStart);
    const qsizetype nsEnd = nsOpen >= 0 ? matchDelimiter(constantsSrc, nsOpen, QLatin1Char('}')) : -1;
    if (nsEnd < 0) {
        *whyFailed = QStringLiteral("SettingProperty namespace is not closed as expected");
        return {};
    }
    const QString settingPropertySrc = constantsSrc.mid(nsStart, nsEnd - nsStart);

    QHash<QString, QString> constants;
    static const QRegularExpression constRe(
        QLatin1String("inline constexpr QLatin1String ([A-Za-z0-9_]+)\\(\"([A-Za-z0-9_]+)\"\\)"));
    auto cit = constRe.globalMatch(settingPropertySrc);
    while (cit.hasNext()) {
        const auto m = cit.next();
        constants.insert(m.captured(1), m.captured(2));
    }
    // Prove the scrape SAW every constant in the block. Miss one — because clang-format
    // wrapped a long declaration, or someone wrote `constexpr auto` — and every fetch
    // through it silently stops being checked.
    const qsizetype declared = settingPropertySrc.count(QLatin1String("constexpr"));
    if (declared != constants.size()) {
        *whyFailed = QStringLiteral(
                         "scraped %1 of %2 SettingProperty constants — one is declared in a shape the "
                         "scrape does not recognize, and every fetch through it would go unchecked")
                         .arg(constants.size())
                         .arg(declared);
        return {};
    }
    return constants;
}

/// Every setting key the effect fetches, scraped from its own sources rather than
/// duplicated here — a hand-copied list is exactly the thing that drifts.
///
/// WHAT counts as a fetch is discovered, not listed: the set is seeded with
/// loadSettingAsync and grows to include any function that hands one of its OWN key
/// parameters to a member of the set (the audio wrappers do exactly that). A wrapper added
/// tomorrow is covered without touching this file, which matters because the alternative —
/// a list of names here — is one more thing to forget, and forgetting it is what once took
/// the numerator and the denominator out of agreement.
///
/// Every fetch must NAME its key somewhere in its argument list, in one of two shapes:
///
///   loadSettingAsync(QStringLiteral("key"), …)
///       a literal
///   loadSettingAsync(QString(PhosphorProtocol::Service::SettingProperty::X), …)
///       a named constant, resolved from ServiceConstants.h. Only the fully qualified
///       spelling resolves: a namespace alias or a `using` leaves the call naming no key.
///
/// and so must every call to a discovered wrapper. A fetch whose key the scrape cannot read
/// off the call site is UNACCOUNTED, and unaccounted is LOUD — including a key bound to a
/// local variable first, which is the shape that defeated the previous version of this file.
///
/// The one thing that is exempt is PLUMBING: a call that forwards a key it was itself
/// handed. That is recognized by POSITION (the call lies inside the brace-matched body of a
/// fetcher) and not by the NAME of the argument, which is not a property of plumbing at all.
///
/// @p unaccounted receives every call site that is neither. The caller asserts it is empty:
/// a fetch written in a shape this function does not know would otherwise simply not be
/// seen, and the test would pass green on precisely the bug it exists to catch. It has done
/// exactly that eight times.
inline QStringList keysFetchedByEffect(QString* whyFailed, QStringList* unaccounted)
{
    const QHash<QString, QString> constants = settingPropertyConstants(whyFailed);
    if (constants.isEmpty()) {
        return {};
    }

    // EVERY effect source, RECURSIVELY. A hand-written file list is a list to forget, and
    // so is a hand-written directory list. The extension filter is a DENY-list, not an
    // allow-list, for the same reason: a fetch that moves into a .ipp or .tpp template-impl
    // file would never be opened, and an unopened file has no tally and no failure — it
    // just quietly stops being checked.
    static const QSet<QString> notSource{QStringLiteral("md"),    QStringLiteral("txt"), QStringLiteral("json"),
                                         QStringLiteral("glsl"),  QStringLiteral("qml"), QStringLiteral("in"),
                                         QStringLiteral("cmake"), QStringLiteral("yml"), QStringLiteral("yaml"),
                                         QStringLiteral("png"),   QStringLiteral("svg"), QStringLiteral("ts")};
    QStringList files;
    QDirIterator it(QStringLiteral(PLASMAZONES_EFFECT_SRC_DIR), QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString path = it.next();
        if (!notSource.contains(QFileInfo(path).suffix().toLower())) {
            files << path;
        }
    }
    if (files.isEmpty()) {
        *whyFailed = QStringLiteral("found no effect sources under %1").arg(QLatin1String(PLASMAZONES_EFFECT_SRC_DIR));
        return {};
    }

    // Read every source ONCE, then discover the fetchers across the WHOLE corpus before
    // scanning: a wrapper may be defined in one file and called from another.
    QHash<QString, QString> sources;
    QHash<QString, QList<SourceFn>> functions;
    for (const QString& path : files) {
        const QString src = readSource(path, whyFailed);
        if (src.isEmpty()) {
            return {};
        }
        sources.insert(path, src);
        functions.insert(path, functionsIn(src));
    }

    // Seed with the primitive. A function JOINS the set by handing one of its own key
    // parameters to a member of the set — which is what a wrapper IS. Iterated to a fixed
    // point so a wrapper of a wrapper is caught too.
    // Seeded with the PRIMITIVE'S NAME — and a name is the wrong thing to key on, so it is
    // not the only seed. Asking "who issues the getSetting D-Bus call?" checks a property of
    // the fetch, whereas asking "who is called loadSettingAsync?" relies on a coincidence of
    // naming — so a SECOND primitive (defined in a linked library, or a hand-rolled
    // ClientHelpers::asyncCall) was invisible to it: never scraped, never counted, never
    // reported. One such primitive really was sitting exported and uncalled in a library the
    // effect links.
    //
    // So ask BOTH questions. Any function whose body names getSetting / getSettings is a
    // fetcher too, whatever it is called, and a bus call inside no function at all is LOUD.
    static const QRegularExpression effectDbusReadRe(dbusReadPattern());
    QStringList keys; ///< accumulates from the bus-call seed below as well as the call scan
    QSet<QString> fetchers{QStringLiteral("loadSettingAsync")};
    for (const QString& path : files) {
        const QString& src = sources[path];
        auto dit = effectDbusReadRe.globalMatch(src);
        while (dit.hasNext()) {
            const auto dm = dit.next();
            bool enclosed = false;
            for (const SourceFn& fn : functions[path]) {
                if (dm.capturedStart(0) > fn.bodyStart && dm.capturedStart(0) < fn.bodyEnd) {
                    fetchers.insert(fn.name);
                    enclosed = true;
                }
            }
            if (!enclosed) {
                *unaccounted << QStringLiteral(
                                    "%1: a getSetting D-Bus call sits outside any function the scrape can "
                                    "see, so the key it fetches is never checked")
                                    .arg(QFileInfo(path).fileName());
            }
            // The key may be named AT the bus call rather than at a wrapper's call site —
            // that is what a hand-rolled ClientHelpers::syncCall(…, "getSetting", {"k"})
            // looks like. Read it here, where it is, instead of waiting for a call site that
            // will never come. A bus call that names no readable key is loud unless it
            // FORWARDS a key parameter of its enclosing function, which is the one case
            // whose keys are named at that function's call sites instead.
            const qsizetype callOpen = src.lastIndexOf(QLatin1Char('('), dm.capturedStart(0));
            const qsizetype callClose = callOpen >= 0 ? matchDelimiter(src, callOpen, QLatin1Char(')')) : -1;
            if (callClose > dm.capturedEnd(0)) {
                const QString callArgs = src.mid(callOpen + 1, callClose - callOpen - 1);
                QString busUnresolved;
                const QStringList busKeys = keysNamedBy(callArgs, constants, &busUnresolved);
                if (!busUnresolved.isEmpty()) {
                    *unaccounted << QStringLiteral(
                                        "%1: a getSetting D-Bus call names SettingProperty::%2, which the "
                                        "ServiceConstants.h scrape cannot resolve")
                                        .arg(QFileInfo(path).fileName(), busUnresolved);
                }
                bool named = false;
                for (const QString& busKey : busKeys) {
                    if (busKey == dm.captured(1)) {
                        continue; // the method name itself, not a setting key
                    }
                    keys << busKey;
                    named = true;
                }
                // A call outside every function was already reported above.
                if (enclosed && !named && busUnresolved.isEmpty()
                    && !forwardsEnclosingParam(functions[path], dm.capturedStart(0), callArgs)) {
                    *unaccounted << QStringLiteral(
                                        "%1: a getSetting D-Bus call names no key the scrape can read and "
                                        "forwards no key parameter of its function, so the key it fetches is "
                                        "never checked")
                                        .arg(QFileInfo(path).fileName());
                }
            } else if (enclosed) {
                *unaccounted << QStringLiteral(
                                    "%1: a getSetting D-Bus call's argument list could not be located, so "
                                    "the key it fetches is never checked")
                                    .arg(QFileInfo(path).fileName());
            }
        }
    }
    bool grew = true;
    while (grew) {
        grew = false;
        for (const QString& path : files) {
            const QString& src = sources[path];
            for (const SourceFn& fn : functions[path]) {
                if (fn.keyParams.isEmpty() || fetchers.contains(fn.name)) {
                    continue;
                }
                const QString body = src.mid(fn.bodyStart, fn.bodyEnd - fn.bodyStart);
                for (const QString& known : std::as_const(fetchers)) {
                    const QRegularExpression forwardRe(QStringLiteral("(?<![A-Za-z0-9_])%1\\s*\\(([^)]*)").arg(known));
                    auto fit = forwardRe.globalMatch(body);
                    bool forwards = false;
                    while (fit.hasNext() && !forwards) {
                        const QStringList args = splitTopLevel(fit.next().captured(1));
                        for (const QString& arg : args) {
                            if (fn.keyParams.contains(arg.trimmed())) {
                                forwards = true;
                                break;
                            }
                        }
                    }
                    if (forwards) {
                        fetchers.insert(fn.name);
                        grew = true;
                        break;
                    }
                }
            }
        }
    }
    if (fetchers.size() < 2) {
        // Only the seed. The effect HAS wrappers today, so this means their shape moved and
        // the scan is now blind to them — which is the silent hole this whole mechanism
        // exists to prevent.
        *whyFailed = QStringLiteral(
            "discovered no setting-fetch wrappers beyond loadSettingAsync — the wrapper "
            "shape has changed and their keys are no longer being checked");
        return {};
    }

    // Longest name first so `loadSettingAsync` cannot match as a prefix of a longer one.
    QStringList fetcherNames(fetchers.cbegin(), fetchers.cend());
    std::sort(fetcherNames.begin(), fetcherNames.end(), [](const QString& a, const QString& b) {
        return a.size() != b.size() ? a.size() > b.size() : a < b;
    });
    const QRegularExpression callRe(
        QStringLiteral("(?<![A-Za-z0-9_])(?:%1)\\s*\\(").arg(fetcherNames.join(QLatin1Char('|'))));
    // A SIGNATURE, not a call: a declaration or definition of a fetcher, whose argument list
    // is a PARAMETER list. Recognized by keyParamsOf, which anchors each top-level argument
    // and so only fires on an argument that IS `QString ident` — never on a call whose lambda
    // body merely mentions the type.
    //
    // This used to search the whole argument text for the token `QString`, on the reasoning
    // that "a call's arguments never contain it". They do. Any callback that opens with
    // `const QString s = v.toString();` put the token inside the argument list, so the call
    // was misread as a declaration and skipped — no key scraped, and NOTHING reported. Seven
    // real fetches were being silently dropped by exactly that, and the test was green
    // because all seven keys happened to be registered. Delete one registration and it would
    // have stayed green while the setting died.

    for (const QString& path : files) {
        const QString& src = sources[path];
        auto cit2 = callRe.globalMatch(src);
        while (cit2.hasNext()) {
            const auto m = cit2.next();
            const qsizetype paren = m.capturedEnd(0) - 1;
            const qsizetype close = matchDelimiter(src, paren, QLatin1Char(')'));
            if (close < 0) {
                *unaccounted
                    << QStringLiteral("%1: a fetch call's argument list is not closed").arg(QFileInfo(path).fileName());
                continue;
            }
            const QString args = src.mid(paren + 1, close - paren - 1);
            if (args.trimmed().isEmpty() || !keyParamsOf(args).isEmpty()) {
                continue; // the fetcher's own declaration or definition — it names no key
            }
            QString unresolved;
            const QStringList named = keysNamedBy(args, constants, &unresolved);
            if (!unresolved.isEmpty()) {
                *unaccounted << QStringLiteral(
                                    "%1: cannot resolve SettingProperty::%2 — is it declared in "
                                    "ServiceConstants.h in the shape the scrape expects?")
                                    .arg(QFileInfo(path).fileName(), unresolved);
                continue;
            }
            if (!named.isEmpty()) {
                keys << named;
                continue;
            }
            // Names no key. The ONLY acceptable reason is that it is forwarding a key it was
            // handed, which is true exactly when it sits inside a fetcher's own body.
            if (insideBodyOf(functions[path], fetchers, m.capturedStart(0))) {
                continue;
            }
            *unaccounted << QStringLiteral(
                                "%1: a fetch at offset %2 names no key the scrape can read, and is not "
                                "inside a fetcher's body — bind the key at the call site, or its value is "
                                "never checked against the registry")
                                .arg(QFileInfo(path).fileName())
                                .arg(m.capturedStart(0));
        }
    }

    if (keys.isEmpty()) {
        *whyFailed = QStringLiteral("scraped 0 keys — has the call shape changed?");
    }
    return keys;
}

} // namespace PlasmaZones::TestHelpers
