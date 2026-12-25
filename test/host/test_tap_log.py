#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# S556 round P2: no password in the tap log. The shell prints "[tap] x,y" for every tap (and for
# drags, flicks, toast/sheet dismissals and tap-aways). While a password keyboard is open, a key tap's
# coordinate plus the known keyboard layout reveals the typed password in the USB log. The rule is:
#   * om::tapLogMasked() is true while ANY password keyboard is open (Settings Wi-Fi passphrase,
#     RPTR Manage/Admin password, Ping password);
#   * every coordinate-printing "[tap]" line is in the else branch of a positive tapLogMasked()
#     guard whose true branch prints "[tap] (password keyboard)" with NO coordinates;
#   * the CardKB key-code line ("[kb] ignored code 0x%02X") is masked the same way;
#   * coordinates stay for every other screen (the helper is false there).
#
# A source scan, like test_est397.py: the point is that no new coordinate [tap] line can slip in
# unguarded, and the guard itself cannot be weakened silently. Negative controls below prove the
# matcher catches the unsafe shapes.
#
# Run it alone against another tree with `python3 test_tap_log.py /path/to/tree`.
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
FAIL = 0

SERIAL_CALL = re.compile(r"Serial\.(?:printf|println)\s*\(")
COORD_FMT = re.compile(
    r"%[-+ #0]*\d*(?:\.\d+)?[diu]\s*,\s*%[-+ #0]*\d*(?:\.\d+)?[diu]")
HEX_FMT = re.compile(r"%[-+ #0]*\d*[Xx]")
MASK_MARK = "(password keyboard)"


def fail(msg):
    global FAIL
    print("FAIL", msg)
    FAIL += 1


# ------------------------------------------------------------------------------------------ scanning
def strip_comments(text):
    """Replace // and /* */ comments with spaces, keeping strings and positions/newlines."""
    out = list(text)
    i = 0
    n = len(text)
    while i < n:
        c = text[i]
        if c == '"':
            i += 1
            while i < n:
                if text[i] == "\\":
                    i += 2
                    continue
                if text[i] == '"':
                    i += 1
                    break
                i += 1
        elif c == "'":
            i += 1
            while i < n:
                if text[i] == "\\":
                    i += 2
                    continue
                if text[i] == "'":
                    i += 1
                    break
                i += 1
        elif text.startswith("//", i):
            j = text.find("\n", i)
            if j < 0:
                j = n
            for k in range(i, j):
                if out[k] != "\n":
                    out[k] = " "
            i = j
        elif text.startswith("/*", i):
            j = text.find("*/", i + 2)
            if j < 0:
                j = n
            for k in range(i, j):
                if out[k] != "\n":
                    out[k] = " "
            i = j
        else:
            i += 1
    return "".join(out)


def mask_literals(cleaned):
    """Blank string/character literal contents (same length/newlines) so braces and parens in text
    never confuse the structural scan."""
    out = list(cleaned)
    i = 0
    n = len(cleaned)
    while i < n:
        c = cleaned[i]
        if c in "\"'":
            quote = c
            out[i] = " "
            j = i + 1
            while j < n:
                if cleaned[j] == "\\":
                    out[j] = " "
                    if j + 1 < n:
                        out[j + 1] = " "
                    j += 2
                    continue
                if cleaned[j] == quote:
                    out[j] = " "
                    j += 1
                    break
                if cleaned[j] != "\n":
                    out[j] = " "
                j += 1
            i = j
        else:
            i += 1
    return "".join(out)


def serial_statements(text, cleaned, code):
    """Every Serial.printf/println call: (start, line, original statement, code statement)."""
    for m in SERIAL_CALL.finditer(code):
        open_idx = m.end() - 1
        depth = 0
        i = open_idx
        while i < len(code):
            ch = code[i]
            if ch == "(":
                depth += 1
            elif ch == ")":
                depth -= 1
                if depth == 0:
                    i += 1
                    break
            i += 1
        start, end = m.start(), i
        yield start, text.count("\n", 0, start) + 1, cleaned[start:end], code[start:end]


