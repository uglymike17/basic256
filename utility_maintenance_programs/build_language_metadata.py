#!/usr/bin/env python3
"""Build the first BASIC-256 language metadata file from what already exists.

This is Phase 0 of the auto-completion / hints work: one file that describes
every keyword, constant, operator and module function, so the highlighter,
completion, parameter hints, F1 help and diagnostics can all read the same
thing instead of keeping lists of their own.

Nothing is typed in by hand that can be read from somewhere else:

  LEX/basicParse.l        the spellings of every keyword (from the regular
                          expressions, NOT the definition names - those lie,
                          e.g. the definition called toint matches "int") and
                          the token each one returns
  LEX/basicParse.y        every form a keyword can take, how many arguments,
                          whether brackets are required, statement or
                          expression, and the opcodes it compiles to
  src/core/Interpreter.cpp
                          which Interpreter_<group>.cpp runs each opcode,
                          giving most keywords their category
  Basic-Doc2 docs/<lang>  parameter names and types, return type, summary,
                          description, example, see-also and the version a
                          keyword arrived in (English), and the summary and
                          Format lines of every translation
  Modules/*.kbs           every module function and subroutine, its
                          parameters and the comment written above it

What cannot be read anywhere (blocks, snippets, a few categories and doc
pages, which parameters take which constants) is in the small tables near the
top of this file.

Usage:
  python utility_maintenance_programs/build_language_metadata.py
         [--docs D:/Data/Basic-Doc2] [--out resources/language] [--force]

The output is meant to be committed and then maintained by hand, so the script
will not overwrite an existing basic256.json unless --force is given. It always
prints a report of everything it could not work out.

Adding a command later: once its lexer and grammar rules exist,

  python utility_maintenance_programs/build_language_metadata.py --entry WORD

prints its entry, ready to paste into basic256.json (and what still needs
doing by hand); check_language_metadata.py then confirms it fits.
"""

import argparse
import json
import os
import re
import sys
from collections import OrderedDict, defaultdict

SCHEMA_VERSION = 1

REPO = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))

# ---------------------------------------------------------------------------
# Hand tables - only what no source file says
# ---------------------------------------------------------------------------

# Tokens the lexer returns that are not keywords a user types
NOT_KEYWORDS = {
    "B256VARIABLE", "B256LABEL", "B256STRING", "B256INTEGER", "B256INTEGERTOOLARGE",
    "B256FLOAT", "B256BINCONST", "B256HEXCONST", "B256OCTCONST", "B256NEWLINE",
}

# Multi-line block structure. Keyed by token. "end" is the token that closes
# it, "middle" the tokens that may appear inside at the block's own level.
BLOCKS = {
    "B256IF":         {"end": "B256ENDIF", "middle": ["B256ELSE"], "note": "only when THEN ends the line"},
    "B256WHILE":      {"end": "B256ENDWHILE", "middle": []},
    "B256DO":         {"end": "B256UNTIL", "middle": []},
    "B256FOR":        {"end": "B256NEXT", "middle": []},
    "B256FOREACH":    {"end": "B256NEXT", "middle": []},
    "B256FUNCTION":   {"end": "B256ENDFUNCTION", "middle": []},
    "B256SUBROUTINE": {"end": "B256ENDSUBROUTINE", "middle": []},
    "B256BEGINCASE":  {"end": "B256ENDCASE", "middle": ["B256CASE"]},
    "B256TRY":        {"end": "B256ENDTRY", "middle": ["B256CATCH"]},
}

# Category for keywords whose opcode is run by Interpreter.cpp itself (so the
# dispatch says nothing) and whose grammar rule doesn't say either.
CATEGORY_BY_TOKEN = {}
for _cat, _toks in {
    "control": "IF THEN ELSE ENDIF WHILE ENDWHILE DO UNTIL FOR FOREACH IN TO STEP NEXT GOTO GOSUB RETURN "
               "CALL END BEGINCASE CASE ENDCASE CONTINUEDO CONTINUEFOR CONTINUEWHILE EXITDO EXITFOR "
               "EXITWHILE FUNCTION ENDFUNCTION SUBROUTINE ENDSUBROUTINE PAUSE INCLUDE REM",
    "errors": "TRY CATCH ENDTRY ONERROR OFFERROR THROWERROR LASTERROR LASTERROREXTRA LASTERRORLINE "
              "LASTERRORMESSAGE",
    "variables": "DIM REDIM GLOBAL LET REF ASSIGNED UNASSIGN TYPEOF VARIABLEWATCH ARRAYBASE MAP",
    "arrays": "ARRAYADD FILL SORT ASCENDING DESCENDING IGNORECASE MATADD MATINV MATMUL MATSUB MATTRN",
    "math": "AND OR XOR NOT MOD DOT CROSS SEED",
    "graphics": "FRAMERATE",
    "files": "OPENSERIAL",
    "strings": "REGEXMINIMAL",
}.items():
    for _t in _toks.split():
        CATEGORY_BY_TOKEN["B256" + _t] = _cat

# Constant groups, by token prefix (after B256). Each group gets one doc page.
CONSTANT_GROUPS = [
    # (group, token regex, doc slug)
    ("error",       r"^ERROR_",        "errorcodesconstants"),
    ("warning",     r"^WARNING_",      "errorcodesconstants"),
    ("mousebutton", r"^MOUSEBUTTON_",  "mousebuttonconstants"),
    ("ostype",      r"^OSTYPE_",       "ostypeconstants"),
    ("slice",       r"^SLICE_",        "sliceconstants"),
    ("type",        r"^TYPE_",         "typeofconstants"),
    ("imagetype",   r"^IMAGETYPE_",    "imagetypeconstants"),
    ("boolean",     r"^BOOL(TRUE|FALSE)$", "booleanconstants"),
    ("boolean",     r"^BOOLEOF$",      "eof"),
    ("number",      r"^PI$",           "numericconstants"),
    ("color",       r"^(DARK)?(BLACK|WHITE|RED|GREEN|BLUE|CYAN|PURPLE|YELLOW|ORANGE|GREY|GRAY)$|^CLEAR$",
                    "colorconstants"),
]

