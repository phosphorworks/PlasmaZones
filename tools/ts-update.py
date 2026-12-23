#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
"""Keep the committed .ts catalogs free of location churn.

lupdate writes each <location> as a path relative to the catalog. Part of the
sources live outside this tree: the pinned phosphor-libs and
phosphor-engine-libs (under .cache/cpm, or a sibling checkout with
-DCPM_<library>_SOURCE) and the build directory (the generated module strings).
Where those trees are depends on the machine, so a plain lupdate run on the
committed catalogs rewrote the locations of thousands of messages and buried the
real change.

update-ts therefore runs lupdate on work copies in the build directory, and
this tool brings back only the real message changes:

    ts-update.py prepare --work-dir W CATALOG...
        Copy each committed CATALOG into W.

    ts-update.py merge --work-dir W --source-dir S --build-dir B
                       [--root NAME=DIR]... CATALOG...
        For each CATALOG, compare the committed file with the work copy that
        lupdate wrote, and change the committed file only where a message
        changed:
          - a message that lupdate added is appended to the end of its context
            (the context is appended to the file when it is new);
          - a message that lupdate dropped (-no-obsolete) is removed, and an
            empty context with it;
          - the <extracomment> of a message that stays takes the new value;
          - an added message whose source and comment match a removed message
            of the same language takes that message's finished translation.
            This keeps the translation of a string whose context or catalog
            changed, where lupdate would only copy it as unfinished.
        A message that stays keeps its committed text, translation and
        locations. The locations of an added message are written in a fixed
        form: a file under a --root DIR as "NAME/<path in DIR>", a file under
        the build directory B as if B were S/build, and any other file relative
        to the catalog, as lupdate writes it.

Review the catalog diff after each update-ts run. A wave of removed messages
that you did not expect means that lupdate missed a source (the scrape-gap
alarm of cmake/PhosphorTranslations.cmake).
"""
import argparse
import os
import re
import shutil
import sys

MSG_RE = re.compile(r"( *<message[^>]*>\n.*?</message>\n)", re.S)
CTX_RE = re.compile(r"(<context>\n\s*<name>(.*?)</name>\n)(.*?)(</context>\n)", re.S)
LOC_RE = re.compile(r'(<location filename=")([^"]*)(")')
EXTRA_RE = re.compile(r" *<extracomment>.*?</extracomment>\n", re.S)
TRANS_RE = re.compile(r" *<translation[^>]*>.*?</translation>\n|<translation[^>]*/>\n", re.S)
# Not the "sourcelanguage" attribute, which the engine catalogs have too.
LANG_RE = re.compile(r'<TS [^>]*\blanguage="([^"]*)"')


def field(msg, tag):
    m = re.search(r"<%s>(.*?)</%s>" % (tag, tag), msg, re.S)
    return m.group(1) if m else None


def key(msg):
    return (field(msg, "source"), field(msg, "comment"))


def parse(text):
    contexts = {}
    for c in CTX_RE.finditer(text):
        messages = {}
        for m in MSG_RE.findall(c.group(3)):
            messages.setdefault(key(m), m)
        contexts[c.group(2)] = messages
    return contexts


class LocationMapper:
    def __init__(self, work_dir, catalog_dir, source_dir, build_dir, roots):
        self.work_dir = os.path.realpath(work_dir)
        self.catalog_dir = os.path.realpath(catalog_dir)
        self.source_dir = os.path.realpath(source_dir)
        self.build_dir = os.path.realpath(build_dir)
        # The longest root first, so a root inside another one wins.
        self.roots = sorted(((n, os.path.realpath(d)) for n, d in roots), key=lambda r: -len(r[1]))

    @staticmethod
    def under(path, root):
        return path == root or path.startswith(root + os.sep)

    def __call__(self, filename):
        path = os.path.realpath(os.path.join(self.work_dir, filename))
        for name, root in self.roots:
            if self.under(path, root):
                return name + "/" + os.path.relpath(path, root).replace(os.sep, "/")
        if self.under(path, self.build_dir):
            path = os.path.join(self.source_dir, "build", os.path.relpath(path, self.build_dir))
        return os.path.relpath(path, self.catalog_dir).replace(os.sep, "/")


def fix_locations(msg, mapper):
    return LOC_RE.sub(lambda m: m.group(1) + mapper(m.group(2)) + m.group(3), msg)


def set_extracomment(msg, new_msg):
    new_extra = EXTRA_RE.search(new_msg)
    old_extra = EXTRA_RE.search(msg)
    if old_extra and new_extra:
        return msg.replace(old_extra.group(0), new_extra.group(0))
    if old_extra:
        return msg.replace(old_extra.group(0), "")
    if new_extra:
        # lupdate writes <extracomment> right after <source> and <comment>.
        anchor = re.search(r"(</comment>\n|</source>\n)(?!.*(</comment>\n|</source>\n))", msg, re.S)
        return msg[: anchor.end()] + new_extra.group(0) + msg[anchor.end() :]
    return msg


