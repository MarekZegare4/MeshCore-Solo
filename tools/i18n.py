#!/usr/bin/env python3
"""UI translations for the solo firmware (docs/solo/developer/i18n.md).

  python3 tools/i18n.py extract   sources -> i18n/solo.pot, merged into i18n/po/*.po
  python3 tools/i18n.py compile   i18n/po/*.po -> i18n/I18nTables.gen.h (test builds' built-in tables)
  python3 tools/i18n.py pack [-o DIR] [CODE...]
                                  i18n/po/<code>.po -> DIR/lang-<code>.bin, the pack the
                                  configurator puts on a device (i18n/LangPack.h)
  python3 tools/i18n.py check     fail if solo.pot or the header is stale, or a text
                                  doesn't fit its buffer in some language (CI)
  python3 tools/i18n.py stats     translated share and flash bytes per language

The English text is the key: TR("x"), TRC("ctx", "x"), TRN("x"), TRCN("ctx", "x")
in examples/companion_radio. The firmware looks texts up by the FNV-1a hash of
the key (with a context: "ctx\\x04x"), which this script and i18n/I18n.h must
compute alike. No dependencies beyond the standard library.
"""
import os
import re
import struct
import sys
import time
import zlib

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
SRC = os.path.join(ROOT, "examples", "companion_radio")
I18N = os.path.join(SRC, "i18n")
POT = os.path.join(I18N, "solo.pot")
PO_DIR = os.path.join(I18N, "po")
GEN = os.path.join(I18N, "I18nTables.gen.h")
LANGS = os.path.join(I18N, "languages.txt")

MACROS = {"TR": False, "TRN": False, "TRC": True, "TRCN": True, "TRP": False}   # name -> has context
STRING_RE = re.compile(r'"(?:[^"\\]|\\.)*"')
CALL_RE = re.compile(r"\b(TRCN|TRC|TRN|TRP|TR)\s*\(")
# Like xgettext --keyword: in these files, these macros' first two arguments
# are texts (a literal, or nullptr). SettingsSchema.h's rows: label and hint.
KEYWORDS = {"SettingsSchema.h": re.compile(r"^\s*(IDX|SW|MAP|MAPB|MAPF|FLAGBIT)\s*\(", re.M)}
PLURALS = {"one": 2, "one01": 2, "slavic": 3, "east": 3, "czech": 3, "none": 1}
RULE_ENUM = {"one": "PL_ONE", "one01": "PL_ONE01", "slavic": "PL_SLAVIC", "east": "PL_EAST", "czech": "PL_CZECH", "none": "PL_NONE"}
FMT_RE = re.compile(r"%(?:%|[-+ #0]*(?:\d+|\*)?(?:\.(?:\d+|\*))?(?:hh|h|ll|l|z|j|t|L)?[diouxXeEfgGcspn])")


def fnv1a(data, h=2166136261):
    for b in data:
        h = ((h ^ b) * 16777619) & 0xFFFFFFFF
    return h


def key_bytes(ctx, msgid):
    k = msgid.encode("utf-8")
    return (ctx.encode("utf-8") + b"\x04" + k) if ctx is not None else k


# ── C string literals ────────────────────────────────────────────────────────

class ParseError(Exception):
    pass


def skip_ws(s, i):
    while i < len(s):
        if s[i] in " \t\r\n":
            i += 1
        elif s.startswith("//", i):
            j = s.find("\n", i)
            i = len(s) if j < 0 else j
        elif s.startswith("/*", i):
            j = s.find("*/", i + 2)
            i = len(s) if j < 0 else j + 2
        else:
            break
    return i


def read_c_literal(s, i):
    """s[i] == '"'. Returns (bytes, index after the closing quote)."""
    out = bytearray()
    i += 1
    while i < len(s):
        c = s[i]
        if c == '"':
            return bytes(out), i + 1
        if c == "\n":
            raise ParseError("newline in a string literal")
        if c != "\\":
            out += c.encode("utf-8")
            i += 1
            continue
        i += 1
        e = s[i]
        simple = {"n": 10, "t": 9, "r": 13, "a": 7, "b": 8, "f": 12, "v": 11,
                  "\\": 92, '"': 34, "'": 39, "?": 63}
        if e in simple:
            out.append(simple[e])
            i += 1
        elif e == "x":
            j = i + 1
            while j < len(s) and s[j] in "0123456789abcdefABCDEF":
                j += 1
            out.append(int(s[i + 1:j], 16) & 0xFF)
            i = j
        elif e in "01234567":
            j = i
            while j < len(s) and j < i + 3 and s[j] in "01234567":
                j += 1
            out.append(int(s[i:j], 8) & 0xFF)
            i = j
        else:
            raise ParseError("unknown escape \\" + e)
    raise ParseError("unterminated string literal")