# Doc pages that aren't simply the keyword with its spaces taken out
DOC_BY_TOKEN = {
    "B256AND": "logicaloperators", "B256OR": "logicaloperators", "B256XOR": "logicaloperators",
    "B256NOT": "logicaloperators", "B256MOD": "arithmeticoperators", "B256INTDIV": "arithmeticoperators",
    "B256DOT": "dot", "B256CROSS": "cross",
    "B256BEGINCASE": "case", "B256ENDCASE": "case",
    "B256ENDTRY": "try", "B256CATCH": "try",
    "B256TO": "for", "B256STEP": "for", "B256IN": "foreach",
    "B256REM": "rem", "B256INCLUDE": "include",
    "B256ASCENDING": "sort", "B256DESCENDING": "sort",
    "B256GTE": "comparisonoperators", "B256LTE": "comparisonoperators", "B256NE": "comparisonoperators",
    "B256BINARYOR": "bitwiseoperators", "B256AMP": "bitwiseoperators", "B256BINARYNOT": "bitwiseoperators",
    "B256BITSHIFTL": "bitwiseoperators", "B256BITSHIFTR": "bitwiseoperators",
    "B256ADD1": "variableoperators", "B256SUB1": "variableoperators", "B256ADDEQUAL": "variableoperators",
    "B256SUBEQUAL": "variableoperators", "B256MULEQUAL": "variableoperators",
    "B256DIVEQUAL": "variableoperators", "B256AMPEQUAL": "variableoperators",
    "B256SEMICOLONEQUAL": "variableoperators", "B256SEMICOLON": "stringoperators",
    "B256MATADD": "mat", "B256MATINV": "mat", "B256MATMUL": "mat", "B256MATSUB": "mat", "B256MATTRN": "mat",
    "B256INPUTINT": "input", "B256INPUTFLOAT": "input", "B256INPUTSTRING": "input",
    "B256OPENB": "open", "B256OPENFILEDIALOG": "opensavefiledialog",
    "B256SAVEFILEDIALOG": "opensavefiledialog", "B256GETARRAYBASE": "arraybase",
    "B256IGNORECASE": "sort", "B256REGEXMINIMAL": "regexminimal", "B256LET": "variables",
}

# Words that only appear inside another statement (SORT a ASCENDING), whose
# grammar rules nevertheless look like little statements of their own
KEYWORD_PARTS = {"B256ASCENDING": "B256SORT", "B256DESCENDING": "B256SORT", "B256IGNORECASE": "B256SORT"}

# Keywords that exist on purpose without documentation or completion
HIDDEN_TOKENS = {"B256DEBUGINFO"}

# Parameters that take a group of constants (Phase 4 offers them). Keyed by
# keyword name, list = per parameter position, "*" = every parameter.
ARG_HINTS = {
    "color": {"*": "color"},
    "clg": {"*": "color"},
    "textcolor": {"*": "color"},
    "textbackground": {"*": "color"},
    "imgsave": {1: "imagetype"},
    "getslice": {4: "slice"},
    "goto": {0: "label"},
    "gosub": {0: "label"},
    "onerror": {0: "subroutine"},
    "call": {0: "subroutine"},
}

# Starting snippets for the block statements
SNIPPETS = [
    {"trigger": "if",          "label": "if … then … end if",
     "body": "if ${1:condition} then\n\t$0\nend if"},
    {"trigger": "ifelse",      "label": "if … then … else … end if",
     "body": "if ${1:condition} then\n\t$2\nelse\n\t$0\nend if"},
    {"trigger": "for",         "label": "for … next",
     "body": "for ${1:i} = ${2:1} to ${3:10}\n\t$0\nnext ${1:i}"},
    {"trigger": "foreach",     "label": "foreach … next",
     "body": "foreach ${1:item} in ${2:list}\n\t$0\nnext ${1:item}"},
    {"trigger": "while",       "label": "while … end while",
     "body": "while ${1:condition}\n\t$0\nend while"},
    {"trigger": "do",          "label": "do … until",
     "body": "do\n\t$0\nuntil ${1:condition}"},
    {"trigger": "function",    "label": "function … end function",
     "body": "function ${1:name}(${2})\n\t$0\n\treturn ${3:value}\nend function"},
    {"trigger": "subroutine",  "label": "subroutine … end subroutine",
     "body": "subroutine ${1:name}(${2})\n\t$0\nend subroutine"},
    {"trigger": "begincase",   "label": "begin case … end case",
     "body": "begin case\n\tcase ${1:condition}\n\t\t$2\n\telse\n\t\t$0\nend case"},
    {"trigger": "try",         "label": "try … catch … end try",
     "body": "try\n\t$1\ncatch\n\tprint lasterrormessage\n\t$0\nend try"},
    {"trigger": "type",        "label": "type … end type",
     "body": "type ${1:Name}\n\t${2:x, y}\nend type"},
]

# Where each module is documented
MODULE_DOCS = {"math.kbs": "modules#the-math-module", "turtle.kbs": "turtle", "toolkit.kbs": "toolkit"}

# Doc link target -> parameter type
DOC_TYPE = {
    "numericexpressions": "number", "floatexpressions": "number", "integerexpressions": "integer",
    "stringexpressions": "string", "booleanexpressions": "boolean", "expressions": "any",
    "arrays": "array", "arrayelements": "array", "lists": "array", "maps": "map",
    "mapelements": "map", "variables": "variable", "colorconstants": "color",
    "labelprogramsyntax": "label", "subroutine": "subroutine", "function": "function",
}

GRAMMAR_ARG_TYPE = {
    "expr": "any", "variable": "variable", "variable_a": "variable", "array_element": "variable",
    "listitems": "list", "functionvariables": "variables", "functionvariablelist": "variables",
    "callexprlist": "arguments", "label": "label", "array_size": "size", "assign": "assignment",
    "listoflists": "array", "matsource": "array",
}

DOC_LANGS = ["de", "es", "fr", "hi", "it", "nl", "pt", "ru"]

report = defaultdict(list)


# ---------------------------------------------------------------------------
# Lexer
# ---------------------------------------------------------------------------

def read(path):
    with open(path, encoding="utf-8", errors="replace") as f:
        return f.read()


def split_flex(text):
    """Return (definitions dict, list of (pattern, action))."""
    parts = re.split(r"^%%\s*$", text, flags=re.M)
    head, rules = parts[0], parts[1]
    defs = OrderedDict()
    in_code = False
    for line in head.splitlines():
        if line.startswith("%{"):
            in_code = True
            continue
        if line.startswith("%}"):
            in_code = False
            continue
        if in_code:
            continue
        m = re.match(r"^([A-Za-z_][A-Za-z0-9_]*)\s+(\S.*?)\s*$", line)
        if m:
            defs[m.group(1)] = m.group(2)
    rule_list = []
    cur = None
    for line in rules.splitlines():
        if line and not line[0].isspace() and line[0] in '{"<^':
            if cur:
                rule_list.append(cur)
            m = re.match(r'^((?:\{[a-z_0-9]+\}|"[^"]*"|<[A-Z_]+>)+)\s*(.*)$', line)
            cur = [m.group(1), m.group(2)] if m else [line, ""]
        elif cur:
            cur[1] += "\n" + line
    if cur:
        rule_list.append(cur)
    return defs, rule_list


def expand_defs(pattern, defs, depth=0):
    if depth > 10:
        raise ValueError("definition loop in " + pattern)
    return re.sub(r"\{([a-z_0-9]+)\}",
                  lambda m: "(" + expand_defs(defs[m.group(1)], defs, depth + 1) + ")"
                  if m.group(1) in defs else m.group(0), pattern)


