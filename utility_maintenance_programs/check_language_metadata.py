#!/usr/bin/env python3
"""Check resources/language/basic256.json against the interpreter.

The metadata file is maintained by hand, so it can fall out of step with the
lexer, the grammar and the modules. This script reads all of them again,
with the same parsers build_language_metadata.py used, and fails when they
disagree, so a keyword is only finished when the lexer, the grammar and the
metadata all describe it the same way.

  python utility_maintenance_programs/check_language_metadata.py [--docs PATH]

Errors (exit status 1):
  - a lexer keyword with no entry, or an entry whose token the lexer lacks
  - spellings that differ from what the lexer accepts, or a match regex that
    does not match every spelling
  - a grammar form (statement/expression, brackets, argument count) with no
    metadata form, or a metadata form the grammar does not have
  - a statement usable without arguments that has no {stmt}":" lexer rule
    (without it "cls:" at the start of a line becomes a label)
  - duplicate names or spellings, unknown kinds/categories/constant groups,
    parameter hints or block keywords that name nothing
  - module functions and subroutines that differ from Modules/*.kbs
  - translation entries for keywords that do not exist
  - with --docs: doc and see-also pages that do not exist, and visible
    keywords with no doc page

Warnings (reported, never fail): forms whose parameters still have
placeholder names because the docs do not describe them yet.
"""

import argparse
import json
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import build_language_metadata as gen  # noqa: E402

REPO = gen.REPO
META_DIR = os.path.join(REPO, "resources", "language")
META = os.path.join(META_DIR, "basic256.json")

KINDS = {"statement", "function", "constant", "operator", "keyword"}
MODULE_KINDS = {"function", "subroutine"}
CONTEXTS = {"statement", "expression", "call"}
PARENS = {"required", "optional", "none"}
EXTRA_HINTS = {"label", "subroutine", "function", "variable"}

errors = []
warnings = []
ANNOTATE = bool(os.environ.get("GITHUB_ACTIONS"))


def error(msg):
    errors.append(msg)


def warn(msg):
    warnings.append(msg)


def form_key(context, parens, nslots):
    return "%s %s %d" % (context, parens, nslots)


def check_keywords(meta):
    lex = gen.parse_lexer()
    rules = gen.parse_grammar()
    uses = gen.analyse_grammar(rules)
    top_statements = {s for syms, _ in rules.get("statement", []) for s in syms}

    entries = meta.get("keywords", [])
    by_token = {}
    names, spellings = {}, {}
    for e in entries:
        tok = e.get("token")
        name = e.get("name")
        if not tok or not name:
            error("entry without name or token: %r" % e.get("name", e.get("token")))
            continue
        if tok in by_token:
            error("%s: token %s is described twice" % (name, tok))
        by_token[tok] = e
        if name in names:
            error("%s: name used twice" % name)
        names[name] = e
        for s in e.get("spellings", []):
            if s in spellings and spellings[s] is not e:
                error("%s: spelling '%s' also belongs to %s" % (name, s, spellings[s]["name"]))
            spellings[s] = e

    # ---- lexer
    for tok in lex:
        if tok not in by_token:
            error("lexer token %s (%s) has no metadata entry" % (tok, "/".join(lex[tok]["spellings"])))
    for tok, e in by_token.items():
        name = e["name"]
        if tok not in lex:
            error("%s: token %s is not returned by any lexer rule" % (name, tok))
            continue
        want = lex[tok]["spellings"]
        if set(e.get("spellings", [])) != set(want):
            error("%s: spellings %s, lexer accepts %s" % (name, e.get("spellings"), want))
        rx = e.get("match")
        if rx:
            try:
                c = re.compile(rx, re.I)
                for s in e.get("spellings", []):
                    if s != "#" and not c.fullmatch(s):
                        error("%s: match regex /%s/ does not match '%s'" % (name, rx, s))
            except re.error as ex:
                error("%s: match regex /%s/ is invalid: %s" % (name, rx, ex))
        elif not e.get("hidden"):
            error("%s: no match regex" % name)
        if bool(e.get("noArgsColonRule")) != bool(lex[tok]["noargColon"]):
            error("%s: noArgsColonRule is %s but the lexer says %s"
                  % (name, e.get("noArgsColonRule"), lex[tok]["noargColon"]))

    # ---- grammar
    for tok, e in by_token.items():
        name = e["name"]
        u = uses.get(tok)
        gforms = u["forms"] if u else []
        if e.get("kind") == "constant":
            continue
        gkeys = {}
        for f in gforms:
            gkeys.setdefault(form_key(f["context"], f["parens"], len(f["slots"])), f["grammar"])
        mkeys = set()
        for f in e.get("forms", []):
            ctx, par, params = f.get("context"), f.get("parens"), f.get("params", [])
            if ctx not in CONTEXTS:
                error("%s: form context '%s'" % (name, ctx))
            if par not in PARENS:
                error("%s: form parens '%s'" % (name, par))
            k = form_key(ctx, par, len(params))
            mkeys.add(k)
            if k not in gkeys:
                error("%s: form '%s' (%s) is not in the grammar" % (name, f.get("syntax"), k))
            for p in params:
                if re.fullmatch(r"(arg|variable|list|variables|arguments|label|size|assignment|array)\d+",
                                p.get("name", "")):
                    warn("%s: '%s' still has placeholder parameter names" % (name, f.get("syntax")))
                    break
        for k, g in gkeys.items():
            if k not in mkeys:
                error("%s: grammar form %s (%s) has no metadata form" % (name, g, k))

        # a statement that may stand alone needs the {stmt}":" lexer rule
        # (TYPE is never alone: it is a declaration only as "type Name")
        # (only rules the statement rule lists itself: SORT's ASCENDING is
        # never at the start of a line)
        alone = [f for f in gforms if f["context"] == "statement" and f["rule"] in top_statements
                 and not f["slots"] and not any(isinstance(i, dict) for i in f["items"])]
        if alone and tok in lex and not lex[tok]["noargColon"] and tok not in ("B256REM", "B256INCLUDE", "B256TYPEDEF"):
            error("%s: can be used without arguments but basicParse.l has no {%s}\":\" rule, "
                  "so '%s:' at the start of a line is read as a label"
                  % (name, name.replace(" ", ""), e["spellings"][0]))
    return names


