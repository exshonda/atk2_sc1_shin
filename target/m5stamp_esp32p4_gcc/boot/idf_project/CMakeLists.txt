# ESP-IDF の 2nd stage bootloader と partition table を作るためだけの
# 最小プロジェクト. アプリ (main/) は使わない (焼かない).
# build_bootloader.sh から呼ぶ.
cmake_minimum_required(VERSION 3.16)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(atk2_p4_boot)
