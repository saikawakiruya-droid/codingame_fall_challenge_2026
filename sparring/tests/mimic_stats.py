"""ログから序盤の数字を数える(旧版)。今は tests/log_stats.py に置き換えた。これは同じ引数で log_stats.py を呼ぶだけ。

    python sparring/tests/mimic_stats.py <ログ or フォルダ> ... [--player top|0|1|<名前の一部>] [--group]
"""
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
TOOL = os.path.join(os.path.dirname(os.path.dirname(HERE)), "tests", "log_stats.py")
sys.exit(subprocess.call([sys.executable, TOOL] + sys.argv[1:]))
