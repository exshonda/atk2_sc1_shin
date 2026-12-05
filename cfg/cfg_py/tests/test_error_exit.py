# -*- coding: utf-8 -*-
#
#  .tf テンプレートの $ERROR$ / $DIE$ が cfg.py の終了コードと出力ファイルに
#  反映されることを確認する回帰テスト．
#
#  以前は pass2 / pass3 が tf_engine.run() の error_count を捨てており，
#  "error:" を標準エラーに出しても終了コード 0 で終わり，Os_Lcfg.c 等も
#  書き出されていた (ビルドが検査に落ちても通る)．
#  $WARNING$ は警告のままで，終了コード・出力に影響しない．
#
#  EK-RA6M5 の fixture (arxml + cfg1_out.{srec,syms}) を流用し，最小の .tf を
#  tmp に作って cfg.py をサブプロセスで走らせる．
#

import os
import shutil
import subprocess
import sys

import pytest

_HERE = os.path.dirname(os.path.abspath(__file__))
_REPO_ROOT = os.path.dirname(os.path.dirname(os.path.dirname(_HERE)))
_CFG_PY = os.path.join(_REPO_ROOT, "cfg", "cfg_py", "cfg.py")
_FIXTURE = os.path.join(_HERE, "fixtures", "ek_ra6m5")
_ARXML_FILES = ["sample1.arxml", "target_serial.arxml",
                "target_hw_counter.arxml"]
_COMMON = [
    "--kernel", "atk2",
    "--api-table", os.path.join(_REPO_ROOT, "kernel", "kernel.csv"),
    "--cfg1-def-table", os.path.join(_REPO_ROOT, "kernel", "kernel_def.csv"),
    "--ini-file", os.path.join(_REPO_ROOT, "kernel", "kernel.ini"),
    "--cfg1-def-table", os.path.join(_REPO_ROOT, "arch", "arm_m_gcc",
                                     "common", "prc_def.csv"),
]

_TF_OK = '$FILE "out_marker.txt"$\nhello\n'
_TF_WARNING = _TF_OK + '$WARNING$ just a warning $END$\n'
_TF_ERROR = _TF_OK + '$ERROR$ deliberate check failure $END$\n'
_TF_DIE = _TF_OK + '$DIE()$\n'


@pytest.fixture()
def ws(tmp_path):
    if not all(os.path.exists(os.path.join(_FIXTURE, f))
               for f in _ARXML_FILES + ["cfg1_out.srec", "cfg1_out.syms"]):
        pytest.skip("EK-RA6M5 fixtures not present")
    for f in _ARXML_FILES + ["cfg1_out.srec", "cfg1_out.syms"]:
        shutil.copy(os.path.join(_FIXTURE, f), str(tmp_path))
    return tmp_path


def _run(ws, pass_num, tf_text):
    tf = ws / "t.tf"
    tf.write_text(tf_text, encoding="utf-8")
    extra = ["--pass", str(pass_num), "-T", str(tf)]
    if pass_num == 3:
        extra += ["--rom-image", "cfg1_out.srec",
                  "--symbol-table", "cfg1_out.syms"]
    return subprocess.run(
        [sys.executable, _CFG_PY] + _COMMON + extra + _ARXML_FILES,
        cwd=str(ws), stdin=subprocess.DEVNULL,
        stdout=subprocess.PIPE, stderr=subprocess.PIPE,
        text=True, encoding="utf-8")


@pytest.mark.parametrize("pass_num", [2, 3])
def test_error_gives_nonzero_exit_and_no_output(ws, pass_num):
    r = _run(ws, pass_num, _TF_ERROR)
    assert "error:" in r.stderr, r.stderr
    assert r.returncode != 0, f"exit 0 despite $ERROR$\n{r.stderr}"
    # 失敗した実行は出力ファイルを確定させない
    assert not (ws / "out_marker.txt").exists()


@pytest.mark.parametrize("pass_num", [2, 3])
def test_die_gives_nonzero_exit(ws, pass_num):
    r = _run(ws, pass_num, _TF_DIE)
    assert r.returncode != 0, r.stderr
    assert not (ws / "out_marker.txt").exists()


@pytest.mark.parametrize("pass_num", [2, 3])
def test_warning_keeps_exit_zero(ws, pass_num):
    r = _run(ws, pass_num, _TF_WARNING)
    assert "warning:" in r.stderr, r.stderr
    assert r.returncode == 0, r.stderr
    assert (ws / "out_marker.txt").exists()


@pytest.mark.parametrize("pass_num", [2, 3])
def test_clean_template_exit_zero(ws, pass_num):
    r = _run(ws, pass_num, _TF_OK)
    assert r.returncode == 0, r.stderr