def first_arg_format(orig_stmt, code_stmt):
    """The format literals of the first argument (Serial.printf/println's format string)."""
    open_idx = code_stmt.find("(")
    if open_idx < 0:
        return ""
    depth = 0
    arg_start = open_idx + 1
    arg_end = len(code_stmt)
    for i in range(open_idx + 1, len(code_stmt)):
        ch = code_stmt[i]
        if ch in "([{":
            depth += 1
        elif ch in ")]}":
            if depth == 0:
                arg_end = i
                break
            depth -= 1
        elif ch == "," and depth == 0:
            arg_end = i
            break
    arg = orig_stmt[arg_start:arg_end]
    return "".join(re.findall(r'"((?:[^"\\\n]|\\.)*)"', arg))


def classify(orig_stmt, code_stmt):
    fmt = first_arg_format(orig_stmt, code_stmt)
    if "[tap]" in fmt:
        if COORD_FMT.search(fmt):
            return "tap_coord"
        if MASK_MARK in fmt:
            return "tap_masked"
        return "tap_other"
    if "[touch]" in fmt:
        # S556 P3-9: the board's one-time touch-clamp diagnostic also carries coordinates.
        if COORD_FMT.search(fmt):
            return "touch_coord"
        if MASK_MARK in fmt:
            return "touch_masked"
        return "touch_other"
    if "[kb] ignored code" in fmt:
        if HEX_FMT.search(fmt):
            return "kb_code"
        if MASK_MARK in fmt:
            return "kb_masked"
        return "kb_other"
    return None


# ------------------------------------------------------------------------------------------ structure
CONTROL = {"if", "for", "while", "switch", "catch"}


def prev_nonws(code, i):
    while i >= 0 and code[i].isspace():
        i -= 1
    return i


def matching_open_brace(code, close):
    depth = 0
    for i in range(close, -1, -1):
        if code[i] == "}":
            depth += 1
        elif code[i] == "{":
            depth -= 1
            if depth == 0:
                return i
    return -1


def matching_close_brace(code, open_idx):
    depth = 0
    for i in range(open_idx, len(code)):
        if code[i] == "{":
            depth += 1
        elif code[i] == "}":
            depth -= 1
            if depth == 0:
                return i
    return -1


def matching_open_paren(code, close):
    depth = 0
    for i in range(close, -1, -1):
        if code[i] == ")":
            depth += 1
        elif code[i] == "(":
            depth -= 1
            if depth == 0:
                return i
    return -1


def keyword_before_paren(code, open_paren):
    k = prev_nonws(code, open_paren - 1)
    end = k + 1
    while k >= 0 and (code[k].isalnum() or code[k] == "_"):
        k -= 1
    return code[k + 1:end]


def enclosing_block_open(code, pos):
    depth = 0
    for i in range(pos - 1, -1, -1):
        c = code[i]
        if c == "}":
            depth += 1
        elif c == "{":
            if depth == 0:
                return i
            depth -= 1
    return -1


def enclosing_function_open(code, pos):
    """The opening brace of the function whose body contains pos (innermost non-control block)."""
    depth = 0
    for i in range(pos - 1, -1, -1):
        c = code[i]
        if c == "}":
            depth += 1
        elif c == "{":
            if depth == 0:
                k = prev_nonws(code, i - 1)
                if k >= 0 and code[k] == ")":
                    op = matching_open_paren(code, k)
                    if op >= 0 and keyword_before_paren(code, op) not in CONTROL:
                        return i
                # keep walking outward
            else:
                depth -= 1
    return -1


def find_if_before_else(code, else_start):
    """The if whose braced true block ends just before else_start: (cond, true_open, true_close)."""
    j = prev_nonws(code, else_start - 1)
    if j < 0 or code[j] != "}":
        return None
    true_open = matching_open_brace(code, j)
    if true_open < 0:
        return None
    k = prev_nonws(code, true_open - 1)
    if k < 0 or code[k] != ")":
        return None
    cond_open = matching_open_paren(code, k)
    if cond_open < 0 or keyword_before_paren(code, cond_open) != "if":
        return None
    return code[cond_open + 1:k].strip(), true_open, j