def flex_atoms(rx):
    """Tokenise the small subset of flex regex used by keyword definitions.
    Returns a list of (options, quantifier) where options is a list of
    alternative strings for that atom. Raises ValueError on anything else."""
    atoms = []
    i = 0
    while i < len(rx):
        c = rx[i]
        if c == "[":
            j = rx.index("]", i + 1)
            body = rx[i + 1:j].replace("\\t", "\t")
            if body in (" \t", "\t "):
                opts = [" "]
            else:
                seen = []
                for ch in body:
                    if ch.lower() not in seen:
                        seen.append(ch.lower())
                opts = seen
            i = j + 1
        elif c == "(":
            depth, j = 1, i + 1
            while depth:
                if rx[j] == "(":
                    depth += 1
                elif rx[j] == ")":
                    depth -= 1
                j += 1
            inner = rx[i + 1:j - 1]
            if "|" in inner:
                raise ValueError("alternation")
            opts = spellings_of(inner)
            i = j
        elif c == '"':
            j = rx.index('"', i + 1)
            opts = [rx[i + 1:j]]
            i = j + 1
        elif c.isalnum() or c == "_":
            opts = [c.lower()]
            i += 1
        else:
            raise ValueError("unsupported " + c)
        q = ""
        if i < len(rx) and rx[i] in "?*+":
            q = rx[i]
            i += 1
        atoms.append((opts, q))
    return atoms


def spellings_of(rx):
    """Every way a user can write the keyword, the preferred one first:
    optional parts left out (color before colour), optional blanks put in
    (begin case before begincase)."""
    results = [""]
    for opts, q in flex_atoms(rx):
        if q == "?":
            opts = [""] + opts
        elif q == "*":
            opts = opts + [""] if opts == [" "] else [""] + opts
        elif q == "+":
            pass
        results = [r + o for r in results for o in opts]
    out = []
    for r in results:
        r = re.sub(r" +", " ", r).strip()
        if r not in out:
            out.append(r)
    return out


def parse_lexer():
    text = read(os.path.join(REPO, "LEX", "basicParse.l"))
    defs, rules = split_flex(text)
    tokens = OrderedDict()   # token -> {"spellings": [], "match": [], "noargColon": bool}
    for pattern, action in rules:
        m = re.search(r"return\s+(B256[A-Z0-9_]+)\s*;", action)
        if not m:
            continue
        tok = m.group(1)
        if tok in NOT_KEYWORDS:
            continue
        lit = re.fullmatch(r'"((?:[^"\\]|\\.)+)"', pattern)
        if lit:
            sym = lit.group(1).replace("\\\\", "\\")
            if tok.startswith("B256"):
                e = tokens.setdefault(tok, {"spellings": [], "match": [], "noargColon": False, "symbol": True})
                e["spellings"].append(sym)
                e["match"].append('"' + sym + '"')
            continue
        if not re.fullmatch(r'(\{[a-z_0-9]+\})+("[^"]*")?', pattern):
            report["lexer: rule not understood"].append(pattern + " -> " + tok)
            continue
        colon = pattern.endswith('":"')
        core = re.sub(r'"[^"]*"$', "", pattern)
        rx = expand_defs(core, defs)
        e = tokens.setdefault(tok, {"spellings": [], "match": [], "noargColon": False})
        e["noargColon"] |= colon
        if rx not in e["match"]:
            e["match"].append(rx)
        try:
            for s in spellings_of(rx):
                if s not in e["spellings"]:
                    e["spellings"].append(s)
        except (ValueError, IndexError) as ex:
            report["lexer: spelling not derived"].append("%s %s (%s)" % (tok, rx, ex))
    # rem and include are matched by whole-line patterns; describe them plainly
    tokens["B256REM"] = {"spellings": ["rem", "#"], "match": [], "noargColon": False,
                         "qregex": r"\brem\b|#"}
    tokens["B256INCLUDE"] = {"spellings": ["include"], "match": [], "noargColon": False,
                             "qregex": r"^[ \t]*include\b"}
    # TYPE starts a record declaration only as "type Name" at the start of a
    # line; anywhere else "type" is an ordinary name
    tokens["B256TYPEDEF"] = {"spellings": ["type"], "match": [], "noargColon": False,
                             "qregex": r"type"}
    report["lexer: spelling not derived"] = [r for r in report["lexer: spelling not derived"]
                                             if not r.startswith("B256REM ")
                                             and not r.startswith("B256TYPEDEF ")]
    return tokens


def flex_to_qregex(rx):
    """Flex keyword regex -> case-insensitive QRegularExpression / Python
    regex body (the case pairs collapse, blanks stay optional)."""
    out = []
    i = 0
    while i < len(rx):
        c = rx[i]
        if c == "[":
            j = rx.index("]", i + 1)
            body = rx[i + 1:j]
            if body in (" \\t", "\\t "):
                out.append("[ \\t]")
            else:
                letters = []
                for ch in body:
                    if ch.lower() not in letters:
                        letters.append(ch.lower())
                out.append(re.escape(letters[0]) if len(letters) == 1 else "[" + "".join(letters) + "]")
            i = j + 1
        elif c == "(":
            out.append("(?:")
            i += 1
        elif c in ")?*+|":
            out.append(c)
            i += 1
        elif c == '"':
            j = rx.index('"', i + 1)
            out.append(re.escape(rx[i + 1:j].replace("\\\\", "\\")))
            i = j + 1
        elif c.isalnum() or c == "_":
            out.append(c.lower())
            i += 1
        else:
            return None
    s = "".join(out)
    # (?:abc) with nothing after it is just abc
    while True:
        t = re.sub(r"\(\?:([^()|]*)\)(?![?*+])", r"\1", s)
        if t == s:
            return s
        s = t


# ---------------------------------------------------------------------------
# Grammar
# ---------------------------------------------------------------------------

