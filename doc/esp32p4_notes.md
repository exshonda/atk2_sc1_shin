# ESP32-P4 移植ノート（未確認事項の確認記録）

ATK2 SC1 を ESP32-P4（HP コア）へ移植するにあたって，設計の前提を確かめた記録．
各項目に根拠を付ける．根拠の略号は次のとおり．

| 略号 | 中身 |
|---|---|
| **IDF** | ESP-IDF v5.5.4（コミット `735507283d5b2f9fb363a1901172dbd9e847945d`）のソース．`components/` からの相対パスと行番号 |
| **VND** | 本リポジトリに取り込んだレジスタ定義（`arch/riscv_gcc/esp32p4/vendor/esp-idf/include/`．IDF の上記コミットの複写） |
| **FMP3** | TOPPERS/FMP3 の ESP32-P4 移植（`exshonda/fmp3_core` 8219486，`arch/riscv_gcc/esp32p4/`）と，その開発記録（`exshonda/fmp3_esp_idf_dev` の `.steering/`） |
| **実測** | 本ノートの作業で実機（M5Stamp P4）を動かして確かめたこと．日付つき |

**TRM（ESP32-P4 Technical Reference Manual）とは照合していない．** 手元に無いため．
TRM で確かめた項目は，今後ここに節番号を書き足す．

各項目の確度は **[確定]**（ソースと実測が一致）／**[資料]**（ソースや先行移植の
記録はあるが実機では未確認）／**[要確認]**（資料どうしが食い違う，または資料が無い）で示す．

## 0. 対象のハードウェア

- ボード: M5Stamp P4．USB は ESP32-P4 内蔵の USB-Serial/JTAG（`303a:1001`）だけ．
- チップ: **ESP32-P4 revision v1.3**（デュアルコア + LP コア，400MHz，水晶 40MHz，
  フラッシュ 16MB）．[確定] 実測 2026-12-05（`esptool chip-id`）
- **v1.x と v3.x は互換でない．** レジスタ定義は IDF の `register/hw_ver1/` と `hw_ver3/` に
  分かれ，CLIC の実装も違う（2 章）．本移植は v1.x を対象にする．
  ブートローダもアプリイメージも v1.x 用に作る（5 章）．

## 1. CLIC

| 項目 | 内容 | 確度 | 根拠 |
|---|---|---|---|
| しきい値レジスタ | **メモリマップド** `CLIC_INT_THRESH_REG` = `0x20800008`，[31:24] がしきい値（8bit）．書いた値がそのまま読める | [確定] | VND `soc/clic_reg.h:61-67` |
| しきい値の CSR | v1.x には `mintthresh` CSR（0x347）が**無い**．CSR で書くと不正命令例外 | [資料] | IDF `riscv/include/esp_private/interrupt_clic.h:50-58`，FMP3 `chip_design.md:40-42` |
| レベルのビット数 | `NLBITS` = 3（8 レベル）．レベルは `clicintctl` の上位 3bit．ハンドラ内で読んだ mil はレベル 1 で 0x3f，レベル 3 で 0x7f | [確定] | VND `soc/clic_reg.h:13` |
| 下位 5bit | `clicintctl` の下位 5bit は 1 になる．割込みは「`clicintctl` > しきい値」のときだけ通るので，しきい値も下位 5bit を 1 で埋めないと，**同じレベルの割込みがマスクされずに通る** | [確定] | FMP3 開発記録（clic-fixes RESULT §2-1，ipmmask-deep RESULT §3-2） |
| しきい値の反映 | 書いた直後には効かない．1 回読み戻す必要がある（本移植も読み戻している．読み戻さない場合の挙動は試していない） | [資料] | FMP3 `idf_riscv_intr_impl.md:94` |
| 外部割込みの番号 | CLIC の線番号 16 から（`CLIC_EXT_INTR_NUM_OFFSET` = 16）．0〜15 は内部（msip = 3，mtimer = 7）．`mcause` の下位に線番号（17 など）がそのまま入る | [確定] | VND `soc/clic_reg.h:14`，FMP3 `esp32p4.h:88-98` |
| `mtvec` / `mtvt` | `mtvec` の MODE = 3 で CLIC モード．`mtvt` は CSR 0x307．本移植も FMP3 と同じく SHV = 0（ハードウェアベクタを使わず，64 バイト境界の入口 1 か所で受けてソフトウェアで振り分け） | [確定] | IDF `interrupt_clic.h:32,46`，FMP3 `chip_kernel_impl.c:156-157` |
| `mintstatus` | v1.x では CSR **0x346**（標準仕様の 0xFB1 ではない）．mil は [31:24] | [確定] | IDF `interrupt_clic.h:55-58,88` |
| ネスト | 割込み受付で mil がそのレベルになり，それ以下はハードウェアでマスクされる．`mepc` と `mcause` を保存して `MIE` を 1 に戻せば，高いレベルの割込みだけがネストし，`mcause` を書き戻して `mret` すれば元に戻る（本移植の `clic_trap.S`）．FMP3 は出口で `mcause.mpil` を 0 にして mil = 0 を保ち，ネストの保護をしきい値で行う別方式 | [確定] | FMP3 `chip_support.S:166-193` |