def guard_for(code, pos):
    """The immediate braced if/else branch containing pos, or None.

    Returns (kind, cond, body_open, body_close) where kind is 'if' (the true branch of an if) or
    'else' (the else branch of an if/else).
    """
    open_brace = enclosing_block_open(code, pos)
    if open_brace < 0:
        return None
    k = prev_nonws(code, open_brace - 1)
    if k >= 3 and code[k - 3:k + 1] == "else":
        b4 = k - 4
        if b4 < 0 or not (code[b4].isalnum() or code[b4] == "_"):
            pair = find_if_before_else(code, k - 3)
            if pair is not None:
                cond, true_open, true_close = pair
                return "else", cond, true_open, true_close
    if k >= 0 and code[k] == ")":
        cond_open = matching_open_paren(code, k)
        if cond_open >= 0 and keyword_before_paren(code, cond_open) == "if":
            return "if", code[cond_open + 1:k].strip(), open_brace, matching_close_brace(code, open_brace)
    return None


def has_mask_decl(code, pos, name):
    """True when `const bool <name> = tapLogMasked();` is in the same function before pos."""
    func_open = enclosing_function_open(code, pos)
    if func_open < 0:
        return False
    pat = re.compile(
        r"\bconst\s+bool\s+" + re.escape(name) +
        r"\s*=\s*(?:om\s*::\s*)?tapLogMasked\s*\(\s*\)\s*;")
    return pat.search(code, func_open, pos) is not None


def is_positive_mask_cond(code, cond, pos):
    c = re.sub(r"\s+", "", cond)
    if c in ("tapLogMasked()", "om::tapLogMasked()"):
        return True
    m = re.fullmatch(r"([A-Za-z_]\w*)", c)
    return bool(m and has_mask_decl(code, pos, m.group(1)))


# ---------------------------------------------------------------------------------------- the check
def check_logs(rel, text):
    """Every coordinate [tap] / key-code line must sit in the else of a positive mask guard whose
    true branch prints the masked line with no coordinates. Returns (problems, counts, tap_total)."""
    problems = []
    cleaned = strip_comments(text)
    code = mask_literals(cleaned)
    stmts = []
    for start, line, orig, cod in serial_statements(text, cleaned, code):
        kind = classify(orig, cod)
        if kind is not None:
            stmts.append((start, line, orig, kind))
    counts = {"tap_coord": 0, "tap_masked": 0, "touch_coord": 0, "touch_masked": 0,
              "kb_code": 0, "kb_masked": 0}
    for _s, _l, _o, kind in stmts:
        counts[kind] = counts.get(kind, 0) + 1

    def body_kinds(open_idx, close_idx):
        return [x[3] for x in stmts if open_idx < x[0] < close_idx]

    mask_for = {"tap_coord": "tap_masked", "touch_coord": "touch_masked", "kb_code": "kb_masked"}
    for start, line, orig, kind in stmts:
        if kind in ("tap_other", "touch_other", "kb_other"):
            continue
        if kind in mask_for:
            g = guard_for(code, start)
            if g is None or g[0] != "else":
                problems.append(
                    f"{rel}:{line}: coordinate/key-code line is reachable without the mask check "
                    f"(must be in the else branch of a tapLogMasked() guard): {orig.splitlines()[0].strip()}")
                continue
            _kind, cond, true_open, true_close = g
            if not is_positive_mask_cond(code, cond, start):
                problems.append(
                    f"{rel}:{line}: guard condition is not a positive tapLogMasked() test "
                    f"({cond!r})")
                continue
            kinds = body_kinds(true_open, true_close)
            want_mask = mask_for[kind]
            if want_mask not in kinds:
                problems.append(
                    f"{rel}:{line}: the masked branch has no {want_mask} line")
            if kind in kinds:
                problems.append(
                    f"{rel}:{line}: a coordinate/key-code line is inside the masked branch")
        else:   # tap_masked, touch_masked or kb_masked
            g = guard_for(code, start)
            if g is None or g[0] != "if":
                problems.append(
                    f"{rel}:{line}: masked line is not in the true branch of a tapLogMasked() guard: "
                    f"{orig.splitlines()[0].strip()}")
                continue
            _kind, cond, _bo, _bc = g
            if not is_positive_mask_cond(code, cond, start):
                problems.append(
                    f"{rel}:{line}: masked line is not guarded by a positive tapLogMasked() test")
    return problems, counts, len(stmts)


