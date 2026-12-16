# Draft issues (not filed)

All reproduced on develop `5ac8f2e1e` (release build). Outputs show only the contents of `<unit>`.

---

## Priority 1 — labels: `Python`, `Dropped Text`, `P1`

### 1. Python call decorator continued at a lower indentation drops the decorated function

In a block, a call decorator whose arguments continue on a line indented less than the decorator loses the rest of the decorator and the whole function; srcML prints `srcML translator error` and exits 0.

```python
class e:
    @d(
2)
    def e(): c
```

Current:
```xml
<class>class <name>e</name><block>:<block_content>
    <function><attribute>@<expr><call><name>d</name><argument_list>(</argument_list></call></expr></attribute></function></block_content></block></class>
```

Expected:
```xml
<class>class <name>e</name><block>:<block_content>
    <function><attribute>@<expr><call><name>d</name><argument_list>(
<argument><expr><literal type="number">2</literal></expr></argument>)</argument_list></call></expr></attribute>
    def <name>e</name><parameter_list>()</parameter_list><block>:<block_content> <expr_stmt><expr><name>c</name></expr></expr_stmt></block_content></block></function>
</block_content></block></class>
```

### 2. Python comprehension continued at a lower indentation inside nested blocks drops text

A list comprehension inside two blocks, whose lines continue at a lower indentation than the statement, loses its closing brackets and the next statement; srcML prints `srcML translator error` and exits 0.

```python
if c:
    if d:
        x = [(
 a()) for k in [
]]
        y
```

Current:
```xml
<if_stmt><if>if <condition><expr><name>c</name></expr></condition><block>:<block_content>
    <if_stmt><if>if <condition><expr><name>d</name></expr></condition><block>:<block_content>
        <expr_stmt><expr><name>x</name> <operator>=</operator> <array>[<expr><operator>(</operator>
</expr></array> <call><name>a</name><argument_list>()</argument_list></call></expr></expr_stmt>)</block_content> <comprehension><for>for <control><expr><name>k</name></expr> <range>in <expr><array>[</array></expr></range></control></for></comprehension></block></if></if_stmt></block_content></block></if></if_stmt>
```

Expected:
```xml
<if_stmt><if>if <condition><expr><name>c</name></expr></condition><block>:<block_content>
    <if_stmt><if>if <condition><expr><name>d</name></expr></condition><block>:<block_content>
        <expr_stmt><expr><name>x</name> <operator>=</operator> <array>[<expr><operator>(</operator>
 <call><name>a</name><argument_list>()</argument_list></call><operator>)</operator></expr> <comprehension><for>for <control><expr><name>k</name></expr> <range>in <expr><array>[
]</array></expr></range></control></for></comprehension>]</array></expr></expr_stmt>
        <expr_stmt><expr><name>y</name></expr></expr_stmt>
</block_content></block></if></if_stmt></block_content></block></if></if_stmt>
```

### 3. Python comprehension decorator containing a conditional expression drops the rest of the file

A decorator that is a list comprehension (PEP 614) with a conditional expression in its iterable loses everything from the `if` to the end of the file; srcML prints `srcML translator error` and exits 0.

```python
@[a for v in [b if c else d]]
class K: pass
x = 1
```

Current:
```xml
<class><attribute>@<expr><array>[<expr><name>a</name></expr> <comprehension><for>for <control><expr><name>v</name></expr> <range>in <expr><array>[<expr><name>b</name></expr></array></expr></range></control></for></comprehension></array></expr></attribute></class> 
```

Expected:
```xml
<class><attribute>@<expr><array>[<expr><name>a</name></expr> <comprehension><for>for <control><expr><name>v</name></expr> <range>in <expr><array>[<expr><name>b</name> <ternary>if <condition><expr><name>c</name></expr></condition> <else>else <expr><name>d</name></expr></else></ternary></expr>]</array></expr></range></control></for></comprehension>]</array></expr></attribute>
class <name>K</name><block>:<block_content> <pass>pass</pass></block_content></block></class>
<expr_stmt><expr><name>x</name> <operator>=</operator> <literal type="number">1</literal></expr></expr_stmt>
```

