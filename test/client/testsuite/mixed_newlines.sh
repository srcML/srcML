#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
#
# @file mixed_newlines.sh
#
# @copyright Copyright (C) 2013-2024 srcML, LLC. (www.srcML.org)

# test framework
source $(dirname "$0")/framework_test.sh

# verify it works
echo -en "\n"
check_lines 1

echo -en "\r\n" | srcml -l C | srcml
check_lines 1

echo -en "\r" | srcml -l C | srcml
check_lines 1

echo -en "\n\n"
check_lines 2

echo -en "\r\n\r\n" | srcml -l C | srcml
check_lines 2

echo -en "\r\r" | srcml -l C | srcml
check_lines 2

echo -en "\n\r" | srcml -l C | srcml
check_lines 2

echo -en "\n\r\n" | srcml -l C | srcml
check_lines 2

echo -en "\r\r\n" | srcml -l C | srcml
check_lines 2

echo -en "\n\n\n"
check_lines 3

echo -en "\r\n\r\n\r\n" | srcml -l C | srcml
check_lines 3

echo -en "\r\r\r" | srcml -l C | srcml
check_lines 3

echo -en "\r\n\r\n\r" | srcml -l C | srcml
check_lines 3

echo -en "\r\n\n\r" | srcml -l C | srcml
check_lines 3

echo -en "\n\r\n\n" | srcml -l C | srcml
check_lines 3

echo -en "\n\r\n\r" | srcml -l C | srcml
check_lines 3

echo -en "\r\r\n\n" | srcml -l C | srcml
check_lines 3

echo -en "\r\r\n\r" | srcml -l C | srcml
check_lines 3

# a ternary on a line after a line ending, where a carriage return with no newline after it also ends a line

# ternary on the second line
defineXML ternary_second_line <<- 'STDOUT'
	<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
	<unit xmlns="http://www.srcML.org/srcML/src" revision="REVISION" language="C"><expr_stmt><expr><name>a</name></expr>;</expr_stmt>
	<expr_stmt><expr><name>b</name> <operator>=</operator> <ternary><condition><expr><name>c</name></expr> ?</condition><then> <expr><name>d</name></expr> </then><else>: <expr><name>e</name></expr></else></ternary></expr>;</expr_stmt>
	</unit>
STDOUT

echo -en "a;\nb = c ? d : e;\n" | srcml -l C
check "$ternary_second_line"

echo -en "a;\r\nb = c ? d : e;\r\n" | srcml -l C
check "$ternary_second_line"

echo -en "a;\rb = c ? d : e;\r" | srcml -l C
check "$ternary_second_line"

# ternary on the third line
defineXML ternary_third_line <<- 'STDOUT'
	<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
	<unit xmlns="http://www.srcML.org/srcML/src" revision="REVISION" language="C"><expr_stmt><expr><name>a</name></expr>;</expr_stmt>
	<expr_stmt><expr><name>b</name></expr>;</expr_stmt>
	<expr_stmt><expr><name>c</name> <operator>=</operator> <ternary><condition><expr><name>d</name></expr> ?</condition><then> <expr><name>e</name></expr> </then><else>: <expr><name>f</name></expr></else></ternary></expr>;</expr_stmt>
	</unit>
STDOUT

echo -en "a;\nb;\rc = d ? e : f;\n" | srcml -l C
check "$ternary_third_line"

echo -en "a;\rb;\nc = d ? e : f;\n" | srcml -l C
check "$ternary_third_line"

echo -en "a;\r\nb;\rc = d ? e : f;\r\n" | srcml -l C
check "$ternary_third_line"

echo -en "a;\rb;\r\nc = d ? e : f;\r" | srcml -l C
check "$ternary_third_line"

echo -en "a;\rb;\rc = d ? e : f;\r" | srcml -l C
check "$ternary_third_line"

# ternary after an empty line
defineXML ternary_after_empty_line <<- 'STDOUT'
	<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
	<unit xmlns="http://www.srcML.org/srcML/src" revision="REVISION" language="C"><expr_stmt><expr><name>a</name></expr>;</expr_stmt>

	<expr_stmt><expr><name>b</name> <operator>=</operator> <ternary><condition><expr><name>c</name></expr> ?</condition><then> <expr><name>d</name></expr> </then><else>: <expr><name>e</name></expr></else></ternary></expr>;</expr_stmt>
	</unit>
STDOUT

echo -en "a;\r\rb = c ? d : e;\r" | srcml -l C
check "$ternary_after_empty_line"

echo -en "a;\n\rb = c ? d : e;\n" | srcml -l C
check "$ternary_after_empty_line"

echo -en "a;\r\r\nb = c ? d : e;\r\n" | srcml -l C
check "$ternary_after_empty_line"

# ternary on both lines
defineXML ternary_both_lines <<- 'STDOUT'
	<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
	<unit xmlns="http://www.srcML.org/srcML/src" revision="REVISION" language="C"><expr_stmt><expr><name>a</name> <operator>=</operator> <ternary><condition><expr><name>b</name></expr> ?</condition><then> <expr><name>c</name></expr> </then><else>: <expr><name>d</name></expr></else></ternary></expr>;</expr_stmt>
	<expr_stmt><expr><name>e</name> <operator>=</operator> <ternary><condition><expr><name>f</name></expr> ?</condition><then> <expr><name>g</name></expr> </then><else>: <expr><name>h</name></expr></else></ternary></expr>;</expr_stmt>
	</unit>
STDOUT

echo -en "a = b ? c : d;\re = f ? g : h;\r" | srcml -l C
check "$ternary_both_lines"

# ternary with a line ending in it
defineXML ternary_two_lines <<- 'STDOUT'
	<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
	<unit xmlns="http://www.srcML.org/srcML/src" revision="REVISION" language="C"><expr_stmt><expr><name>a</name></expr>;</expr_stmt>
	<expr_stmt><expr><name>b</name> <operator>=</operator> <ternary><condition><expr><name>c</name></expr> ?</condition><then>
	<expr><name>d</name></expr> </then><else>: <expr><name>e</name></expr></else></ternary></expr>;</expr_stmt>
	</unit>
STDOUT

echo -en "a;\rb = c ?\rd : e;\r" | srcml -l C
check "$ternary_two_lines"