def tokenize_bison(src):
    toks = []
    i, n = 0, len(src)
    while i < n:
        c = src[i]
        if c.isspace():
            i += 1
        elif src.startswith("/*", i):
            i = src.index("*/", i) + 2
        elif src.startswith("//", i):
            i = src.find("\n", i)
            i = n if i < 0 else i
        elif c == "{":
            depth, j = 0, i
            while True:
                ch = src[j]
                if src.startswith("/*", j):
                    j = src.index("*/", j) + 2
                    continue
                if src.startswith("//", j):
                    j = src.index("\n", j)
                    continue
                if ch in "\"'":
                    k = j + 1
                    while src[k] != ch:
                        k += 2 if src[k] == "\\" else 1
                    j = k + 1
                    continue
                if ch == "{":
                    depth += 1
                elif ch == "}":
                    depth -= 1
                    if depth == 0:
                        break
                j += 1
            toks.append(("ACTION", src[i:j + 1]))
            i = j + 1
        elif c == "'":
            j = i + 1
            while src[j] != "'":
                j += 2 if src[j] == "\\" else 1
            toks.append(("CHAR", src[i:j + 1]))
            i = j + 1
        elif c.isalpha() or c == "_":
            m = re.match(r"[A-Za-z_][A-Za-z0-9_.]*", src[i:])
            toks.append(("ID", m.group(0)))
            i += len(m.group(0))
        elif c in ":|;":
            toks.append((c, c))
            i += 1
        elif src.startswith("%prec", i):
            i += 5
            while src[i].isspace():
                i += 1
            m = re.match(r"\S+", src[i:])
            i += len(m.group(0))
        elif src.startswith("%empty", i):
            i += 6
        else:
            raise ValueError("bison tokenizer: unexpected %r at %d" % (c, i))
    return toks


def parse_grammar():
    text = read(os.path.join(REPO, "LEX", "basicParse.y"))
    rules_src = re.split(r"^%%\s*$", text, flags=re.M)[1]
    toks = tokenize_bison(rules_src)
    rules = OrderedDict()   # nonterminal -> [ (symbols, actiontext) ]
    i = 0
    while i < len(toks):
        if toks[i][0] == "ID" and i + 1 < len(toks) and toks[i + 1][0] == ":":
            name = toks[i][1]
            i += 2
            alts, syms, acts = [], [], []
            while i < len(toks):
                kind, val = toks[i]
                if kind == "ID" and i + 1 < len(toks) and toks[i + 1][0] == ":":
                    break
                if kind == ";":
                    i += 1
                    break
                if kind == "|":
                    alts.append((syms, " ".join(acts)))
                    syms, acts = [], []
                elif kind == "ACTION":
                    acts.append(val)
                else:
                    syms.append(val)
                i += 1
            alts.append((syms, " ".join(acts)))
            rules.setdefault(name, []).extend(alts)
        else:
            i += 1
    return rules


def reachable(rules, start, stop=()):
    seen, todo = set(), [start]
    while todo:
        nt = todo.pop()
        if nt in seen or nt in stop or nt not in rules:
            continue
        seen.add(nt)
        for syms, _ in rules[nt]:
            for s in syms:
                if s in rules:
                    todo.append(s)
    return seen


ARGS_RE = re.compile(r"^args_(none|e+|ea|ev)$")


def describe_form(head, rest, rules):
    """Turn the symbols after a keyword into a form:
    {"parens": "required|optional|none", "slots": [...], "items": [...]}
    items mix literal strings (other keywords, punctuation) with
    {"slot": n} entries."""
    items, slots = [], []
    parens = "none"
    syms = list(rest)
    # strip a direct '(' ... ')' wrapper
    if syms and syms[0] == "'('" and syms[-1] == "')'":
        parens = "required"
        syms = syms[1:-1]
    for s in syms:
        m = ARGS_RE.match(s)
        if m:
            kind = m.group(1)
            if kind == "none":
                if parens == "none":
                    parens = "optional"
                continue
            if parens == "none":
                parens = "optional"
            letters = kind
            for k, ch in enumerate(letters):
                if k:
                    items.append(",")
                t = {"e": "expr", "a": "array_element", "v": "variable"}[ch]
                items.append({"slot": len(slots)})
                slots.append(t)
        elif s.startswith("'"):
            items.append(s.strip("'"))
        elif s.startswith("B256"):
            items.append({"keyword": s})
        else:
            items.append({"slot": len(slots)})
            slots.append(s)
    return {"parens": parens, "slots": slots, "items": items}


def analyse_grammar(rules):
    # expression rules first: FOREACH ... IN expr_dataelement would otherwise
    # make expr_dataelement look like part of a statement
    expr_nts = reachable(rules, "expr", stop=("statement",))
    stmt_nts = reachable(rules, "statement", stop=tuple(expr_nts | {"expr"}))
    uses = defaultdict(lambda: {"forms": [], "secondary": set(), "opcodes": set(), "nts": set()})
    for nt, alts in rules.items():
        if nt.startswith("args_"):
            continue
        context = "statement" if nt in stmt_nts else "expression" if nt in expr_nts else None
        for syms, acts in alts:
            ops = set(re.findall(r"\b(OP_[A-Z0-9_]+)\b", acts))
            for k, s in enumerate(syms):
                if not s.startswith("B256"):
                    continue
                u = uses[s]
                u["opcodes"] |= ops if k == 0 else set()
                u["nts"].add(nt)
                if k == 0 and context:
                    form = describe_form(s, syms[1:], rules)
                    form["context"] = context
                    form["rule"] = nt
                    form["grammar"] = " ".join(syms)
                    u["forms"].append(form)
                else:
                    before = syms[k - 1] if k else ""
                    after = syms[k + 1] if k + 1 < len(syms) else ""
                    if context == "expression" and before == "expr" and after == "expr":
                        u["secondary"].add("binary")
                    elif context == "expression" and k == 0:
                        u["secondary"].add("prefix")
                    else:
                        u["secondary"].add("part:" + (syms[0] if syms[0].startswith("B256") else nt))
    # unary operators sit at the front of an expression alternative
    return uses


def parse_dispatch():
    """opcode -> group from the exec<Group>Op(opcode) calls in execByteCode."""
    lines = read(os.path.join(REPO, "src", "core", "Interpreter.cpp")).splitlines()
    group = {}
    pending = []
    for line in lines:
        s = line.strip()
        m = re.match(r"case\s+(OP_[A-Z0-9_]+)\s*:\s*(.*)$", s)
        if m:
            if m.group(2) and not m.group(2).startswith("//"):
                pending = []
                continue
            pending.append(m.group(1))
            continue
        if not pending:
            continue
        g = re.search(r"exec(\w+)Op\(opcode\)", s)
        if g:
            for op in pending:
                group[op] = g.group(1).lower()
            pending = []
        elif s.startswith("break") or s.startswith("}"):
            pending = []
    return group


GROUP_CATEGORY = {"graphics": "graphics", "sound": "sound", "sprite": "sprites", "file": "files",
                  "textoutput": "text output", "database": "database", "network": "network",
                  "system": "system", "gif": "graphics"}


# ---------------------------------------------------------------------------
# Docs
# ---------------------------------------------------------------------------

LINK_RE = re.compile(r"\[([^\]]*)\]\(([^)]*)\)")


def md_text(s):
    s = LINK_RE.sub(lambda m: m.group(1), s)
    s = s.replace("\\*", "\x00")          # an escaped star is a real one, not emphasis
    s = re.sub(r"\*\*([^*]+)\*\*", r"\1", s)
    s = re.sub(r"(?<![\w*])\*([^*]+)\*(?![\w*])", r"\1", s)
    s = s.replace("\x00", "*")
    s = re.sub(r"\\([\\`*_{}\[\]()#+\-.!<>|$])", r"\1", s)   # markdown escapes
    s = re.sub(r"\\$", "", s)
    return re.sub(r"\s+", " ", s).strip()