### 4. Python `except` with a multi-parameter lambda drops the rest of the file

An `except` clause whose expression is an unparenthesized lambda with two or more parameters loses everything after the parameters; srcML prints `srcML translator error` and exits 0.

```python
try: pass
except lambda f, g: f: pass
z = 1
```

Current:
```xml
<try>try<block>:<block_content> <pass>pass</pass></block_content></block>
<catch>except <alias><expr><lambda>lambda <parameter><name>f</name></parameter>, <parameter><name>g</name></parameter></lambda></expr></alias></catch></try>
```

Expected:
```xml
<try>try<block>:<block_content> <pass>pass</pass></block_content></block>
<catch>except <expr><lambda>lambda <parameter><name>f</name></parameter>, <parameter><name>g</name></parameter>: <expr><name>f</name></expr></lambda></expr><block>:<block_content> <pass>pass</pass></block_content></block></catch></try>
<expr_stmt><expr><name>z</name> <operator>=</operator> <literal type="number">1</literal></expr></expr_stmt>
```

### 5. Python number written directly before `for` in a nested comprehension drops text

A number directly followed by `for` (`0for`, valid with a SyntaxWarning) in an inner comprehension, with a conditional expression in the outer iterable, loses `if d else f]]`; srcML prints `srcML translator error` and exits 0.

```python
[[0for v in e if b]for v in[c if d else f]]
```

Current:
```xml
<expr><array>[<expr><array>[<expr><literal type="number">0for</literal> <name>v</name> <operator>in</operator> <name>e</name> <ternary>if <condition><expr><name>b</name></expr></condition><else/></ternary></expr></array></expr></array>]</expr><comprehension><for>for <control><expr><name>v</name></expr> <range>in<expr><array>[<expr><name>c</name></expr></array></expr></range></control></for></comprehension> 
```

Expected:
```xml
<expr_stmt><expr><array>[<expr><array>[<expr><literal type="number">0</literal></expr><comprehension><for>for <control><expr><name>v</name></expr> <range>in <expr><name>e</name></expr></range></control></for> <if>if <condition><expr><name>b</name></expr></condition></if></comprehension>]</array></expr><comprehension><for>for <control><expr><name>v</name></expr> <range>in<expr><array>[<expr><name>c</name> <ternary>if <condition><expr><name>d</name></expr></condition> <else>else <expr><name>f</name></expr></else></ternary></expr>]</array></expr></range></control></for></comprehension>]</array></expr></expr_stmt>
```

---

## Priority 2 — labels: `Python`, `Block Confusion`, `P2`

### 6. Python comment before `else`/`elif`/`except`/`finally` splits the statement

An own-line comment as the last line of a block makes the following `else`, `elif`, `except` or `finally` start a separate statement (125 of 5,572 corpus files have this shape).

```python
if a: pass
# c
else: pass
```

Current:
```xml
<if_stmt><if>if <condition><expr><name>a</name></expr></condition><block>:<block_content> <pass>pass</pass></block_content></block></if></if_stmt>
<comment type="line"># c</comment>
<if_stmt><else>else<block>:<block_content> <pass>pass</pass></block_content></block></else></if_stmt>
```

Expected:
```xml
<if_stmt><if>if <condition><expr><name>a</name></expr></condition><block>:<block_content> <pass>pass</pass></block_content></block></if>
<comment type="line"># c</comment>
<else>else<block>:<block_content> <pass>pass</pass></block_content></block></else></if_stmt>
```

### 7. Python one-token statement with a trailing comment after a nested block closes the `try`/`if`

A one-token statement (`raise`, `return`, `pass`, a name) with a trailing comment, right after a nested block, closes the compound statement, so the following `except`/`finally`/`else`/`elif` is outside it.

```python
try:
    if c:
        r
    raise  # p
except E:
    w
```