**v3.x との違い**: IDF は `CONFIG_ESP32P4_SELECTS_REV_LESS_V3` が無いとき（v3.x）は
標準の CLIC として扱う（`mintthresh` CSR 0x347，`mintstatus` 0xFB1）．
IDF `interrupt_clic.h:60-66`．

### 実機での確認（2026-12-05，フェーズ 2）

試験プログラムは `target/m5stamp_esp32p4_gcc/bringup/bringup_main.c`．

**しきい値（T2）**: レベル 2 の線（`clicintctl` = 0x5f）に 1ms 周期の割込みを向け，
しきい値ごとに 20ms の間に入った回数．

| しきい値 | 0x1f | 0x3f | **0x40** | 0x5f | 0x60 | 0x7f | 0xff |
|---|---|---|---|---|---|---|---|
| 意味 | レベル 0 | レベル 1 | レベル 2（埋めない） | レベル 2 | レベル 3（埋めない） | レベル 3 | レベル 7 |
| 回数 | 20 | 21 | **21** | 0 | 0 | 0 | 0 |

0x40 では通り，0x5f で止まる．「レベル 2 以下をマスク」のつもりで `2 << 5` を書くと
レベル 2 が通ってしまう．`(l << 5) | 0x1f` を書くこと．

**ネスト（T3）**: 低（レベル 1，10ms 周期，ハンドラが 3ms 居座る）と
高（レベル 3，1ms 周期）を 200ms 動かした．線の割り当てを入れ替えた 2 通りとも同じ結果．

| 項目 | 結果 |
|---|---|
| 低の回数 / 高の回数 | 21 / 204 |
| 低の処理中に高が入った回数 | 71（低 1 回あたり最小 3） |
| 高の処理中に低が入った回数 | **0** |

上位は下位に割り込め，下位は上位に割り込まない．優先度は線番号ではなくレベルで決まる．

## 2. 割込みマトリクス

| 項目 | 内容 | 確度 | 根拠 |
|---|---|---|---|
| マッピングレジスタ | core0: `0x500D6000`，core1: `0x500D6800`．割込み源ごとに 4 バイト（`+4 × 割込み源番号`），[5:0] に CPU 割込み番号 | [資料] | VND `soc/reg_base.h:102,198-199`，`soc/interrupt_core0_reg.h:17-24` |
| [5:0] に書く値 | **CLIC の線番号（16〜47）をそのまま書く．** 17 を書くと線 17 に来て，1 を書くとどの線にも来ない | [確定] | 実測 2026-12-05（T1: 線 16〜47 をすべて許可して来た線を調べた） |
| 切り離す値 | 許可していない線へ向ければ来ない．値 6（内部の線）を書くと，どの外部の線にも来なかった．IDF の「CPU 割込み番号 6」は ROM の関数が 16 を足すので線 22 にあたる | [確定] | IDF `esp_hw_support/intr_alloc.c:885-886,945`，FMP3 `clic-intr-shim README:337-347` |
| 使えない線 | 線 16（外部 0）は USB-Serial/JTAG が使う（FMP3 の場合） | [資料] | FMP3 `chip_design.md:71-72` |
| 割込み源の番号 | `soc/interrupts.h` の列挙型．**行を数えると 1 ずれる**（明示的な代入が混ざる）ので，値はコンパイルで確かめること．主な値: LP_WDT = 1，USB_SERIAL_JTAG = 22，UART0 = 31，TG0_WDT_LEVEL = 48，SYSTIMER_TARGET0/1/2 = 53/54/55，ETS_MAX = 136 | [資料] | VND `soc/interrupts.h`（ホストの gcc で値を出力して確認，2026-12-05） |
| v1.x での番号 | 列挙型は v1.x と v3.x で共通．v1.x では末尾の番号が実在しないだけ（ETS_MAX のコメント） | [資料] | VND `soc/interrupts.h:162` |

マッピングは cfg から静的に生成する方針（指示書 3.3）．実行時に割り当てる仕組みは作らない．

## 3. SYSTIMER

| 項目 | 内容 | 確度 | 根拠 |
|---|---|---|---|
| ベース | `0x500E2000` | [資料] | VND `soc/reg_base.h:116` |
| クロック | XTAL（40MHz）を固定の 2.5 分周 → **16MHz**．1ms 周期（16000 カウント）の割込み 61000 回を PC の時計で測って +7ppm | [確定] | IDF `esp_hw_support/port/esp32p4/systimer.c:10` |
| アラーム割込み源 | `ETS_SYSTIMER_TARGET0/1/2_INTR_SOURCE` = 53 / 54 / 55（0 と 1 を実機で使用） | [確定] | 2 章の表 |
| 64bit カウンタの読み方 | `UNIT_OP` で値の取り込み（snapshot）を指示 → valid フラグを待つ → 下位・上位を読む．取り込みは共有の状態なので，割込みと排他する | [確定] | IDF `hal/esp32p4/include/hal/systimer_ll.h:100-125` |