def operator_rows(raw, spellings):
    """Rows (operator, name, example, comments) of the operator tables on a
    page whose first cell is one of the spellings. A row with an empty first
    cell continues the row above it."""
    rows, last = [], None
    want = {s.lower() for s in spellings}
    for line in raw.split("\n"):
        if not line.startswith("|"):
            last = None
            continue
        cells = [md_text(c.replace("\\|", "|")) for c in re.split(r"(?<!\\)\|", line.strip())[1:-1]]
        if len(cells) < 3:
            continue
        op = cells[0].lower()
        if op in want:
            last = op
        elif op or last is None:
            last = None
            continue
        cells += [""] * (4 - len(cells))
        rows.append(tuple(cells[:4]))
    return rows


def first_sentence(p):
    m = re.search(r"^(.+?[.!?。।])(\s|$)", p)
    s = m.group(1) if m else p
    # don't stop on e.g. / i.e.
    if re.search(r"\b(e\.g|i\.e|etc)\.$", s) and m:
        rest = p[len(s):]
        m2 = re.search(r"^(.+?[.!?])(\s|$)", rest)
        if m2:
            s += m2.group(1)
    return s.strip()


def parse_doc_page(path):
    text = read(path).replace("\r\n", "\n")
    text = re.sub(r"^---\n.*?\n---\n", "", text, flags=re.S)
    page = {"title": None, "kind": None, "sections": OrderedDict(), "raw": text}
    m = re.search(r"^## (.+)$", text, flags=re.M)
    if m:
        t = m.group(1).strip()
        km = re.match(r"^(.*?)\s*\(([^)]*)\)\s*$", t)
        page["title"], page["kind"] = (km.group(1), km.group(2).strip().lower()) if km else (t, None)
    for sm in re.finditer(r"^### ([^\n]+)\n(.*?)(?=^### |\Z)", text, flags=re.M | re.S):
        page["sections"][sm.group(1).strip()] = sm.group(2)
    return page


def format_lines(body):
    out = []
    for line in body.split("\n"):
        if not line.strip():
            continue
        if line.lstrip().lower().startswith("returns") or line.startswith("    "):
            continue
        if "**" not in line and not re.match(r"^[A-Za-z][A-Za-z0-9_$]*\s*(\(|\[|\\|$|\s)", line.strip()):
            continue
        out.append(line.rstrip().rstrip("\\").rstrip())
    return out


def parse_format_line(line):
    """-> (keyword words, params[{name,type,optional}], bracketed)"""
    work = line
    params = []
    optional_depth = 0
    # walk through the line picking parameter tokens in order
    pos = 0
    tokens = []
    pattern = re.compile(r"\*\*([^*]+)\*\*|\[([^\]]+)\]\(([^)]*)\)|\*([^*]+)\*|([A-Za-z_][A-Za-z0-9_$]*)|(\\?\[)|(\\?\])|(\S)")
    for m in pattern.finditer(work):
        if m.group(1):
            tokens.append(("kw", m.group(1).strip()))
        elif m.group(2) is not None:
            target = os.path.splitext(os.path.basename(m.group(3).split("#")[0]))[0].lower()
            tokens.append(("param", m.group(2).strip(), DOC_TYPE.get(target, "any")))
        elif m.group(4):
            tokens.append(("param", m.group(4).strip(), "any"))
        elif m.group(5):
            tokens.append(("param", m.group(5), "any"))
        elif m.group(6):
            tokens.append(("open", None))
        elif m.group(7):
            tokens.append(("close", None))
        else:
            tokens.append(("punct", m.group(8)))
    kws = []
    bracketed = False
    seen_kw = False
    if not any(t[0] == "kw" for t in tokens):
        # keyword written without bold: the first word is the keyword
        for k, t in enumerate(tokens):
            if t[0] == "param":
                tokens[k] = ("kw", t[1])
                break
    for t in tokens:
        if t[0] == "kw":
            kws.append(t[1].lower())
            seen_kw = True
        elif t[0] == "punct" and t[1] == "(" and seen_kw and not params:
            bracketed = True
        elif t[0] == "open":
            optional_depth += 1
        elif t[0] == "close":
            optional_depth = max(0, optional_depth - 1)
        elif t[0] == "param" and seen_kw:
            params.append({"name": t[1], "type": t[2], "optional": optional_depth > 0})
    return kws, params, bracketed


def code_block(body):
    lines = body.split("\n")
    block, started = [], False
    for line in lines:
        if line.startswith("    ") or (started and not line.strip()):
            started = True
            block.append(line[4:] if line.startswith("    ") else "")
        elif started:
            break
    while block and not block[-1].strip():
        block.pop()
    return "\n".join(block)


def parse_docs(docs_root, lang):
    d = os.path.join(docs_root, "docs", lang)
    pages = {}
    if not os.path.isdir(d):
        return pages
    for fn in sorted(os.listdir(d)):
        if fn.endswith(".md"):
            pages[fn[:-3]] = parse_doc_page(os.path.join(d, fn))
    return pages


def english_prose(page):
    s = page["sections"]
    fmt_body = s.get("Format", "")
    desc = s.get("Description", "")
    paras = [p for p in re.split(r"\n\s*\n", desc.strip()) if p.strip()]
    first = md_text(paras[0]) if paras else ""
    returns = None
    rm = re.search(r"^returns\s+(.*)$", fmt_body, flags=re.M | re.I)
    if rm:
        lm = LINK_RE.search(rm.group(1))
        if lm:
            target = os.path.splitext(os.path.basename(lm.group(2)))[0].lower()
            returns = DOC_TYPE.get(target, md_text(rm.group(1)))
        else:
            returns = md_text(rm.group(1))
    since = None
    hist = s.get("History", "")
    for row in re.findall(r"^\|\s*([^|]+?)\s*\|\s*([^|]+?)\s*\|", hist, flags=re.M):
        if re.match(r"^[0-9]", row[0]) and re.search(r"new", row[1], re.I):
            since = row[0].strip()
            break
    if since is None:
        av = s.get("Availability", "")
        am = re.search(r"\b(\d+\.\d+(?:\.\d+)*)\b", av)
        if am:
            since = am.group(1)
    see = []
    for lm in LINK_RE.finditer(s.get("See Also", "")):
        slug = os.path.splitext(os.path.basename(lm.group(2)))[0]
        if slug and slug not in see:
            see.append(slug)
    return {
        "formats": format_lines(fmt_body),
        "returns": returns,
        "summary": first_sentence(first) if first else "",
        "description": first,
        "example": code_block(s.get("Example", "")),
        "since": since,
        "seeAlso": see,
    }