def finished_translation(msg):
    """The <translation> element of @p msg when it is finished, else None."""
    t = TRANS_RE.search(msg)
    if not t or 'type="' in t.group(0).split(">", 1)[0]:
        return None
    if re.search(r"<translation[^>]*>\s*</translation>|<translation[^>]*/>", t.group(0)):
        return None
    return t.group(0)


def removed_translations(committed, work):
    """(source, comment) -> finished <translation> of each message that the
    merge removes from @p committed."""
    new_ctx = parse(work)
    pool = {}
    for name, messages in parse(committed).items():
        for k, m in messages.items():
            if k in new_ctx.get(name, {}):
                continue
            t = finished_translation(m)
            if t is not None:
                pool.setdefault(k, t)
    return pool


def carry_translation(msg, pool, counts):
    t = pool.get(key(msg))
    current = TRANS_RE.search(msg)
    if t is None or current is None or finished_translation(msg) is not None:
        return msg
    counts["carried"] += 1
    return msg.replace(current.group(0), t)


def merge(committed, work, mapper, pool=None):
    pool = pool or {}
    new_ctx = parse(work)
    old_ctx = parse(committed)
    counts = {"added": 0, "removed": 0, "comments": 0, "carried": 0}

    def fix_context(c):
        name = c.group(2)
        news = new_ctx.get(name, {})
        olds = old_ctx[name]

        def fix_msg(m):
            msg = m.group(1)
            new_msg = news.get(key(msg))
            if new_msg is None:
                counts["removed"] += 1
                return ""
            if field(msg, "extracomment") != field(new_msg, "extracomment"):
                counts["comments"] += 1
                return set_extracomment(msg, new_msg)
            return msg

        body = MSG_RE.sub(fix_msg, c.group(3))
        for k, m in news.items():
            if k not in olds:
                body += carry_translation(fix_locations(m, mapper), pool, counts)
                counts["added"] += 1
        if not MSG_RE.search(body):
            return ""
        return c.group(1) + body + c.group(4)

    result = CTX_RE.sub(fix_context, committed)
    for name, messages in new_ctx.items():
        if name in old_ctx:
            continue
        block = "<context>\n    <name>%s</name>\n%s</context>\n" % (
            name,
            "".join(carry_translation(fix_locations(m, mapper), pool, counts) for m in messages.values()),
        )
        result = result.replace("</TS>", block + "</TS>", 1)
        counts["added"] += len(messages)
    return result, counts


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    sub = parser.add_subparsers(dest="command", required=True)
    prepare = sub.add_parser("prepare")
    prepare.add_argument("--work-dir", required=True)
    prepare.add_argument("catalogs", nargs="+")
    merge_cmd = sub.add_parser("merge")
    merge_cmd.add_argument("--work-dir", required=True)
    merge_cmd.add_argument("--source-dir", required=True)
    merge_cmd.add_argument("--build-dir", required=True)
    merge_cmd.add_argument("--root", action="append", default=[], metavar="NAME=DIR")
    merge_cmd.add_argument("catalogs", nargs="+")
    args = parser.parse_args()

    os.makedirs(args.work_dir, exist_ok=True)
    if args.command == "prepare":
        for catalog in args.catalogs:
            shutil.copyfile(catalog, os.path.join(args.work_dir, os.path.basename(catalog)))
        return 0

    roots = []
    for item in args.root:
        name, sep, directory = item.partition("=")
        if not sep or not name or not directory:
            parser.error("--root takes NAME=DIR, not %r" % item)
        roots.append((name, directory))
    texts = {}
    pools = {}
    for catalog in args.catalogs:
        work = os.path.join(args.work_dir, os.path.basename(catalog))
        with open(catalog, encoding="utf-8") as f:
            committed = f.read()
        with open(work, encoding="utf-8") as f:
            updated = f.read()
        texts[catalog] = (committed, updated)
        lang = LANG_RE.search(committed)
        pool = pools.setdefault(lang.group(1) if lang else "", {})
        for k, t in removed_translations(committed, updated).items():
            pool.setdefault(k, t)
    for catalog in args.catalogs:
        committed, updated = texts[catalog]
        mapper = LocationMapper(args.work_dir, os.path.dirname(catalog), args.source_dir, args.build_dir, roots)
        lang = LANG_RE.search(committed)
        merged, counts = merge(committed, updated, mapper, pools.get(lang.group(1) if lang else "", {}))
        if merged != committed:
            with open(catalog, "w", encoding="utf-8") as f:
                f.write(merged)
        print(
            "%s: %d added (%d with a carried translation), %d removed, %d comments changed"
            % (os.path.basename(catalog), counts["added"], counts["carried"], counts["removed"], counts["comments"])
        )
    return 0


if __name__ == "__main__":
    sys.exit(main())