def check_structure(meta, names):
    cats = set(meta.get("categories", []))
    groups = meta.get("constantGroups", {})
    hints_ok = set(groups) | EXTRA_HINTS
    grouped = {}
    for g, members in groups.items():
        for m in members:
            if m not in names:
                error("constant group %s lists '%s', which is not a keyword" % (g, m))
            grouped[m] = g
    for e in meta.get("keywords", []) + meta.get("moduleEntries", []):
        name = e.get("name")
        module = e.get("module")
        if module is None and e.get("kind") not in KINDS:
            error("%s: unknown kind '%s'" % (name, e.get("kind")))
        if module is not None and e.get("kind") not in MODULE_KINDS:
            error("%s: unknown module entry kind '%s'" % (name, e.get("kind")))
        if e.get("category") not in cats:
            error("%s: category '%s' is not in the categories list" % (name, e.get("category")))
        if e.get("kind") == "constant" and module is None:
            if grouped.get(name) != e.get("group"):
                error("%s: group '%s' but constantGroups puts it in '%s'"
                      % (name, e.get("group"), grouped.get(name)))
        for f in e.get("forms", []):
            for p in f.get("params", []):
                if "name" not in p or "type" not in p:
                    error("%s: parameter without name or type in '%s'" % (name, f.get("syntax")))
                if p.get("hint") and p["hint"] not in hints_ok:
                    error("%s: parameter hint '%s' names no constant group" % (name, p["hint"]))
        b = e.get("block")
        if b:
            for w in [b.get("end")] + b.get("middle", []):
                if w not in names:
                    error("%s: block keyword '%s' is not a keyword" % (name, w))
        for w in e.get("closes", []):
            if w not in names:
                error("%s: closes '%s', which is not a keyword" % (name, w))
        if not e.get("hidden") and not e.get("summary") and e.get("kind") != "constant":
            warn("%s: no summary" % name)
    triggers = set()
    for s in meta.get("snippets", []):
        t = s.get("trigger")
        if not t or not s.get("body"):
            error("snippet without trigger or body: %r" % s)
        if t in triggers:
            error("snippet trigger '%s' used twice" % t)
        triggers.add(t)