def translated_prose(page):
    secs = list(page["sections"].items())
    if not secs:
        return None
    fmt = format_lines(secs[0][1])
    desc = ""
    if len(secs) > 1:
        paras = [p for p in re.split(r"\n\s*\n", secs[1][1].strip()) if p.strip()]
        desc = md_text(paras[0]) if paras else ""
    return {"title": page["title"], "formats": [md_text(f) for f in fmt],
            "summary": first_sentence(desc) if desc else ""}


# ---------------------------------------------------------------------------
# Modules
# ---------------------------------------------------------------------------

def parse_modules():
    mods, entries = [], []
    mdir = os.path.join(REPO, "Modules")
    for fn in sorted(os.listdir(mdir)):
        if not fn.endswith(".kbs"):
            continue
        lines = read(os.path.join(mdir, fn)).replace("\r\n", "\n").split("\n")
        # module description: first real comment line
        desc = ""
        for line in lines:
            t = line.strip().lstrip("#").strip()
            if t and not re.fullmatch(r"[*=\-\s]*", t):
                desc = t
                break
        names = []
        for i, line in enumerate(lines):
            m = re.match(r"^\s*(function|subroutine)\s+([A-Za-z][A-Za-z0-9_]*\$?)\s*\(([^)]*)\)", line, re.I)
            if not m:
                continue
            kind, name, plist = m.group(1).lower(), m.group(2), m.group(3)
            names.append(name)
            params = [p.strip() for p in plist.split(",") if p.strip()]
            # the comment paragraph right above: stops at a blank "#" line, a
            # separator (#****, # ---) or a line that isn't a comment, so the
            # file's own header doesn't become the first function's comment
            j = i - 1
            comment = []
            while j >= 0 and lines[j].lstrip().startswith("#"):
                c = lines[j].strip().lstrip("#").strip()
                if not c or re.fullmatch(r"[*=\-\s]*", c) or c.startswith("***") or c.startswith("---"):
                    if comment:
                        break
                    j -= 1
                    continue
                comment.insert(0, c)
                j -= 1
            text = " ".join(comment)
            text = re.sub(r"\s+", " ", text).strip()
            # drop the leading "name(args) --" or "name - "
            base = re.escape(name)
            text = re.sub(r"^" + base + r"(\s*\([^)]*\))?\s*(--|-|:)\s*", "", text, flags=re.I)
            if not text:
                report["modules: no comment above"].append(fn + " " + name)
            hidden = bool(re.search(r"not meant to be called", text, re.I))
            entries.append({
                "name": name,
                "kind": kind,
                "module": fn,
                "category": "module",
                "forms": [{
                    "context": "expression" if kind == "function" else "call",
                    "syntax": ("%s(%s)" if kind == "function" else "call %s(%s)") % (name, ", ".join(params)),
                    "parens": "required",
                    "params": [{"name": p, "type": "string" if p.endswith("$") else "any"} for p in params],
                    "returns": ("string" if name.endswith("$") else "any") if kind == "function" else None,
                }],
                "summary": first_sentence(text) if text else "",
                "description": text,
                "doc": MODULE_DOCS.get(fn),
                "hidden": hidden,
            })
        prefix = os.path.commonprefix([n.lower() for n in names])
        prefix = prefix[:prefix.rfind("_") + 1] if "_" in prefix else prefix
        mods.append({"file": fn, "prefix": prefix, "summary": desc, "doc": MODULE_DOCS.get(fn),
                     "include": 'include "%s"' % fn})
        if fn not in MODULE_DOCS:
            report["modules: no doc page in MODULE_DOCS"].append(fn)
    return mods, entries


# ---------------------------------------------------------------------------
# Putting it together
# ---------------------------------------------------------------------------

def spelling_of(tok, lex):
    return lex[tok]["spellings"][0] if tok in lex and lex[tok]["spellings"] else tok[4:].lower()


def render_syntax(name, form, params, lex):
    out = [name]
    slot_names = [p["name"] for p in params]
    body = []
    for it in form["items"]:
        if isinstance(it, dict) and "slot" in it:
            body.append(slot_names[it["slot"]] if it["slot"] < len(slot_names) else "?")
        elif isinstance(it, dict):
            body.append(spelling_of(it["keyword"], lex))
        else:
            body.append(it)
    s = " ".join(body)
    s = re.sub(r" ,", ",", s).replace("( ", "(").replace(" )", ")")
    if form["parens"] == "required":
        return name + "(" + s + ")"
    if form["parens"] == "optional" and not form["slots"]:
        return name
    return (name + " " + s).strip()


def pick_doc_params(form, doc_formats, spellings):
    """Find the documentation line with the same number of parameters,
    preferring one with matching brackets."""
    n = len(form["slots"])
    want_brackets = form["parens"] == "required"
    best = None
    for line in doc_formats:
        kws, params, bracketed = parse_format_line(line)
        if not kws or kws[0].replace(" ", "") not in {sp.replace(" ", "") for sp in spellings}:
            continue
        required = len([p for p in params if not p.get("optional")])
        if len(params) == n:
            use, score = params, 4
        elif required <= n < len(params) and all(p.get("optional") for p in params[n:]):
            use, score = [dict(p, optional=False) for p in params[:n]], 2
        else:
            continue
        score += 1 if bracketed == want_brackets else 0
        if best is None or score > best[0]:
            best = (score, use)
    return best[1] if best else None