# ------------------------------------------------------------------------------------- source checks
def extract_body(text, open_idx):
    close = matching_close_brace(text, open_idx)
    return text[open_idx + 1:close] if close >= 0 else ""


def check_sources(root):
    src = root / "src"
    tap_h = (src / "tap_log.h").read_text(encoding="utf-8") if (src / "tap_log.h").exists() else ""
    main_cpp = (src / "main.cpp").read_text(encoding="utf-8")
    chat_h = (src / "ui/chat_layout.h").read_text(encoding="utf-8")
    chat_cpp = (src / "ui/chat_layout.cpp").read_text(encoding="utf-8")
    rptr_h = (src / "screens/rptr_tab.h").read_text(encoding="utf-8")
    rptr_cpp = (src / "screens/rptr_tab.cpp").read_text(encoding="utf-8")
    nodes_cpp = (src / "screens/nodes_tab.cpp").read_text(encoding="utf-8")
    settings_cpp = (src / "ui/screen_settings.cpp").read_text(encoding="utf-8")
    main_code = mask_literals(strip_comments(main_cpp))
    chat_code = mask_literals(strip_comments(chat_cpp))
    rptr_code = mask_literals(strip_comments(rptr_cpp))

    if "bool tapLogMasked();" not in tap_h:
        fail("tap_log.h: bool tapLogMasked() is not declared")
        return

    m = re.search(r"\bbool\s+om\s*::\s*tapLogMasked\s*\(\s*\)\s*\{", main_code)
    if not m:
        fail("main.cpp: om::tapLogMasked() is not defined")
    else:
        body = extract_body(main_code, m.end() - 1)
        for needle in ("keyboardFieldPassword(settingsEditField(), true)",
                       "nodes_tab::pingPwOpen()",
                       "rptr_tab::keyboardPassword()"):
            if needle not in body:
                fail(f"main.cpp: tapLogMasked() does not cover {needle}")

    if "bool keyboardFieldPassword(KeyboardField field, bool secret);" not in chat_h:
        fail("ui/chat_layout.h: keyboardFieldPassword() is not declared")
    m = re.search(r"\bbool\s+keyboardFieldPassword\s*\([^)]*\)\s*\{", chat_code)
    if not m:
        fail("ui/chat_layout.cpp: keyboardFieldPassword() is not defined")
    else:
        body = extract_body(chat_code, m.end() - 1)
        if not re.search(r"if\s*\(\s*field\s*==\s*KeyboardField::RptrPassword\s*\)\s*return\s+true\s*;", body):
            fail("ui/chat_layout.cpp: RptrPassword is not always a password field")
        if not re.search(r"return\s+field\s*==\s*KeyboardField::WifiPassword\s*&&\s*secret\s*;", body):
            fail("ui/chat_layout.cpp: WifiPassword must be a password field only when secret is on")

    # Accent logs print typed characters; password fields must never offer accents.
    m = re.search(r"\bbool\s+keyboardAccents\s*\(\s*KeyboardField\s+field\s*\)\s*\{", chat_code)
    if not m:
        fail("ui/chat_layout.cpp: keyboardAccents() is not defined")
    else:
        body = extract_body(chat_code, m.end() - 1)
        for field in ("WifiPassword", "RptrPassword"):
            if re.search(r"field\s*!=\s*KeyboardField::" + field, body) is None:
                fail(f"ui/chat_layout.cpp: keyboardAccents() does not exclude {field}")

    if "bool keyboardPassword();" not in rptr_h:
        fail("screens/rptr_tab.h: keyboardPassword() is not declared")
    m = re.search(r"\bbool\s+keyboardPassword\s*\(\s*\)\s*\{", rptr_code)
    if not m:
        fail("screens/rptr_tab.cpp: keyboardPassword() is not defined")
    else:
        body = extract_body(rptr_code, m.end() - 1)
        for needle in ("!g_rptrOsk", "keyboardFieldPassword", "g_rptrSecret"):
            if needle not in body:
                fail(f"screens/rptr_tab.cpp: keyboardPassword() is missing {needle}")

    # The concrete password keyboards reach the helper through these fields.
    if "case SettingsEditor::WifiPass: return KeyboardField::WifiPassword;" not in settings_cpp:
        fail("ui/screen_settings.cpp: the Settings password editor is not KeyboardField::WifiPassword")
    if "KeyboardField::RptrPassword" not in rptr_cpp or "rptrOpenSheet(1, om::ui::KeyboardField::RptrPassword" not in rptr_cpp:
        fail("screens/rptr_tab.cpp: the RPTR password sheet is not KeyboardField::RptrPassword")
    if "KeyboardField::RptrPassword" not in nodes_cpp:
        fail("screens/nodes_tab.cpp: the Ping password keyboard is not KeyboardField::RptrPassword")


