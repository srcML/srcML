#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
#
# @file parse_error.sh
#
# @copyright Copyright (C) 2026 srcML, LLC. (www.srcML.org)

# test framework
source $(dirname "$0")/framework_test.sh

# test
##
# input the parser cannot fully parse

createfile sub/a.py "e for if\n"
createfile sub/b.py "x = 1\n"

defineXML output <<- 'STDOUT'
	<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
	<unit xmlns="http://www.srcML.org/srcML/src" revision="REVISION" language="Python" filename="sub/a.py"><expr><name>e</name></expr> <comprehension><for>for <control><expr/></control></for></comprehension></unit>
STDOUT

srcml sub/a.py
check_exit 1 "$output" "srcml: Unable to fully parse sub/a.py\n"

defineXML archive <<- 'STDOUT'
	<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
	<unit xmlns="http://www.srcML.org/srcML/src" revision="REVISION">

	<unit revision="REVISION" language="Python" filename="sub/a.py" hash="abdfbd3497655c2fb25164e89b7f8d52bd19554d"><expr><name>e</name></expr> <comprehension><for>for <control><expr/></control></for></comprehension></unit>

	<unit revision="REVISION" language="Python" filename="sub/b.py" hash="e139f73e34322031189110afc1939eb1877a8954"><expr_stmt><expr><name>x</name> <operator>=</operator> <literal type="number">1</literal></expr></expr_stmt>
	</unit></unit>
STDOUT

srcml sub/a.py sub/b.py
check_exit 1 "$archive" "srcml: Unable to fully parse sub/a.py\n"

defineXML stdin <<- 'STDOUT'
	<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
	<unit xmlns="http://www.srcML.org/srcML/src" revision="REVISION" language="Python"><expr><name>e</name></expr> <comprehension><for>for <control><expr/></control></for></comprehension></unit>
STDOUT

srcml -l Python <<< "e for if"
check_exit 1 "$stdin" "srcml: Unable to fully parse\n"