def build(docs_root):
    lex = parse_lexer()
    rules = parse_grammar()
    uses = analyse_grammar(rules)
    dispatch = parse_dispatch()
    en_pages = parse_docs(docs_root, "en")
    lang_pages = {l: parse_docs(docs_root, l) for l in DOC_LANGS}

    all_tokens = list(lex.keys())
    for t in uses:
        if t not in lex and t.startswith("B256") and t not in NOT_KEYWORDS and t != "B256REM":
            report["grammar token with no lexer rule"].append(t)

    entries = []
    used_pages = set()
    for tok in sorted(all_tokens, key=lambda t: spelling_of(t, lex)):
        lx = lex[tok]
        name = spelling_of(tok, lex)
        u = uses.get(tok, {"forms": [], "secondary": set(), "opcodes": set(), "nts": set()})
        forms = u["forms"]
        nts = u["nts"]

        # ---- kind
        const_group = None
        for grp, rx, _ in CONSTANT_GROUPS:
            if re.search(rx, tok[4:]):
                const_group = grp
                break
        if any(f["rule"] in ("expr_constants", "expr_errors") for f in forms) or const_group:
            kind = "constant"
        elif tok == "B256IN":
            kind = "keyword"          # FOREACH v IN list - not an operator
        elif "binary" in u["secondary"] or "prefix" in u["secondary"]:
            kind = "operator"
        elif forms and all(f["context"] == "expression" and f["parens"] == "none" and f["slots"] == ["expr"]
                           for f in forms):
            kind = "operator"         # NOT expr
            u["secondary"].add("prefix")
        elif tok in KEYWORD_PARTS:
            kind = "keyword"
            u["secondary"].add("part:" + KEYWORD_PARTS[tok])
        elif any(f["context"] == "statement" for f in forms):
            kind = "statement"
        elif forms:
            kind = "function"
        else:
            kind = "keyword"
        if tok in ("B256REM", "B256INCLUDE"):
            kind = "statement"
        if lx.get("symbol"):
            kind = "operator"

        # ---- doc page
        doc = DOC_BY_TOKEN.get(tok)
        if not doc and const_group:
            doc = next(d for g, rx, d in CONSTANT_GROUPS if g == const_group and re.search(rx, tok[4:]))
        if not doc:
            for sp in lx["spellings"]:
                cand = sp.replace(" ", "")
                if cand in en_pages:
                    doc = cand
                    break
        hidden = tok in HIDDEN_TOKENS
        if doc and doc not in en_pages:
            report["doc page named but missing"].append("%s -> %s" % (name, doc))
            doc = None
        if not doc and not hidden and not lx.get("symbol"):
            report["no doc page"].append(name)
        if doc:
            used_pages.add(doc)
        page = en_pages.get(doc) if doc else None
        prose = english_prose(page) if page and not (kind == "constant" or tok in DOC_BY_TOKEN) else None
        page_kind = page["kind"] if page else None
        if prose is None and page and kind != "constant":
            # shared page (operators, case/try parts): still take its summary
            prose = english_prose(page)
            prose["example"] = prose["example"] if tok not in DOC_BY_TOKEN else ""
        if prose is not None and kind == "operator":
            rows = operator_rows(page["raw"], lx["spellings"])
            if rows:
                names = []
                for r in rows:
                    if r[1] and r[1] not in names:
                        names.append(r[1])
                prose["summary"] = " / ".join(names)
                comments = [r[3] for r in rows if r[3]]
                prose["description"] = " ".join(comments) if comments else prose["summary"]
                prose["example"] = "\n".join(r[2] for r in rows if r[2])
            elif not prose["summary"]:
                report["operator not in its page's table"].append("%s (%s)" % (name, doc))
        if prose is not None and not prose["summary"] and not page["sections"]:
            # a page that only says "See [If](./if.md)"
            m = re.search(r"See \[([^\]]+)\]", page["raw"])
            if m:
                opener = [spelling_of(o, lex).upper() for o, b in BLOCKS.items() if b["end"] == tok]
                prose["summary"] = ("Ends a block started by %s." % " or ".join(opener)) if opener \
                    else "Part of the %s statement." % m.group(1)
                prose["description"] = prose["summary"] + " See " + m.group(1) + "."

        # ---- category
        cat = "operators" if kind == "operator" else None
        for op in sorted(u["opcodes"]) if not cat else []:
            if op in dispatch:
                cat = GROUP_CATEGORY.get(dispatch[op], dispatch[op])
                break
        if not cat:
            cat = CATEGORY_BY_TOKEN.get(tok)
        if not cat and kind == "constant":
            cat = "constants"
        if not cat:
            if "expr_string" in nts:
                cat = "strings"
            elif "expr_numeric" in nts:
                cat = "math"
            elif "expr_dataelement" in nts:
                cat = "arrays"
        if not cat and lx.get("symbol"):
            cat = "operators"
        if not cat:
            cat = "other"
            report["no category"].append(name)

        # ---- forms with names
        out_forms = []
        doc_formats = prose["formats"] if prose else []
        for f in forms:
            if kind == "constant":
                break
            params = pick_doc_params(f, doc_formats, lx["spellings"]) if doc_formats else None
            if params is None:
                if f["slots"]:
                    report["form without a matching doc Format line"].append(
                        "%s: %s" % (name, f["grammar"]))
                params = [{"name": "%s%d" % (GRAMMAR_ARG_TYPE.get(s, s) if s != "expr" else "arg", i + 1),
                           "type": GRAMMAR_ARG_TYPE.get(s, "any")} for i, s in enumerate(f["slots"])]
            else:
                params = [dict(p) for p in params]
                for p, s in zip(params, f["slots"]):
                    if s != "expr" and p["type"] == "any":
                        p["type"] = GRAMMAR_ARG_TYPE.get(s, "any")
            hints = ARG_HINTS.get(name, {})
            for i, p in enumerate(params):
                h = hints.get(i, hints.get("*"))
                if h:
                    p["hint"] = h
                if not p.get("optional"):
                    p.pop("optional", None)
            ret = None
            if f["context"] == "expression":
                ret = (prose or {}).get("returns") or {"expr_string": "string", "expr_numeric": "number",
                                                       "expr_dataelement": "array"}.get(f["rule"], "any")
            of = OrderedDict()
            of["context"] = f["context"]
            of["syntax"] = render_syntax(name, f, params, lex)
            of["parens"] = f["parens"]
            of["params"] = params
            if ret:
                of["returns"] = ret
            of["grammar"] = f["grammar"]
            if not any(x["syntax"] == of["syntax"] and x["context"] == of["context"] for x in out_forms):
                out_forms.append(of)

        e = OrderedDict()
        e["name"] = name
        e["token"] = tok
        e["spellings"] = lx["spellings"]
        if lx.get("qregex"):
            e["match"] = lx["qregex"]
        elif lx["match"]:
            qr = [flex_to_qregex(m) for m in lx["match"]]
            if all(qr):
                e["match"] = "|".join(qr) if len(qr) > 1 else qr[0]
            else:
                report["no match regex"].append(name)
        e["kind"] = kind
        if kind == "constant" and const_group:
            e["group"] = const_group
        e["category"] = cat
        e["module"] = None
        if out_forms:
            e["forms"] = out_forms
        if kind == "operator":
            e["operator"] = "prefix" if "prefix" in u["secondary"] else "binary"
        if tok in BLOCKS:
            b = BLOCKS[tok]
            e["block"] = OrderedDict([("end", spelling_of(b["end"], lex)),
                                      ("middle", [spelling_of(m, lex) for m in b["middle"]])])
            if b.get("note"):
                e["block"]["note"] = b["note"]
        closes = [spelling_of(o, lex) for o, b in BLOCKS.items() if b["end"] == tok]
        if closes:
            e["closes"] = closes
        parts = sorted(spelling_of(p[5:], lex) for p in u["secondary"] if p.startswith("part:B256"))
        if parts and kind == "keyword":
            e["partOf"] = parts
        e["noArgsColonRule"] = lx["noargColon"]
        e["doc"] = doc
        if prose:
            e["summary"] = prose["summary"]
            if prose["description"] != prose["summary"]:
                e["description"] = prose["description"]
            if prose["example"]:
                e["example"] = prose["example"]
            if prose["seeAlso"]:
                e["seeAlso"] = [s for s in prose["seeAlso"] if s != doc]
            if prose["since"]:
                e["since"] = prose["since"]
        if page_kind and kind not in ("constant", "operator", "keyword") and page_kind not in (kind, kind + "s") \
                and tok not in DOC_BY_TOKEN:
            report["docs call it something else"].append("%s: grammar=%s docs=%s" % (name, kind, page_kind))
        e["hidden"] = hidden
        if not prose and not hidden and kind not in ("constant",):
            if doc:
                pass
        entries.append(e)

    mods, mod_entries = parse_modules()

    # pages that look like keyword pages but match no keyword
    for slug, p in en_pages.items():
        if slug in used_pages or slug.startswith("_"):
            continue
        if p["kind"] in ("statement", "function"):
            report["keyword doc page with no keyword"].append(slug)

    # translations
    translations = {}
    by_doc = defaultdict(list)
    for e in entries + mod_entries:
        if e.get("doc") and "#" not in e["doc"] and not e.get("hidden"):
            by_doc[e["doc"]].append(e)
    for lang, pages in lang_pages.items():
        t = OrderedDict()
        missing = 0
        for e in entries:
            if e["hidden"] or not e.get("doc") or e["kind"] == "constant" or e["token"] in DOC_BY_TOKEN:
                continue
            p = pages.get(e["doc"])
            if not p:
                missing += 1
                continue
            tp = translated_prose(p)
            if tp and (tp["summary"] or tp["formats"]):
                t[e["name"]] = OrderedDict([("summary", tp["summary"]), ("formats", tp["formats"])])
        translations[lang] = t
        if missing:
            report["translation pages missing"].append("%s: %d" % (lang, missing))

    meta = OrderedDict()
    meta["schema"] = SCHEMA_VERSION
    meta["about"] = ("BASIC-256 language metadata: the one description of every keyword that the "
                     "highlighter, completion, hints, F1 help and diagnostics read. First generated by "
                     "utility_maintenance_programs/build_language_metadata.py, maintained by hand since.")
    meta["categories"] = sorted({e["category"] for e in entries + mod_entries})
    groups = OrderedDict()
    for e in entries:
        if e["kind"] == "constant" and e.get("group"):
            groups.setdefault(e["group"], []).append(e["name"])
    meta["constantGroups"] = groups
    meta["modules"] = mods
    meta["snippets"] = SNIPPETS
    meta["keywords"] = entries
    meta["moduleEntries"] = mod_entries
    return meta, translations


