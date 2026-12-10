#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
#
# @file output_gz.sh
#
# @copyright Copyright (C) 2013-2024 srcML, LLC. (www.srcML.org)

# test framework
source $(dirname "$0")/framework_test.sh

# output as gz requires libarchive 3.2.0 or later
libversion=$(srcml --dev --text="" -l C++ 2>&1 >/dev/null | grep '^libarchive ')
if [[ "$libversion" =~ ^libarchive\ ([0-9]+)\.([0-9]+)\.([0-9]+) ]]; then
	numversion=$(printf "%d%03d%03d" "$((10#${BASH_REMATCH[1]}))" "$((10#${BASH_REMATCH[2]}))" "$((10#${BASH_REMATCH[3]}))")
	if [[ $numversion -lt 3002000 ]]; then
		echo "Test Skipped: Output as gz not available on this platform"
		exit 0
	fi
fi

# test compression tool

define sfile <<- 'STDOUT'

	a;
STDOUT

defineXML sxmlfile <<- 'STDOUT'
	<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
	<unit xmlns="http://www.srcML.org/srcML/src" revision="REVISION">

	<unit revision="REVISION" language="C++" filename="sub/a.cpp" hash="1a2c5d67e6f651ae10b7673c53e8c502c97316d6">
	<expr_stmt><expr><name>a</name></expr>;</expr_stmt>
	</unit>

	</unit>
STDOUT

defineXML xmlfile <<- 'STDOUT'
	<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
	<unit xmlns="http://www.srcML.org/srcML/src" revision="REVISION" language="C++" filename="sub/a.cpp">
	<expr_stmt><expr><name>a</name></expr>;</expr_stmt>
	</unit>
STDOUT

# src --> srcml
createfile sub/a.cpp "$sfile"

srcml sub/a.cpp -o sub/a.cpp.xml.gz && gunzip -c sub/a.cpp.xml.gz
check "$xmlfile"

srcml sub/a.cpp -o sub/a.cpp.xml.gz && gunzip -c sub/a.cpp.xml.gz
check "$xmlfile"

srcml -l C++ sub/a.cpp -o sub/a.cpp.xml.gz && gunzip -c sub/a.cpp.xml.gz
check "$xmlfile"

srcml -l C++ sub/a.cpp -o sub/a.cpp.xml.gz && gunzip -c sub/a.cpp.xml.gz
check "$xmlfile"

srcml --archive sub/a.cpp -o sub/a.cpp.xml.gz && gunzip -c sub/a.cpp.xml.gz
check "$sxmlfile"

srcml --archive sub/a.cpp -o sub/a.cpp.xml.gz && gunzip -c sub/a.cpp.xml.gz
check "$sxmlfile"

# srcml --> src
createfile sub/a.cpp.xml "$xmlfile"

srcml sub/a.cpp.xml -o sub/b.cpp.gz && gunzip -c sub/b.cpp.gz
check "$sfile"

srcml sub/a.cpp.xml -o sub/b.cpp.gz && gunzip -c sub/b.cpp.gz
check "$sfile"