# -------------------------------------------------------------------------------------- self-test
def guard_snippet(body):
    return "void f(int x, int y) {\n" + body + "\n}\n"


NEGATIVE_CONTROLS = [
    ('unguarded coordinate',
     guard_snippet('  Serial.printf("[tap] %d,%d\\n", x, y);')),
    ('coordinate in the masked branch',
     guard_snippet('  if (om::tapLogMasked()) {\n'
                   '    Serial.printf("[tap] %d,%d\\n", x, y);\n'
                   '  } else {\n'
                   '    Serial.println("[tap] (password keyboard)");\n'
                   '  }')),
    ('masked branch still prints the coordinate',
     guard_snippet('  if (om::tapLogMasked()) {\n'
                   '    Serial.printf("[tap] (password keyboard) %d,%d\\n", x, y);\n'
                   '  } else {\n'
                   '    Serial.printf("[tap] %d,%d\\n", x, y);\n'
                   '  }')),
    ('unrelated condition named tapMasked',
     guard_snippet('  const bool tapMasked = false;\n'
                   '  if (tapMasked) {\n'
                   '    Serial.println("[tap] (password keyboard)");\n'
                   '  } else {\n'
                   '    Serial.printf("[tap] %d,%d\\n", x, y);\n'
                   '  }')),
    ('negated mask guard puts the coordinate on the masked side',
     guard_snippet('  if (!om::tapLogMasked()) {\n'
                   '    Serial.printf("[tap] %d,%d\\n", x, y);\n'
                   '  } else {\n'
                   '    Serial.println("[tap] (password keyboard)");\n'
                   '  }')),
    ('unguarded CardKB key code',
     guard_snippet('  Serial.printf("[kb] ignored code 0x%02X\\n", (unsigned)x);')),
    ('unguarded touch coordinate',
     guard_snippet('  Serial.printf("[touch] raw %u,%u -> %d,%d\\n", rx, ry, cx, cy);')),
]

CLEAN_CONTROLS = [
    guard_snippet('  if (om::tapLogMasked()) {\n'
                  '    Serial.println("[tap] (password keyboard)");\n'
                  '  } else {\n'
                  '    Serial.printf("[tap] %d,%d\\n", x, y);\n'
                  '  }'),
    guard_snippet('  const bool tapMasked = om::tapLogMasked();\n'
                  '  if (tapMasked) {\n'
                  '    Serial.println("[tap] (password keyboard) away");\n'
                  '  } else {\n'
                  '    Serial.printf("[tap] %d,%d away\\n", x, y);\n'
                  '  }'),
    guard_snippet('  if (om::tapLogMasked()) {\n'
                  '    Serial.printf("[kb] ignored code (password keyboard) (%lu)\\n", 1ul);\n'
                  '  } else {\n'
                  '    Serial.printf("[kb] ignored code 0x%02X (%lu)\\n", (unsigned)x, 1ul);\n'
                  '  }'),
    guard_snippet('  if (om::tapLogMasked()) {\n'
                  '    Serial.println("[touch] raw point clamped (password keyboard)");\n'
                  '  } else {\n'
                  '    Serial.printf("[touch] raw %u,%u -> %d,%d (clamped)\\n", rx, ry, cx, cy);\n'
                  '  }'),
]