**周期モードの罠** [確定] 実測 2026-12-05: アラームを周期モードのまま止めて設定を書き直すと，
再開後に **1 回しか割込みが入らない**．いったんワンショット（`TARGETn_CONF` = 0）にして
`COMPn_LOAD` で反映し，それから周期モードを入れ直すと，毎回正しく周期割込みになる
（3 通りの手順を 3 回ずつ比べた．`esp32p4_systimer_start_periodic()`）．

FMP3 は SYSTIMER ではなく CLINT の `mtime`/`mtimecmp`（線 7）を使っていた．`mtime` は
CPU クロックで進むので，CPU クロックが変わると時間がずれる（FMP3 `esp32p4.h:27-31`）．
ATK2 は指示書どおり SYSTIMER を使う．

## 4. ウォッチドッグ

| WDT | 誰がどうするか | 確度 | 根拠 |
|---|---|---|---|
| RWDT（LP_WDT，RTC WDT） | ROM が起動時の保護として有効にする．ブートローダはこの保護を外したうえで，`CONFIG_BOOTLOADER_WDT_ENABLE=y`（既定）なら**改めて 9000ms で有効にしたままアプリに渡す**．アプリが止める必要がある | [確定] | IDF `bootloader_support/src/bootloader_init.c:70-93`，`bootloader/Kconfig.projbuild:306-309` |
| MWDT0（TIMG0） | ROM の保護をブートローダが外す．アプリは触らなくてよい | [資料] | IDF `bootloader_init.c:95-99` |
| MWDT1（TIMG1） | ブートローダは触らない．ROM が有効にするという記録は無い | [要確認] | — |
| スーパー WDT（SWD） | ブートローダが自動給餌（auto-feed）を有効にして渡す．アプリは触らなくてよい | [資料] | IDF `bootloader_support/src/esp32p4/bootloader_esp32p4.c:89-94,134` |

**実測で確定（2026-12-05，フェーズ 1）**: ブートローダから渡った後のリセットの
原因は RWDT である．
- RWDT を止める処理（`arch/riscv_gcc/esp32p4/esp32p4_init.c`）を入れると，
  実機で 30 秒，エミュレータで 30 秒，リセットが起きない．
- その処理だけを外した版（`-DESP32P4_KEEP_RWDT`）では，実機で約 10 秒ごと
  （アプリに渡ってから約 9 秒），エミュレータで約 8 秒ごとにリセットが戻る．
- **リセット要因の表示は実機とエミュレータで違う．** 実機は
  `rst:0x7 (HP_SYS_HP_WDT_RESET)`，エミュレータは `rst:0x10 (CHIP_LP_WDT_RESET)`
  （とログに `LP_WDT (RTC watchdog) expired`）．原因はどちらも RWDT で，
  実機の表示名からは LP 側の WDT と読み取れないので注意．

FMP3 はブートローダ側で `CONFIG_BOOTLOADER_WDT_ENABLE=n` にして RWDT を止めていた．
本移植はブートローダを既定のまま使い，アプリで止める（止め損なえば 9 秒でリセット
されるので，停止処理の確認になる）．

## 5. ブート

### 起動の流れ [確定]

ROM → 2nd stage bootloader（フラッシュ 0x2000）→ partition table（0x8000）→
factory アプリ（0x10000）の `_start`．ブートローダは RAM のセグメントを実行アドレスへ
コピーし，flash のセグメントは MMU にマップしてから飛ぶ．
実測 2026-12-05（ブートローダのログ: `Loaded app from partition at offset 0x10000`）．

### ブートローダとチップリビジョン [確定]

- 本リポジトリの `target/m5stamp_esp32p4_gcc/boot/` に，IDF v5.5.4 で作った
  `bootloader.bin` と `partition-table.bin` を置く．作り方・設定・ハッシュは同じ場所の
  `build_bootloader.sh`，`idf_project/`，`BUILDINFO`．
- IDF v5.5.4 の既定では最小リビジョンが v3.01 で，v1.3 は弾かれる．
  `CONFIG_ESP32P4_SELECTS_REV_LESS_V3=y` と `CONFIG_ESP32P4_REV_MIN_100=y` が要る．
- アプリイメージ側も `elf2image --min-rev-full 100 --max-rev-full 199` で v1.x 用にする．
- ツールチェーンは riscv32-esp-elf `esp-14.2.0_20260121`（IDF v5.5.4 がこの版しか受け付けない）．
- `CONFIG_APP_REPRODUCIBLE_BUILD=y` で，同じ IDF とツールチェーンからは
  `bootloader.bin` がバイト単位で一致する（2 回作って確認）．入れないと日時と作業パスが入り，毎回変わる．