Current:
```xml
<try>try<block>:<block_content>
    <if_stmt><if>if <condition><expr><name>c</name></expr></condition><block>:<block_content>
        <expr_stmt><expr><name>r</name></expr></expr_stmt>
</block_content></block></if></if_stmt>    <throw>raise</throw></block_content></block></try>  <comment type="line"># p</comment>
<catch>except <expr><name>E</name></expr><block>:<block_content>
    <expr_stmt><expr><name>w</name></expr></expr_stmt>
</block_content></block></catch>
```

Expected:
```xml
<try>try<block>:<block_content>
    <if_stmt><if>if <condition><expr><name>c</name></expr></condition><block>:<block_content>
        <expr_stmt><expr><name>r</name></expr></expr_stmt>
</block_content></block></if></if_stmt>    <throw>raise</throw>  <comment type="line"># p</comment>
</block_content></block><catch>except <expr><name>E</name></expr><block>:<block_content>
    <expr_stmt><expr><name>w</name></expr></expr_stmt>
</block_content></block></catch></try>
```

### 8. Python files that mix indent widths get the wrong block structure

srcML infers one "spaces per indent" from the first indented line of the file, so later blocks with a different width are closed at the wrong level.

```python
def f():
  pass
def g():
    if c:
        y
    return z
```

Current:
```xml
<function>def <name>f</name><parameter_list>()</parameter_list><block>:<block_content>
  <pass>pass</pass>
</block_content></block></function><function>def <name>g</name><parameter_list>()</parameter_list><block>:<block_content>
    <if_stmt><if>if <condition><expr><name>c</name></expr></condition><block>:<block_content>
        <expr_stmt><expr><name>y</name></expr></expr_stmt>
    <return>return <expr><name>z</name></expr></return>
</block_content></block></if></if_stmt></block_content></block></function>
```

Expected:
```xml
<function>def <name>f</name><parameter_list>()</parameter_list><block>:<block_content>
  <pass>pass</pass>
</block_content></block></function><function>def <name>g</name><parameter_list>()</parameter_list><block>:<block_content>
    <if_stmt><if>if <condition><expr><name>c</name></expr></condition><block>:<block_content>
        <expr_stmt><expr><name>y</name></expr></expr_stmt>
</block_content></block></if></if_stmt>    <return>return <expr><name>z</name></expr></return>
</block_content></block></function>
```

### 9. Python line inside brackets at a low indentation ends the enclosing block

A line inside `(` or `[` indented at or below the column of the enclosing block's header is treated as a dedent, although Python ignores indentation inside brackets.

```python
if a:
 x = (1 +
2)
```

Current:
```xml
<if_stmt><if>if <condition><expr><name>a</name></expr></condition><block>:<block_content>
 <expr_stmt><expr><name>x</name> <operator>=</operator> <operator>(</operator><literal type="number">1</literal> <operator>+</operator></expr></expr_stmt>
</block_content></block></if></if_stmt><expr_stmt><expr><literal type="number">2</literal></expr></expr_stmt>)
```

Expected:
```xml
<if_stmt><if>if <condition><expr><name>a</name></expr></condition><block>:<block_content>
 <expr_stmt><expr><name>x</name> <operator>=</operator> <operator>(</operator><literal type="number">1</literal> <operator>+</operator>
<literal type="number">2</literal><operator>)</operator></expr></expr_stmt>
</block_content></block></if></if_stmt>
```

With `[`, the rest of the file is pulled into the block instead:

```python
if a:
 x = [
]
z = 4
```

Current:
```xml
<if_stmt><if>if <condition><expr><name>a</name></expr></condition><block>:<block_content>
 <expr_stmt><expr><name>x</name> <operator>=</operator> <array>[</array>
]</expr></expr_stmt>
<expr_stmt><expr><name>z</name> <operator>=</operator> <literal type="number">4</literal></expr></expr_stmt></block_content></block></if></if_stmt>
```