def self_test():
    for name, text in NEGATIVE_CONTROLS:
        problems, _counts, _n = check_logs("negative.cpp", text)
        if not problems:
            fail(f"negative control not caught: {name}")
    for i, text in enumerate(CLEAN_CONTROLS):
        problems, _counts, _n = check_logs(f"clean{i}.cpp", text)
        for p in problems:
            fail(f"false positive on clean control {i}: {p}")


def find_label(root, line):
    """Best-effort enclosing function name for the report."""
    try:
        lines = (root / "src/main.cpp").read_text(encoding="utf-8").splitlines()
    except OSError:
        return ""
    for i in range(min(line - 1, len(lines) - 1), -1, -1):
        m = re.match(r"^(?:static\s+)?(?:[A-Za-z_][\w:<>*& ]*\s+)?([A-Za-z_]\w*)\s*\([^;]*\)\s*\{$",
                     lines[i].strip())
        if m:
            return m.group(1)
    return ""


def main(argv):
    root = pathlib.Path(argv[1]).resolve() if len(argv) > 1 else ROOT
    src = root / "src"
    files = sorted(list((src).rglob("*.cpp")) + list((src).rglob("*.h")))
    if len(files) < 60:
        fail(f"only {len(files)} source files found; the scan is not looking at the tree")
    self_test()

    total_tap_coords = 0
    total_tap_masked = 0
    total_touch_coords = 0
    total_touch_masked = 0
    total_kb_code = 0
    total_kb_masked = 0
    for path in files:
        rel = path.relative_to(root).as_posix()
        text = path.read_text(encoding="utf-8", errors="replace")
        problems, counts, _n = check_logs(rel, text)
        for p in problems:
            fail(p)
        total_tap_coords += counts.get("tap_coord", 0)
        total_tap_masked += counts.get("tap_masked", 0)
        total_touch_coords += counts.get("touch_coord", 0)
        total_touch_masked += counts.get("touch_masked", 0)
        total_kb_code += counts.get("kb_code", 0)
        total_kb_masked += counts.get("kb_masked", 0)

    # Positive controls: the scan must SEE the real lines, or "clean" means nothing.
    if total_tap_coords < 10:
        fail(f"only {total_tap_coords} coordinate [tap] lines scanned; the matcher is broken")
    if total_tap_masked < 10:
        fail(f"only {total_tap_masked} masked [tap] lines scanned; the matcher is broken")
    if total_touch_coords < 1 or total_touch_coords != total_touch_masked:
        fail(f"coordinate [touch] lines: {total_touch_coords} coordinate / {total_touch_masked} "
             f"masked; the board clamp diagnostic must be masked")
    if total_kb_code != 1 or total_kb_masked != 1:
        fail(f"CardKB ignored-code lines: {total_kb_code} coordinate / {total_kb_masked} masked, "
             f"expected 1 and 1")
    if total_tap_coords != total_tap_masked:
        fail(f"{total_tap_coords} coordinate [tap] lines but {total_tap_masked} masked lines; "
             f"every coordinate line must have its masked pair")

    # The helper itself, and the password fields it must cover.
    if len(argv) > 1 and not (src / "tap_log.h").exists():
        fail("tap_log.h missing")
    else:
        check_sources(root)

    if FAIL:
        print(f"{FAIL} tap-log source check(s) FAILED (root {root})")
        return 1
    print(f"tap-log: {total_tap_coords} coordinate [tap] lines (0 reachable without the mask check), "
          f"{total_tap_masked} masked pairs, {total_touch_coords} coordinate [touch] line masked, "
          f"{total_kb_code} CardKB key-code line masked; "
          f"{len(NEGATIVE_CONTROLS)} negative controls caught")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
