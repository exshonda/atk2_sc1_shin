#!/usr/bin/env python3
"""互換用の入口. 本体は utils/gcov/gcov_extract.py (ESP32-P4 と共用).

従来どおり python3 arch/v850_gcc/gcov/gcov_extract.py ... で呼べる.
"""
import os
import runpy
import sys

_body = os.path.join(os.path.dirname(os.path.abspath(__file__)),
                     '..', '..', '..', 'utils', 'gcov', 'gcov_extract.py')
sys.argv[0] = _body
runpy.run_path(_body, run_name='__main__')