Expected:
```xml
<if_stmt><if>if <condition><expr><name>a</name></expr></condition><block>:<block_content>
 <expr_stmt><expr><name>x</name> <operator>=</operator> <array>[
]</array></expr></expr_stmt>
</block_content></block></if></if_stmt><expr_stmt><expr><name>z</name> <operator>=</operator> <literal type="number">4</literal></expr></expr_stmt>
```

### 10. Python backslash continuation onto a column-0 line ends the enclosing block

A `\` continuation whose next line starts at column 0 inside a block ends the statement and the block.

```python
def f():
    x = 1 + \
2
    y
```

Current:
```xml
<function>def <name>f</name><parameter_list>()</parameter_list><block>:<block_content>
    <expr_stmt><expr><name>x</name> <operator>=</operator> <literal type="number">1</literal> <operator>+</operator></expr></expr_stmt> \
</block_content></block></function><expr_stmt><expr><literal type="number">2</literal></expr></expr_stmt>
    <expr_stmt><expr><name>y</name></expr></expr_stmt>
```

Expected:
```xml
<function>def <name>f</name><parameter_list>()</parameter_list><block>:<block_content>
    <expr_stmt><expr><name>x</name> <operator>=</operator> <literal type="number">1</literal> <operator>+</operator> \
<literal type="number">2</literal></expr></expr_stmt>
    <expr_stmt><expr><name>y</name></expr></expr_stmt>
</block_content></block></function>
```

### 11. Python one-token block body with no space after the colon swallows the next statement

A one-line block body of a single token written directly after the colon (`if a:pass`) pulls the next statement into the block.

```python
if a:pass
b
```

Current:
```xml
<if_stmt><if>if <condition><expr><name>a</name></expr></condition><block>:<block_content><pass>pass</pass>
<expr_stmt><expr><name>b</name></expr></expr_stmt></block_content></block></if></if_stmt>
```

Expected:
```xml
<if_stmt><if>if <condition><expr><name>a</name></expr></condition><block>:<block_content><pass>pass</pass></block_content></block></if></if_stmt>
<expr_stmt><expr><name>b</name></expr></expr_stmt>
```

### 12. Python trailing whitespace after a one-line block body swallows the next statement

Trailing spaces or tabs after a one-line block body pull the next statement into the block.

```python
if b: c 
x
```
(note the space after `c`)

Current:
```xml
<if_stmt><if>if <condition><expr><name>b</name></expr></condition><block>:<block_content> <expr_stmt><expr><name>c</name></expr></expr_stmt> 
<expr_stmt><expr><name>x</name></expr></expr_stmt></block_content></block></if></if_stmt>
```

Expected:
```xml
<if_stmt><if>if <condition><expr><name>b</name></expr></condition><block>:<block_content> <expr_stmt><expr><name>c</name></expr></expr_stmt> </block_content></block></if></if_stmt>
<expr_stmt><expr><name>x</name></expr></expr_stmt>
```

### 13. Python form feed at the start of a line ends the enclosing block

A form-feed line inside a block ends the block, although Python treats a leading form feed as whitespace.

```python
class t:
    a
^L
    s
```
(`^L` is a form feed, `\x0c`)

Current:
```xml
<class>class <name>t</name><block>:<block_content>
    <expr_stmt><expr><name>a</name></expr></expr_stmt>
</block_content></block></class><escape char="0x0c"/>
    <expr_stmt><expr><name>s</name></expr></expr_stmt>
```

Expected:
```xml
<class>class <name>t</name><block>:<block_content>
    <expr_stmt><expr><name>a</name></expr></expr_stmt>
<escape char="0x0c"/>
    <expr_stmt><expr><name>s</name></expr></expr_stmt>
