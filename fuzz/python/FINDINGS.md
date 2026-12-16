# srcML Python fuzzing findings

All results are against `develop` @ 5ac8f2e1e (origin/develop as of 2026-12-16). There are two builds of it: ASAN/UBSan Debug
(`srcML-build-asan`, used for fuzzing) and RelWithDebInfo (`srcML-build-rel`, used to confirm crashes and timings without
sanitizers). Every repro was rechecked on the develop release build in iteration 9. "1.1.0" means the old installed release and
is mentioned only for history. Reproducers are in `repro/`.
Categories: HANG, CRASH, SANITIZER, ROUNDTRIP, MARKUP. One entry per root cause.

## Filed issues (srcML/srcML)
Tracking: #2813 "Python correctness".
- Dropped Text: F29 #2794, F29b #2795, F23b #2796, F22e #2797, F17b #2798
- Block Confusion: F13 #2799, F37 #2800, F26 #2801, F9/F34 #2802, F30 #2803, F27 #2804, F58 #2805, F28 #2806, F31 #2807,
  F7 #2808, F12 #2809, F22 #2810, F23 (generator/call form) #2811, F35 #2812
- Filed earlier: F2 #2427, F3 #2451, F5c #2450, F4b #2453

## Findings

### F1 ROUNDTRIP: UTF-8 source is detected on parse but unparsed as ISO-8859-1
- Input (`repro/F1-utf8-roundtrip.py`): `x = 'é'`
- `srcml f.py -o f.xml && srcml f.xml` outputs byte `0xE9` instead of `C3 A9`. Characters outside Latin-1
  come out as `&#8212;` and similar entities. The XML is correct. Unparse defaults to ISO-8859-1
  (`srcml_unit.cpp:1015`) when the unit has no source encoding recorded, but the new UTF8CharBuffer
  auto-detects UTF-8 on input. Confirmed on the develop release build. (1.1.0 round-trips only because it also
  reads the input as Latin-1, which double-encodes the XML as `Ã©`. So this is a develop regression.)
- Not Python-specific. Affected 171/1505 CPython `Lib/` files. Workaround for single files (used by the harness): unparse with
  `--src-encoding=UTF-8`.
- b. That workaround does not work for archives: `srcml dir -o a.xml` then `srcml --src-encoding=UTF-8 a.xml --to-dir out`
  still writes Latin-1. `--src-encoding` is ignored with `--to-dir` in either argument order; without `--to-dir` it works.
  Confirmed on both develop builds. Archive units carry `hash` but no source-encoding attribute, so nothing records that
  the input was UTF-8. In a 300-file archive round trip, the 25 non-ASCII files differed only by this UTF-8 → Latin-1
  conversion (characters outside Latin-1 become `&#…;`).

### F2 ROUNDTRIP/MARKUP: extra newline emitted after a backslash continuation in a one-line block body
- Minimal input (`repro/F2-continuation-dup-newline.py`): `if a:b+\` / `c` / (newline at EOF)
- The srcML text has two newlines after `c` where the source has one, so unparse adds a blank line.
- Same with `while`, `class`, and `def f(): return m and \`. It does not happen when the body is on its own
  indented line, or without a newline at EOF. An operator before the `\` is not required when the next line starts with
  a bracket: valid `if a:b\` / `(c)` (a call continued across the line) also adds the newline (found by the grammar
  generator, iteration 16). `if a:b\` / `c` does not.
- Found in CPython `Lib/test/test_inspect/inspect_fodder2.py` (`def twolinefunc(m): return m and \`).
- Variant: `if a: \ \` / `b` (a stray backslash before the continuation) does the same. So do `def:s \` + blank line,
  `def:. \` + blank line, and `async:\ \` + blank line (iteration 9 minimizations). Probably the same
  OffSideRule continuation handling as F3.

### F3 CRASH/SANITIZER: segfault in OffSideRule::arrangeBlockEnds when a block ends on a `\` continuation (also in valid code)
- Minimal input (`repro/F3-offside-empty-tempbuffer.py`): `if a:\` / (blank line). Even `if:\` + `\n\n` triggers it.
  So do `def`, `class`, `while`, and `if a:x\` + blank line.
- `OffSideRule.cpp:419`: `while (tempBuffer.back()->getLine() != blockEndLine)` keeps popping after
  `tempBuffer` is empty, then calls `back()` on the empty container. ASAN reports an uninitialized pointer
  (`0xbebebebe…`) and then a SEGV. The develop release build segfaults (rc 139). 1.1.0 does too, so it is not new.
- A comment line instead of the blank line triggers it too: `if a:\` / `# c`, and `except:\` / `#`.
  It needs the block to have no body: valid code with a blank or comment line between `if a:\` and an indented
  body (`if a:\` / `` / `    pass`) is fine, as is a nested `if a:\` / blank / indented body. Code after the empty
  block at column 0 (`if a:\` / `` / `x`) still crashes. (Iteration 20: minimized 6 of the 12 `--indent` crashes; all
  reduced to this pattern, so there is no second crash site.)
- A realistic trigger is an editor buffer with a trailing `\` after a block header.
- b. Valid code crashes too (iteration 64; `repro/F3b-backslash-comment-block-end.py`): the block's last statement ends in `\` and the
  next line holds only a comment, then the block ends (dedent or EOF): `if b:` / `    a \` / `    # c`. Python joins the lines, so
  the comment ends the statement. Same for `def`/`class`, any comment indentation, and `x = 1 \`. Fine when another statement of
  the same block follows (`a \` / `# c` / `    b` is marked up correctly) or at top level (`a \` / `# c`). Release build: rc 139.
  Real code: SymPy `sympy/solvers/tests/test_solvers.py` (`assert guess_solve_strategy(...) \` / `    #== GS_RATIONAL_CV_1` as the
  last line of a function); 1 of 13142 corpus files.
- In an archive run (`srcml dir -o a.xml`), the crash takes down the whole process: with an F3 file among 183 inputs the archive
  held only 12 units (rc 1), so one bad file loses every unit not yet written.

### F4 ROUNDTRIP: source text silently dropped after some malformed constructs (exit 0)
The srcML ends early and the remaining tokens never appear in the output. Each trigger below was reduced on
its own. They may be separate root causes in error recovery, so they are listed separately until one is fixed.
- a. `a for)` (`repro/F4-comprehension-drops-rest.py`): drops `)` and every later line. Output:
  `<expr><name>a</name></expr> <comprehension><for>for<control><expr/></control></for></comprehension>`.
  Also `()for)` and `""for)`. Not triggered by `for)`, `a for]`, `a for}`, `f(a for)`, or `x = [a for)`.
- b. `a for if` (`repro/F4b-comprehension-for-if.py`): drops `if` and the rest. `a for x if` does the same.
- c. `@[def` (`repro/F4c-decorator-bracket-def.py`): drops `def` and the rest, e.g. `@[def f(): pass`.
  `@[class`, `@[if`, `@(def`, and `[def` are fine.
- d. `from a import s[as` (`repro/F4d-import-bracket-as.py`): drops `as` and the rest. `import s[as` is fine.
- e. `(return` / `for(,continue` (`repro/F4e-return-paren-continue.py`): drops `continue`. It needs both
  lines; `(` / `for(,continue` is fine.
- f. `if for lambda ` / `b` (`repro/F4f-if-for-lambda.py`): drops everything after `lambda`.
  `if for lambda x ` does the same. `for lambda `, `if lambda `, and `if for a ` are fine. (Restored in iteration 19; this
  entry was lost when F5 was restructured in iteration 9.)
- g. `x = a for s in t.` / `b` (`repro/F4g-comprehension-dangling-dot.py`): drops the newline and everything after the
  dangling `.`. `a for s.` / `b = 1` does the same. Only for an unbracketed comprehension at statement level: `x = a.`,
  `f(a.`, `[a for s in t.`, `a if s.`, and `lambda: s.` followed by more lines are fine. (A plausible mid-edit buffer state.)
- h. An unfinished decorator on its own line followed by a `def`/`class` (`repro/F41-unfinished-decorator-drops-rest.py`: `@a.` / `def`)
  drops everything from the definition to the end of the file. stderr says `srcML translator error`; exit 0; well-formed XML.
  `@n[` / `def g(): pass` / `x = 1` / `class C: pass` keeps 4 of 38 bytes. Endings: `@a.`, `@n[`, `@n{`, `@n[1:`, `@n[,`, `@(,`, `@(a,`, `@a if`,
  also inside `@d(…`. Lines between the decorator and the `def` are kept, and `async def`/`class` trigger it too. Not triggered by `@n(`,
  `@n(,`, `@(`, `@.`, or when no definition follows. Related to d: `from a import (n[` / `def g(): pass` keeps 18 of 32 bytes, and at EOF
  `from a import (n[` (nothing lost) still prints `translator error` with exit 0; likewise `except,` and `h for c.` (F4g at EOF). Later archive units are kept. The most damaging F4
  form for incomplete code: a half-typed decorator above existing functions silently loses them. Found by the mid-file
  incomplete-code matrix (iteration 58; first recorded as F41).

### F5 ERROR: unit end fails after unbalanced parser output (misleading "Unable to open file")
When the parser leaves its element stack unbalanced, `srcml_write_end_unit` → `add_end_unit()` fails
(SRCML_STATUS_INVALID_INPUT = 3). `srcml_consume.cpp:123` reports every status other than ERROR as
`srcml: Unable to open file f.py` and exits 1 (both develop builds). That gives two problems: the parser triggers below
and the misleading message. (1.1.0 additionally aborts with `tcache_thread_shutdown(): unaligned tcache chunk detected`.
Develop does not, and ASAN is clean without `--position`. With `--position` every F5 trigger reads out of bounds: see F44.)
- a. `1(?)?` (`repro/F5-question-mark-ternary.py`): C-style `?` ternary handling runs for Python. Also
  `a 1(?)?`, `a''(?)?`, and `1(?)?2`. The same input as C is fine. Related wrong markup that still round-trips:
  `a b(?)?` → `<ternary><condition>…<call><name>b</name><argument_list>(<argument><expr/></argument></argument_list></call></expr>?</condition><then/></ternary>`
  with the call's `)` outside the argument list. `?` is not a Python operator.
- b. `(lambda:a(,` at EOF (`repro/F5b-unclosed-lambda-call.py`): an unclosed call with a leading comma inside a
  lambda inside an unclosed paren. Also `f(lambda:a(,` and `(lambda x:a(,`. Not triggered by `lambda:a(,`,
  `[lambda:a(,`, `(lambda:a(`, `(lambda:a[,`, or `(lambda:a(,)`. A realistic editor-buffer state.
  Wider than first recorded (iteration 57 EOF matrix): after any open parenthesis, 27 of 45 statement starts trigger it, including
  `f(`, `if (`, `return(`, `x = (`, `with (`, `@d(`, `print(`, and `type X = (`.
- c. `assert(n(a,` at EOF (`repro/F5c-assert-unclosed-call.py`): `assert` followed by a parenthesized unclosed call that already has
  a comma. Also `assert (n(,` and with a trailing newline. Not triggered by `assert n(,`, `assert(n[,`, `assert(n(,)`, or the same
  shape after `return`, `raise`, `del`, `if`, `while`, `yield`, `print`, or `x =`. Found by truncating real files at random
  points (iteration 56); like b, a realistic editor-buffer state.
  Also without the outer parenthesis when the call nests: `assert a(b(,`. `n(a=1,` behaves like `n(a,`.
- d. `(a for` followed by a newline at EOF (`repro/F5d-unfinished-generator-newline.py`): an unfinished generator expression inside an
  open parenthesis. `f(a for` + newline, `if (a for`, `while (a for`, `x = (a for`, `assert(a for`, and 25 of 45 statement starts in total.
  Fine without the trailing newline, with more tokens (`(a for b`), and in `[a for` / `{a for`. A very common state while typing.
- e. Valid code (iteration 80; `repro/F5e-case-class-pattern-as-trailing-comma.py`): `match v:` / `    case (C(x as z,)):` / `        pass`.
  A class pattern whose arguments contain an `as` capture and a trailing comma (or a later argument: `C(x as z, y)`, `C(a=x as z,)`),
  inside parentheses. Fine unparenthesized (`case C(x as z,):`), in `[…]`, without the comma, or without `as`. Exit 1 with "Unable to
  open file", no output. Found by the match-pattern generator (5 of 2529 programs).

### F6 PERF: statement-level operator chains are parsed in quadratic time
- `repro/F6-quadratic-operator-chain.py`: `x = 1 + 1 + … + 1`. On the develop release build, 4000 terms take 0.27s,
  8000 take 0.93s, and 16000 take 3.0s; the same 16000-term expression as C (`-l C`) takes 0.14s. (ASAN build:
  2000 take 0.9s, 4000 take 3.2s, and 8000 exceed 10s.)
- Any binary operator (`+`, `or`, …), juxtaposed names (`a a a …`), and adjacent string literals
  (`x = 'a' 'a' …`, a real idiom for long strings) trigger it. The same chain inside parentheses, a list,
  call arguments, or a tuple is linear.
- Also (iteration 55, n = 5000 → 20000 terms, all ratios about 16): `**` chains, `and`/`or` chains, chained conditional expressions
  (`a if b else c if d else …`; linear when parenthesized), backslash-continued operator chains, and unary prefix chains
  (`not not … a`, `- - … a`). Comma-separated forms (call arguments, keyword arguments, tuple assignment, dict and list-of-tuple
  literals), statement sequences, blocks, decorators, `except` chains, imports, and long strings/comments are linear.
- Cause: `expression_part` (srcMLParser.g:20850) calls `perform_tuple_check_no_paren_py()` for every term
  at statement level. Each call scans ahead to the end of the statement (srcMLParser.g:26758) looking for
  a top-level comma.

### F7 MARKUP: a conditional expression in a `case` body is parsed as the case guard
- Minimal input (`repro/F7-case-body-ternary.py`): `match t:` / ` case _:` / `  x = a if b else c`
- Output: `<case>case <expr><name>_</name></expr><block>:<block_content><expr_stmt><expr><name>x</name> <operator>=</operator> <name>a</name></expr></expr_stmt></block_content></block> if <condition><expr><name>b</name> else <name>c</name></expr></condition></case>`.
  The case block is closed at `if`, the ternary becomes a guard `<condition>`, and `else` is bare text. Inside a call
  (`n(a if b else c,)`) it also yields an empty `<expr/>`, and a statement after the `match` loses all markup.
- Scope (context-differential run): any conditional expression at statement level or directly in call arguments
  inside a case body. That covers assignments, `print(a if b else c)`, `f(a, b if c else d)`, `if`/`while`/`with`
  conditions, `assert`, and `raise`. Not affected: `return`/`yield` ternaries, ternaries inside `[]`/`{}`/comprehensions,
  and lambda bodies.
- Valid, common code. `if` statements and comprehension `if`s in case bodies are fine. Found in CPython
  `Lib/annotationlib.py`.
- A conditional expression as the guard itself (iteration 73): `case 1 if a if b else c:` gives two guards,
  `if <condition>a</condition> if <condition>b else c</condition>`. `case 1 if a or b:` is right.

### F8 MARKUP: PEP 696 type parameter defaults (Python 3.13) are mismarked
- `repro/F8-type-param-defaults.py` has all forms below. Found in CPython `Lib/test/test_type_params.py`; F40 (iteration 51) was
  the same bug and is merged here.
- a. `repro/F40-type-param-default-star.py`: `def f[*Ts = int](): pass` gives `<parameter_list type="generic">[<parameter type="args">*<name>Ts</name></parameter></parameter_list> = <name>int</name>]`:
  the list closes before `=`, and `= int]` is loose text in the function. Same for `**P = int` and `*Ts = *tuple[int, ...]`.