def read_literals(s, i):
    """One or more adjacent literals ("a" "b"). Returns (bytes, index)."""
    i = skip_ws(s, i)
    if i >= len(s) or s[i] != '"':
        raise ParseError("expected a string literal")
    data = b""
    while i < len(s) and s[i] == '"':
        part, i = read_c_literal(s, i)
        data += part
        i = skip_ws(s, i)
    return data, i


def source_files():
    for d, dirs, files in os.walk(SRC):
        dirs[:] = sorted(x for x in dirs if x not in ("i18n", "fonts"))
        for f in sorted(files):
            if f.endswith((".h", ".cpp", ".c")):
                yield os.path.join(d, f)


def read_arg(s, i):
    """A keyword argument: literals -> (bytes, i); nullptr / NULL -> (None, i)."""
    i = skip_ws(s, i)
    for null in ("nullptr", "NULL"):
        if s.startswith(null, i):
            return None, skip_ws(s, i + len(null))
    return read_literals(s, i)


def extract_messages():
    """Returns {(ctx, msgid): [refs, plural]} in first-seen order, and the errors."""
    msgs = {}
    errors = []

    def add(ctx, msgid, ref, plural=None):
        e = msgs.setdefault((ctx, msgid), [[], None])
        e[0].append(ref)
        if plural is not None:
            if e[1] is not None and e[1] != plural:
                errors.append("%s: %r has two plurals, %r and %r" % (ref, msgid, e[1], plural))
            e[1] = plural

    for path in source_files():
        with open(path, encoding="utf-8") as fh:
            s = fh.read()
        rel = os.path.relpath(path, ROOT)
        kw = KEYWORDS.get(os.path.basename(path))
        for m in (kw.finditer(s) if kw else []):
            line = s.count("\n", 0, m.start()) + 1
            try:
                i = m.end()
                for _ in range(2):
                    data, i = read_arg(s, i)
                    if data:
                        add(None, data.decode("utf-8"), "%s:%d" % (rel, line))
                    if s[i] != ",":
                        raise ParseError("expected a second argument")
                    i += 1
            except (ParseError, UnicodeDecodeError, IndexError) as e:
                errors.append("%s:%d: %s(...): %s" % (rel, line, m.group(1), e))
        for m in CALL_RE.finditer(s):
            line = s.count("\n", 0, m.start()) + 1
            # Skip the macro's own definition and mentions in comments.
            ls = s.rfind("\n", 0, m.start()) + 1
            prefix = STRING_RE.sub("", s[ls:m.start()])   # a "//" in a text (a URL) is no comment
            if "#define" in prefix or "//" in prefix:
                continue
            try:
                ctx = None
                i = m.end()
                if MACROS[m.group(1)]:
                    c, i = read_literals(s, i)
                    if s[i] != ",":
                        raise ParseError("expected , after the context")
                    ctx = c.decode("utf-8")
                    i += 1
                data, i = read_literals(s, i)
                plural = None
                if m.group(1) == "TRP":
                    if s[i] != ",":
                        raise ParseError("expected , after the singular")
                    pdata, i = read_literals(s, i + 1)
                    if s[i] != ",":
                        raise ParseError("expected , after the plural")
                    plural = pdata.decode("utf-8")
                elif s[i] != ")":
                    raise ParseError("the text must be string literals only")
                msgid = data.decode("utf-8")
            except (ParseError, UnicodeDecodeError, IndexError) as e:
                errors.append("%s:%d: %s(...): %s" % (rel, line, m.group(1), e))
                continue
            if not msgid:
                errors.append("%s:%d: empty text" % (rel, line))
                continue
            add(ctx, msgid, "%s:%d" % (rel, line), plural)
    return msgs, errors


# ── PO files ─────────────────────────────────────────────────────────────────

