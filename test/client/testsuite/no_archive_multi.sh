#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
#
# @file no_archive_multi.sh
#
# @copyright Copyright (C) 2013-2024 srcML, LLC. (www.srcML.org)

# test framework
source $(dirname "$0")/framework_test.sh

defineXML srcmla <<- 'STDOUT'
	<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
	<unit xmlns="http://www.srcML.org/srcML/src" revision="REVISION" language="C++" filename="a.cpp" hash="a301d91aac4aa1ab4e69cbc59cde4b4fff32f2b8"><expr_stmt><expr><name>a</name></expr>;</expr_stmt></unit>
STDOUT

defineXML srcmlb <<- 'STDOUT'
	<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
	<unit xmlns="http://www.srcML.org/srcML/src" revision="REVISION" language="C++" filename="b.cpp" hash="9a1e1d3d0e27715d29bcfbf72b891b3ece985b36"><expr_stmt><expr><name>b</name></expr>;</expr_stmt></unit>
STDOUT

# test --no-archive
createfile a.cpp "a;"
createfile b.cpp "b;"

srcml --to-dir . a.cpp b.cpp
check a.cpp.xml "$srcmla"
check b.cpp.xml "$srcmlb"

srcml --to-dir . a.cpp b.cpp
check a.cpp.xml "$srcmla"

srcml a.cpp b.cpp --to-dir .
check a.cpp.xml "$srcmla"

srcml a.cpp b.cpp --to-dir .
check a.cpp.xml "$srcmla"

srcml a.cpp b.cpp --to-dir .
check a.cpp.xml "$srcmla"

# absolute unit filename is written under the target directory
absolute=$(pwd)
relative=${absolute#/}

defineXML absfile <<- STDOUT
	<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
	<unit xmlns="http://www.srcML.org/srcML/src" revision="REVISION" language="C++" filename="${absolute}/origin/a.cpp"><expr_stmt><expr><name>a</name></expr>;</expr_stmt></unit>
STDOUT

createfile origin/a.cpp "a;"
createfile origin/a.cpp.xml "original\n"

srcml --to-dir out -f "${absolute}/origin/a.cpp" origin/a.cpp
check "out/${relative}/origin/a.cpp.xml" "$absfile"
check origin/a.cpp.xml "original\n"

# a filename with a parent directory is refused
createfile escape.cpp.xml "original\n"

srcml --to-dir out -f ../escape.cpp a.cpp
check_exit 1 'Unable to write file "../escape.cpp": invalid filename
'
check escape.cpp.xml "original\n"