### アプリイメージの条件

| 条件 | 内容 | 確度 | 根拠 |
|---|---|---|---|
| `esp_app_desc_t` | **必要．** セグメント #0 の先頭 256 バイトとして置く．ブートローダは magic（`0xABCD5432`）と efuse ブロック版の範囲（0〜199）を検査する | [確定] | IDF `bootloader_support/src/esp_image_format.c:767-776`，`esp_app_format/include/esp_app_desc.h`．実測で受付 |
| flash のセグメント | **ちょうど 2 本でないと assert で止まる**（`assert(rom_index == 2)`）．このビルドで assert が生きていることも確認した | [確定] | IDF `bootloader_utility.c:816-843`，`boot/BUILDINFO` |
| RAM のセグメント | `0x4FF00000`〜`0x4FF2CBD0` に置く．上端はブートローダ自身の `iram_loader_seg` | [確定] | IDF `bootloader/subproject/main/ld/esp32p4/bootloader.ld`（`ASSERT(... == 0x4FF2CBD0)`），`esp_system/ld/esp32p4/memory.ld.in:23-24` |
| 詰め物セグメント | esptool がロード先 0 の詰め物を入れる．ロード先が `0x10000000` 未満のセグメントはブートローダが読み飛ばす | [確定] | IDF `esp_image_format.c:901-912`．実測でも `segment 2 ... vaddr=00000000` を飛ばしてアプリへ渡った |

本移植は XIP を使わないので，flash のセグメントは `esp_app_desc` と中身の無い詰め物の
2 本だけにした（`arch/riscv_gcc/esp32p4/esp32p4_app_desc.c`）．アプリからは参照しない．
MMU とキャッシュはブートローダがこの 2 本のために設定するが，アプリは触らない．

### L2MEM の使い分け（rev < 3）[資料]

| 範囲 | 用途 |
|---|---|
| `0x4FF00000`〜`0x4FF2CBD0`（約 179KB） | ブートローダがコピーするセグメント（`.text` / `.rodata` / `.data`） |
| `0x4FF2CBD0`〜`0x4FF40000` | ブートローダと ROM が使用中（ROM のスタックは `0x4FF3CFC0`）．使わない |
| `0x4FF40000`〜`0x4FFA0000`（384KB） | 起動後にアプリが使う（`.bss`，スタック） |
| `0x4FFA0000`〜`0x4FFC0000` | L2 キャッシュ（ブートローダの既定 128KB） |

根拠: IDF `soc/esp32p4/include/soc/soc.h:167-189,226-227`，`esp_system/ld/esp32p4/memory.ld.in:23-32`，
`esp_system/port/soc/esp32p4/Kconfig.cache:5,19`．

### その他

- フラッシュのオフセット: ブートローダ 0x2000，partition table 0x8000，アプリ 0x10000．[確定] 実測
- ブートローダが渡す CPU クロック: **90MHz**（ルートクロック CPLL，`CPU_CLK_DIV_NUM` = 3 で
  4 分周．CPLL は 360MHz）．[確定] 実測 2026-12-05（9 章 C1）．FMP3 の記録
  （stage5 README:45-101）と一致．本移植は上げずに使う．
- **core1**: FMP3 の記録では，ブートローダから渡った時点で core1 が動いていて，
  LP_AON に残った前回の起動番地へ飛んで転んでいた（FMP3 stage6:154-221）．ただしそれは
  FMP3 自身が前回 core1 を起こしていたため．**本移植の構成（IDF v5.5.4 の
  ブートローダ + core1 を起こさないアプリ）では，渡った時点で core1 は
  クロック停止・リセット保持だった**．[確定] 実測 2026-12-05（9 章 C0）．
  それでもアプリの起動時に，IDF の single core mode と同じ手順で止め直し，
  起動番地を 0 にする（`chip_config.c` の `esp32p4_core1_stop()`）．
- **コンソール**: M5Stamp P4 の USB は USB-Serial/JTAG で，UART0 のピンは PC に
  つながっていない．**ブートローダもアプリも USB-Serial/JTAG に出す**
  （2026-12-05 決定．指示書の「UART0 に hello」から変更）．
  - 出力は EP1 に 1 文字ずつ書き，`WR_DONE` で送る（`esp32p4_usj.c`）．
    PC 側がポートを開いていないと FIFO が空かないので，待ちに上限を置いた．
  - **チップをリセットすると USB が再接続（再列挙）され，その間（約 1 秒）に
    書いた文字は失われる．** [確定] 実測: esptool の書き込み後リセットや RTS による
    リセットの直後は，ROM のバナーもブートローダのログもアプリの最初の出力も
    届かなかった．WDT によるリセットでは USB が切れず，ログは届いた．
    そこで，アプリは USB の SOF フレーム番号（`USB_SERIAL_JTAG_FRAM_NUM_REG`，
    1ms ごとに進む）が約 1000 進むまで待ってから出力する（上限つき）．