def po_escape(text):
    out = text.replace("\\", "\\\\").replace('"', '\\"').replace("\t", "\\t")
    if "\n" in out and out != "\n":
        parts = out.split("\n")
        lines = [p + "\\n" for p in parts[:-1]] + ([parts[-1]] if parts[-1] else [])
        return '""\n' + "\n".join('"%s"' % l for l in lines)
    return '"%s"' % out.replace("\n", "\\n")


def po_unescape(body):
    out = []
    i = 0
    while i < len(body):
        c = body[i]
        if c == "\\" and i + 1 < len(body):
            e = body[i + 1]
            out.append({"n": "\n", "t": "\t", "r": "\r", '"': '"', "\\": "\\"}.get(e, e))
            i += 2
        else:
            out.append(c)
            i += 1
    return "".join(out)


class Entry:
    def __init__(self):
        self.ctx = None
        self.msgid = None
        self.plural = None    # msgid_plural
        self.msgstr = ""
        self.forms = []       # msgstr[k] of a plural
        self.comments = []    # translator comments "# ..." and "#. ..."
        self.refs = []
        self.flags = set()
        self.obsolete = False

    def key(self):
        return (self.ctx, self.msgid)


def parse_po(path):
    entries = []
    header = None
    cur = Entry()
    field = None

    def flush():
        nonlocal cur, header, field
        if cur.msgid is not None:
            if cur.msgid == "" and cur.ctx is None:
                header = cur
            else:
                entries.append(cur)
        cur = Entry()
        field = None

    with open(path, encoding="utf-8") as fh:
        lines = fh.read().split("\n")
    for raw in lines:
        line = raw.strip()
        obsolete = line.startswith("#~")
        if obsolete:
            line = line[2:].strip()
        if not line:
            flush()
            continue
        if line.startswith("#,"):
            cur.flags |= {f.strip() for f in line[2:].split(",") if f.strip()}
        elif line.startswith("#:"):
            cur.refs += line[2:].split()
        elif line.startswith("#") and not obsolete:
            cur.comments.append(raw)
        else:
            m = re.match(r'(msgctxt|msgid_plural|msgid|msgstr(?:\[(\d+)\])?)\s+"(.*)"$', line)
            if m:
                if m.group(1) in ("msgctxt", "msgid") and cur.msgid is not None:
                    flush()
                field = m.group(1)
                val = po_unescape(m.group(3))
                if field == "msgctxt":
                    cur.ctx = val
                elif field == "msgid":
                    cur.msgid = val
                elif field == "msgid_plural":
                    cur.plural = val
                elif m.group(2) is not None:
                    k = int(m.group(2))
                    while len(cur.forms) <= k:
                        cur.forms.append("")
                    cur.forms[k] = val
                    field = ("form", k)
                else:
                    cur.msgstr = val
                cur.obsolete = obsolete
            elif line.startswith('"') and field:
                val = po_unescape(line[1:-1])
                if field == "msgctxt":
                    cur.ctx += val
                elif field == "msgid":
                    cur.msgid += val
                elif field == "msgid_plural":
                    cur.plural += val
                elif isinstance(field, tuple):
                    cur.forms[field[1]] += val
                else:
                    cur.msgstr += val
    flush()
    return header, entries


def write_entry(fh, e, with_msgstr=True, nforms=2):
    for c in e.comments:
        fh.write(c + "\n")
    if e.refs and not e.obsolete:
        line = "#:"
        for r in e.refs:
            if len(line) + 1 + len(r) > 78 and line != "#:":
                fh.write(line + "\n")
                line = "#:"
            line += " " + r
        fh.write(line + "\n")
    flags = sorted(e.flags)
    if flags:
        fh.write("#, " + ", ".join(flags) + "\n")
    p = "#~ " if e.obsolete else ""
    if e.ctx is not None:
        fh.write(p + "msgctxt " + po_escape(e.ctx) + "\n")
    fh.write(p + "msgid " + po_escape(e.msgid).replace("\n", "\n" + p) + "\n")
    if e.plural is not None:
        fh.write(p + "msgid_plural " + po_escape(e.plural).replace("\n", "\n" + p) + "\n")
        for k in range(nforms):
            f = e.forms[k] if with_msgstr and k < len(e.forms) else ""
            fh.write(p + "msgstr[%d] " % k + po_escape(f).replace("\n", "\n" + p) + "\n")
        fh.write("\n")
        return
    fh.write(p + "msgstr " + po_escape(e.msgstr if with_msgstr else "").replace("\n", "\n" + p) + "\n\n")