</block_content></block></class>
```

### 14. Python comment between decorators creates a nameless outer function

A comment between two decorators wraps the real function in an extra `<function>` with no name, parameters or block (33 of 6,662 corpus files).

```python
@a  # c
@b
def f(): pass
```

Current:
```xml
<function><attribute>@<expr><name>a</name></expr></attribute>  <comment type="line"># c</comment>
<function><attribute>@<expr><name>b</name></expr></attribute>
def <name>f</name><parameter_list>()</parameter_list><block>:<block_content> <pass>pass</pass></block_content></block></function></function>
```

Expected:
```xml
<function><attribute>@<expr><name>a</name></expr></attribute>  <comment type="line"># c</comment>
<attribute>@<expr><name>b</name></expr></attribute>
def <name>f</name><parameter_list>()</parameter_list><block>:<block_content> <pass>pass</pass></block_content></block></function>
```

### 15. Python conditional expression in a `case` body becomes the case guard

A conditional expression in a statement of a `case` body closes the case block at `if` and turns the condition into the case guard.

```python
match t:
 case _:
  x = a if b else c
```

Current:
```xml
<switch>match <condition><expr><name>t</name></expr></condition><block>:<block_content>
 <case>case <expr><name>_</name></expr><block>:<block_content>
  <expr_stmt><expr><name>x</name> <operator>=</operator> <name>a</name></expr></expr_stmt></block_content></block> if <condition><expr><name>b</name> else <name>c</name></expr></condition></case>
</block_content></block></switch>
```

Expected:
```xml
<switch>match <condition><expr><name>t</name></expr></condition><block>:<block_content>
 <case>case <expr><name>_</name></expr><block>:<block_content>
  <expr_stmt><expr><name>x</name> <operator>=</operator> <name>a</name> <ternary>if <condition><expr><name>b</name></expr></condition> <else>else <expr><name>c</name></expr></else></ternary></expr></expr_stmt>
</block_content></block></case></block_content></block></switch>
```

### 16. Python guard after an unparenthesized tuple pattern loses the case block

A guard after an unparenthesized tuple pattern becomes a conditional expression, and the case gets no block.

```python
match t:
 case a, b if v: pass
```

Current:
```xml
<switch>match <condition><expr><name>t</name></expr></condition><block>:<block_content>
 <case>case <expr><tuple><expr><name>a</name></expr>, <expr><name>b</name> <ternary>if <condition><expr><name>v</name></expr></condition><else/></ternary></expr></tuple>: pass</expr></case></block_content></block></switch>
```

Expected:
```xml
<switch>match <condition><expr><name>t</name></expr></condition><block>:<block_content>
 <case>case <expr><tuple><expr><name>a</name></expr>, <expr><name>b</name></expr></tuple></expr> if <condition><expr><name>v</name></expr></condition><block>:<block_content> <pass>pass</pass></block_content></block></case>
</block_content></block></switch>
```

### 17. Python lambda in a block header takes the block's colon

An unparenthesized lambda in an `if`/`elif`/`while`/`for`/`with`/`except`/`match` header or a decorator takes the block's colon, so the statement gets no block.

```python
if lambda: a: pass
```

Current:
```xml
<if_stmt><if>if <condition><expr><lambda>lambda</lambda>: <name>a</name><annotation>:</annotation> pass</expr></condition></if></if_stmt>
```

Expected:
```xml
<if_stmt><if>if <condition><expr><lambda>lambda: <expr><name>a</name></expr></lambda></expr></condition><block>:<block_content> <pass>pass</pass></block_content></block></if></if_stmt>
```

### 18. Python conditional expression in a call in a generator's iterable closes the enclosing block

A conditional expression inside a call in a generator expression's iterable is parsed as a comprehension filter, and the misplaced `)` closes the enclosing block.

```python
def f():
    x = (a for v in g(b if c else d))
    y = 1
```

Current:
```xml
<function>def <name>f</name><parameter_list>()</parameter_list><block>:<block_content>
    <expr_stmt><expr><name>x</name> <operator>=</operator> <operator>(</operator><name>a</name> <comprehension><for>for <control><expr><name>v</name></expr> <range>in <expr><call><name>g</name><argument_list>(<argument><expr><name>b</name></expr></argument></argument_list></call></expr></range></control></for> <if>if <condition><expr><name>c</name></expr></condition></if></comprehension> else <name>d</name>)</expr></expr_stmt>)</block_content></block></function>
    <expr_stmt><expr><name>y</name> <operator>=</operator> <literal type="number">1</literal></expr></expr_stmt>