## 6. トレースエンコーダ

未調査（フェーズ 0〜1 の範囲外）．

## 7. esp-emulator

**v1.4.0（2026-12-04）で，v1.x 用のイメージがアプリまで動いた．** [確定] 実測 2026-12-05
（2026-08 に評価した v0.39.0 では，2nd stage ブートローダの直後で止まっていた）．

- 内蔵の P4 ROM は v3.x（eco5）用で，v1.x 用のイメージは起動時に拒否される
  （`esp32p4 image built for silicon v1.0..v1.99 but the loaded ROM serves v3.0..v3.99`）．
  IDF の `esp-rom-elfs`（20241011）の `esp32p4_rev0_rom.elf` を `--rom` に，
  esp-emulator の `tools/make-efuse.py --chip esp32p4 --chip-rev 1.3` で作った eFuse を
  `--efuse` に渡すと動く（esp-emulator `docs/guides/CLI.md`
  「ESP32-P4 images built for rev 0.x / 1.x silicon」）．
- 入力はフラッシュ全体（0 番地から 16MB）のイメージ．`--skip-bootloader` / `--skip-rom` は
  使わずに，実 ROM → 2nd stage bootloader → アプリの順で動いた．
- アプリが USB-Serial/JTAG の EP1 に直接書いた出力は，`--console usb-jtag` を付けないと
  表示されない（既定の `auto` ではブートローダのログしか見えなかった）．
- エミュレータの eFuse ファイルは終了時に書き戻される．毎回作り直す．
- 手順は `obj/obj_m5stamp_esp32p4_bringup/` の `make emu`．

**実機との違い**（実機を正とする）

| 項目 | 実機 | エミュレータ |
|---|---|---|
| ROM の版 | `esp32p4-eco2-20240710` | `esp32p4-20230811`（rev0 ROM ELF） |
| RWDT によるリセットの要因表示 | `rst:0x7 (HP_SYS_HP_WDT_RESET)` | `rst:0x10 (CHIP_LP_WDT_RESET)` |
| RWDT の周期（アプリに渡ってから） | 約 9 秒 | 約 8 秒 |
| USB の SOF フレーム番号 | 進む（ホスト接続中） | 進まない（ホスト待ちは上限で抜ける） |
| リセット直後の USB の再接続 | あり（約 1 秒，その間の出力は失われる） | なし |

**CLIC とタイマの再現度**（フェーズ 2 の試験を同じイメージで実行）

| 項目 | 実機 | エミュレータ |
|---|---|---|
| 割込みマトリクスのマップ値 | 線番号そのまま | 同じ |
| しきい値でのマスク（通る／止まる） | 上の表 | 同じ |
| しきい値の読み戻し | 書いた値（0x40 → 0x40） | **下位 4bit が埋まる**（0x40 → 0x4f，0x60 → 0x6f） |
| ネスト（上位が下位に割り込む，逆は無い） | 成立 | 成立 |
| ハンドラ内の mil | 0x3f / 0x7f | 同じ |
| **SYSTIMER の周期アラームの周期** | 16000 カウントで 1ms | **半分**（カウンタ 499ms の間に 1000 回．1ms のつもりが 0.5ms） |
| SYSTIMER のカウンタの進み（100 万回の nop の間） | 533354 | 533338 |

エミュレータは，しきい値・ネスト・マトリクスの論理の確認には使える．
**周期アラームの周期が実機の半分になる**ので，時間に関わる確認は実機で行う．

## 8. カーネルのトラップ処理の前提（フェーズ 3）

ATK2 のプロセッサ依存部（`arch/riscv_gcc/common/prc_support.S`）が頼っている
ハードウェアの挙動．試験プログラムは `target/m5stamp_esp32p4_gcc/bringup/phase3_probe.c`
（`make BRINGUP_MAIN=phase3_probe`，`obj/obj_m5stamp_esp32p4_bringup/`）．
実測 2026-12-05，同じ結果を 3 回（電源投入相当のリセット 1 回，RWDT リセット 2 回）．

| 試験 | 内容 | 結果 | 確度 |
|---|---|---|---|
| E2 | `mstatus.MIE` = 0 のまま `wfi`．線 17（レベル 1）に 5ms 後，線 18（レベル 2）に 30ms 後のアラーム | 5000us で起きる．起きた時点でハンドラは 0 回（MIE = 0 なので受け付けない）．MIE = 1 にした所で受け付ける | [確定] |
| E2 対照 1 | 線 17 の IE = 0 | 30000us で起きる（線 18 で）．**許可していない線では起きない** | [確定] |
| E2 対照 2 | しきい値 0x3f（レベル 1 を止める） | 30000us で起きる．**しきい値で止めた割込みでは起きない** | [確定] |
| E3 | レベル 3 の割込みの処理中に，`mcause.mpil` = 0，`mpie` = 0，`mpp` = M にして `mret` で別の番地へ抜ける | 抜けた先で mil = 0（処理中は 127 = 0x7f），MIE = 0．その後レベル 1 の割込みを受け付けた | [確定] |