POT_HEADER = '''# Solo firmware UI texts. Made by `python3 tools/i18n.py extract`: do not edit.
msgid ""
msgstr ""
"Content-Type: text/plain; charset=UTF-8\\n"

'''


def read_langs():
    langs = []
    with open(LANGS, encoding="utf-8") as fh:
        for line in fh:
            line = line.split("#", 1)[0].strip()
            if not line:
                continue
            lid, code, rule, name = line.split(None, 3)
            if rule not in PLURALS:
                raise SystemExit("languages.txt: unknown plural rule %r" % rule)
            langs.append((int(lid), code, rule, name))
    return langs


def cmd_extract(check=False):
    msgs, errors = extract_messages()
    for e in errors:
        print("error: " + e, file=sys.stderr)
    if errors:
        return 1
    pot_entries = []
    for (ctx, msgid), (refs, plural) in msgs.items():
        e = Entry()
        e.ctx, e.msgid, e.refs, e.plural = ctx, msgid, refs, plural
        if FMT_RE.search(msgid.replace("%%", "")):
            e.flags.add("c-format")
        pot_entries.append(e)
    pot_entries.sort(key=lambda e: (e.refs[0].rsplit(":", 1)[0], int(e.refs[0].rsplit(":", 1)[1])))

    import io
    buf = io.StringIO()
    buf.write(POT_HEADER)
    for e in pot_entries:
        write_entry(buf, e, with_msgstr=False)
    new_pot = buf.getvalue()
    stale = []
    old = open(POT, encoding="utf-8").read() if os.path.exists(POT) else ""
    if old != new_pot:
        stale.append(POT)
        if not check:
            with open(POT, "w", encoding="utf-8") as fh:
                fh.write(new_pot)

    for lid, code, rule, name in read_langs():
        nforms = PLURALS[rule]
        path = os.path.join(PO_DIR, code + ".po")
        if os.path.exists(path):
            header, old_entries = parse_po(path)
        else:
            header, old_entries = None, []
        by_key = {e.key(): e for e in old_entries}
        out = io.StringIO()
        if header is not None:
            for c in header.comments:
                out.write(c + "\n")
            out.write('msgid ""\nmsgstr ' + po_escape(header.msgstr) + "\n\n")
        else:
            out.write("# %s translation of the solo firmware UI.\n" % name)
            out.write('msgid ""\nmsgstr ""\n"Language: %s\\n"\n"Content-Type: text/plain; charset=UTF-8\\n"\n\n' % code)
        used = set()
        for p in pot_entries:
            e = Entry()
            e.ctx, e.msgid, e.refs, e.flags, e.plural = p.ctx, p.msgid, p.refs, set(p.flags), p.plural
            o = by_key.get(p.key())
            if o is not None:
                e.msgstr, e.forms, e.comments = o.msgstr, o.forms, o.comments
                e.flags |= o.flags & {"fuzzy"}
                if o.obsolete or o.plural != p.plural:   # back from obsolete, or the plural changed
                    e.flags.add("fuzzy")
                used.add(p.key())
            write_entry(out, e, nforms=nforms)
        for o in old_entries:   # keep dropped translations as #~ for a while
            if o.key() not in used and (o.msgstr or any(o.forms)):
                o.obsolete = True
                o.refs = []
                write_entry(out, o, nforms=nforms)
        new_po = out.getvalue().rstrip("\n") + "\n"
        old_po = open(path, encoding="utf-8").read() if os.path.exists(path) else ""
        if old_po != new_po:
            stale.append(path)
            if not check:
                with open(path, "w", encoding="utf-8") as fh:
                    fh.write(new_po)
    if check and stale:
        for p in stale:
            print("stale: " + os.path.relpath(p, ROOT) + " (run tools/i18n.py extract)", file=sys.stderr)
        return 1
    if not check:
        print("%d texts from the sources" % len(pot_entries))
    return 0


# ── The C++ tables ───────────────────────────────────────────────────────────