- b. `repro/F40b-type-param-default-last-bracket.py`: when the last type parameter has a default, the closing `]` lands inside
  `<init>`: `class A[T = int]` gives `<init>= <expr><name>int</name></expr>]</init>`. Also `def f[T = int]()`, `type X[T = int] = T`. Fine when it is not last.
- c. `repro/F40c-type-param-bound-and-default.py`: a bound plus a default nests the default inside the bound:
  `def f[T: int = int]` gives `<annotation>: <expr><name>int</name> <init>= …</init></expr></annotation>`, while a function parameter
  `x: int = 1` keeps `<annotation>` and `<init>` as siblings.
- Plain type parameters (`[T]`, `[T: int]`, `[T: (int, str)]`, `[*Ts]`, `[**P]`), class/type-alias forms without defaults, and
  `async def f[T]` are fine. Found from a bracket-check report in CPython `test_type_params.py` (iteration 51). Both develop builds.

### F9 MARKUP: a line inside brackets indented at or below the enclosing block header's column is treated as a dedent
- Minimal input (`repro/F9-paren-continuation-col0.py`): `if a:` / ` x = (1 +` / `2)`
- The offside rule dedents inside an open `(`: `</block_content></block></if></if_stmt><expr_stmt><expr><literal type="number">2</literal>…`.
  Python ignores indentation inside brackets. `if a:` / ` (` / `)` and `x = (1` / `)` put the `)` after
  `</if_stmt>`, and `x = (1,` / `)` puts it after `</expr_stmt>`.
- Rule (iteration 64, `lowm*` matrices): inside `(`, `[`, a call or a subscript, a line whose indentation is at or below the column of
  the header that opened the current block (`if b:` at 4 → columns 0–4) is treated as a dedent; lines deeper than that header are
  fine even if indented less than the block. With one block the header is at column 0, so only column-0 lines break (hence F34).
  Symptoms by bracket: `(` and calls break the block structure (the next statement moves out); `[` and subscripts split the
  bracket (`<array>[</array>` and a bare `]`) and at column 0 also break blocks; `{` only at column 0.
- Calls (corrects the old "calls are fine" claim): `repro/F9b-call-continuation-at-outer-level.py`, `if a:` / `    if b:` /
  `        g(1,` / `    2)` / `        y` ends the call after `1,`, makes `2` a statement, closes both blocks, and makes `y`
  top-level. A call is fine only if the low line comes before the first argument (`g(` / `    )` or `g(` / `    1)`).
- 17 of 7145 CPython/pydantic/Django/SymPy files have such a line (160 in calls, 24 dicts, 17 parens, 4 lists), e.g. SymPy
  `solvers/ode/single.py` (`gensol = Eq(log(fx), (` / `))` below the block), `parsing/sympy_parser.py`, `simplify/tests/test_cse.py`.
- Not only column 0 (corrected in iteration 30): any continuation line inside a non-call `(` with less indentation than the
  current block is treated as a dedent. `if a:` / `    if b:` / `        x = (1,` / `    2)` / `        y` puts `y` in `if a:`
  instead of `if b:`, and `class C:` / `    def f(self):` / `        x = (` / `    )` / `        y` makes `y` top-level. A
  continuation at the same or deeper indentation is fine. Found in bulk by the bracket line-break injector (iteration 30).
- Found in CPython `Lib/test/test_profiling/…/test_integration.py` (a `''' … ''' + s.replace(` / `…` / `) + '''` chain).