- E2 から，アイドル処理は「MIE = 0，OS 割込み禁止を解除，`wfi`，MIE = 1」の順で
  割込みの許可と待ちを不可分にできる（V850 の `di` / `halt` / `ei` と同じ形）．
- E3 から，割込みの出口でディスパッチするときは，`mcause.mpil` を 0 にして
  `mret` でディスパッチャへ抜ければ mil が 0 に戻る（mil を残したままディスパッチすると，
  そのレベル以下の割込みが止まったままになる）．FMP3 も出口で mpil を 0 にしている
  （`chip_support.S` の `irc_end_int`）．
- E3 の `mret` は，`mret` 後に `mstatus.MPP` が U になる実装でも M に留まるよう，
  `mcause.mpp` と `mstatus.MPP` に M を書いてから行う（ネストした割込みの `mret` の後は
  MPP が M とは限らないため．**推測**: P4 が U モードを持つかは確かめていない）．

## 9. フェーズ 3 で確かめたこと（core1，CPU クロック，SYSTIMER）

試験プログラムは 8 章と同じ．

**C0: core1 の状態**（アプリの `main` に入った直後に読んだ値）

| 項目 | レジスタ | 値 |
|---|---|---|
| クロック | `HP_SYS_CLKRST_SOC_CLK_CTRL0_REG` の `CORE1_CPU_CLK_EN` | 0（停止） |
| リセット | `HP_SYS_CLKRST_HP_RST_EN0_REG` の `RST_EN_CORE1_GLOBAL` | 1（保持） |
| PMU の stall コード | `PMU_CPU_SW_STALL_REG[23:16]` | 0x00 |
| 起動番地 | `LP_SYSTEM_REG_BOOT_ADDR_HP_CORE1_REG` | 0 |

書き込み直後のリセット（esptool の RTS）でも，RWDT によるリセットの後でも同じ．
[確定] 実測 2026-12-05．`ASSIST_DEBUG` の PC 記録（`CORE_n_RCD_PDEBUGPC`）も読んだが，
core0（自分）でも 1ms ごとに同じ値を返し，「動いているか」の判定には使えなかった
（記録を有効にした時点の値を保持しているように見える．**推測**）．
カーネルは起動時にクロック停止・リセット保持・起動番地 0 を書き直す（冪等）．
起動時に 1 行（`core1: held in reset at boot (kept stopped)`）出す．

**C1: CPU クロック**: `mcycle` の増分を SYSTIMER の 100ms（1600041 カウント）で割って
**89999 kHz**．ルートクロックの選択 `LP_CLKRST_HP_ROOT_CLK_SRC_SEL` = 1（CPLL），
`HP_SYS_CLKRST_REG_CPU_CLK_DIV_NUM` = 3（4 分周）．[確定] 実測 2026-12-05．

**E1: SYSTIMER のアラームに過去の時刻を設定したとき**（ワンショット，割込みは使わず
`SYSTIMER_INT_RAW` を見た）

| 目標 | 設定直後 | 2ms 後 |
|---|---|---|
| 現在 - 1ms | 0 | **1** |
| 現在（設定時には既に過ぎている） | 0 | **1** |
| 現在 + 1ms | 0 | 1 |
| 現在 + 10ms（対照） | 0 | 0 |

過ぎた時刻を設定しても，すぐに（2ms 以内に）要求が立つ．[確定] 実測 2026-12-05．
IDF の `SOC_SYSTIMER_ALARM_MISS_COMPENSATE`（`soc_caps.h:637`）の記述と合う．
「設定直後」が 0 なのは，比較が SYSTIMER の次の更新で行われるためと思われる（**推測**）．
ハードウェアカウンタの `trigger`（強制割込み）と，過ぎた満了時刻の設定はこれに頼る．

## 10. フェーズ 3: sample1 を実機で動かした結果

ビルドは `obj/obj_m5stamp_esp32p4/`（`make`，`make flash`）．ログは PC 側で行ごとに
受信時刻を付けて記録した（pyserial．読み出しの待ちは 50ms なので，時刻の誤差は 50ms 程度）．
実測 2026-12-05．

- 起動: `core1: held in reset at boot (kept stopped)`，バナー
  `TOPPERS/ATK2-SC1 Release 1.4.2 for M5Stamp P4(ESP32-P4 RISC-V)`，`Input Command:` の順に出る．
- コマンド: `a` `k` `K` `T` `d` `D` `f` `z` `Z` `p` `B` `b` `v` `V` `W` `e` `E` `w`
  `n` `N` `h` `j` `J` `s` `x` `r` `q` が期待どおりに応答した．`B` は 2 回の値が
  9900，9315 と減った．`v` は `Call SetRelAlarm(ActTskArm, 500, 0)` の直後に
  `Task1 ACTIVATE`（500 ティック = 500us 後）．`x` は不正命令例外で
  `ProtectionHook` / `E_OS_PROTECTION_EXCEPTION` を出し，次の命令から再開してコマンド待ちに戻る．
  `q` は `ShutDownCode:E_OK` の後に `Kernel Exit...`．