def c_literal(data):
    out = []
    for b in data:
        if b == 0x22:
            out.append('\\"')
        elif b == 0x5C:
            out.append("\\\\")
        elif b == 0x3F:
            out.append("\\?")
        elif 0x20 <= b < 0x7F:
            out.append(chr(b))
        else:
            out.append("\\%03o" % b)   # three digits: never runs into the next one
    return '"' + "".join(out) + '"'


def formats(s):
    return [f for f in FMT_RE.findall(s) if f != "%%"]


def language_rows(errors):
    """[(lid, code, rule, name, rows, done, total)]: each language's sorted (hash, [texts]) rows."""
    msgs, errs = extract_messages()
    errors += errs
    keys = {}
    for (ctx, msgid) in msgs:
        h = fnv1a(key_bytes(ctx, msgid))
        if h in keys and keys[h] != (ctx, msgid):
            errors.append("hash collision: %r and %r -- add a context to one" % (keys[h], (ctx, msgid)))
        keys[h] = (ctx, msgid)
    langs = []
    for lid, code, rule, name in read_langs():
        nforms = PLURALS[rule]
        path = os.path.join(PO_DIR, code + ".po")
        if not os.path.exists(path):
            continue
        _, entries = parse_po(path)
        rows = []
        total = done = 0
        for e in entries:
            if e.obsolete:
                continue
            total += 1
            if "fuzzy" in e.flags or e.key() not in msgs:
                continue
            if e.plural is not None:
                texts = e.forms[:nforms]
                if len(texts) < nforms or not all(texts):
                    continue
                if e.plural != msgs[e.key()][1]:
                    continue
                bad = [t for t in texts if formats(t) != formats(e.plural)]
                if bad:
                    errors.append("%s.po: %r: the forms' %%-formats differ from %s" % (code, e.msgid, formats(e.plural)))
                    continue
            else:
                if not e.msgstr:
                    continue
                if formats(e.msgid) != formats(e.msgstr):
                    errors.append("%s.po: %r: the translation's %%-formats %s differ from %s"
                                  % (code, e.msgid, formats(e.msgstr), formats(e.msgid)))
                    continue
                if e.msgstr == e.msgid:
                    done += 1
                    continue   # same as English: no row needed
                texts = [e.msgstr]
            rows.append((fnv1a(key_bytes(e.ctx, e.msgid)), texts))
            done += 1
        rows.sort(key=lambda r: r[0])
        langs.append((lid, code, rule, name, rows, done, total))
    return langs


def build_tables():
    """Returns (header text, errors, stats)."""
    errors = []
    out = ["// Made by `python3 tools/i18n.py compile` from i18n/po/*.po: do not edit.",
           "#pragma once", "", "namespace i18n {", "namespace gen {", ""]
    tails = []
    stats = []
    for lid, code, rule, name, rows, done, total in language_rows(errors):
        pool = b""
        offs = []
        lits = []
        for h, texts in rows:
            data = b"".join(t.encode("utf-8") + b"\0" for t in texts)
            offs.append(len(pool))
            pool += data
            lits.append(c_literal(data))
        guard = "SOLO_LANG_" + code.upper().replace("-", "_")
        fn = "lang_" + code.replace("-", "_")
        out.append("#if defined(%s)" % guard)
        out.append("inline const Lang* %s() {" % fn)
        if rows:
            out.append("  static const uint32_t H[] = {")
            for i in range(0, len(rows), 6):
                out.append("    " + " ".join("0x%08Xu," % h for h, _ in rows[i:i + 6]))
            out.append("  };")
            out.append("  static const uint32_t O[] = {")
            for i in range(0, len(offs), 10):
                out.append("    " + " ".join("%d," % o for o in offs[i:i + 10]))
            out.append("  };")
            out.append("  static const char T[] =")
            for l in lits:
                out.append("    " + l)
            out.append("    ;")
            out.append('  static const Lang L = { %d, "%s", %s, %d, H, O, T, %s, sizeof(T) - 1, nullptr };'
                       % (lid, code, c_literal(name.encode("utf-8")), len(rows), RULE_ENUM[rule]))
        else:
            out.append('  static const Lang L = { %d, "%s", %s, 0, nullptr, nullptr, "", %s, 0, nullptr };'
                       % (lid, code, c_literal(name.encode("utf-8")), RULE_ENUM[rule]))
        out.append("  return &L;")
        out.append("}")
        C = code.upper().replace("-", "_")
        out.append("#define I18N_GEN_%s , ::i18n::gen::%s()" % (C, fn))
        out.append("#define I18N_GEN_ID_%s , %d" % (C, lid))
        out.append("#define I18N_GEN_HAS_%s + 1" % C)
        out.append("#else")
        out.append("#define I18N_GEN_%s" % C)
        out.append("#define I18N_GEN_ID_%s" % C)
        out.append("#define I18N_GEN_HAS_%s" % C)
        out.append("#endif")
        out.append("")
        tails.append("I18N_GEN_%s" % code.upper().replace("-", "_"))
        stats.append((code, done, total, len(pool) + 8 * len(rows)))
    out += ["}  // namespace gen", "}  // namespace i18n", "",
            "#define I18N_GEN_LANGS " + " ".join(tails),
            "#define I18N_GEN_IDS " + " ".join(t.replace("I18N_GEN_", "I18N_GEN_ID_") for t in tails),
            "// The number of languages besides English in this build.",
            "#define I18N_HAS_LANGS (0 " + " ".join(t.replace("I18N_GEN_", "I18N_GEN_HAS_") for t in tails) + ")", ""]
    return "\n".join(out), errors, stats


