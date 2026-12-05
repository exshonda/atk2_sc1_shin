# M5Stamp P4 (ESP32-P4) ターゲット依存部

TOPPERS/ATK2 SC1 を ESP32-P4（HP コア，RISC-V）に移植するためのターゲット．
ESP-IDF には依存しない（ブートローダのバイナリとレジスタ定義だけを使う）．

**状態: フェーズ 2（割込みとタイマ）完了．カーネルはまだ載っていない．**
CLIC・割込みマトリクス・SYSTIMER の周期割込み・しきい値によるマスク・ネストを実機で確認した．
設計の前提と確認記録は [`doc/esp32p4_notes.md`](../../doc/esp32p4_notes.md)．

## ボード

- M5Stamp P4．ESP32-P4 **revision v1.3**（v1.x 用に作る．v3.x とは互換でない）
- USB は ESP32-P4 内蔵の USB-Serial/JTAG だけ（書き込み・ログ・JTAG とも）．
  **コンソールも USB-Serial/JTAG**（UART0 は PC につながっていない）

## ブートローダ（`boot/`）

ESP-IDF の 2nd stage bootloader と partition table を，バイナリで置いている．

| ファイル | フラッシュの番地 |
|---|---|
| `boot/bootloader.bin` | 0x2000 |
| `boot/partition-table.bin` | 0x8000（factory アプリ 0x10000，1MB） |

作成に使った IDF の版・ツールチェーン・ハッシュは `boot/BUILDINFO`．
設定は `boot/idf_project/sdkconfig.defaults` で，要点は次のとおり．

- チップリビジョン v1.x を受け付ける（`CONFIG_ESP32P4_SELECTS_REV_LESS_V3`，`REV_MIN_100`）
- RTC WDT は既定のまま有効（9 秒）．**アプリの起動処理で止める**
- ログは USB-Serial/JTAG へ
- 再現可能なビルド（同じ IDF とツールチェーンならバイト単位で一致）

作り直すとき:

```sh
target/m5stamp_esp32p4_gcc/boot/build_bootloader.sh <ESP-IDF v5.5.4 の clone>
```

## 立ち上げ用プログラム（`bringup/`，カーネルなし）

CLIC・割込みマトリクス・SYSTIMER の挙動を確かめる試験プログラム
（スタートアップ・RWDT の停止・USB-Serial/JTAG への出力はフェーズ 1 で確認済み）．

```sh
cd obj/obj_m5stamp_esp32p4_bringup
make                           # bringup -> bringup.bin -> bringup_flash.bin
make flash PORT=/dev/ttyACM0   # フラッシュの 0x2000 番地から書き込む
make emu                       # esp-emulator で動かす (EMU_TIMEOUT=30s)
```

出力（USB-Serial/JTAG，実機）:

```
phase2 start
T1 map=17 -> line=17 ...           割込みマトリクスのマップ値 = CLIC の線番号
T2 level=2 thresh=0x40 ... count=21   しきい値ごとの割込み回数（0x5f 以上で 0）
T3 low(...) count=21 ... | high(...) count=204 ... high_in_low=71 ... low_in_high=0
T4 ticks=1000 systimer_ms=999      以後 1 秒ごと（1ms 周期の割込み 1000 回ごと）
```

各試験の意味と結果の読み方は `doc/esp32p4_notes.md` の 1〜3 章．

- コンパイラ: riscv32-esp-elf GCC（既定は `~/.espressif` の esp-14.2.0_20260121．
  `TOOLCHAIN_BIN` で変えられる）
- esptool: pip の `esptool`（`ESPTOOL` で変えられる）
- esp-emulator: v1.4.0 以降（`ESP_EMU`）．v1.x 用のイメージなので，IDF の
  `esp-rom-elfs` の rev0 ROM（`ESP_EMU_ROM`）と，esp-emulator の
  `tools/make-efuse.py`（`ESP_EMU_MAKE_EFUSE`）で作る v1.3 の eFuse を使う．
  詳しくは `doc/esp32p4_notes.md` の 7 章．
- `make BRINGUP_CDEFS=-DESP32P4_KEEP_RWDT` で RWDT を止めない版になる
  （約 10 秒ごとにリセットされる．RWDT が原因であることの確認用）．

### ログの取り方の注意

チップをリセットすると USB が再接続され，約 1 秒間の出力が失われる．
ROM のバナーとブートローダのログは，書き込み直後のリセットでは見えない
（WDT によるリセットでは見える）．アプリは USB の再接続を待ってから出力するので，
`hello` は見える．