- 75 秒，リセットも例外も無く動いた（その間 MainCycArm の 10ms 周期の割込みと，
  割込みの出口でのディスパッチが約 7500 回ずつ起きている）．
- **時間の正しさ**: `6` コマンド（MainCycArm の満了 500 回 = 5 秒ごとに 1 行）を 3 回続けて
  実行し，最初の行から最後の行までを PC の時刻で測った: カウンタで 57.040000 秒，
  PC で 57.063 秒（+0.04%．PC 側の時刻の粒度 50ms の範囲内）．`j` から `J` までの経過も
  カウンタ 64.000605 秒に対して PC 64.002 秒．
- **陽性対照**: ティックの換算をわざと 2 倍にずらした版（`CDEFS=-DHWC_TICK_SHIFT=3U`）では，
  同じ測り方で「5 秒」の行が PC の時刻で 2.5 秒ごとに出た．この測り方は 2 倍のずれを
  検出できる．
- エミュレータ（esp-emulator v1.4.0，`make emu`）: バナーと `Input Command:` まで出る．
  エミュレータの標準入力は UART0 につながり，USB-Serial/JTAG の受信には届かないので，
  コマンドの試験と時間の測定はしていない．

## 11. フェーズ 4: AKTSP で見つかったこと（2026-12-06）

ATK2 のテストスイート AKTSP（`aktsp_shin` の `library/target/m5stamp_esp32p4_gcc/`）を
実機とエミュレータで流した．手順と結果の表はそちらの README．ここには ESP32-P4 と
本移植について新たに確定した事実を書く．

### 11.1 テスト用の割込みの起こし方 [確定]

- AKTSP の割込み番号（`AKTSP_INTNO_A`〜`N`，`HWCNT`）には，誰も使わない周辺
  （H264 とその DMA，JPEG，PPA，ISP．割込み源 95, 96, 100, 115〜126）を当て，
  cfg が CLIC の線につなぐ．
- 発生は，CLIC の線の `ATTR` をエッジ検出（trig[0] = 1）にしてから `IP` に 1 を書く．
  レベル検出の線の `IP` は入力に従うので書いても残らない．非ベクタ（SHV = 0）の
  エッジ検出の線の `IP` は受け付けても消えないので，ISR の先頭（`AktspClearIntRequest`）で
  0 を書く．実機・エミュレータとも，この方法で syssrv_test の割込み関係が通った．
- CLIC の線のレジスタはバイト単位（`BYTE_CLIC_INT_IP_REG` / `IE` / `ATTR`）で読み書きできる．

### 11.2 例外の処理中の印 MEXSTATUS.EXPT_VLD とロックアップ [確定]

- HP コアは例外を受け付けると `MEXSTATUS`（CSR 0x7E1）の bit5（`EXPT_VLD`）を 1 にし，
  例外からの復帰の `mret`（`mcause` の割込みビットが 0）で 0 に戻す．
  `EXPT_VLD` = 1 のまま次の例外が起きると CPU が止まる（ロックアップ．リセットはされず，
  出力が止まったままになった）．IDF の `RESET_REASON_CPU_LOCKUP` の説明
  「exception inside the exception handler」と合う．
- 実測（`MEXSTATUS` を起動ごとに読んだ）: 起動直後 0x2410，例外の処理中から
  割込みビット 1 の `mret` で抜けた後 0x2c30（`EXPT_VLD` = 1 のまま），
  例外からの復帰の形の `mret` を先に挟むと 0x2c10．
- `csrc 0x7e1, 0x20` では消えなかった（命令が入っていることを逆アセンブルで確認したうえで
  0x2c30 のまま）．
- 対策（`chip_asm.inc` の `chip_exc_allow_nest`）: 例外の入口で情報を保存した後，
  `mepc` を直後の命令，`mcause` を「例外，mpie = 0，mpp = M」にして `mret` する．
  プロテクションフックの中の例外（→ `E_OS_PROTECTION_FATAL`）が処理できるようになった
  （修正前はハング．入口の対策だけを外した版で再びハングすることも確かめた）．

### 11.3 mret と mil [確定]

- 例外の処理中（`mcause` の割込みビットが 0）に `mcause.mpil` = 0 にして `mret` しても，
  **mil は元のまま**だった（C1ISR の中の例外からシャットダウンして main に戻った後，
  `mintstatus` = 0xdf000000．次の StartOS 以降，レベル 6 以下の割込みが入らない）．
- 割込みビットを 1 にした `mcause`（mpil = 0）で `mret` すると mil = 0 になった．
  8 章 E3（割込みの処理中の `mret`）と合わせると，**`mret` が mil を `mcause.mpil` に
  戻すのは `mcause` の割込みビットが 1 のときだけ**と見られる（**推測**: 割込みビット 0 で
  mpil が非 0 の場合は試していない）．