def cmd_compile(check=False):
    text, errors, stats = build_tables()
    for e in errors:
        print("error: " + e, file=sys.stderr)
    if errors:
        return 1
    old = open(GEN, encoding="utf-8").read() if os.path.exists(GEN) else ""
    if old != text:
        if check:
            print("stale: " + os.path.relpath(GEN, ROOT) + " (run tools/i18n.py compile)", file=sys.stderr)
            return 1
        with open(GEN, "w", encoding="utf-8") as fh:
            fh.write(text)
    if not check:
        for code, n, total, size in stats:
            print("%s: %d/%d translated, %d bytes of flash" % (code, n, total, size))
    return 0


RULE_INDEX = ["one", "one01", "slavic", "east", "czech", "none"]   # i18n/I18n.h's PluralRule, in order
PACK_SLOT = 128 * 1024   # i18n/LangPack.h's SLOT_SIZE: the largest pack


LFS_BLOCK = 4096   # the LittleFS block of nRF52's QSPI flash, where a pack is a file


# ── Do the texts fit where they are written? ─────────────────────────────────

FILL_RE = re.compile(r"\b(snprintf|textfit::fmt|textfit::copy)\(")
# Texts to a computer, or a log: a cut inside a letter bothers nobody there.
RAW_OK = ("SettingsCli.h", "MyMeshCli.h", "MyMeshBackup.h", "CoverageRecorder.h", "TestHooks.h", "TestCommands.h", "CrashLog.h", "TextFit.h")
SPEC_RE = re.compile(r"%([-+ #0]*)(\d+|\*)?(?:\.(\d+|\*))?(?:hh|h|ll|l|z|j|t|L)?([diouxXeEfgGcsp%])")
CHAR_DECL_RE = re.compile(r"\bchar\s+([^;(){}]*\[[^;(){}]*)[;=]")
SAME_SIZE_RE = re.compile(r"\bchar\s+(\w+)\[sizeof\((\w+)\)\]")   # char text[sizeof(_alert)]
UNKNOWN_TEXT, UNKNOWN_NUMBER = 5, 3   # a %s nobody can tell the length of; a %d


def call_args(s, i):
    """s[i] just past the opening parenthesis: the call's arguments as text."""
    args, depth, start = [], 0, i
    while i < len(s):
        c = s[i]
        if c == '"':
            _, i = read_c_literal(s, i)
            continue
        if c == "'":
            i += 4 if s[i + 1] == "\\" else 3
            continue
        if c in "([{":
            depth += 1
        elif c in ")]}":
            if not depth:
                args.append(s[start:i])
                return args
            depth -= 1
        elif c == "," and not depth:
            args.append(s[start:i])
            start = i + 1
        i += 1
    raise ParseError("unterminated call")


