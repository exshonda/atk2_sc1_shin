# M5Stamp P4 (ESP32-P4) ターゲット依存部

TOPPERS/ATK2 SC1 を ESP32-P4（HP コア，RISC-V）に移植するためのターゲット．
ESP-IDF には依存しない（ブートローダのバイナリとレジスタ定義だけを使う）．

**状態: フェーズ 0（調査と骨組み）．カーネルはまだ載っていない．**
設計の前提と確認記録は [`doc/esp32p4_notes.md`](../../doc/esp32p4_notes.md)．

## ボード

- M5Stamp P4．ESP32-P4 **revision v1.3**（v1.x 用に作る．v3.x とは互換でない）
- USB は ESP32-P4 内蔵の USB-Serial/JTAG だけ（書き込み・ログ・JTAG とも）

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

スタートアップ・リンカスクリプト・イメージ作成の経路を確かめるためのもの．

```sh
cd obj/obj_m5stamp_esp32p4_bringup
make                           # bringup -> bringup.bin -> bringup_flash.bin
make flash PORT=/dev/ttyACM0   # フラッシュの 0x2000 番地から書き込む
```

- コンパイラ: riscv32-esp-elf GCC（既定は `~/.espressif` の esp-14.2.0_20260121．
  `TOOLCHAIN_BIN` で変えられる）
- esptool: pip の `esptool`（`ESPTOOL` で変えられる）

フェーズ 0 の `main` は空の無限ループなので，RTC WDT により約 10 秒ごとにリセットされる．
