"""旧版のテストゲームのスクリプト。今は tests/cg_test.py に置き換えた。これは古い引数を直して cg_test.py を呼ぶだけ。

    python run_test.py [回数] [相手] [cpp|py] [seed]   →   python tests/cg_test.py current|bot.py -n 回数 --opponent 相手 [--seed seed]
相手の既定は boss(自分のリーグのボス)。回数の上限などのルールは cg_test.py が守る。詳しくは tests/README.md。
"""
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
a = sys.argv[1:]
args = [os.path.join(HERE, "bot.py") if len(a) > 2 and a[2] == "py" else "current",
        "-n", a[0] if a else "1", "--opponent", a[1] if len(a) > 1 and a[1] != "default" else "boss"]
if len(a) > 3:
    args += ["--seed", a[3]]
sys.exit(subprocess.call([sys.executable, os.path.join(HERE, "tests", "cg_test.py")] + args))