def texts_in(expr, longest):
    """The string literals of an expression, each in every language: [(text, bytes)]."""
    out, i = [], 0
    while True:
        i = expr.find('"', i)
        if i < 0:
            return out
        head = expr[:i].rstrip()
        try:
            data, i = read_literals(expr, i)
        except ParseError:
            return out
        if re.search(r"(?:==|!=|strcmp\([^()]*,|TRCN?\()$", head):   # compared with, or a context
            continue
        text = data.decode("utf-8", "replace")
        out += longest.get(text, [text]) if re.search(r"TR[PCN]*\((?:[^()]*,)?$", head) else [text]


def length(fmt, args):
    """About how many bytes a format fills: numbers and names taken short, translated words as they are."""
    n, last, k = 0, 0, 0
    for m in SPEC_RE.finditer(fmt):
        n += len(fmt[last:m.start()].encode())
        last = m.end()
        flags, width, prec, kind = m.groups()
        if kind == "%":
            n += 1
            continue
        k += (width == "*") + (prec == "*")
        known = args[k] if k < len(args) else None
        k += 1
        if kind == "s":
            w = max((len(t.encode()) for t in known), default=0) if known else UNKNOWN_TEXT
            if prec and prec != "*":
                w = min(w, int(prec))
        elif kind == "c":
            w = 1
        elif kind in "eEfgG":
            w = 2 + (1 + int(prec) if prec not in (None, "*", "0") else 0)
        else:
            w = int(width) if width and width != "*" and "0" in flags else UNKNOWN_NUMBER
        n += max(w, int(width) if width and width != "*" else 0)
    return n + len(fmt[last:].encode())


def tight_buffers():
    """Translated texts longer than the buffer they are written into (cut in one language and not in another),
    and texts written with a plain snprintf, which cuts in the middle of a letter."""
    longest = {}
    for _, code, _, _ in read_langs():
        path = os.path.join(PO_DIR, code + ".po")
        if os.path.exists(path):
            for e in parse_po(path)[1]:
                if not e.obsolete:
                    longest.setdefault(e.msgid, [e.msgid]).extend([t for t in ([e.msgstr] if e.plural is None else e.forms + [e.plural]) if t])
    sources, sizes_of = [], {}
    for path in source_files():
        with open(path, encoding="utf-8") as fh:
            s = fh.read()
        decls = {}
        for m in CHAR_DECL_RE.finditer(s):
            for name, size in re.findall(r"(\w+)\[(\d+)\]", m.group(1)):
                decls.setdefault(name, []).append((m.start(), int(size)))
                sizes_of.setdefault(name, set()).add(int(size))
        sources.append((path, s, decls))
    out = []
    for path, s, decls in sources:
        rel = os.path.relpath(path, ROOT)
        for m in SAME_SIZE_RE.finditer(s):   # the other one may be a member, declared in another file
            if m.group(2) in sizes_of:
                decls.setdefault(m.group(1), []).append((m.start(), min(sizes_of[m.group(2)])))
        for name in decls:
            decls[name].sort()
        for m in FILL_RE.finditer(s):
            try:
                a = [x.strip() for x in call_args(s, m.end())]
            except (ParseError, IndexError):
                continue
            if len(a) < 3:
                continue
            where = "%s:%d: " % (rel, s.count("\n", 0, m.start()) + 1)
            shown = re.search(r"\bTR[PC]?\(|\btrc?\(", ",".join(a[2:])) or re.search(r"%\.\d+s", a[2])
            if m.group(1) == "snprintf" and shown and os.path.basename(path) not in RAW_OK:
                out.append(where + "a text for the screen: textfit::fmt, not snprintf")
            if a[1] != "sizeof(%s)" % a[0] or "TR" not in ",".join(a[2:]):
                continue
            if m.group(1) == "textfit::copy":
                a.insert(2, '"%s"')
            sizes = decls.get(re.split(r"\.|->", a[0])[-1])
            if not sizes:
                continue
            before = [n for at, n in sizes if at < m.start()]
            size = before[-1] if before else min(n for _, n in sizes)
            args = [texts_in(x, longest) for x in a[3:]]
            need, text = max(((length(f, args), f) for f in texts_in(a[2], longest)), default=(0, ""))
            if need >= size:
                out.append(where + "%s[%d] is too small, about %d bytes: %r" % (a[0], size, need + 1, text))
    return out