```

Expected:
```xml
<function>def <name>f</name><parameter_list>()</parameter_list><block>:<block_content>
    <expr_stmt><expr><name>x</name> <operator>=</operator> <operator>(</operator><name>a</name> <comprehension><for>for <control><expr><name>v</name></expr> <range>in <expr><call><name>g</name><argument_list>(<argument><expr><name>b</name> <ternary>if <condition><expr><name>c</name></expr></condition> <else>else <expr><name>d</name></expr></else></ternary></expr></argument>)</argument_list></call></expr></range></control></for></comprehension><operator>)</operator></expr></expr_stmt>
    <expr_stmt><expr><name>y</name> <operator>=</operator> <literal type="number">1</literal></expr></expr_stmt>
</block_content></block></function>
```

### 19. Python chained conditional expression in a list in an `if` condition moves the block outside `<if>`

A chained conditional expression in a list or tuple with another element, in an `if` condition, puts the closing bracket and the block outside `<if>`.

```python
if [a if b else c if d else e, f]: pass
```

Current:
```xml
<if_stmt><if>if <condition><expr><array>[<expr><name>a</name> <ternary>if <condition><expr><name>b</name></expr></condition> <else>else <expr><name>c</name> <ternary>if <condition><expr><name>d</name></expr></condition> <else>else <expr><name>e</name></expr></else></ternary></expr></else></ternary></expr>, <expr><name>f</name></expr></array></expr></condition></if>]<block>:<block_content> <pass>pass</pass></block_content></block></if_stmt>
```

Expected:
```xml
<if_stmt><if>if <condition><expr><array>[<expr><name>a</name> <ternary>if <condition><expr><name>b</name></expr></condition> <else>else <expr><name>c</name> <ternary>if <condition><expr><name>d</name></expr></condition> <else>else <expr><name>e</name></expr></else></ternary></expr></else></ternary></expr>, <expr><name>f</name></expr>]</array></expr></condition><block>:<block_content> <pass>pass</pass></block_content></block></if></if_stmt>
```

---

## Tracking issue — label: `Python`

### Python correctness

Valid Python that srcML marks up wrongly, found by fuzzing develop (`5ac8f2e1e`). Priority 1 issues lose source text; priority 2 issues put statements in the wrong block.

**P1: Dropped Text**
- [ ] #N1 Python call decorator continued at a lower indentation drops the decorated function
- [ ] #N2 Python comprehension continued at a lower indentation inside nested blocks drops text
- [ ] #N3 Python comprehension decorator containing a conditional expression drops the rest of the file
- [ ] #N4 Python `except` with a multi-parameter lambda drops the rest of the file
- [ ] #N5 Python number written directly before `for` in a nested comprehension drops text

**P2: Block Confusion**
- [ ] #N6 Python comment before `else`/`elif`/`except`/`finally` splits the statement
- [ ] #N7 Python one-token statement with a trailing comment after a nested block closes the `try`/`if`
- [ ] #N8 Python files that mix indent widths get the wrong block structure
- [ ] #N9 Python line inside brackets at a low indentation ends the enclosing block
- [ ] #N10 Python backslash continuation onto a column-0 line ends the enclosing block
- [ ] #N11 Python one-token block body with no space after the colon swallows the next statement
- [ ] #N12 Python trailing whitespace after a one-line block body swallows the next statement
- [ ] #N13 Python form feed at the start of a line ends the enclosing block
- [ ] #N14 Python comment between decorators creates a nameless outer function
- [ ] #N15 Python conditional expression in a `case` body becomes the case guard
- [ ] #N16 Python guard after an unparenthesized tuple pattern loses the case block
- [ ] #N17 Python lambda in a block header takes the block's colon
- [ ] #N18 Python conditional expression in a call in a generator's iterable closes the enclosing block
- [ ] #N19 Python chained conditional expression in a list in an `if` condition moves the block outside `<if>`

(`#N…` are replaced with the real issue numbers once the 19 issues are filed.)