def check_modules(meta):
    mods, found = gen.parse_modules()
    have = {(e["module"], e["name"]): e for e in meta.get("moduleEntries", [])}
    files = {m["file"] for m in meta.get("modules", [])}
    for m in mods:
        if m["file"] not in files:
            error("Modules/%s is not in the modules list" % m["file"])
    for f in files:
        if f not in {m["file"] for m in mods}:
            error("modules list names %s, which is not in Modules/" % f)
    for e in found:
        key = (e["module"], e["name"])
        m = have.pop(key, None)
        if m is None:
            error("%s %s in Modules/%s has no entry" % (e["kind"], e["name"], e["module"]))
            continue
        if m.get("kind") != e["kind"]:
            error("%s: kind '%s' but Modules/%s defines a %s" % (e["name"], m.get("kind"), e["module"], e["kind"]))
        want = [p["name"] for p in e["forms"][0]["params"]]
        got = [p.get("name") for p in (m.get("forms") or [{}])[0].get("params", [])]
        if [w.lower() for w in want] != [g.lower() for g in got if g]:
            error("%s: parameters %s but Modules/%s has %s" % (e["name"], got, e["module"], want))
    for (mod, name) in have:
        error("%s: entry for %s, which Modules/%s no longer defines" % (name, mod, mod))


def check_translations(names, meta_dir):
    for fn in sorted(os.listdir(meta_dir)):
        m = re.fullmatch(r"basic256_([a-z]{2})\.json", fn)
        if not m:
            continue
        try:
            with open(os.path.join(meta_dir, fn), encoding="utf-8") as f:
                t = json.load(f)
        except ValueError as ex:
            error("%s is not valid JSON: %s" % (fn, ex))
            continue
        if t.get("language") != m.group(1):
            error("%s: language is '%s'" % (fn, t.get("language")))
        for k in t.get("keywords", {}):
            if k not in names:
                error("%s: '%s' is not a keyword" % (fn, k))


def check_docs(meta, docs_root):
    pages = set()
    d = os.path.join(docs_root, "docs", "en")
    for fn in os.listdir(d):
        if fn.endswith(".md"):
            pages.add(fn[:-3])
    for e in meta.get("keywords", []) + meta.get("moduleEntries", []):
        name = e.get("name")
        doc = e.get("doc")
        if doc:
            if doc.split("#")[0] not in pages:
                error("%s: doc page '%s' does not exist" % (name, doc))
        elif not e.get("hidden") and not (e.get("kind") == "operator" and not re.match(r"^\w", name)):
            error("%s: no doc page" % name)
        for s in e.get("seeAlso", []):
            if s not in pages:
                error("%s: see-also page '%s' does not exist" % (name, s))
    for m in meta.get("modules", []):
        if m.get("doc") and m["doc"].split("#")[0] not in pages:
            error("module %s: doc page '%s' does not exist" % (m["file"], m["doc"]))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--docs", help="Basic-Doc2 checkout: also check doc pages")
    ap.add_argument("--meta", default=META, help="metadata file (default: resources/language/basic256.json)")
    ap.add_argument("--quiet", action="store_true", help="don't list warnings")
    args = ap.parse_args()

    try:
        with open(args.meta, encoding="utf-8") as f:
            meta = json.load(f)
    except (OSError, ValueError) as ex:
        print("cannot read %s: %s" % (args.meta, ex))
        return 1
    if meta.get("schema") != gen.SCHEMA_VERSION:
        error("schema %s, this checker knows %s" % (meta.get("schema"), gen.SCHEMA_VERSION))

    names = check_keywords(meta)
    check_structure(meta, names)
    check_modules(meta)
    check_translations(names, os.path.dirname(os.path.abspath(args.meta)))
    if args.docs:
        if not os.path.isdir(os.path.join(args.docs, "docs", "en")):
            print("docs not found at %s" % args.docs)
            return 1
        check_docs(meta, args.docs)

    if warnings and not args.quiet:
        print("warnings (%d):" % len(warnings))
        for w in warnings:
            print("   " + w)
    try:
        rel = os.path.relpath(os.path.abspath(args.meta), REPO).replace(os.sep, "/")
    except ValueError:      # another drive on Windows
        rel = os.path.abspath(args.meta)
    for e in errors:
        print(("::error file=%s::%s" % (rel, e)) if ANNOTATE else "ERROR: " + e)
    print("%d keywords, %d module entries: %d errors, %d warnings%s"
          % (len(meta.get("keywords", [])), len(meta.get("moduleEntries", [])), len(errors), len(warnings),
             "" if args.docs else " (docs not checked)"))
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())