def lfs_block_starts(limit):
    """Where each block's data starts in a LittleFS file, up to limit: block
    i > 0 begins with ctz(i) + 1 pointers of its own (littlefs's CTZ list)."""
    starts, at, i = [0], LFS_BLOCK, 1
    while at < limit:
        starts.append(at)
        at += LFS_BLOCK - 4 * (((i & -i).bit_length() - 1) + 1)
        i += 1
    return starts


def paged_pool(rows, base):
    """The texts, one after another, with none crossing a block of the file it lies in (the
    pack at 0, its text at base): padded with NULs to the next block where one
    would. nRF52 reads a pack where its file lies, a block at a time; ESP32
    reads the padding as nothing."""
    starts = lfs_block_starts(base + 2 * PACK_SLOT)
    pool, offs, k = bytearray(), [], 0
    for h, texts in rows:
        data = b"".join(t.encode("utf-8") + b"\0" for t in texts)
        pos = base + len(pool)
        while k < len(starts) and starts[k] <= pos:
            k += 1
        if k < len(starts) and pos + len(data) > starts[k]:
            pool += bytes(starts[k] - pos)
        offs.append(len(pool))
        pool += data
    return bytes(pool), offs


def make_pack(lid, code, rule, name, rows, stamp):
    """The pack's bytes (i18n/LangPack.h has the layout)."""
    pool, offs = paged_pool(rows, 64 + 8 * len(rows))
    code_b, name_b = code.encode("utf-8"), name.encode("utf-8")
    if len(code_b) > 7 or len(name_b) > 31:
        raise SystemExit("%s: code or name too long for the pack header" % code)
    body = struct.pack("<BBBBII8s32s", 1, lid, RULE_INDEX.index(rule), 0, len(rows), stamp, code_b, name_b)
    body += struct.pack("<%dI" % len(rows), *[h for h, _ in rows])
    body += struct.pack("<%dI" % len(offs), *offs)
    body += pool
    size = 12 + len(body)   # magic, crc, size, then the rest
    tail = struct.pack("<I", size) + body
    return b"SLNG" + struct.pack("<I", zlib.crc32(tail) & 0xFFFFFFFF) + tail


def cmd_pack(args):
    out_dir = os.path.join(ROOT, "build", "i18n")
    if args[:1] == ["-o"] and len(args) > 1:
        out_dir, args = args[1], args[2:]
    errors = []
    langs = language_rows(errors)
    for e in errors:
        print("error: " + e, file=sys.stderr)
    if errors:
        return 1
    wanted = set(args)
    unknown = wanted - {l[1] for l in langs}
    if unknown:
        print("error: no po/%s.po" % ", po/".join(sorted(unknown)), file=sys.stderr)
        return 1
    os.makedirs(out_dir, exist_ok=True)
    stamp = int(os.environ.get("SOURCE_DATE_EPOCH", time.time()))
    for lid, code, rule, name, rows, done, total in langs:
        if wanted and code not in wanted:
            continue
        data = make_pack(lid, code, rule, name, rows, stamp)
        if len(data) > PACK_SLOT:
            print("error: %s: the pack is %d bytes, over the %d a device holds" % (code, len(data), PACK_SLOT), file=sys.stderr)
            return 1
        path = os.path.join(out_dir, "lang-%s.bin" % code)
        with open(path, "wb") as fh:
            fh.write(data)
        print("%s: %d/%d translated, %d bytes -> %s" % (code, done, total, len(data), os.path.relpath(path, ROOT)))
    return 0


def cmd_stats():
    _, errors, stats = build_tables()
    for e in errors:
        print("error: " + e, file=sys.stderr)
    for code, n, total, size in stats:
        pct = 100.0 * n / total if total else 0
        print("%-6s %5d/%-5d %5.1f%%  %6d bytes" % (code, n, total, pct, size))
    return 1 if errors else 0


def cmd_fits():
    bad = tight_buffers()
    for b in bad:
        print("error: " + b, file=sys.stderr)
    return 1 if bad else 0


def main():
    cmd = sys.argv[1] if len(sys.argv) > 1 else ""
    if cmd == "extract":
        return cmd_extract()
    if cmd == "compile":
        return cmd_compile()
    if cmd == "check":
        return cmd_extract(check=True) or cmd_compile(check=True) or cmd_fits()
    if cmd == "stats":
        return cmd_stats()
    if cmd == "pack":
        return cmd_pack(sys.argv[2:])
    print(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main())