def write_json(path, data):
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        json.dump(data, f, ensure_ascii=False, indent=1)
        f.write("\n")


def print_entry(word, docs_root):
    """--entry: the generated entry for one new (or changed) keyword, for
    pasting into the hand-maintained basic256.json. Works without the docs
    checkout too - a brand-new command has no page yet - but then has no
    parameter names, summary or example."""
    have_docs = os.path.isdir(os.path.join(docs_root, "docs", "en"))
    if not have_docs:
        print("(docs not found at %s: no parameter names, summary or example)\n" % docs_root)
        docs_root = os.path.join(REPO, "no-docs")      # parse_docs finds no pages
    meta, _ = build(docs_root)
    w = word.strip().lower()
    w = re.sub(r"\s+", " ", w)
    found = [e for e in meta["keywords"] + meta["moduleEntries"]
             if w in (e["name"].lower(), e.get("token", "").lower())
             or w in [s.lower() for s in e.get("spellings", [])]]
    if not found:
        print("'%s' is neither a keyword in LEX/basicParse.l nor a function in Modules/*.kbs.\n"
              "Add the lexer definition and its rule (returning a B256 token) first." % word)
        return 1
    for e in found:
        where = "moduleEntries" if e.get("module") else "keywords"
        print("// for the \"%s\" list in resources/language/basic256.json, in alphabetical order by name"
              % where)
        print(json.dumps(e, ensure_ascii=False, indent=1))
        notes = [(k, v) for k, vs in sorted(report.items()) for v in vs
                 if re.match(r"^%s\b" % re.escape(e["name"]), v) and (have_docs or "doc" not in k)]
        if notes:
            print("\nto finish by hand:")
            for k, v in notes:
                print("   %s: %s" % (k, v))
        print()
    print("Then check it: python utility_maintenance_programs/check_language_metadata.py --docs %s"
          % (docs_root if have_docs else "<Basic-Doc2 checkout>"))
    return 0


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--docs", default=os.environ.get("BASIC256_DOCS",
                                                     os.path.normpath(os.path.join(REPO, "..", "..", "Basic-Doc2"))),
                    help="Basic-Doc2 checkout (default: $BASIC256_DOCS or ../../Basic-Doc2)")
    ap.add_argument("--out", default=os.path.join(REPO, "resources", "language"))
    ap.add_argument("--force", action="store_true", help="overwrite an existing basic256.json")
    ap.add_argument("--dry-run", action="store_true", help="only print the report")
    ap.add_argument("--entry", metavar="WORD",
                    help="print the entry for one keyword (any spelling, or its B256 token) or module "
                         "function, ready to paste into basic256.json; writes nothing")
    args = ap.parse_args()

    if args.entry:
        return print_entry(args.entry, args.docs)

    if not os.path.isdir(os.path.join(args.docs, "docs", "en")):
        sys.exit("docs not found at %s (use --docs)" % args.docs)

    meta, translations = build(args.docs)

    kinds = defaultdict(int)
    for e in meta["keywords"]:
        kinds[e["kind"]] += 1
    print("keywords: %d (%s)" % (len(meta["keywords"]),
                                 ", ".join("%s %d" % kv for kv in sorted(kinds.items()))))
    print("module entries: %d in %d modules" % (len(meta["moduleEntries"]), len(meta["modules"])))
    print("translations: " + ", ".join("%s %d" % (l, len(t)) for l, t in translations.items()))
    for k in sorted(report):
        print("\n%s (%d):" % (k, len(report[k])))
        for v in report[k]:
            print("   " + v)

    if args.dry_run:
        return
    main_path = os.path.join(args.out, "basic256.json")
    if os.path.exists(main_path) and not args.force:
        sys.exit("\n%s exists - it is maintained by hand now; use --force to regenerate" % main_path)
    os.makedirs(args.out, exist_ok=True)
    write_json(main_path, meta)
    for lang, t in translations.items():
        write_json(os.path.join(args.out, "basic256_%s.json" % lang),
                   OrderedDict([("schema", SCHEMA_VERSION), ("language", lang), ("keywords", t)]))
    print("\nwrote %s and %d translation files" % (main_path, len(translations)))


if __name__ == "__main__":
    sys.exit(main())