- 本移植で mil を変える `mret` は，割込みの出口のディスパッチ（割込みの `mcause`）と
  `return_main`（割込みビットを立てる）だけ．例外からの復帰は mil を変える必要がない．

### 11.4 移植の不具合（AKTSP で見つけて直したもの）

| 不具合 | 症状（AKTSP） | 修正 |
|---|---|---|
| 割込みの許可・禁止で `IP` を 0 にしていた | 禁止中に立った要求が `EnableInterruptSource` で消え，ISR が起動しない（DisableInterruptSource_nml_1/2） | `chip_config.h`: `IE` のバイトだけを書く |
| スタックモニタリングが無効だと `kernel_ostk` が `--gc-sections` で消える | pass3 の `kernel_check.tf` の `PEEK` で cfg_py が例外終了（modistarc，cpu_exception がビルドできない） | `Makefile.prc`: `-Wl,--undefined=kernel_ostk` |
| C2ISR から戻ったときにマジックナンバーを調べていなかった | ISR の中で壊して戻るスタックオーバフローを検出しない（stack_monitoring NM_4，illegal_terminate_c2isr，additional stack_monitoring_005） | `prc_support.S`: ISR から戻った時点で検査（V850 依存部と同じ） |
| 例外の処理中の例外でロックアップ | プロテクションフックの中の例外でハング（additional EnableAllInterrupts_N_002_0018 等，cpu_exception notmerge） | 11.2 |
| `return_main`（強制マージ用に本フェーズで追加）で mil が戻らない | C1ISR の中の例外の次のテストで割込みが入らない | 11.3 |
| 割込みマトリクスの切り離しで，v1.x に無い割込み源 128〜135 の番地にも書いていた（潜在） | 目に見える失敗なし．`INTERRUPT_CORE0_CLOCK_GATE_REG`（0x500D6210）の `REG_CLK_EN` が 1 → 0 になっていた（実測） | `chip_config.c`: 0〜127 だけ．`chip.tf`: 128〜135 を cfg のエラーにする |

上の 5 件は「直す前の版で FAIL，直した版で PASS」を実機で確かめた（aktsp_shin の README）．
最後の 1 件は，レジスタの値（修正前 0x0，修正後 0x1）と，割込み番号 130 の ISR が
修正前は cfg を通り修正後は `illegal OsIsrInterruptNumber(130)` になることで確かめた．

### 11.5 AKTSP の結果とエミュレータとの違い

最終版（本章の修正をすべて入れた版）で，SC1 の全テスト群 11,248 件（YAML 11,166）を
実機とエミュレータで流した結果は同じ: PASS 11,246，FAIL 1（additional_test の
ShutdownOS_E_002_0005．ShutdownHook の中の ShutdownOS が戻ることを期待するテストで，
カーネル共通部はシャットダウンを続ける．AKTSP 側にも同名の手書きテスト（nontesry_test）が
あり，TESRY 版は判定できない），実行不可 1（ActivateTask_modistarc_0003．1 件で
ロード領域を約 270KB（-O2）使い，L2MEM のロード領域約 179KB に入らない）．

修正の途中で見えた，エミュレータ（esp-emulator v1.4.0）と実機の違い:

| 項目 | 実機 | エミュレータ |
|---|---|---|
| 例外の処理中の例外（11.2） | ロックアップ（ハング） | 普通に例外を受け付ける（`MEXSTATUS.EXPT_VLD` のロックアップを再現しない．修正前の版の EnableAllInterrupts_N_002_0018 が実機ではハング，エミュレータでは PASS） |
| 例外の処理中からの `mret` で mil が戻らない（11.3） | 戻らない | 同じ（再現する） |
| 割込みの許可で保留が消える（11.4 の 1 件目） | 消える | 同じ |
| 1 ブロックの実行時間 | 書き込みを含め 5 秒前後（syssrv: 127 ブロックで 655 秒．全群で約 35 分） | 9 秒前後（起動ごとに eFuse を作り直す．syssrv: 1147 秒．全群で約 52 分） |
| SYSTIMER の周期 | — | AKTSP はダミーのハードウェアカウンタ（ソフトウェアの割込み）を使うので，7 章の 2 倍速は結果に影響しない |

## 更新履歴

- 2026-12-05: フェーズ 0（1〜5 章）．
- 2026-12-05: フェーズ 1（4 章の WDT を確定，5 章のコンソール，7 章のエミュレータ）．
- 2026-12-05: フェーズ 2（1〜3 章を実機で確定，7 章に CLIC とタイマの再現度）．
- 2026-12-05: フェーズ 3（5 章の CPU クロックと core1 を確定，8〜10 章を追加）．
- 2026-12-06: フェーズ 4（11 章．AKTSP で見つけた不具合と，MEXSTATUS・mret と mil の挙動）．
