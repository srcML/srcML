#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
#
# @file parse_no_progress.sh
#
# @copyright Copyright (C) 2026 srcML, LLC. (www.srcML.org)

# test framework
source $(dirname "$0")/framework_test.sh

# input where the parser makes no progress, which must still end and round trip

define cs_class_struct <<- 'INPUT'
	a class; b struct;
INPUT

echo -n "$cs_class_struct" | srcml -l C# 2>/dev/null | srcml
check "$cs_class_struct"

define cpp_lambda <<- 'INPUT'
	void f()
	{
	    g(h(a, {}), x, [] {});
	}
INPUT

echo -n "$cpp_lambda" | srcml -l C++ 2>/dev/null | srcml
check "$cpp_lambda"

define c_struct <<- 'INPUT'
	typedef struct{b f(,const))
INPUT

echo -n "$c_struct" | srcml -l C 2>/dev/null | srcml
check "$c_struct"

define js_label_array <<- 'INPUT'
	l: [b = 1];
INPUT

echo -n "$js_label_array" | srcml -l JavaScript 2>/dev/null | srcml
check "$js_label_array"

define ts_parameter_type <<- 'INPUT'
	type Handler = (t: as<V>) => void;
	function q() { return 2; }
INPUT

echo -n "$ts_parameter_type" | srcml -l JavaScript 2>/dev/null | srcml
check "$ts_parameter_type"

define js_object_arrow <<- 'INPUT'
	(n[({n})())=>
INPUT

echo -n "$js_object_arrow" | srcml -l JavaScript 2>/dev/null | srcml
check "$js_object_arrow"

define ts_type_parameters <<- 'INPUT'
	(a<extends
INPUT

echo -n "$ts_type_parameters" | srcml -l JavaScript 2>/dev/null | srcml
check "$ts_type_parameters"