### F10 MARKUP: nested parentheses in a `del` target end the `<delete>` early
- Minimal input (`repro/F10-del-nested-parens.py`): `del ((a),b)` → `<delete>del ((<name>a</name>),b</delete>)`.
  `b` gets no markup and the final `)` is outside the statement. `del ((),)` → `<delete>del ((),</delete>)`.
  `del (` / `(a, b),` / `c,` / `)` loses `c` the same way (found in black's `tests/data/cases/cantfit.py`).
- `del (a, b)`, `del (a,)`, `del [a, b]`, and `del a[0], b.c` are fine. Targets are bare `<name>`s with no `<expr>`,
  which differs from other statements but is consistent within `del`.

### F11 MARKUP: an `as` capture inside a sequence or mapping pattern closes the container
- Minimal input (`repro/F11-case-as-in-sequence.py`): `match t:` / ` case [a as b]: pass` →
  `<expr><array>[<expr><name>a</name></expr></array> as <name>b</name>]</expr>`. `as` is bare text
  and `]` is outside the `<array>`. `{"k": a as b}` does the same with `<dictionary>`.
- `(a as b, c)` and a top-level `a as b` correctly give `<alias>`. Realistic: `case ["go", ("north" | "south") as direction]`
  (black `pattern_matching_simple.py`).
- Related: the class pattern `C(x=a as b)` is marked up with `<operator>(</operator>`… instead of `<call>`, unlike
  `Point(x=0, y=y)`, which is a `<call>`.

### F12 MARKUP: a guard after an unparenthesized tuple pattern becomes a ternary and the case block is lost
- Minimal input (`repro/F12-case-tuple-guard.py`): `match t:` / ` case a, b if v: pass` →
  `<tuple>…<expr><name>b</name> <ternary>if <condition>…</condition><else/></ternary></expr></tuple>: pass</expr></case>`.
  There is no `<block>`, and `pass` is text inside `<expr>`. `case "h", if v:` does the same.
- `case (a,) if v:` and `case a if v:` are fine. Differs from F7 (there the body's ternary becomes the guard;
  here the guard becomes a ternary).

### F13 MARKUP: a comment before `elif`/`else` splits the statement
- Minimal input (`repro/F13-comment-before-else.py`): `if a: pass` / `# c` / `else: pass` →
  `…</if></if_stmt><comment type="line"># c</comment>` / `<if_stmt><else>else…</else></if_stmt>`.
  The `else` starts a new `<if_stmt>`.
- Any own-line comment as the last line of the block triggers it, at any indentation: column 0, less than the block, the block's own
  depth (`if a:` / `    pass` / `    # c` / `else:`, the most natural place, e.g. commented-out code), or deeper (corrected in iteration 62).
  125 of 5572 CPython/pydantic/Django files have an own-line comment directly before `else`/`elif`/`except`/`finally`; the most common
  bug in real code.
- The same happens with `elif`, with an indented comment (`  # c`) at less than block depth, and with `for … else`
  and `while … else`, where the loop's `else` becomes an `<if_stmt><else>` and so no longer belongs to the loop.
- `try`/`except`/`finally` breaks too: `try:` / `    pass` / `# c` / `except E:` → `</try><comment>…</comment><catch>…</catch>`,
  so the catch is outside the `<try>`. `finally` does the same, and `try … except … # c else:` makes the else an `<if_stmt>`.
  (This corrects iteration 8, which wrongly listed try as fine. The context-differential run caught it.) It happens at any
  nesting depth. `match`/`case` with a comment between cases is fine, as is a blank line in any of these.

### F14 MARKUP (low): docstring detection deviates from Python semantics
- `repro/F14-docstring-prefixes.py`: f-strings (`f"""…"""`) and bytes (`b"""…"""`) as the first statement get
  `format="docstring"`. Python does not treat either as a docstring (`__doc__` is None).
- Implicit concatenation `"a" "b"` as the first statement marks only `"a"` as the docstring (Python's docstring is `"ab"`).
  A parenthesized `("""doc""")` is a docstring in Python but is not marked.
- Module docstrings are never marked. `DocstringPython.cpp` only handles function and class bodies, and the spec
  example is a class body, so this is a design choice; it's noted here for completeness.

### F15 CRASH (low): Python parser segfaults on very deep nesting where C does not
- `x = ((((…1…))))` with 25000 nested `(` (or 30000 `[`) segfaults (rc 139, stack overflow) on the develop release build.
  20000 works. The same input as C parses fine at 30000. Generate the input with
  `python3 -c "print('x = ' + '('*25000 + '1' + ')'*25000)"`.
- Extreme input. Python uses more stack per nesting level than C.
- Before the crash depth, nesting is quadratic: `x = ((((a))))` with 2000 levels takes 0.01s and with 8000 levels 0.22s; a nested
  walrus chain `(a0 := (a1 := … := 1))` 0.04s → 0.59s (iteration 55). Unrealistic depths; same root as the crash (recursion).

### F16 MARKUP: PEP 701 f-strings (3.12+) that reuse the outer quote inside `{}` are split
- Minimal input (`repro/F16-pep701-fstring-quotes.py`): `x = f"{"a"}"` →
  `<literal type="string">f"{"</literal><name>a</name><literal type="string">"}"</literal>`. The f-string ends at the
  inner quote. The same happens with `'`, triple quotes (`f"""{"""a"""}"""`), `f"{a["k"]}"`, and `f"{"\n".join(a)}"`.
- It can spill past the line (`repro/F16b-pep701-fstring-cascade.py`): `x = f"{"\""}"` / `y = 1` leaves an
  unterminated string that swallows the rest of the file. No later statement gets markup, and the first statement loses
  `<expr_stmt>`. Round trip is still exact.
- Valid since Python 3.12 and increasingly common (dict lookups and `"\n".join` inside f-strings). f-strings with
  different inner quotes, nested format specs, `=`, `!r`, comments, and multi-line replacement fields are fine
  (as one opaque string literal, per the spec).

### F17 MARKUP (low): the number lexer swallows following identifier characters
- `repro/F17-number-swallows-identifier.py`: `x = 1if a else 2` → `<literal type="complex">1if</literal> <name>a</name> else …`.
  `else` is bare text and there's no `<ternary>`. `y = 1..real` → `<literal type="number">1..real</literal>` (Python:
  the float `1.` then attribute `.real`).
- `1if` is still valid in Python (SyntaxWarning since 3.12) and appears in minified or golfed code. `1 .real` is fine.
- b. Escalates to source text loss (ROUNDTRIP) together with F23 (`repro/F17b-number-for-ternary-text-loss.py`):
  `[[0for v in e if b]for v in[c if d else f]]` unparses as `[[0for v in e if b]for v in[c ` (`if d else f]]` and the newline are
  missing from the XML). Valid Python (only a SyntaxWarning). `0 for` with a space, or either part alone, round-trips. Found by the
  grammar generator, character-level minimized (iteration 44). Both develop builds.
- Real code (iteration 67): CPython `test_types.py` `3.0.__format__` gives `<literal type="number">3.0.__format</literal>__` (the
  attribute is swallowed into the number up to the first `_` after the name starts).

### F18 MARKUP: `print`/`exec` followed by an operator are parsed as Python 2 statements
- Minimal input (`repro/F18-print-as-name.py`): `print = log` → `<print>print <expr><operator>=</operator> <name>log</name></expr></print>`.
  It should be an `<expr_stmt>` assigning to `<name>print</name>`.
- Also `print = partial(print, flush=True)` (a common Python 3 idiom), `print += 1`, `print == x`, `print is None`,
  `print if a else b`, `exec = 1`, and `exec == 1`. Fine: `print: T = f`, `print, x = …`, `print.x`, `print[0]`,
  `x = print`, `print(...)`, `exec(...)`.
- A `print`/`exec` statement can't start with a binary or assignment operator, so the statement form should only be
  chosen when the next token can begin an expression. (`print -1` and `print *a` are genuinely ambiguous between
  Python 2 and 3.)

### F19 MARKUP (Python 2): tuple parameters break the function and lambda
- Minimal input (`repro/F19-py2-tuple-params.py`): `def f((a, b)): pass` →
  `<function>def <name>f</name><parameter_list>(</parameter_list>(<name>a</name>, <expr_stmt><expr><name>b</name></expr></expr_stmt></function>))<block>…`.
  The parameter list closes at once, `</function>` comes mid-signature, and the body `<block>` is outside the function.
  The following code is fine.
- `lambda (a, b): a` → `<lambda>lambda</lambda> (<tuple>…</tuple>)<annotation>: <expr><name>a</name></expr></annotation>`.
- Python 2 only (removed by PEP 3113). The spec covers Python 2 `print`/`exec`, which is the reason to care. Other Python 2
  syntax is handled: `print >>f, x`, `print x,`, `exec c in g, l`, `except E, e`, backticks, `<>`, `0777L`, `ur''`,
  `raise E, "m", tb`.

### F20 MARKUP: `match`/`case` used as a name on the last line without a final newline become `<switch>`/`<case>`
- Minimal input (`repro/F20-match-name-no-final-newline.py`, no trailing newline): `match = re.match(p, s)` →
  `<switch>match <condition><expr><operator>=</operator> <call>…</call></expr></condition></switch>`.
- Also `match.group(1)`, `match(a)`, `match[a]`, `case = 1`, and `case.x`, at any indentation, as long as they are
  on the final line and the file has no final newline. With a trailing newline, all of these are correct.
  Files without a final newline are common (some editors, generated code, stdin snippets).
- `type` as a name is handled correctly in every form (`type = 1`, `type(x)`, `type.mro()`, `type += 1`,
  `type: int = 1`), and `type X = int` is a `<typedef>`.
- Running 400 seed files with the final newline stripped changed nothing else in the markup.
- Also `match, rest = f()` and `match=()` (F36, iteration 45, `repro/F36-match-assignment-at-eof-no-newline.py`, merged here).
- Raises the priority for srcQL: a query pattern never ends in a newline, so `srcml --srcql='FIND match = $V1.match(p, s)'` and
  `--srcql='FIND match.group($V1)'` parse the pattern as a match statement and find nothing in code that contains exactly that
  statement (`match` is the conventional name for a regex result). Appending a newline to the query makes it match (iteration 83).

### F21 POSITION (low, all languages): combining marks U+0340–U+036F counted as one column
- `repro/F21-combining-mark-column.py`: `x = "eͣ" + y` (e + U+0363) with `--position` → `y` at `1:12`; the documented
  convention gives `1:11`.
- `Position.hpp:41-46` documents combining marks U+0300 through U+036F as zero width but implements it by skipping
  UTF-8 lead byte `0xCC`, which only covers U+0300–U+033F. U+0340–U+036F have lead byte `0xCD`. U+0301 and U+033F are
  zero width; U+0340, U+0345, U+0363, and U+036F count as 1. Same in C.
- Other positions are right: 300 seed files plus edge cases (CRLF, lone CR, form feed, tabs mid-line, multi-line
  docstrings, astral, CJK, BOM, continuations, decorators, no final newline) all match. Combining marks in other blocks
  (U+1AB0, U+20D0, …) and zero-width/full-width characters count as 1, which follows the documented convention.

### F22 MARKUP: an unparenthesized `lambda` in a block header takes the block colon
- Minimal input (`repro/F22-lambda-in-block-header.py`): `if lambda: a: pass` →
  `<if><condition><expr><lambda>lambda</lambda>: <name>a</name><annotation>:</annotation> pass</expr></condition></if>`.
  The lambda is empty, its body becomes an `<annotation>`, and the `if` has no `<block>`. With a multi-line body, the
  body statements end up outside the `if`.
- The same happens with `elif`, `while`, `for v in lambda: a:`, `with lambda: a:` (the `:` becomes an `<operator>`), and
  `match lambda: a:` (the cases end up outside the switch). Fine: `x = lambda: a`, `assert lambda: a`, `if f(lambda: a):`,
  and `[lambda: a]`.
- b. `class C(lambda: a): pass` (`repro/F22b-lambda-in-super-list.py`): the class `<block>` is placed inside
  `<super_list>` (`…</block></super_list></class>`).
- Valid but unusual code; found by the grammar generator.
- c. In a return annotation: `def f() -> lambda: a:` / `    pass`. The function gets no `<block>`, the lambda is empty, its body
  becomes `<annotation>`, and the `:` becomes a nested `<annotation>`; `pass` ends up a top-level statement. A lambda in a parameter
  annotation (`def f(x: lambda: a): pass`) is fine. Found by the structural check on generated code (iteration 28).
- Block consequence (iteration 54): inside a block, the `if` also closes the enclosing blocks: `def f():` / `    if lambda: a: pass` / `    x = 1`
  puts `x = 1` at top level, outside the function.
- d. A bare lambda decorator (PEP 614; iteration 72; `repro/F22d-lambda-decorator.py`): `@lambda f: f` / `def g(): pass` gives
  `<expr_stmt><expr><operator>@</operator><lambda>lambda <parameter><name>f</name></parameter></lambda>: <name>f</name></expr></expr_stmt>`
  followed by an undecorated `<function>`: the decorator is not attached and the lambda body is outside `<lambda>`. Same before `class`
  and `async def`, at top level and nested. `@(lambda f: f)` is right.
- Slot matrix (iteration 73: 59 expression kinds × 38 slots): unparenthesized lambdas break in exactly the block-header slots: `if`,
  `elif`, `while`, `for … in`, `with` (with or without `as`), `except`, `match` subject, `case` guard, return annotation and decorator.
  Every non-header slot is fine.
- e. In `except`, a lambda with two or more parameters silently loses text (`repro/F22e-except-lambda-params-drops-rest.py`):
  `try: pass` / `except lambda f, g: f: pass` / `z = 1` outputs `<catch>except <alias><expr><lambda>lambda f, g</lambda></expr></alias></catch>`
  and nothing after it (stderr `srcML translator error`, exit 0; with `--position`, F5's "Unable to open file"). Also `except*`.
  Fine with one parameter, `*g` alone, parenthesized, or inside a call; the comma is probably taken as Python 2's `except E, e:`.

### F23 MARKUP: a ternary in a bracketed iterable of a list/set comprehension closes the comprehension
- Minimal input (`repro/F23-ternary-in-comprehension-iterable.py`): `x = [a for v in [b if c else d]]` →
  `…<range>in <expr><array>[<expr><name>b</name></expr></array></expr></range></control></for></comprehension></array> if <name>c</name> else <name>d</name>]]`.
  The inner and outer arrays and the comprehension all close at `if`, leaving `if c else d]]` as text. A following
  `if` filter becomes a `<ternary>` with an empty `<else/>`.
- Also `[a for v in {b if c else d}]`, `[a for v in f(b if c else d)]`, `[a for v in x[b if c else d]]`,
  `[a for v in [b, c if d else e]]`, set comprehensions, and nested comprehensions in a `for` statement header
  (`for v in {a for w in {b if c else d}}:`). Generator expressions are affected only when the iterable is a call:
  `(a for v in f(b if c else d))` → the ternary's `if` becomes a comprehension `<if>` filter, `else d` is bare text, and the call's
  `)` lands after `</expr_stmt>` (iteration 17). Fine: generator expressions `(a for v in [b if c else d])` and `(a for v in g[b if c else d])`,
  a tuple iterable `(b if c else d,)`, a parenthesized ternary `(b if c else d)`, a ternary in the element
  `[[b if c else d] for v in e]`, and `for v in [b if c else d]:` statements.
- Also a ternary as a dict value in the iterable: `[a for v in {b: c if d else e}]` (iteration 44).
- Realistic (`[x for x in f(a if b else c)]`). Found by the grammar generator. Real code: Django `db/migrations/graph.py`
  (`[(n, False) for n in sorted(node.parents if forwards else node.children)]`, iteration 48).
- Block consequence (iteration 54): the misplaced `)` of the generator-with-call form closes the enclosing block: `def f():` /
  `    x = (a for v in f(b if c else d))` / `    y = 1` puts `)` after `</expr_stmt>` and `y = 1` at top level.
- b. In a decorator it silently loses text (iteration 71; `repro/F23b-decorator-comprehension-drops-rest.py`): `@[a for v in [b if c else d]]` /
  `class K: pass` / `x = 1` outputs only `<class><attribute>@…<array>[<expr><name>b</name></expr></array>…</attribute></class>`; everything
  from `if` to the end of the file is gone. stderr says `srcML translator error`; exit 0 (the ASAN build with `--position` exits 1 with
  F5's "Unable to open file"). Needs the decorator expression itself to be the comprehension (PEP 614): `@[…]`, `@([…])`, at any
  nesting (`if`/`while`/`try`/`except` bodies too), before `def` or `class`. Fine inside a call (`@f([…])`, `@f(a for v in g(…))`) or
  an assignment. No corpus occurrences. Found by random generated programs.

### F24 NOTWF: a truncated UTF-8 sequence at end of file is copied raw into the XML (archives lose later units)
- Minimal input: a single byte `\xc3` (`repro/F24-truncated-utf8-at-eof.py` is `x = 1` / `\xc3`). Also `\xe2\x82` and
  `\xf0\x9f\x98` at EOF, inside a comment or string too. Not language-specific: C behaves the same. Both develop builds, ASAN clean.
- Output is `<name>\xc3</name>` with `encoding="UTF-8"`, which is not well-formed XML. Exit code 0.
- Invalid bytes anywhere else (`\xff`, a lone continuation byte, overlong, encoded surrogates, a truncated sequence mid-file)
  are handled consistently: the whole file is decoded as Latin-1. Only an incomplete sequence at the very end gets past
  detection, apparently treated as a sequence split by the buffer boundary.
- Impact: `srcml in -o a.xml` with `in/{a,b,c}.py`, where `b.py` ends in `\xc3`, exits 0. `srcml a.xml --to-dir out`
  then prints "Error Parsing: Input is not proper UTF-8" but still exits 0, and writes only `a.py`. `b.py` and `c.py` are
  silently lost, and `--show-unit-count` reports 1.
- A realistic source is a file cut off mid-character (an interrupted download or copy, or a size-limited read).

### F25 Markup: a file containing only a UTF-8 BOM produces a phantom NUL character
- `repro/F25-bom-only-phantom-nul.py` is the 3 bytes `EF BB BF`. Output is `<unit …><escape char="0x00"/></unit>`, and
  unparsing writes a single NUL byte. An empty file, a BOM plus a newline, or a BOM plus code are all fine. Same in C, both
  develop builds.
- Only when the file is read directly: the same bytes via stdin (`srcml -l Python < f`) or `.gz` input give an empty unit
  (correct), so the bug is in the direct-file read path, not the decoder.


### F26 Markup: indentation levels are computed from a single, file-wide "spaces per indent", so valid code with non-uniform indent widths gets wrong block structure
- Cause: `OffSideRule.cpp` (around line 214) sets `numSpacesPerIndent = ceil(len(first indented line's WS) / numIndents)` once
  per file, then turns each line into a level with `ceil(len(WS) / numSpacesPerIndent)`, counting a tab as one character.
  Python instead compares each line's indentation against a stack of the enclosing blocks' column widths.
- Under-close (`repro/F26-indent-width-inferred-once.py`): `def f():` / `  pass` / `def g():` / `    if c:` / `        y` /
  `    return z`. The 2-space first block sets the width to 2, so `return z` (4 spaces = "level 2") stays inside `if c:`.
- Over-close (`repro/F26b-indent-width-overclose.py`): `if a:` / `        x` / `if b:` / `    if c:` / `        y` / `    z`. The
  8-space first block sets the width to 8, so `if c:` gets an empty block and `y` becomes a statement of `if b:`.
- Tabs (`repro/F26c-tab-then-spaces.py`): `if c:` / `\tif a:` / `\t    if b:` / `\t        x` / `\t    d` puts `d` inside
  `if b:`. Tab + 1 or 2 spaces happens to work, because the ceil rounding absorbs it.
- Exit 0 and the round trip is exact; only the structure is wrong. Both develop builds. Found by the context differential on
  corpus statements (iteration 26). Running srcML's formula against Python's tokenizer at each INDENT shows mismatches in
  14 of 7319 corpus files (e.g. CPython `inspect.py`, `pty.py`), counting INDENT lines only. Files that mix 2- and 4-space styles,
  or have one odd continuation-indented block first, are affected throughout.


### F27 Markup: a one-line block body of a single token directly after the colon swallows the next statement
- `repro/F27-one-token-body-no-space.py`: `if a:pass` / `b`. srcML puts `b` inside the `if` block (`<block_content><pass>…` then
  `<expr_stmt>b</expr_stmt></block_content>`). The same happens for `if a:return`, `if a:continue`, `if a:break`, `else:pass`,
  `try:pass` / `except:pass`, `class C:pass`, `def f():return`, `while k:a`, `if k:1`, and `def f()->T:...` (an `...` stub body, iteration 75), at top level or nested.
- Exactly one following statement is absorbed; the one after it is placed correctly.
- Fine: a space or tab after the colon (`if a: pass`), multi-token bodies (`if a:x=1`, `if k:a.b()`), a string body (`if k:"x"`),
  and a blank line before the next statement.
- Valid compact style, but rare in PEP 8 code: 6 of 5320 CPython/pydantic/2.7 corpus files have this shape. More common in
  hand-written scripts and minified code. Exit 0 and an exact round trip, so it is silent.
  Both develop builds. Found by the new structural check (iteration 27) in CPython `test_capi/test_misc.py`
  (`class foo(object):pass`).


### F28 Markup: a form feed at the start of a line inside a block ends the block
- `repro/F28-formfeed-line-ends-block.py`: `class t:` / `    a` / `\f` / `    s`. The class block closes before `<escape char="0x0c"/>`,
  and `s` becomes a top-level statement. Same with `\f    s` (form feed then indentation) or `\f s` as the first body line, where
  the class gets an empty `<block_content/>`.
- Python's tokenizer treats a form feed at line start as whitespace that resets the column count, so all of these are valid
  with unchanged structure. A form feed at top level (`\fx = 1`, or a `\f` line between top-level statements) is fine.
- Form-feed page-break lines appear in older code (3 corpus files, e.g. Python 2.7 `base64.py`, where they sit between
  top-level definitions). Both develop builds. Found by trivia injection (iteration 29).


### F29 ROUNDTRIP/ERROR: continuation lines inside brackets indented less than the block can silently drop text (valid code)
- `repro/F29-decorator-args-low-indent-drops-text.py`: `class e:` / `    @d(` / `2)` / `    def e(): c`. Without `--position`, the
  output drops `2)` and the whole `def` line (exit 0, ROUNDTRIP). With `--position`, the same input fails with F5's unit-end
  error ("Unable to open file", no output).
- Needs a call-style decorator (`@d(`; `@(` is fine) inside a block, and a continuation line indented less than the decorator.
  Found 4 times by the bracket line-break injector, all on pydantic `@model_serializer(` / CPython `@unittest.skipIf(`.
  Both develop builds.
- Related to F9 (a non-call `(` continuation dedents), but this case loses text instead of only misnesting.
- b. `repro/F29b-comprehension-low-indent-drops-text.py`: `if c:` / `    if d:` / `        x = [(` / ` a()) for k in [` / `]]` /
  `        y`. Drops `]]` and `y`; the release build also prints "srcML translator error" on stderr but exits 0. Needs two
  enclosing blocks, a parenthesized element continued at lower indentation, and a bracketed iterable closed at lower
  indentation. Fine with one enclosing block or `for k in b`. Found in CPython `test_pyrepl/test_keymap.py` with a tab-indented
  continuation (iteration 30–31).


### F30 Markup (low): a backslash continuation onto a column-0 line inside a block ends the block
- `repro/F30-backslash-continuation-col0.py`: `def f():` / `    x = 1 + \` / `2` / `    y`. srcML ends the `expr_stmt` after `+`,
  closes the function, and makes `2` and `y` top-level statements. The round trip is exact; only the structure is wrong.
- Same for `x = "s" \` / `"t"` and `assert x, \` / `"msg"` in an `if` body, and for `[1, \` / `2]` (inside brackets). Only column 0:
  a continuation at any nonzero indentation (even below the block's) is fine, at top level too. Python allows any indentation
  after `\`.
- Rare in practice (1 of 5320 corpus files has a column-0 continuation inside a block), but valid. Both develop builds. Found by
  the backslash respacing pairs (iteration 33). Related to F9 (the same dedent-inside-a-statement problem for a non-call `(`).


### F31 Markup: a comment between two decorators splits the definition into a nameless outer function/class
- `repro/F31-comment-between-decorators.py`: `@a  # c` / `@b` / `def f(): pass` gives
  `<function><attribute>@a</attribute> <comment/> <function><attribute>@b</attribute> def <name>f</name>…</function></function>`:
  an outer `<function>` with no name, no parameters, and no block, wrapping the real one. An own-line comment between the
  decorators (`@a` / `# c` / `@b`) does the same; so does `class`.
- Fine: a comment between the last decorator and `def`, or a blank line between decorators.
- Common in real code (trailing comments on `@pytest.mark…`/`@unittest.skip…` lines, or commented-out decorators):
  33 of 6662 CPython/pydantic/typeshed files. Tools that count or name functions get a phantom nameless one. Both develop builds.
  Found by the construct census (iteration 37).


### F32 Markup: after `case`/`match` is used as a name inside an expression, every later `print(...)`/`exec(...)` is a Python 2 statement
- `repro/F32-case-name-turns-print-into-statement.py`: `f(case=1)` / `print(a)` gives `<print>print<expr><operator>(</operator><name>a</name>…</print>`
  instead of a `<call>`. The state lasts to the end of the file (through later defs, blank lines, and so on).
- Lasting triggers (to end of file; both `print(...)` and `exec(...)`): `match`/`case` inside brackets or as a parameter:
  `f(case=1)`, `[case]`, `(case, 1)`, `{'k': case}`, `def g(case)`, `def g(a, case=1)`. Not triggers: `case = 1` or `match = 1` at
  statement start, `for case in cases:`, `re.match(…)`, or any other name (`soft`).
- d. The same lasting state also turns every later statement that starts with `match`/`case` into a match/case statement
  (`repro/F32d-match-in-brackets-later-match-statement.py`): `f(match)` / `match = 1` gives `<switch>match <condition><expr><operator>=</operator> 1…`;
  likewise `match.y()`, `match, rest = g()`, and `case = 1` / `case.y = 1` after `f(case)` (`<case>`). Real code: `self.assertIsNone(match)`
  followed by `match, rest = …` and `match.add_note(…)` in CPython `test_exception_group.py` (28 statements in that file). 8 of 6654
  corpus files have phantom match/case elements (43). Found by the statement span check (iteration 45).
- b. Local variant (`repro/F32b-soft-keyword-at-eol-next-print.py`): when a line ends with `type`, `match`, `case`, `print`, or `exec`
  (`x = type`, `x = y.match`, `import type`, `del case`, `global print`, `assert type`, `x = not exec`), the immediately following
  statement's `print(...)`/`exec(...)` becomes a Python 2 statement. Only the next statement; a statement in between avoids it.
  `x = type` / `print(a)` is plausible in real code. (Systematic soft-keyword × context leak matrix, iteration 39.)
- c. Same trigger, other effect (`repro/F32c-eol-match-next-switch.py`): after a line ending in `match`/`case`, a next statement
  starting with that word becomes a `match`/`case` statement: `x = match` / `match(a)` gives `<switch>match<condition>…`, and
  `x = case` / `case.y = 1` gives `<case>`. Real shape: `m = pattern.match` / `match(s)`. A blank line or another statement in between
  avoids it; `type` does not do this.
- The keyword argument itself is also mismarked; see F33.
- Real code: `with self.subTest(case=…)` in CPython `test_named_expressions.py` turns 30+ later `exec(code, {})` calls into
  `<exec>` statements. 5 of 4655 CPython/pydantic files contain such phantom print/exec statements (43 elements). Both develop builds.
  Found by the construct census (iteration 38).
- Prevalence (iteration 95, text scan of all 13 corpora, 13,918 files): 347 files use `pytest.raises(…, match=…)`, the most common
  trigger; 40 files (0.3%) have a `match=`/`case=` keyword argument followed later by a `print(`/`exec(` statement and are affected.
  Most in pytest's own tests (14 of 274), pydantic (14) and CPython (8).


### F33 Markup: keyword arguments named `match`, `case`, `type`, `print`, `exec`, or `void` are marked as an assignment expression
- `repro/F33-soft-keyword-keyword-argument.py`: `f(match=1)` gives `<argument><expr><name>match</name><operator>=</operator><literal>1</literal></expr></argument>`;
  any other name gives `<argument><name>x</name>=<expr><literal>1</literal></expr></argument>`.
- Very common: `pytest.raises(E, match=…)`, argparse `add_argument(…, type=int)`, `subTest(case=…)`. 225 of 6662 corpus files use
  such keyword arguments, and 888 arguments are mismarked. Queries for keyword arguments miss them, and the `=` is reported as an operator.
- Found with a 174-name × 18-position identifier matrix (iteration 41): C, C++, C#, Java, Qt, and C preprocessor words (`new`, `this`,
  `default`, `template`, `operator`, `signal`, `delegate`, `include`, …) are all handled as plain names in every position; only these
  six names differ. `void` differs only as a keyword argument.


### F34 Markup: a list continued on a column-0 line inside a block ends the `<array>` and swallows the rest of the file into the block
- `repro/F34-list-continued-at-col0.py`: `if a:` / ` x = [` / `]` / `z = 4` gives `<array>[</array>` followed by a bare `]`, and
  `z = 4` (and every later top-level statement, def, or class) ends up inside the `if` block.
- Any line of the list at column 0 triggers it: `x = [1,` / `2]` and `x = [` / `]` alike. A continuation at column 2 under a
  4-space block is fine, as are `{…}` and call parentheses at column 0 (unlike F9's `(`).
- Real code: a call whose first argument is a triple-quoted string ending at column 0 followed by a list (`self._run_check("""` /
- Same rule as F9 (iteration 64): F34 is the one-block case. Kept separate for the extra symptom (the rest of the file joins the block).
  `…` / `""", [` / `…` / `])` in CPython `test_htmlparser.py`; also `test_logging.py`, `test_pprint.py`, `test_tokenize.py`). Found by the
  bracket-alignment check (iteration 43). Both develop builds.


### F35 Markup (low): a chained conditional expression in a list or tuple with another element, in an `if` condition, moves the closing bracket and block outside `<if>`
- `repro/F35-chained-ternary-in-if-list.py`: `if [a if b else c if d else e, f]: pass` gives
  `<if>if <condition>…<array>[… , <expr><name>f</name></expr></array></expr></condition></if>]<block>:…</block></if_stmt>`: the `]` and the
  whole block are outside `<if>`. The same for tuples (`if x in (a if b else c if d else e, f):`) and for the ternary in any position.
- Needs a chained ternary (`… else c if d else e`) plus another element; a single ternary is fine. `while`, `for`, `with`, `assert`,
  sets, and calls are fine. Found by the grammar generator + bracket check (iteration 44). Both develop builds.


### F36 (merged into F20)

### F37 Markup: a one-token statement with a trailing comment, right after a nested block and before `except`/`finally`/`else`/`elif`, closes the compound statement
- `repro/F37-trailing-comment-one-token-before-except.py`: `try:` / `    if c:` / `        r` / `    raise  # p` / `except E:` / `    w` gives
  `<try>…<throw>raise</throw></block_content></block></try>  <comment># p</comment><catch>…`: the `try` ends at `raise`, and the comment and
  the `except` clause are outside it. Same with `finally:`, `try … else:`, `for`/`while … else:`, and `if … elif`/`else`
  (`if c:` / `    if d:` / `        x` / `    pass  # c` / `else:` closes the `if_stmt` at `pass`, and the `else` starts a second `<if_stmt>`).
- Needs all three: a nested block that ends just before, a one-token statement (`raise`, `return`, `pass`, `break`, a bare name),
  and a trailing comment. Fine: `raise E  # p`, `x = 1  # p`, `f()  # p`, no comment, or another statement after it.
- Real code: `raise  # pragma: no cover` before `except` (pydantic `_internal/_contextlib.py`); 4 of 4663 CPython+pydantic files.
  Distinct from F13 (own-line comments). Found by the span check (iteration 46). Both develop builds.
- Correction (iteration 61): the first test of `if … else` searched the output for `</if> <comment`, but for `if` the element that
  closes early is `</if_stmt>`, so that test could not detect the bug. `if`/`elif`/`else` are affected.
- Trigger matrix (iteration 78: 31 statement forms × 7 comment spellings × 6 clause kinds, 1246 files): every one-token statement
  triggers it, not just the keywords: a name, a number, `None`, `...`, `pass`, `return`, `raise`, `yield`, `break`, `continue`,
  `print`. Any non-empty comment works (`# c`, `#c`, a tab before `#`, `#!x`, `# type: ignore`); an empty `#` does not, except after
  `print`. Never: strings, two or more tokens (`return x`, `x.y`, `f()`, `-x`, `(x)`, `x, y`, `x;`, `pass;`), or no comment.
  Clauses: `else`/`elif` of `if`, `for`/`while … else`, `except`, `finally`.

### F38 Markup (low): a call in a `del` target is not marked up
- `repro/F38-del-target-with-call.py`: `del f().x` gives `<delete>del <name>f</name>().x</delete>`; the argument list, attribute, and any
  subscript after the call are bare text. Also `del globals()["k"]`, `del A().x`, `del type(item).a`, `del a, f()[0]`,
  `del self.loader.__class__.mro()[1].set_data`.
- Fine: `del a.b`, `del a[0]`, `del a[f(x)]` (a call inside an index), slices. Related to F10 (del targets are parsed as names
  only), but no text is misplaced. 15 targets in 11 CPython/pydantic/Django files. Found by the expression span check
  (iteration 49). Both develop builds.


### F39 Position (low, all languages): each control character written as `<escape>` loses one column for the rest of the line
- `repro/F39-escaped-control-char-position.py` (contains a raw U+001C): `x = "a<0x1c>b"; yy = 2` with `--position` gives the string
  `pos:end="1:8"` (should be 1:9) and `yy` `pos:start="1:11"` (should be 1:12). Two control characters shift by two.
- Any character srcML writes as `<escape char="…"/>` (`\x01`–`\x1f` other than tab/newline/CR, such as `\x0b`, `\x0c`, `\x1c`–`\x1e`): valid
  inside Python strings and comments. The same in C (`int x = "a\x01\x02b"; int yy;` puts `yy` at 1:19 instead of 1:21), so it is
  in the shared position code, not the Python parser. Round-trip is unaffected. Found by the span check on Unicode/control-character
  line-break cases (iteration 50). Both develop builds.


### F40 (merged into F8)

### F41 (merged into F4h)
- Moved to F4 h (iteration 59): the same symptom class (text silently dropped after a malformed construct, exit 0) as F4c `@[def`.

### F42 Markup (low): number lexer gaps: an underscore in a float's fraction splits signed exponents; some imaginary forms typed `number`
- `repro/F42-underscore-fraction-exponent.py`: `x = 1.0_5e+3 * 2` gives `<literal type="number">1.0_5e</literal><operator>+</operator>
  <literal type="number">3</literal> <operator>*</operator> …`: the signed exponent is split off, so `* 2` binds to `3`. `-` and `E` too.
  `y = 1.0_5j` (and `1.0_5e3j`, `1_0.0_1j`, `1.0_5J`) is typed `number` instead of `complex`.
- Number matrix (iteration 68: 168 valid number forms × 5 contexts, checking literal text and type): the split happens for every
  float with `_` in the fraction and a signed exponent (`1.5_6e+3`, `1_2.5_6E-3`, `1.5_6e+3_0`). Imaginary numbers are typed
  `number` instead of `complex` in three cases: `_` in the fraction (`1.5_6j`), a leading `.` (`.5j`, `.5e+3j`), and `_` in the
  exponent (`1e3_0j`, `1.5e+3_0j`). All integers (decimal, `0x`/`0o`/`0b` in either case, with underscores) and the other floats are right.
- Needs a digit before the `.` and an `_` after it: `2.5e+3`, `1_0.5e+3`, `.1_0e+3`, `1.0_5e3`, `1e+1_0` and `1.5j` are right, and
  oddly so is `1.0_5e+3j`.
- Real code: CPython `Lib/statistics.py` (`2.50908_09287_30122_6727e+3`, 45 constants in the inverse-normal-CDF tables); 1 of 7632
  corpus files. Found by the new leaf-token check (iteration 67). Both develop builds.

### F43 Markup (low): adjacent `--` and `++` are one operator (C increment/decrement), which Python does not have
- `repro/F43-double-plus-minus-operator.py`: `x = a--b` gives `<name>a</name><operator>--</operator><name>b</name>` (Python: `a - (-b)`),
  and `y = ++c` gives `<operator>++</operator><name>c</name>` (two unary `+`). `---a` is `--` + `-`. With spaces (`a - -b`) they are
  separate operators; `~~a` and `-+a` are right.
- Real code: CPython `_pydecimal.py` `a--n//a>>1` (integer square root), `test_grammar.py` `---1*1`, `test_unary.py` `--2`, SymPy `test_power.py` `--sqrt(…)`; 6 in 4 of
  7632 corpus files. Found by the operator matrix (iteration 69). Both develop builds.

### F44 SANITIZER: `--position` reads and writes out of bounds when an end tag arrives with no open element (every F5 input)
- `repro/F44-position-end-tag-empty-stack.py` (= F5e, valid code): `srcml --position` on the ASAN build reports
  `heap-buffer-overflow … READ of size 8` in `srcMLOutput::positionToken` (`srcMLOutput.cpp:1703`), "8 bytes before" the
  `startElementStack` vector allocated at line 1693. All F5 repros (a–e) do the same with `--position`; without it they only fail
  with F5's error.
- Cause: for an end tag, `tokenQueue[startElementStack.back()].end = Position(…)` runs when `startElementStack` is empty (the
  parser emitted more end tags than start tags, F5's condition). `back()` on an empty vector reads before the buffer, and the
  garbage index is then used for a write into `tokenQueue`: an out-of-bounds write. The develop release build exits 1 with F5's
  message every time (5 of 5 runs), so the write currently lands somewhere harmless, but it is undefined behavior on input as
  small as `1(?)?`, and on valid code via F5e.
- Also reached without `--position`: `--tabs N` turns on position tracking (`pos:tabs` and `pos:start`/`pos:end` attributes), and so
  does declaring the position namespace with `--xmlns pos=http://www.srcML.org/srcML/position` (iteration 81).
- Fix direction: check `startElementStack.empty()` before using `back()` (and let F5's unit-end check report the imbalance).

### F45 CRASH: srcQL queries with `*$VAR` inside a quote segfault on Python units
- `srcml --srcql="FIND print('*\$X')" repro/F45-srcql-quote-star-var.py` segfaults on the develop release build (rc 139). Minimal query:
  `'*$` (three characters). Also `"*$`, `'*$X`, `FIND $F("*$X")`, `FIND $X = '*$Y'`. Fine: `*$`, `'$`, `'+$`, `FIND '$X'`,
  `FIND $X * $Y`, `FIND 'a' * $Y`, and all of these on a C++ unit.
- ASAN/UBSan: `xpath_node.hpp:46: runtime error: member call on null pointer of type 'struct XPathNode'` in `XPathNode::add_child`
  ← `XPathGenerator::organize_add_calls` (`xpath_generator.cpp:833`, recursive) ← `get_xpath_from_argument` ← `convert` (:277) ←
  `srcql_convert_query_to_xpath` (`libsrcql.cpp:53`). The query pattern is parsed as Python, where `'*$` is an unterminated string;
  the XPath generator then dereferences a missing node.
- Found by fuzzing srcQL query strings (iteration 82: 443 queries, 1 crash). A user searching for string contents (`print('*$X')`)
  can hit it.

### F46 CRASH: srcQL `WHERE COUNT`/`WHERE MATCH(` without a closing parenthesis read past the query (any language)
- `srcml --srcql='FIND $X WHERE COUNT' repro/F46-srcql-where-unterminated.py`: ASAN `stack-buffer-overflow` in
  `XPathGenerator::convert` (`xpath_generator.cpp:361`). The release build segfaults (rc 139) on `FIND $X WHERE COUNT(` and
  `FIND $X WHERE COUNT($X`; for bare `COUNT` it happens to exit 0. Same on a C++ unit.
- Cause: the `COUNT(` scanner (`:352–364`) takes `find("(")` without checking for `npos` and runs `while (count != 0)` over
  `other_clause[j]` with no bound, so a missing `)` walks off the end of the string.
- b. `FIND $X WHERE MATCH(`: UBSan `reference binding to null pointer`, release segfault. The `MATCH(` branch (`:336–344`) uses
  `args[0]` and `args[1]` from `split(match_content, ",")` without checking how many there are. `WHERE MATCH($X)` (one argument)
  and bare `WHERE MATCH` are fine.
- Found in iteration 84 (1500 grammar-generated queries); both are easy to type while editing a query.

### F47 Performance: chained srcQL `FOLLOWED BY` with variables grows as about the 4th–5th power of file size (any language)
- `srcml --srcql='FIND $A FOLLOWED BY $B FOLLOWED BY $C' repro/F47-srcql-followed-by-800-lines.py` (the first 800 lines of
  CPython's `dataclasses.py`) takes 8.2 s on the develop release build; 400 lines take 0.28 s, 200 lines 0.009 s. The full
  1832-line file takes over 16 s with `FIND '$S' FOLLOWED BY $X FOLLOWED BY s`, which is how the fuzzer's 20 s timeout found it.
- C++ is worse: the same query on the first 200/400/800 lines of `src/libsrcml/srcml_transform.cpp` takes 0.21/2.6/28 s.
- One `FOLLOWED BY` stays fast (0.06 s Python, 0.15 s C++ at 800 lines), and chains of literal names (`x FOLLOWED BY y FOLLOWED
  BY z FOLLOWED BY w`) are instant. So the cost is in the XPath generated for a chain with unbound variables, likely nested
  `following::` searches over every element.

### F48 Markup: `except* A, B:` (PEP 758, Python 3.14) splits the `except*` keyword and binds `B` as a name
- `repro/F48-except-star-two-types.py`: `try: pass` / `except* A, B: pass` gives
  `<catch>except<alias><expr><operator>*</operator> <name>A</name></expr>, <name>B</name></alias>`: the `*` leaves the keyword and
  becomes a unary operator on `A`, and `B` is marked as the bound name of Python 2's `except A, e:`. `except*` never existed in
  Python 2, so only the Python 3.14 reading (catch `A` or `B`) applies.
- Same with a dotted first type (`except* A.b, B:`). Fine: `except* A, B, C:` (a tuple of three, correctly), `except* (A, B):`,
  `except* A as e:`, `except* (A, B) as e:`, and `except* A:` (keyword `except*`).
- Iteration 86.

### F49 CRASH: `--xpath` + `--element` on a result that includes the `<unit>` element double-frees (any language)
- `srcml repro/F49-xpath-element-wraps-unit.py --xpath=/src:unit --xmlns:pre=urn:x --element=pre:w` aborts on the develop release
  build with `double free or corruption (fasttop)` (rc 134; rc 139 when parsing from source in the same command). ASAN: SEGV in
  `xmlFreeDoc` ← `srcml_transform.cpp:649` (the transformed document's deleter) ← `srcml_unit_apply_transforms` (`:955`).
- Any result set containing the unit does it: `/src:unit`, `/src:unit | //src:name`, `//text()/..` (the unit holds text such as
  newlines between top-level statements), and `//src:*[1]` on a file with no elements (only `\n`). Same on C++ units.
  `--attribute=pre:a=1` on the unit is fine, and `--element` on anything inside the unit is fine.
- Found in iteration 88 by inserting elements/attributes with 9 XPaths into 223 files and converting back to source; apart from
  this crash and the known F3/F5 inputs, the source came back unchanged in every case.
- b. Wrapping an attribute (iteration 97): `srcml x.py --xpath=//@filename --xmlns:pre=urn:x --element=pre:w` aborts with
  `free(): invalid pointer` (release rc 134, 3 of 3 runs); ASAN `attempting free on address which was not malloc()-ed` in the same
  deleter (`srcml_transform.cpp:649`). Wrapping elements, text nodes and comments is fine. So `--element` is only safe on nodes
  that are children of an element inside the unit.

### F50 SECURITY: `--to-dir` writes units to absolute and `../` filenames outside the target directory (any language)
- `srcml repro/F50-to-dir-escape.py -f ../escaped.py -o a.xml`, then `srcml a.xml --to-dir out` writes `escaped.py` next to `out`,
  not inside it (rc 0, no warning). `-f /abs/path/x.py` writes to `/abs/path/x.py`, and `-f sub/../../x.py` also escapes.
  `-f inside/ok.py` correctly goes to `out/inside/ok.py`. Develop release build.
- Archives record the path as given on the command line, so any archive built from absolute paths (`srcml $PWD/*.py`,
  `--files-from` with absolute paths) extracts back over the original files instead of into `--to-dir`. That is how it was found:
  iteration 89 extracted a 56-unit archive with `--to-dir out`, `out` stayed empty, and the 56 input copies were rewritten in place
  (same content, so nothing was lost).
- An archive from someone else can carry any `filename` attribute, so extracting it with `--to-dir` can overwrite any file the user
  can write (the "zip slip" problem). Archive tools normally strip a leading `/` and refuse `..` components.
- Tar entries keep such names too: `repro/F50b-tar-escaping-names.tar` holds `../up.py` and `/abs.py`; `srcml F50b….tar -o a.xml`
  stores them unchanged, so `--to-dir` on that archive writes outside the target (iteration 90).
- c (low): `--unit 0` outputs unit 1 with rc 0; `--unit 57` on a 56-unit archive correctly says "Requested unit 57 out of range".

### F51 NOTWF: a filename that is not valid UTF-8 is copied raw into the `filename` attribute (any language)
- `repro/F51-non-utf8-filename.tar` holds `lat\xe9.py` (Latin-1 `é`). `srcml F51….tar` writes `filename="lat\xe9.py"` with the raw
  byte 0xE9, so the output is not well-formed XML and the whole archive fails to load in an XML parser. Same when the file is named
  on the command line (`srcml lat\xe9.py`) and with `-f "$(printf 'n\xe9.py')"`. The file content itself is fine.
- Same family as F24 (invalid UTF-8 copied into the XML), but through the name, which comes from the filesystem, a tar, or `-f`.
  Found in iteration 90.

### F52 Data loss: a NUL byte in a tar or zip entry splits it into two units with the same filename
- `repro/F52-nul-in-tar-entry-splits-unit.tar` holds `n.py` = `a = 1\0b = 2\n`. `srcml F52….tar` gives two units both named `n.py`
  (`a = 1` and `b = 2`), and the NUL is gone. `--to-dir` then writes `n.py` twice, keeping only `b = 2`. Same from a zip. Read
  directly (`srcml n.py`), the same file is one unit with `<escape char="0x00"/>`.
- A compressed file inside a tar (`g.py.gz`) is not decompressed: its 31 bytes become 7 units named `g.py.gz`, split at each NUL,
  holding the compressed bytes read as Latin-1. Directly, `srcml g.py.gz` decompresses correctly to `g.py`. Found in iteration 90.

### F53 Lost input: a zip entry with the UTF-8 name flag silently stops reading the zip (any language)
- `repro/F53-zip-utf8-name-stops-reading.zip` holds `a.py`, `ü.py`, `b.py` (Info-ZIP marks `ü.py` with flag 0x800). `srcml F53….zip`
  outputs only `a.py`, with rc 0 and nothing on stderr: the UTF-8-named entry and every entry after it are dropped. A zip that
  starts with such an entry gives an empty archive. Same under `LC_ALL=C.UTF-8`. In a tar the same names work.
- Likely cause: the input loop in `src_input_libarchive.cpp:241` continues only while `archive_read_next_header` returns
  `ARCHIVE_OK`; libarchive returns `ARCHIVE_WARN` for such entries (name conversion), which ends the loop as if at EOF.
- Found in iteration 90. Non-ASCII names in zips are common (zips made on macOS and Windows, localized projects).

### F54 Exit status: malformed or truncated srcML input is reported on stderr but exits 0, with partial output (any language)
- a. `repro/F54-truncated-archive.xml` (a 3-unit archive cut off inside unit 2): `srcml F54-truncated-archive.xml -S -o out.py`
  prints `Error Parsing: Premature end of data in tag expr line 7` and exits 0; `out.py` holds only unit 1. The same with `-X`,
  `--xpath=…`, `-L` (lists 1 unit), and `--to-dir` (writes only `a.py`). Scripts that check the exit status, which is all of
  them, take a damaged archive (interrupted write, partial download, full disk) as complete and lose the rest without notice.
- b. `repro/F54b-truncated-unit.xml` (one unit, no `</unit>`): `srcml F54b….xml -S` exits 0 with empty output when writing to
  stdout, but exits 1 with `-o out.py`. Same for a mismatched end tag and an undefined entity: the exit status depends on where
  the output goes, not on the input.
- F24's impact (an archive with invalid UTF-8 extracts only the units before it, exit 0) is this behavior; F24 is the writer
  producing bad XML, F54 is the reader accepting it.
- c (low). `repro/F54c-junk-after-unit.xml` (`<unit …>a = 1</unit>junk b = 2`): text after the root element is dropped with no
  message and exit 0.
- Found in iteration 93: 1500 XML-level mutants of srcML files (removed, duplicated, renamed tags; truncation; entities, CDATA,
  comments, PIs, NUL, 70 KB attributes, 5000 nested elements, broken namespaces, nested units). ASAN on `-S`, `-L`, `--unit 1 -S`,
  `--xpath`: no sanitizer reports, crashes or timeouts in 6000 runs; 40 non-well-formed mutants exited 0 from `-S`.

### F55 CRASH: an `--xpath` result that includes the document node segfaults (any language)
- `srcml repro/F55-xpath-document-node.py --xpath=/` segfaults on the develop release build (rc 139), every run; same for a C++
  unit. Also `/.`, `//.`, `(/)`, `/self::node()`, and `//src:unit/..`. Fine: `//src:name/..`, attribute results (`//@filename`),
  text results (`//src:name/text()`), and number/string results (`count(…)`, `string(/)`).
- UBSan: `srcml_transform.cpp:600: member access within misaligned address 0xffffffffffffffff for type 'struct xmlNs'` in
  `usesURI` ← `srcml_unit_apply_transforms` (`:842`). The result-node loop reads the namespace of each node as if it were an
  element; the document node (an `xmlDoc`) has no such field. Related to F49 (which crashes when the unit element is wrapped).
- Iteration 96.
- Namespace nodes do the same (iteration 97): `--xpath=//namespace::*` segfaults (release rc 139), UBSan at the same `usesURI`
  line. So every node type that is not an element, text, comment or attribute crashes the result loop.

### F56 SANITIZER: `--xpath` followed by `--xslt` reads freed memory
- `srcml repro/F56-xpath-then-xslt.py --xpath=//src:name --xslt=repro/F56-identity.xsl`: ASAN `heap-use-after-free` READ in
  `srcml_unit_apply_transforms` (`srcml_transform.cpp:801`); the memory was allocated by libxslt's `xsltCopy` and freed by
  `xmlFreeDoc` in `xsltTransformation.cpp:82`. The XPath result loop still points into the document the XSLT step freed.
- The release build exits 0 with plausible output (3 of 3 runs), so the corruption is silent. Any language; any stylesheet that
  copies nodes. `--xslt` alone and `--xpath` alone are clean.
- Iteration 96.

### F57 CRASH: a RELAX NG schema that is XML but does not compile aborts with `terminate called without an active exception`
- `srcml repro/F57-relaxng-invalid-schema.py --relaxng=repro/F57-relaxng-undefined-ref.rng` (the schema has `<ref name="a"/>`
  with no matching `<define>`): libxml2 prints `Relax-NG parser error : Internal found no define for ref a`, then srcml aborts
  (rc 134). The same with an XSLT file as the schema. A non-XML file or a missing file correctly gives
  `srcml: error with relaxng transformation` and rc 1; a valid schema that matches nothing gives rc 0.
- An exception escapes a thread (no handler), so a schema mistake kills the process. Iteration 96.

### F58 Markup: trailing whitespace after a one-line block body pulls the next statement into the block
- `repro/F58-trailing-space-one-line-body.py`: `if b: c ` (trailing space) / `x` puts `x` inside the `if` block
  (`<block_content> <expr_stmt>c</expr_stmt> \n<expr_stmt>x</expr_stmt></block_content>`). Without the trailing space `x` follows the
  `if_stmt`. A trailing tab does the same.
- Every one-line compound body: `while b: pass `, `for v in b: v `, `def f(): return 1 `, `class C: pass `, `with a: b `,
  `try: a ` / `except: b `, multi-token bodies (`if b: c = 1 `, `if b: f(a) `) and `;` chains (`if b: c; d `), at top level or
  nested (the absorbed statement may be several dedent levels out). A blank line before the next statement avoids it.
- Same effect as F27 (one-token body with no space after the colon) but a different trigger: here the space after the colon is
  present and the body can be any length. Silent (exit 0, exact round trip).
- 2 of 13,918 corpus files have the shape (linted projects strip trailing whitespace), but it is common in hand-edited scripts.
  Found by the new `ast.unparse` differential (iteration 98).

## Questionable markup (low priority; the spec doesn't say)
- `--text` interprets backslash escapes (iteration 76; all languages): `srcml -l Python --text 'x = "\xa0"'` stores an actual
  U+00A0 in the string literal instead of the four characters `\xa0`, so Python source with escapes or regexes passed through `--text`
  is changed (22 of 100 small corpus files). `--help` only says "Input source code from STRING". Probably intended for `\n`, but undocumented.
- Complex literals (iteration 67): `1+1j` and even `1.5 + 3j` (with spaces) are one `<literal type="complex">`, so the `+` is not an
  operator. Python has no complex literal with a real part; `x = 2 * 1.5 + 3j` gives `2 * <literal>1.5 + 3j</literal>`, which reads
  as `2 * (1.5 + 3j)` although Python computes `(2 * 1.5) + 3j`. It also defeats srcQL: `FIND x = a + $V + 1j` cannot match
  `x = a + 1e-3 + 1j`, because the code has the merged literal `1e-3 + 1j` (iteration 83). ~1000 tokens in CPython's complex/cmath tests.
- `with (open(a) as f, open(b) as g):`: the parenthesized with-items become a `<tuple>` that contains `<alias>`.
- `class C(B, metaclass=M)`: the keyword becomes `<super><expr><name>metaclass</name><operator>=</operator>…`,
  unlike call keyword arguments (`<argument><name>k</name>=<expr>`).
- `from a.b import c`: the module is a flat `<name>a.b</name>`, while `import a.b` and `x = a.b` nest
  `<name><name>a</name><operator>.</operator><name>b</name></name>`. The testsuite expects the flat form
  (`from b.c.d`, `from ..module`), so this is intentional but inconsistent.
- `from a import *`: `*` is a `<name>`.
- Generator expression `(i for i in y)`: parens are `<operator>`, with no container element (lists, dicts and sets get one).
- Comprehensions with several `for` clauses nest each later clause inside the previous clause's `<range>`:
  `[a for b in c for d in e]` gives `<range>in <expr><name>c</name></expr> <comprehension><for>for d in e…</for></comprehension></range>`,
  so the second clause reads as part of the first clause's iterable. (Found while calibrating the census, iteration 37.)
- A call on a parenthesized callee is not a `<call>`: `(f)()` and `(lambda: 0)()` give `<operator>(</operator>…<operator>)</operator><tuple>()</tuple>`,
  so the argument list is marked as an empty tuple (and with arguments, `(f)(a)`, as a tuple). Common idioms like `(a or b)()` and an
  immediately invoked lambda lose their call markup.
- A call on a parenthesized receiver marks only the method: `(a).b()` gives `<operator>(</operator><name>a</name><operator>)</operator><operator>.</operator><call><name>b</name>…`.
  This matches `a().b()` (each call is separate), so it is consistent, but the receiver and `.` are outside the `<call>`.
- `except A, B:` (two types, no parentheses) is marked as Python 2's `except A, e:` (`<alias>` with `B` as the bound name), but
  `except A, B, C:` becomes a tuple. In Python 3.14 (PEP 758) both mean "catch any of these types"; srcML has no version setting,
  so the two-type form is ambiguous. Iteration 86.
- Spec disagreement: srcML puts the newline that ends a block's last line inside `<block_content>`
  (`…<expr_stmt>B</expr_stmt>\n</block_content></block></if></if_stmt>`), mid-file and at end of file. Every block example in the
  spec (36 of 123 examples; e.g. "if A: / B") shows the closing tags right after the last statement and the newline after them.
  srcML is consistent about it, and either reading is defensible, but the spec and the parser should agree. Iteration 91.

## Unsupported syntax
- t-strings (PEP 750, Python 3.14): `t"{a}"`, `tr"…"`, and `rt"…"` → `<name>t</name><literal type="string">"{a}"</literal>`.
  Other prefixes (`Rb`, `BR`, `u`, `U`, `F`, `fR`) are fine.
- Lazy imports (PEP 810, Python 3.15; already used in CPython `Lib/`, e.g. `inspect.py`, `pdb.py`, `contextlib.py`): `lazy import socket`
  gives `<expr_stmt><expr><name>lazy</name> import <name>socket</name></expr></expr_stmt>` (bare `import` text), and
  `lazy from m import (` / `…` / `)` likewise. 42 statements in 300 sampled CPython files; 40 CPython 3.15 `Lib/` files use it.
  (Iteration 45.)
- Source encoding declarations (PEP 263, iteration 66): `# coding: cp1252` / `x = '€'` comes out as `'\x80'`, and koi8-r,
  shift_jis and euc-jp text as Latin-1 mojibake (`привет` → `ÐÒÉ×ÅÔ`). srcML ignores the declaration: it tries UTF-8 and falls back
  to Latin-1, so `latin-1` files are right unless their bytes happen to be valid UTF-8 (`# coding: latin-1` / `'\xc3\xa9'` gives
  `é`, Python `Ã©`). The default round trip is byte-exact except where F1 applies. Workaround: `--src-encoding=<enc>` decodes all of
  these correctly. 17 of 7821 corpus files declare a non-UTF-8 encoding (iso-8859-1 11, latin-1 3, koi8-r 2).
- A tar inside a tar (`nested.tar` holding `plain.tar`) gives an empty archive with rc 0 and no message (iteration 90).

## Not bugs (expected behavior)
- ASAN-only stack overflows at about 400 nested `(`/`[`/`f(`: ASAN frames are bigger, and the develop release build handles 20000 (see F15).
- xmllint rejects srcML deeper than 256 (2048 with `--huge`). The harness checks well-formedness with expat
  instead.
- CRLF and a lone CR are normalized to LF, and a UTF-8 BOM is dropped, on round trip. The harness ignores these.

## Coverage log
- Iteration 1: CPython `Lib/` (Lib/*.py, Lib/test, Lib/asyncio; 1505 files < 400 KB). No hangs, crashes,
  or sanitizer errors. Round-trip failures: F1 and F2.
- Iteration 1 hand snippets checked OK: walrus, async def/for/with, await, slices, `*`/`**` args,
  dict comprehension, raise-from, return annotation, `except*`, match (class, sequence, mapping, or, guard,
  as patterns), decorated generic class, f-string format spec, starred list, `global a, b`,
  `not in`/`is not`, lambda with args/kwargs.
- Iteration 2: `mutate.py` with seed 1, 600 cases (CPython chunks with truncation, token insertion, deletion,
  indent changes, splicing, repeats, and newline changes). Results: 3 SANITIZER (all F3), 2 ROUNDTRIP
  (F2 variant, F4), 102 CR-only (expected).
- Iteration 3: `mutate.py` with seed 2, 1000 cases. Results: 1 SANITIZER (F3), 1 ERROR (F5), 8 ROUNDTRIP
  (F4 a–e, plus 2 F2 variants with extra text). No hangs.
- Iteration 4: stress cases in `cases/deep/` (26 kinds: deep nesting, long chains, long lines, many
  decorators, elifs, tabs, continuations) gave F6 and nesting depths. `mutate.py --tokens` with seed 3
  (1500 random 2–10 token sequences) gave F4f only.
- Iteration 5: new `markup_check_python.py` heuristics (wrong-parent keywords, non-identifier `<name>`, empty `<expr/>`,
  stray operator text; only on files that compile) over the 1505 seed files. Found F7, F8, and F9; logged from-import
  naming as questionable and `lazy import` as unsupported.
- Iteration 6: black `tests/data` corpus (396 files, sparse clone in srcML-fuzz-corpus/black). All round-trip OK.
  The markup checker (now with `-v` context) found F10, F11, and F12. Type-param default hits are F8.
- Iteration 7: new `context_diff_python.py`, a differential oracle that checks a statement's markup is the same in
  13 contexts (top/def/class/if/else/for/while/with/try/except/case/async def/nested/tab indent) as at top level
  (or in a def body). 94 statements, about 1250 files: only `case` differs, and all of it is F7, now scoped above.
  Semicolon-separated and one-line compound statements are fine.
- Iteration 8: comment placement (column 0 or partial-dedent comments in blocks, before continuation clauses,
  between decorators, inside parameter lists and brackets) found F13. Docstring rules found F14. Comments inside
  blocks and brackets and between a decorator and `def` are fine.
- Iteration 9: `mutate.py` with seed 4, 1000 cases from black seeds. 2 SANITIZER (F3), 6 add-ROUNDTRIP (F2),
  2 drop-ROUNDTRIP (F4a), 1 ERROR (new F5b trigger; F5 restructured around the shared unit-end failure).
- Iteration 9 recheck (prompted by the user): confirmed the ASAN build is current develop (`libsrcml.so.1 → 1.2.0`;
  the old `libsrcml.so.1.1.0` is a stale leftover). Built a develop RelWithDebInfo build and reran all repros plus the
  timing and nesting checks against it. Corrected the F5 heap-corruption claim (1.1.0 only), F6 timings, and F13
  (try/except also breaks). Added F15 (a Python-specific deep-nesting segfault, previously masked by the 1.1.0
  comparison). The context-differential run with comment statements is what exposed the F13 try/except miss.
- Iteration 10: develop unchanged (5ac8f2e1e). 73 literal edge cases (`cases/lit/`): string prefixes, PEP 701 f-strings,
  t-strings, escapes, continuations in strings, unterminated strings at EOF, and numeric forms. All round-trip exactly
  (including unterminated strings). Found F16, F17, and the t-string gap.
- Iteration 11: develop unchanged (5ac8f2e1e). pydantic corpus (3161 files, clone in srcML-fuzz-corpus/pydantic): all
  round-trip OK with no crashes or hangs. The markup checker only hit known issues (F7: a ternary in a `case {...}` body;
  F11: `{…: a | b as name}`). Mainstream typed code is handled well; the remaining bugs are in less common syntax.
- Iteration 12: Python 2 syntax and `print`/`exec` used as names. Found F18 and F19.
- Iteration 13: soft keywords as names (`match`/`case`/`type`/`_`) found F20. Harness fixes: `show.sh` used to drop
  the final newline (it now adds one; set `SHOW_NO_NL=1` to omit). I rechecked that F7–F19 reproduce from their
  newline-terminated repro files. `run.sh` now retries the default unparse encoding before reporting ROUNDTRIP, which
  removes false positives for non-UTF-8 sources such as KOI8-R. 400 seeds with the final newline stripped: no other
  markup changes.
- Iteration 14: new `position_check.py` oracle for `--position` (recomputes leaf element start/end from the text). 300 seed
  files and 20 edge cases are clean. 1000 mutants with `--position`: crashes only from F3 and F5; positions differ only
  for F21 and the end-of-trailing-tab convention (a comment ending in `\t` ends at the tab's last column, which is fine).
- Iteration 15: new `gen_python.py` grammar generator (random valid programs from nested templates, filtered by
  `compile()`). 800 programs: all round-trip; markup checker plus parallel auto-minimization (predicate = compiles
  and keeps the same checker message), then hand reduction. Found F22 and F23; the other hits were F11, F17, and
  the questionable `from .m` naming.
- Iteration 16: grammar generator seed 6, 1500 valid programs. 1 ROUNDTRIP (an F2 variant on valid code, where `if a:b\` /
  `(c)` needs no operator; F2 updated). 25 markup-check hits, 11 distinct messages auto-minimized: all known (F11, F16, F17,
  F22, F23).
- Iteration 17: new `gen_triage.sh` (one command for generate → run → markup check → parallel minimize) on the widened
  generator, seed 7, 1200 programs. All round-trip. 211 checker hits: 61 were `=` in `<typedef>` (matches the spec; the checker
  now ignores it), and the 9 minimized messages were all known (F9, F16, F17, F23). Extended the F23 scope to generator expressions
  with a call iterable. Hand-checked the new constructs (step slices, chained comparisons, star assignment, `type T[U]`, `except*`,
  `while…else`, parenthesized multi-line `with`, calls with comments): all fine.
- Iteration 18: srcML features around the Python parser. Extension detection works for `.py`, `.pyi`, `.pyw`, and `.PY`
  (an extensionless shebang script is not detected, which is expected). A 300-file archive is deterministic across two
  runs, ASAN-clean, and round-trips byte-exactly through `--to-dir` apart from F1b (found here).
- Iteration 19: new `mutate.py --indent` mode (keeps each line's code and randomizes its leading whitespace: spaces,
  tabs, mixed, form feeds, whitespace-only lines, comment lines, stray continuations). Seed 8, 1500 cases: 12 SANITIZER
  (all F3 at OffSideRule.cpp:419), 37 add-ROUNDTRIP (all contain continuations; 3 minimized were F2: `with:: \`,
  `class: s\`, `async:: \`), and 2 drop-ROUNDTRIP gave the new F4g. No hangs. Indentation mutations trigger F3 about
  10× more often than generic mutation. Also restored the F4f entry, which was missing from the findings.
- Iteration 20: minimized 6 of the 12 iteration-19 F3 crashes (`def:\`/`#`, `except:\`/`#`, `async:\`/blank). All share
  the F3 shape; a comment line works as well as a blank line. Valid code with a blank or comment line between the
  `:\` and an indented body does not crash. F3 entry updated.
- Iteration 21: typeshed corpus (shallow clone in srcML-fuzz-corpus), 1999 random `.pyi` stubs. All OK (no crash, hang,
  or round-trip failure). The markup check found only `from m import *` (`*` as `<name>`, already questionable). Hand-checked
  stub constructs, all fine: positional-only `/` and keyword-only `*` markers, `= ...` defaults, `...` bodies, `TypeAlias`/`Final`
  annotations, PEP 695 constrained type parameters `[T: (int, str)]`, `[*Ts, **P]`, `*args: *Ts`, `tuple[*Ts]`, `**kw: Unpack[TD]`,
  and `Protocol[T_co]` with a decorated method.
- Iteration 22: encoding and decoding edge cases (Unicode identifiers including astral and combining characters, NUL, invalid
  UTF-8, overlong, encoded surrogates, U+110000+, a truncated sequence mid-file and at EOF, BOM-only, double BOM, a UTF-16
  BOM, NBSP indentation, U+2028, NEL, a `coding: latin-1` cookie). New: F24 (truncated UTF-8 at EOF gives non-well-formed XML,
  and archives silently lose later units) and F25 (BOM-only file gives a phantom NUL). Everything else is consistent: one invalid
  byte makes the whole file Latin-1, and a UTF-16 BOM is detected.
- Iteration 23: input-path differential. 150 seeds plus all repros, parsed as file vs stdin vs `.gz`, and as directory vs `.tar` vs
  `.zip` archive; `--text` checked by hand. All agree, apart from F25 (direct-file read only, entry updated). F3 inside an
  archive aborts the whole archive (entry updated).
- Iteration 24: Python 2. Hand-checked Py2-only forms: `print "a", b` and `print >>f, a` (`<print>`), `exec "x" in d` (`<exec>`), backticks,
  `<>`, `0777L`/`10l`, `ur""`, `except E, e:` (`<alias>`), `raise E, "m", tb`. All reasonable (bare `print` is `<expr_stmt><name>`,
  also valid Py3). Corpus: CPython 2.7 `Lib/` and `Lib/test/` (673 files, 192 with print statements), all OK apart from 1 ROUNDTRIP,
  which is F2 (`def twolinefunc(m): return m and \`, the form already listed).
- Iteration 25: performance scaling scan (new `perf_scan_python.py`), release build at n=20k/80k: call args, params, elif
  chains, `;` statements, dict literals, match cases, class methods, comprehension ifs, tuple assignment, flat statements
  all ×3–6 (linear); decorators, string concatenation, dotted names, chained calls and subscripts, f-string fields,
  comments, and lambda chains are all under 0.02s at n=8000. Deep indentation is linear in bytes (tabs, depth 1k/2k/4k at
  0.02/0.08/0.32s); depth 8000 does not crash (unlike F15's bracket nesting). F6 remains the only quadratic path found.
- Iteration 26: context differential on 425 real statements, extracted with `ast` from the CPython/pydantic seeds (56 shapes,
  up to 4 lines), × 13 contexts. Fixed the checker to ignore inter-tag whitespace (indentation before `except` in a context was a
  false diff). Remaining diffs: F7 (case body ternary) and the new F26 (indent width inferred once per file). Harness:
  `run.sh` now does all srcml calls for a batch in one `podman exec` (9× faster, identical statuses on all repros);
  `context_diff_python.py` runs batches in parallel and supports `--resume`.
- Iteration 27: new structural check (`structure_check_python.py`; Python tokenizer block depth vs. `block_content` depth
  from `--position` output) on 4666 CPython+pydantic files. After skipping lines that follow a decorator (a checker artifact),
  15 files mismatch: F26 ×2 (plus 4 of the 6 minimized cases, which reduce to mixed indent widths), F13 ×1 (comment before
  `except`), F22 ×2 (`lambda` in a `for` header), F7 ×1, `inspect_fodder2` (follows an F2 line), and the new F27
  (`class foo(object):pass`). `test_pprint` was not reduced (the cut lost it). Note: new scripts need `chmod +x` or minimize
  predicates fail silently.
- Iteration 28: structural check on 1999 typeshed stubs (clean) and 1000 generated programs (seed 28): 10 mismatches,
  all minimized. 8 are F22 (lambda in `while`/`for`/`match`/`with`/`if` headers) plus the new F22c (lambda in a return annotation),
  and 1 is F27 (`while{…}:y`). No new root cause.
- Iteration 29: trivia injection (new `inject_trivia_python.py`: comment, blank, whitespace-only, and form-feed lines at random
  boundaries outside strings, with random indentation; output kept only if it compiles) into 1200 cuts of CPython/pydantic
  files, then the structural check, which now also reports SPLIT when an `else`/`elif`/`except`/`finally` line starts a new
  srcML statement (F13 class; a one-line `else:` body was a checker false positive, fixed). All 1200 round-trip. 141 flagged:
  139 contain a form feed → new F28; the other 2 are F13 (`# c \` and `#: x` comment lines before `else`). Injected comment
  lines at any indentation are otherwise harmless.
- Iteration 30: bracket line-break injection (new `inject_trivia_python.py --breaks`: a newline plus random indentation after
  `(`/`[`/`{`/`,` inside brackets, outside f-strings; compiled to stay valid) into 1200 cuts. 4 ERROR (only with
  `--position`; without it they are ROUNDTRIP) and 1 ROUNDTRIP: 4 of the 5 are the new F29 (call decorator args continued at lower
  indentation); `b30_00517` (86 lines dropped) was minimized in iteration 31 to F29b. 199 DEPTH and 17 SPLIT, sampled and minimized: F9 (generalized: any non-call `(` continuation
  indented less than the block, not only column 0; entry corrected), F26, F27.
- Iteration 32: metamorphic respacing (new `respace_python.py` + `markup_equal.py`): 600 pairs of 150-line CPython/pydantic
  cuts, where one copy has inter-token spaces removed (only where the token stream is unchanged) and/or widened with spaces
  and tabs. Whitespace-insensitive markup is identical for all 600, and all 1200 round-trip. The oracle was validated on
  F27 (`if a: pass` vs `if a:pass`, which it flags). Apart from F27 (and F17, which the token check excludes), srcML markup
  does not depend on inter-token spacing.
- Iteration 33: `respace_python.py --backslash` (1–3 inter-token gaps replaced by ` \` + newline + random indentation, which
  Python joins) on 600 CPython/pydantic cuts. All 1200 round-trip; 106 pairs differ in markup. Minimized 10 with a single-file
  predicate (markup of the file vs. its backslash-joined version): all are the new F30 (continuation line at column 0 inside a
  block). Backslash continuations at any other indentation do not change markup.
- Iteration 34: `respace_python.py --comments` (trailing comments at line ends, own-line comments inside open brackets) on 600
  cuts, compared with `markup_equal.py --nocomment`. All 1200 round-trip; after fixing a comparison artifact (removing a
  comment split adjacent text into two pieces, e.g. `(` + `)` vs `()`; text runs are now merged), 0 of 600 pairs differ.
  Comment placement inside brackets and at line ends does not change markup. The F30 evidence (iteration 33) was re-verified
  with the fixed comparison: still 106 differing pairs.
- Iteration 35: uniform re-indentation pairs (new `reindent_python.py`: every logical-line start re-indented to depth × unit,
  with unit 1, 2, or 3 spaces or a tab; continuation lines untouched) on 600 200-line cuts. All 1200 round-trip, and markup is
  identical for all 600 pairs. Uniform indentation of any width, including tabs, is handled correctly; F26 needs non-uniform
  widths.
- Iteration 36: new `gen_offside_python.py` (valid programs dense in block structure: deep nesting, `elif`/`else`/`except`/`finally`,
  one-line bodies, `;`, comment/blank lines, bracket and backslash continuations, decorators, multi-line strings with column-0 text,
  `match`/`case`, `async def`) built to avoid every known trigger (uniform indentation, continuation lines at or deeper than the
  block, a space after `:`, no form feeds). First run, 1500 programs: 78 DEPTH + 51 SPLIT, all from `lambda: 0` in block
  headers (F22). After removing lambda from headers: 1500/1500 round-trip with 0 DEPTH and 0 SPLIT. Outside the known
  triggers, the offside rule handled every structure generated.
- Iteration 37: construct census (new `census_python.py`: per-file counts of calls, lambdas, defs/classes, decorators, return,
  loops, raise/assert/del/global/nonlocal, comprehension clauses, try/with/if, yield/await in Python's `ast` vs. srcML elements)
  on 400 CPython files. Calibrated for srcML design: `await` is `<operator>`, one `<comprehension>` per `for` clause, and calls
  inside f-string replacement fields are not marked (the f-string is a literal). Remaining mismatches located by line/name: the
  new F31 (comment between decorators), and calls on a parenthesized callee (`(f)()` → `<tuple>()`; listed under questionable markup).
- Iteration 38: census over all corpora (4655 CPython+pydantic, 1999 typeshed); calls inside f-strings are now excluded from
  the ast count. 81 mismatching files: every function/class mismatch is F31 (24+4 files). Call mismatches, compared by callee
  text, are mostly naming differences (srcML's `<call><name>` omits a call or literal receiver), plus the new F32 (a `case=`
  keyword argument turns later `exec(...)`/`print(...)` into Python 2 statements).
- Iteration 39: soft-keyword leak matrix. 9 names (`match`, `case`, `type`, `_`, `print`, `exec`, `async`, `await`, plus a control
  name) × 30 syntactic positions, each followed by fixed probes (`print(a)`, `exec(b)`, `type X = int`, `match`/`case`,
  `type(y)`, `async def`/`await`), compared with a baseline without the prefix. 57 of 270 leak. 12 are the lasting F32 effect
  (`match`/`case` in brackets or as parameters; narrowed from the iteration 38 claims), and 45 are the new local F32b (a line ending
  in `type`/`match`/`case`/`print`/`exec` turns the next `print(...)`/`exec(...)` into a statement). The `type X`, `match`, `type(y)`, and
  `async`/`await` probes never changed.
- Iteration 40: statement-prefix leak test (new `leak_probe_python.py`): each of 259 valid real statements from the corpus
  (`stmts_corpus_s.txt`) followed by 20 probe statements covering print/exec calls, docstring def, match/case, type alias and
  `type()` call, decorated class with metaclass, lambda, comprehension, nested f-string, async/await, try/except/else, multi-item
  with, global/del, paren and backslash continuations. Probe markup is identical to the baseline for all 259; the F32 control
  (`f(case=1)`) is detected (2 probes differ). Apart from F32/F32b, no real-world statement leaks parser state into later
  statements.
- Iteration 41: identifier matrix. 174 names (C/C++/C#/Java/Qt/preprocessor keywords, builtins, soft keywords) × 18 positions
  (assignment target/value, call, attribute, keyword argument, parameter, default, def/class name, list, subscript, for target,
  import, annotation), compared with a control name by text-only substitution. New F33 (`match`/`case`/`type`/`print`/`exec`/`void` as
  keyword arguments) and F32c (a line ending in `match`/`case` turns a next `match…`/`case…` statement into a match/case statement).
  Note: substituting names in serialized XML is wrong when the name is also a tag/attribute (`operator`, `function`, `init`, `type`);
  substitute in text nodes only.
- Iteration 42: options. (a) `--position --tabs=1/3/8` on 40 tab-indented files (generated with `reindent_python.py`; no corpus
  file indents with tabs): all OK, `position_check.py` reports no mismatches, and markup is identical across `--tabs` values (the
  indentation logic is independent of the tab width). (b) 35 XPath queries (Python element paths, predicates, `count()`/`string()`,
  `text()`, `last()`, long leaves) on a 150-file Python archive (16 MB) under ASAN: all exit 0, no sanitizer reports, no timeouts.
- Iteration 43: bracket-alignment oracle (new `bracket_check_python.py`: argument_list/parameter_list/tuple/array/dictionary/index
  must start at an opening bracket and end at its tokenizer-matched closing bracket) on 6662 corpus files: 12 files report. New F34
  (list continued at column 0 inside a block). The rest are known: F7 (ternary in a case body), F9/F30 (continuations below the
  block), F11 (`as` in a dict pattern). Checker notes: unparenthesized tuples starting with a bracket (`[], []`) are skipped, and
  CRLF must be normalized because expat converts it.
- Iteration 44: bracket check on 3000 generated programs (`gen_python.py`, `gen_offside_python.py`). Offside programs: 0 reports.
  Grammar programs: 17 files, minimized in parallel (`xargs -P10`, each `timeout 500`). They are F23 (plus a dict-value variant),
  F17 (`2if`), and the new F35 (a chained ternary in a list with another element in an `if` condition). 3 ROUNDTRIP failures: two minimize
  to backslash continuations onto column 0 (F2/F30); the third, character-level minimized, is new F17b (`0for` + F23 drops text).
- Iteration 45: statement span oracle (new `span_check_python.py`, needs `--position`): every ast statement must have a srcML element
  of the matching kind starting at its position and reaching its end. On 300 CPython files: F32d (lasting `match` state turns later
  `match…` statements into `<switch>`), F13 (comments before `else` at lower indentation), F27 (`try:1`), F9 (`""(` / `)` at column 0),
  lazy imports (unsupported), and the new F36 (`match = 1` at EOF without a newline). Checker calibration: a `yield` statement is
  `<yield>`, not `<expr_stmt>`.
- Iteration 46: span check on pydantic + typeshed (5160 files, all OK with `--position`): 26 reports. They are F13 (comments before
  `elif`/`else`, most), F7 (ternary in a case body), F32 (`print` after `match` in brackets), and the new F37 (one-token statement with a
  trailing comment before `except`). Reduction note: `minimize.py` drifted onto known triggers (F26 mixed widths, F27 `try:()`, F13)
  three times. A line-deletion-only reducer with a predicate requiring exact 4-space indent steps (`UNIFORM4`) kept the real trigger.
- Iteration 47: span check on the remaining 1205 CPython files (1204 OK, 1 ROUNDTRIP = F2 in `inspect_fodder2.py`): 424 reports in
  100 files, auto-classified. F30/F34/F32 account for the three largest files (270); F13 65 (element ends at an own-line comment followed
  by `else`/`elif`/`except`/`finally`), F32 12, F22 3, F37 2, lazy imports 66, F7/F9/F30 one each. No new findings. Checker fix:
  U+0300–U+036F are zero-width in srcML columns, which the span checker now matches (removed 2 false reports).
- Iteration 48: new corpus, Django (909 files of `django/`): all OK with `--position`. Span check: 63 reports, 58 F13 and the
  rest F23 (`graph.py`, see F23) and F10 (`del (await self._aget_session())[key]` in `sessions/backends/base.py`). Bracket check: 2
  reports, both the same F23 statement. No new findings.
- Iteration 49: expression span oracle (new `expr_span_check_python.py`: calls with name/dotted callees, lambdas, and ternaries against
  ast spans, f-strings skipped) on Django + CPython + pydantic + typeshed with `--position`. 134 reports: F32/F32d (`print`, `case.`,
  `match.` after `match`/`case` in brackets), F30/F34/F9 files, F7, F22 (lambda in `for` headers), F23, F10, and the new F38 (calls in
  `del` targets). `(a).b()` added under questionable markup.
- Iteration 50: Unicode identifiers (26 valid names: accented, Greek, CJK, combining marks, NFKC-normalized like `ℌ`/`ﬁle`, non-BMP
  `𝔘`) × 14 positions: every occurrence is one whole `<name>`; positions agree with srcML's convention. Line-break-like characters
  (U+2028, U+2029, U+0085, `\x0b`, `\x0c`, `\x1c`–`\x1e`) in comments, strings, and docstrings: no line splitting and exact round-trip;
  new F39 (escaped control characters shift later columns). Checker fix: `position_check.py` now gives a combining mark the column of
  its base character (srcML's convention), removing false reports.
- Iteration 51: PEP 695/696 type parameter matrix (22 forms: bounds, constraints, `*Ts`, `**P`, defaults, class/def/type alias,
  async) with bracket and span checks: new F40 (defaults: star parameters, last-parameter `]`, bound + default).
- Iteration 52: newer-syntax matrix (51 valid forms: PEP 614 decorator expressions, PEP 646 `a[*b]` and `*args: *Ts`, `/` and `*`
  parameter markers in def and lambda, walrus in if/while/list/call/dict-comprehension, async comprehensions/for-else/with, `yield`
  and `yield from` as values, `return *a, b`, `for x in *a, b`, parenthesized and multi-line `with` items, `not in`/`is not`, `@`/`@=`,
  extended slices, star unpacking targets, chained comparisons, `raise … from`, underscored number literals) through round-trip,
  bracket, span, and expression-span checks, plus manual reading: all correct. No new findings.
- Iteration 53: context differential with 4 new contexts (`elif`, `for … else`, `finally`, decorated def body; now 17 contexts) on the
  51 newer-syntax forms from iteration 52 and the existing 109-statement list (now merged, 149 unique statements). The only differences are
  in `case` bodies (F7). No new findings.
- Iteration 54: pairwise differential (new `pair_diff_python.py`): 2912 valid pairs of the 149 statements, at top level or in 8 contexts,
  compared with the two statements' separate markup. 45 differences, all with one of two known prefixes: `if lambda: a: pass` (F22) and
  `x = (a for v in f(b if c else d))` (F23). Both turn out to close the enclosing function, so the next statement becomes top-level
  (added to F22 and F23). No other statement pair interacts.
- Iteration 55: performance scan extended to 39 shapes (20 new: deep/laddered blocks, ternary/boolean/unary/power/walrus chains, backslash
  lines, long strings and comments, triple-quoted strings, `except` chains, nested comprehensions, keyword arguments, data tables,
  imports, blank lines, comments at column 0 inside a function, adjacent strings), release build, n = 5000 and 20000, 60s limit each.
  No timeouts. All quadratic shapes are single statement-level expressions without commas (F6 scope widened); deep parenthesis
  nesting is quadratic too (added to F15).
- Iteration 56: truncation fuzzing: 3000 prefixes (random byte cuts, including mid-token, mid-string, mid-indentation, and inside
  brackets) of 30 CPython/pydantic files, ASAN build. No crashes, sanitizer reports, timeouts, or round-trip failures; one ERROR,
  character-minimized to the new F5c (`assert(n(a,`).
- Iteration 57: EOF matrix, 46 statement starts × 30 unfinished endings × with/without a final newline (2760 files): 95 ERROR, all F5.
  They are F5b (`lambda:a(,`, now known after 27 prefixes), F5c (`assert` + nested unclosed call with a comma, plus `assert a(b(,`),
  and the new F5d (`(a for` + newline). No crashes or timeouts.
- Iteration 58: incomplete code mid-file: the EOF matrix's 1380 unfinished statements, each followed by a blank line, a function, and
  a top-level statement. 35 ERROR (F5b/F5c, also mid-file) and 22 ROUNDTRIP. Those are all the new F41 (unfinished decorator or
  `from … import (` followed by a definition: silent loss of the rest of the file, exit 0).
- Iteration 59: stderr audit. `run.sh` now reports `STDERR` when a run passes every check but srcML printed something (srcML prints
  `srcML translator error` and still exits 0). The 30 `translator error` cases in the incomplete-code matrices are all F41. That entry
  is merged into F4 as F4h (same symptom class as F4c), and the EOF-only `from a import (n[` case is added there.
  Older mutation cases rerun with the new status: 5 more `STDERR` inputs, all invalid Python, minimized to `except,` and `h for c.`.
- Iteration 60: maintenance plus line endings. All 60 repro files are referenced and every reference exists. Rerunning the repros
  gives the statuses their entries describe (F3 SANITIZER, F5 ERRORs, F24 NOTWF, ROUNDTRIP for F2/F4/F17b, …). No valid corpus file
  printed to stderr. Line endings: 200 CPython files as LF, CRLF, CR-only, and random LF/CRLF mixes (800 files): all round-trip
  byte-exactly, whitespace-insensitive markup identical to LF, and `--position` lines and span-check results identical. No new findings.
- Iteration 61: comments in block-heavy generated programs. Own-line comments (1081 files from `inject_trivia_python.py` on 400
  `gen_offside_python.py` programs, `--position`): 23 span reports, all F13 (classifier widened to one-line clause bodies). Trailing
  comments (1500 `respace_python.py --comments` pairs, `markup_equal.py --nocomment`): 14 differences, line-only minimized: 13 are
  F31 (trailing comment on a non-last decorator) and 1 is F37 with `if … else`. That case corrected F37: `if`/`elif`/`else` are affected
  too (an earlier test's pattern could not detect it).
- Iteration 62: re-verified 19 "fine" claims about comments with the markup oracle (`pred_comment_strip_python.sh`: markup with
  comments, ignoring comment elements, must equal the markup without them) instead of output greps. Correct: `match`/`case` with
  comments between cases (any indentation), comments between the last decorator and `def`, F37's fine cases, comments inside
  brackets/parameters, after colons, in class bodies, and column-0 comments mid-block. Wrong: F13 was recorded as column-0 and
  less-indented comments only; any own-line comment before the continuation clause triggers it (entry widened, prevalence measured).
- Iteration 63: cross-unit state in archives (`archive_leak.py`: one archive per prefix file followed by 12 CPython files, each
  later unit compared with its standalone markup, ASAN build). Prefixes: all 60 repros, then 123 ROUNDTRIP/ERROR/STDERR mutation
  cases. No leaks: offside-rule indentation, `match`/`case` state (F32), and error recovery (F4/F5) do not carry into the next
  unit, and units after an F5 error or F4 text loss are all present. Only failures: F3 (sanitizer) and F24 (malformed XML, already
  documented as losing later units on extraction).
- Iteration 64: SymPy corpus (1573 files, `--position`). 1572 OK; one SANITIZER in valid code, minimized to F3b (a block ending in
  `\` plus a comment-only line). F3 is now a valid-code crash.
- Iteration 64 (cont.): SymPy markup checks. Span reports: F13 142, F32 13, the rest F26 (mixed indent widths in the original files)
  and F30. Bracket check: fixed a checker false positive (line offsets used `str.splitlines()`, which splits at U+2029 inside
  strings; `structure_check_python.py` had the same bug). The rest led to widening F9: any bracket line at or below the
  enclosing block header's column is a dedent, including calls (F9b), established with three matrices over bracket kind,
  indentation and nesting depth.
- Iteration 65: (1) F30 at nesting depths 1–3 (binop, string, assert, call; every even column up to the block): only column 0
  breaks, at every depth, so F30's "any nonzero indentation is fine" holds and it is a different mechanism from F9's
  header-column rule. (2) Size scaling of generated-code shapes, release build, 5k–40k elements: list/dict/call/kwarg-call
  literals, one element per line, unparenthesized tuples, 10–400 KB bytes literals, 400-deep nested dicts, 40k statements,
  and 40k-line implicit string concatenation. All linear (40k elements ≤ 0.07 s, with or without `--position`). The quadratic
  cases remain F6 (operator chains) and F15 (deep nesting). No new findings.
- Iteration 66: PEP 263 source encoding declarations (cp1252, koi8-r, shift_jis, euc-jp, latin-1, `fileencoding=` on line 2,
  utf-8-sig), comparing string literal text with Python's decoding. srcML ignores the declarations (recorded under Unsupported);
  `--src-encoding` works around it. Merged the duplicated lazy-import item there.
- Iteration 67: Home Assistant core (487 files: helpers, util, auth, and 7 large integrations; `--position`): all OK; span, bracket
  and expression checks found only F13, F37, F38 and F23. New leaf-token oracle (`leaf_check_python.py`: every identifier, number
  and non-f string token must be a `<name>`/`<literal>` starting at its position; calibrated for dotted import names, merged
  `a+bj` complex literals and f-string interiors) over CPython, pydantic, typeshed, Django, SymPy and Home Assistant: new F42
  (underscore in a float's fraction breaks signed exponents; 45 constants in `statistics.py`); the rest are F9/F34, F10, F17
  (`3.0.__format__`, `1or`), F32 and F38.
- Iteration 68: number-literal matrix (168 forms from the Python grammar × 5 contexts): integers all right; widened F42 (split
  exponents with `_` in the fraction; `.5j` and `1e3_0j` typed `number`).
- Iteration 68 (cont.): string-literal matrix (25 prefix spellings × 4 quote styles × 19 contents incl. escaped quotes, trailing
  backslashes, embedded other quotes, backslash-newline and newlines × 4 contexts = 6780 valid files): all round-trip; every literal
  is one `<literal type="string">` with exact text except 80 F16 cases (same-quote reuse inside `{}`, also with `fr`/`rf`).
- Iteration 69: operator matrix (25 binary/keyword operators × 10 contexts, 14 assignment operators × 5, 4 unary × 4, walrus, chained
  comparisons, `->`, star/double-star; 348 valid files, `--position`): each operator token must be an `<operator>` with the same text
  at its position. Conventions: comprehension `in` belongs to `<range>`, keyword-argument `=` and `->` are not operators, and `not in`/
  `is not` are one operator. New F43 (`--`/`++` lexed as one operator); everything else right.
- Iteration 70: adjacent operators without spaces (19 binary and 14 assignment operators followed by unary `-`/`+`/`~`, plus `:=`,
  defaults, slices, dict values, `if`/`else`, `lambda:`, `not`; 339 files): all right except `--`/`++` (F43). New
  `operator_check_python.py` (operator tokens vs `<operator>` elements, calibrated for srcML's conventions) over CPython, pydantic,
  typeshed, Django, SymPy and Home Assistant: 58 reports, all F40 (PEP 696 defaults), F43, F9, F17 and the F34 file.
- Iteration 71: 2600 generated programs (`gen_python.py` + `gen_offside_python.py`, `--position`) through all checkers (leaf, operator,
  span, bracket, expression span), one representative per report kind minimized with the new generic `pred_check_python.sh`
  (CHECK/PAT or STATUS). New F23b (a comprehension decorator with an F23 iterable silently drops the rest of the file); the rest
  were F2, F5, F17 (`1.5.attr`, `1if`, `1else`), F22, F23, and two checker artifacts (`type` alias after `if …:` on one line;
  `((yield))` statements start with `(`).
- Iteration 72: PEP 614 decorator expressions (64 expression kinds incl. comprehensions, generator/set/dict comprehensions, lambdas,
  conditionals, walrus, subscripts, call chains, operators, literals, `await`, `yield` × def/class/async def × top level/nested =
  384 files) through all checkers: only the bare `@lambda` form is wrong (F22d, originally labelled F22c). The F23b iterable shape was not in this matrix's
  comprehensions; `[a for v in [b, c]]` and `[a for v in b if c]` are fine.
- Iteration 73: expression × slot matrix (59 expression kinds incl. lambdas, conditionals, walrus, comprehensions, await/yield ×
  38 slots: block headers, defaults, annotations, bases, subscripts/slices, dict/list elements, comprehension parts, conditional
  branches, walrus, match subject, guard, type alias, augmented assignment, raise-from, yield-from, call args, decorator;
  2108 files, all checkers). Failures: F23 shape in all 31 slots it fits; lambdas in every block-header slot (F22 widened: `except`,
  `with … as`, guard), new F22e (multi-parameter lambda in `except` drops the rest), and F7 for a conditional guard. Relabelled the
  lambda decorator item F22c → F22d (F22 already had a c).
- Iteration 74: one-line bodies and semicolons (8 compound headers incl. `try`/`except`/`finally`, `else`, `async def`, `match`/`case` ×
  1–3 of 23 simple statements joined by `;`, with trailing `;`, comment, or `;` + comment × top level / nested `def` / `if` × following
  statement; 3245 valid files, `--position`, all checkers): no failures. Fixed an operator-checker artifact (a `type` alias after `;`
  or a one-line header colon).
- Iteration 75: full despacing (new `despace_python.py`: removes every inter-token space Python does not need, token stream
  verified unchanged) on 750 Home Assistant/SymPy/Django files; new `pred_despace_python.sh` compares a file's markup with its
  despaced version. All 1500 OK; 9 SymPy files differ, all line-minimized to F27 (`def f()->T:...` overload stubs and
  `class K(B):pass` once despaced). srcML markup is otherwise independent of optional spacing.
- Iteration 76: input paths. File vs stdin (`-l Python < f`) on 393 files (289 with non-ASCII text): identical XML, no stderr.
  UTF-8 characters of 2/3/4 bytes straddling 1–64 KiB buffer boundaries at every byte offset, through file, stdin and `.py.gz`
  input (102 files × 3, ASAN): all decoded correctly. `--text` interprets escapes (recorded under Questionable).
- Iteration 77: nested block endings before continuation clauses (9 outer forms: `if`/`else`, `if`/`elif`, `for`/`while … else`,
  `try`/`except`/`finally`/`else`, `match`/`case`, plain function × nesting depth 1–3 × 7 inner headers × 23 last-line forms incl.
  one-token, strings, docstrings, multi-line brackets, triple-quoted strings, trailing comments, blank lines, semicolons, one-line
  nested bodies, lambdas; 4011 files, `--position`, span/bracket/leaf/operator checks). Only F13 (153 files with a comment line as
  the block's last line). Every other block ending closes at the right level.
- Iteration 78: F37 trigger matrix (above): 296 of 1246 files reproduce F37; the trigger set is exactly one-token statements
  with a non-empty trailing comment (plus `print` with an empty `#`).
- Iteration 79: Ansible core (422 files: module_utils, modules, plugins, executor, playbook) and Twisted (420 files: internet, python,
  web, conch, words), `--position`, all checkers. All 842 OK. Reports: F13 (65), F32/F32d (9; e.g. Twisted `case.addCleanup(…)` and
  `match = lambda …` after a `match`/`case` state), F7 (Twisted `_ranges.py`: `ending = endInclusive + 1 if endInclusive < size else size`
  in a `case` body), and `(a).b()` (questionable). No new findings.
- Iteration 80: random `match` patterns (literal incl. signed/complex, capture, dotted value, sequence with `*rest`, mapping with
  `**rest`, class with positional/keyword args, OR, `as`, groups, nested to depth 4, optional guards; 2529 valid programs,
  `--position`). New F5e (valid class pattern `(C(x as z,))` breaks the unit) and F44 (with `--position`, F5 inputs read/write out
  of bounds in `positionToken`; F5's old "ASAN is clean" was only true without `--position`). The span/bracket reports (441 files)
  sampled and minimized: all F12 (a guard after an unparenthesized tuple pattern, which this generator emits often).
- Iteration 81: parse options under ASAN on all 64 repros + 60 corpus files (tab-indented, non-ASCII, random): `--tabs 1/4/8`,
  `--expand-tabs` (with and without `--position`, `--tabs 3`), `--xml-encoding ISO-8859-1`/`UTF-16`, `--hash --timestamp`,
  `--no-xml-declaration --xmlns`, `-j 1`. Sanitizer reports only F3 (always) and F44 (with any option that enables positions,
  including `--tabs` alone and the `pos` namespace declaration; recorded in F44). ISO-8859-1 and UTF-16 output carries the same text
  as UTF-8; `--expand-tabs` text equals the tab-expanded source at tab stops 8 and 3. `--xml-encoding US-ASCII` is rejected as an
  invalid encoding name (not a bug).
- Iteration 82: srcQL on Python (new): 43 hand-written Python patterns (`FIND $X = $Y`, calls, `if`/`for`/`while`, imports, lambdas,
  comprehensions, `def`/`class`, `with`, walrus, f-strings, `WHERE`) + 400 mutated queries (inserted brackets, keywords, quotes, F5
  fragments, truncation) against a 1832-line CPython file under ASAN. New F45 (`'*$` crashes the XPath generator); no other crash,
  sanitizer report or hang. Queries without a `$` variable only warn.
- Iteration 83: srcQL semantic check: 309 queries built from `stmts.txt` statements by replacing 1–2 identifiers/numbers with `$V`
  variables, each run on a file containing that statement (ASAN). No crash or sanitizer report; 295 match. The 14 misses: F20 (then filed as F36)
  (query patterns have no final newline, so `match = …`, `match.group(…)`, `case = 1` become match/case statements; 9), merged
  complex literals (4, questionable), and a variable inside an f-string (expected, f-strings are one literal).
- Iteration 84: srcQL operator grammar (FIND with CONTAINS, FOLLOWED BY, WITHIN, WITH, FROM, UNION, INTERSECT, DIFFERENCE, WHERE
  with `=`, `NOT`, `MATCH`, `COUNT`; patterns, XPath and tag operands; mutations by truncation/duplication/deletion; 1500 queries,
  ASAN, 20 s timeout) on the 1832-line CPython file. 63 null calls were all F45. New F46 (unterminated `COUNT(`/`MATCH(` read past
  the query; crash) and F47 (one timeout: chained `FOLLOWED BY` with variables is high-degree polynomial). Both are in the shared
  query code and also hit C++.
- Iteration 85: thread determinism. 600 corpus files (SymPy, Django, Home Assistant, Twisted) as one archive, 3 runs each with
  `-j 1` and `-j 32` on the release build: all 6 archives byte-identical (33 MB). ASAN with `-j 32` and `--position`, `--srcql`,
  `--xpath`: no reports; srcQL output identical with `-j 1` and `-j 32` (54332 matches). No new findings.
- Iteration 86: merged F40 into F8 (same PEP 696 bug, found twice). PEP 758 (`except A, B:` without parentheses, Python 3.14):
  new F48 (`except* A, B:` splits the keyword), and the two-type plain `except` is the Python 2 form (questionable, ambiguous).
- Iteration 87: duplicate audit of all titles: merged F36 into F20 (same final-line `match`/`case` bug, found twice). F10/F38
  (`del` targets) stay separate: related cause, different effects, cross-referenced.
- Iteration 88: XPath transforms that add markup (`--xpath` with `--element` and with `--attribute`; `//src:name`, `expr`, `block`,
  `comment`, `literal`, `operator`, `block_content`, `//text()/..`, `//src:*[1]`) on 150 corpus files + repros, then back to
  source: the text is unchanged for every input srcML parses. New F49 (wrapping the unit element double-frees); 62 reports, one
  cause, minimized from an Ansible file to a single newline and then to `/src:unit` on any file.
- Iteration 89: archive extraction on 56 corpus files (20 non-ASCII, 10 with tabs), ASAN: `--unit N -S` returns each file
  byte-identical, `-L` lists them in order, out-of-range `--unit` is rejected. No sanitizer reports. New F50 (`--to-dir` follows
  absolute and `..` filenames out of the target directory; `--unit 0` is treated as 1).
- Iteration 90: tar/zip/tar.gz input with awkward entries (empty file, symlink, subdirectory, XML-special and space characters,
  non-UTF-8 and UTF-8 names, file without extension, `.py.gz` inside, `../` and `/` names, nested tar), ASAN: no sanitizer reports.
  XML-special names are escaped correctly, symlinks and subdirectories work. New F51 (non-UTF-8 names make the XML invalid), F52
  (NUL splits a tar/zip entry into two units; `.gz` inside a tar is split instead of decompressed), F53 (UTF-8-named zip entry stops
  the read silently); tar names `../`, `/` added to F50.
- Iteration 91: all 123 source/srcML example pairs from the spec page (https://www.srcml.org/doc/python_srcML.html), run on the
  release build with new `scripts/spec_check.py`. 86 match exactly; the other 37 differ only in where a block's final newline goes
  (questionable section), and with that one difference normalized all 123 match. No new findings.
- Iteration 92: new `gen_oneline_python.py` (one-line compound bodies with `;` chains, clause chains elif/else/except/else/finally,
  for/while-else, `except*`, match, decorators, nesting in def/class; `--uniform` for 4-space indents). 2000 mixed-indent + 2000
  uniform programs with `--position`, ASAN: all OK, bracket check clean. Span reports: mixed-indent run mostly F26 (random
  indent widths) and F13; uniform run F13 (98), F37 (3), F32 (1), and 6 hand-checked files that reduced to F13 (comment far from
  the reported end), F37, F26 (minimizer drift), and F27 (`try:c` / `finally:x` with no space after the colon swallows the next
  clause and statement). New guard `uniform_indent_python.py` keeps minimization from drifting into F26. No new findings.
- Iteration 93: srcML XML input (srcML's reader rather than the Python parser): 1500 XML mutants of 16 repro outputs, 4 commands each,
  ASAN, 20 s timeout. Memory-safe. New F54 (malformed/truncated input exits 0 with partial output; exit status differs for stdout
  and `-o`).
- Iteration 94: new corpora numpy (498 files), pytest (274), FastAPI (1243; mostly docs_src examples with modern typing,
  `Annotated`, dependency decorators), 2014 files with `--position`, ASAN: all OK and exact round trips. Bracket, leaf and
  operator checks: 0 reports. Span: 75 reports in 37 files, all F13, F32 (`match = r"…"`, `match=` keyword arguments,
  `case.check(…)` followed by `print(…)`), F7 (a ternary in a `case` body in pytest `python.py`) and F9 (a triple-quoted string
  starting at column 0 inside parentheses in numpy `test_mrecords.py`). Expression span: 6, all F32 and F7. No new findings.
- Iteration 95: F32 prevalence count across all corpora (recorded in F32). No new findings.
  Position check on the 2014 numpy/pytest/FastAPI files from iteration 94: 0 mismatches.
- Iteration 96: output and query options under ASAN on an archive, single, empty, truncated (F54) and control-character unit:
  `--xslt` (identity, replace-root, text output, invalid, missing, chained), `--relaxng` (valid, non-matching, invalid, non-schema),
  `-S -H`, `--eol=CRLF/CR`, `-Z`, `--output-srcml-inner/outer`, `-i`, `-I`, every `--show-*`, and `--xpath` returning numbers,
  strings, text, attributes and the document node. New F55 (the document node in an XPath result segfaults), F56 (`--xpath` then
  `--xslt` is a use-after-free), F57 (an invalid RELAX NG schema aborts the process). Everything else exits normally.
- Iteration 97: transform chains. 36 single transforms (10 XPaths returning elements, text, attributes, comments, namespace nodes,
  unions, numbers and strings, each plain, with `--element`, and with `--attribute`; 2 srcQL; 3 XSLT; RELAX NG) and 700 random
  ordered pairs, ASAN. Only 3 causes: F56 (only `--xpath` then `--xslt`; `--xpath` then `--srcql` or `--xpath` is clean),
  F49b (new: wrapping an attribute), F55 (now also namespace nodes). An earlier run of this matrix showed `terminate` and more
  use-after-free pairs: harness artifacts (I built the argument list with `eval`, so `|` in an XPath became a pipe and `$F` in
  srcQL a shell variable).
- Iteration 98 (final): new `unparse_diff_python.py` differential: 1495 corpus files vs their `ast.unparse` form (no comments,
  canonical layout), compared by statement skeleton (`elif` normalized). 88 differences; with comments stripped, 49 remain
  (the 39 others are F13 and other comment findings). 13 minimized with `pred_unparse_python.sh`: F26 (5), F9 (3), F22, F27 (2) and
  new F58 (trailing whitespace after a one-line block body). One sanitizer report: F3b (SymPy `test_solvers.py`).
  The 5-minute cron loop was cancelled at the user's request after this iteration.
