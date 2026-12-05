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

章の一覧: 0〜5 対象・CLIC・割込みマトリクス・SYSTIMER・WDT・ブート（フェーズ 0〜2），
6 トレースエンコーダ，7 esp-emulator，8〜10 カーネル（フェーズ 3），11 AKTSP（フェーズ 4），
12 OpenOCD，13 gcov，14 カバレッジ（フェーズ 5），15 AKTSP 全体のカバレッジ（フェーズ 6）．
6 章と 12・13 章は別ブランチの実験の記録を取り込んだもの（12・13 章は取り込み時に
8・9 章から振り直し，フェーズ 4 との統合でさらに 1 つずらした）．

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

**結論: rev v1.3 の HP コア 0 のトレースエンコーダ（TRACE0）は動き，出力から
実行された命令のアドレス列を再構成できた．割込みの入口（`clic_trap.S`）から
`mret` までのアセンブリの命令アドレスも取れた．** [確定] 実測 2026-12-05（2 台目の実機）．

実験プログラムは `target/m5stamp_esp32p4_gcc/trace/`（ビルドは `obj/obj_m5stamp_esp32p4_trace/`），
PC 側は `utils/esp32p4/` の `trace_host.py`（コマンド送信とダンプの受信，CRC-32 で検査），
`etrace_decode.py`（パケットの解析とデコード），`trace_check.py`（既知の経路との突き合わせ），
`trace_matrix.sh`（一式を流す）．資料は ESP32-P4 Chip Revision v1.3 TRM（以下 TRM-v1.3）
2 章「RISC-V Trace Encoder (TRACE)」．

### 有効化とレジスタ

| 項目 | 内容 | 確度 | 根拠 |
|---|---|---|---|
| ベース | TRACE0 = `0x3FF04000`（core0），TRACE1 = `0x3FF05000` | [確定] | VND `soc/reg_base.h:25-26`．実測で読み書きできた |
| クロック | `HP_SYS_CLKRST_SOC_CLK_CTRL0_REG`（`0x500E6014`）の bit11 `TRACE_CPU_CLK_EN` と bit24 `TRACE_SYS_CLK_EN` を 1 にする．起動直後は 0（ブートローダ後の値 `0x66df97ff`）．**クロックを入れる前はトレースのレジスタがすべて 0 に読める**（`DATE` も既定値も）．入れた後は既定値どおり（`END_ADDR`=`0xffffffff`，`FIFO_STATUS`=1，`TRIGGER`=`0xc`，`RESYNC_PROLONGED`=`0x80`，`CLOCK_GATE`=1，`DATE`=`0x02211300`） | [確定] | VND `soc/hp_sys_clkrst_reg.h:147,225-228,316-319`（説明は "Reserved"）．IDF にはこのビットを立てるコードが無い．実測 `r` コマンド |
| リセット | `HP_SYS_CLKRST_HP_RST_EN0_REG` bit9 `RST_EN_CORETRACE0` は 0（解除済み） | [確定] | VND `hp_sys_clkrst_reg.h:3064,3128`．実測 `0x00000040` |
| 書き込み先 | L2MEM（`0x4FF00000`〜`0x4FFBFFFF`）か PSRAM．本実験は `0x4FF80000` から（.bss とスタックの上．`trace_buf.ld` で重なりを検査） | [確定]（L2MEM のみ） | TRM-v1.3 2.8.3 |
| キャッシュ | エンコーダは AHB で L2MEM に直接書く．CPU はキャッシュを通らない別名（`+0x40000000`）でだけバッファに触る（クリアも読み出しも）．キャッシュ経由で触ると古い内容を読むか，書き戻しでトレースを壊しうる | [資料] | IDF `hal/esp32p4/include/hal/cache_ll.h:27`，`soc/ext_mem_defs.h:68` |
| **`END_ADDR` の扱い** | **`END_ADDR` の 1 ワードにも書く．** ループモードでは環の大きさが `END-START+4`．ループしないモードで満ちると，そのワードは後のパケットで上書きされ続ける（中身は使えない）．バッファは `END_ADDR+4` まで確保すること | [確定] | 実測: 埋め値 0x55 で `END_ADDR` から 4 バイトだけ書かれ，その先は 0x55 のまま（`t 1 3e8 5 0 4 80 100 55` と `... 0 0 ...`） |
| `MEM_CURRENT_ADDR` | 次に書く番地．ワード単位で進む（最後のパケットの後は 0 で埋まる） | [確定] | 実測 |
| 開始・停止 | `TRIGGER` に `ON`(bit0) / `OFF`(bit1) を書く．同じレジスタの `MEM_LOOP`(bit2) と `RESTART_ENA`(bit3) は R/W なので，毎回いっしょに書く．止めた後 `FIFO_EMPTY` を待つ（実測では待ち 0〜1 回） | [確定] | VND `trace_reg.h:144-171`，TRM-v1.3 2.8.4 |
| 始まりと終わり | `ON` を書いた `sw` の 2 命令後から記録された．終わりは `OFF` を書く `sw` 自身まで | [確定] | 実測（`main` の逆アセンブルと突き合わせ） |
| CPU への影響 | パケットを出さない条件（フィルタで全部落とす）と出す条件で，同じ処理のサイクル数がほぼ同じ（9052 / 9058） | [確定] | 実測（`tt_storm` 1000 回） |

`minstret` は v1.3 で読める（`marchid`=`0x80000003`，`mimpid`=1）．デコード結果の命令数と
`minstret` の差が一致することを，検証に使った．

### パケット形式 [確定]

TRM-v1.3 2.6 節のとおりで，実測と一致した．E-Trace（Efficient Trace for RISC-V）v2.0 の
`te_inst` を，ESP 独自の枠に入れたもの．

- 枠: `header`（1 バイト: [4:0] = パケット全体のバイト数 4〜13，[6:5] flow，[7] timestamp．
  実測ではいつも 0）+ `index`（2 バイト，通し番号）+ payload（1〜10 バイト，LSB から順に詰める）．
- パケットの間に 0 のバイトが入る．先頭と，128 パケットごとに 14 バイトの 0（アンカー）．
  header は 0 にならないので，0 を読み飛ばしながら読めば区切れる．
- `index` の連番で欠落が分かる．また，循環バッファでアンカーが残っていないときは，
  「ヘッダが正しく，`index` が連番で，`MEM_CURRENT_ADDR` でちょうど終わる」開始位置を
  探して区切りを決められる（`find_start_by_index`）．
- payload: format 3 subformat 0（同期: 完全なアドレス），subformat 1（トラップ: ecause，
  interrupt，thaddr，アドレス），subformat 3（support: enable，qual_status，ioptions），
  format 2（アドレスだけ），format 1（分岐の taken/not-taken のビット列 + アドレス，
  または 31 分岐分のビット列だけ）．format 0 は無い．
- アドレスは 2 で割った値．既定（delta）は前回報告したアドレスとの差（符号付き，8/16/24/32 bit．
  幅はパケット長から決まる）．`CONFIG.FULL_ADDRESS`(bit4) で絶対値になり，support パケットの
  `ioptions` の bit2 が 1 になる．
- 実測で見えた並び: 開始時に support（`enable`=0，`qual_status`=0）→ 同期（最初の命令）→ …
  → 終了時にアドレスつきのパケット（最後の命令）→ support（`enable`=1，`qual_status`=1 = ended_rep）．
  `enable` の値は TRM の説明（エンコーダが有効か）と逆に見える．[要確認]
- 定期的な同期は `RESYNC_PROLONGED` の [25:24] で選ぶ（0 = なし，2 = パケット数，3 = サイクル数）．
  **既定は 0（なし）で，同期は開始時の 1 回だけ．** ループモードで一周すると同期が
  残らずデコードを始められないので，`0x02000010`（16 パケットごと）などにする．

デコーダは自作した（`utils/esp32p4/etrace_decode.py`，Python 標準ライブラリのみ）．
E-Trace v2.0 の参照デコーダのアルゴリズムを，この実装のパラメータ（TRM-v1.3 表 2.3-1:
分岐予測・ジャンプ先キャッシュ・暗黙の return・sijump なし，`iaddress_lsb_p`=1）に
絞って写した．ELF の命令を見て，条件分岐はパケットのビット列で，`jalr` / `c.jr` /
`c.jalr` / `mret` の飛び先はパケットのアドレスで決める．既存のデコーダ（riscv-trace-spec の
参照実装，Rust の `riscv-etrace` 等）は，ESP 独自の枠（header / index）を外す前処理が
要るので使っていない．Espressif 製のデコーダは見つからなかった．

### 実行経路の再構成の検証（2026-12-05，`trace_matrix.sh`，21 条件すべて PASS）

試験関数はアセンブリで書いた（`trace_tests.S`）．分岐先に大域ラベルを付け，デコード結果の
各ラベルの通過回数を期待値と比べる．あわせて，区間の命令数を `minstret` の差と比べる．

| 試験 | 条件 | 判定 | 結果 |
|---|---|---|---|
| `tt_loop(n, mask)` | n = 0, 1, 10, 100, 1000．mask = 0, 1, 3, 5, `0xffffffff`．delta / full address | ループ頭が n+1 回，`(i & mask)` が 0 / 非 0 の側を個数どおり，区間の命令数 = `minstret` の差 | すべて一致（例: n=1000, mask=5 で 6274 命令，even 250 / odd 750） |
| `tt_indirect(sel)` | sel = 0, 1．delta / full | `jalr` の飛び先が sel = 0 なら `tt_fa` だけ，1 なら `tt_fb` だけ | 一致 |
| 割込み | SYSTIMER のワンショット（線 17，レベル 1）を `tt_spin` で待つ．発火まで 40 / 400 / 4000 カウント | トラップのパケットが 1 個（ecause = 17，interrupt = 1），`clic_trap_entry` の入口・`mret`・`clic_handle_interrupt` を 1 回ずつ通り，例外側（`riscv_handle_exception`）を通らない | 一致 |
| ループモード | 256 バイトの環，16 パケットごとに同期 | 一周した後のデコード結果が，一周しない同条件のデコード結果の末尾と一致 | 1699 命令が一致 |
| ループしないモード | 256 バイト | 満ちた所まで矛盾なくデコードでき，回数が上限を超えない | 一致 |

**陰性対照**（比較器とデコーダが常に通るのでないことの確認）: 別の条件の期待値で判定すると
5 通りとも FAIL（例: mask=1 の結果を mask=0 の期待値で見ると even 5 / odd 5 が
10 / 0 と食い違う）．branch_map の 1 ビットを反転させたデータは，デコーダが
「未処理の分岐が残る」で止まり FAIL．

**割込みの記録の中身**: 割り込まれる直前の命令までがアドレスつきのパケットで報告され，
続いて format 3 subformat 1（ecause = 17，interrupt = 1，thaddr = 1，アドレス =
`clic_trap_entry`）が出る．`clic_trap.S` の入口から保存・`call`・復帰・`mret` までが
命令単位で再構成され，`mret` の後は割り込まれた命令の次（`mepc`）に戻ることが見えた．
例外側の分岐（`bgez t1` の先）は現れなかった．

### 制約の実測

| 項目 | 結果 | 確度 |
|---|---|---|
| 容量の目安 | 分岐だけのループ: 約 11 命令/バイト（6274 命令で 0x240 バイト）．割込み 1 回を含む待ちループ: 約 7.5 命令/バイト．`jalr`+`ret` を 2.5 命令ごとに繰り返す最悪寄りの例: 約 0.45 命令/バイト（5028 命令で 0x2c00 バイト）．64KB のバッファで数万〜数十万命令 | [確定] 実測 |
| FIFO あふれ（lost） | **再現できなかった．** `tt_storm`（約 1.2 バイト/サイクル）と，キャッシュを通らない L2MEM への読み書きを混ぜた `tt_storm_mem` で，`STALL_ENA` の有無・`RESTART_ENA` の有無とも，`index` の欠番なし・`FIFO_OVERFLOW` なし・サイクル数も同じ．よって `STALL_ENA` の効果は確かめられていない | [確定]（この負荷では起きない） |
| ループモード | `MEM_FULL` の割込み要因（`INTR_RAW` bit1）が立つ．最古のデータは `MEM_CURRENT_ADDR` から．アンカーが消えていても `index` の連番で区切りを決められた．同期を定期的に入れないと始点が無い | [確定] |
| フィルタ | アドレス範囲で絞れた．`FILTER_CONTROL`=3（有効 + 比較器），`COMPARATOR_CONTROL`=`0x10814`（P: >=，S: <，P かつ S），P = 範囲の先頭，S = 範囲の末尾．`[tt_loop, tt_indirect)` なら `tt_loop` の 72 命令だけ，`[clic_trap_entry, clic_trap_init)` なら割込みの入口・出口の 95 命令だけが記録された．範囲に入るたびに同期パケットから始まり，出ると support（ended_rep）が出る．範囲内では割込みのトラップパケットは出ない | [確定] |

### アセンブリのカバレッジ計測への使い方（案）

判定: **使える（部分的に真）**．命令アドレス単位の実行の有無は正確に取れる．制約は
バッファ容量（L2MEM の空き 384KB の中から取る）と，取り出しの手間．

1. 計測したい区間で `TRIGGER_ON` / `OFF` を書く．ATK2 全体を通して取るなら，
   フィルタでアドレス範囲（`prc_support` やトラップ入口のあるテキスト範囲）に絞ると
   容量が大きく節約できる（C の大部分を記録しない）．
2. 長時間なら，ループモード + 定期同期（`RESYNC_MODE`=2）で「最後の N バイト」を残すか，
   ループしないモードで満ちたら（`MEM_FULL` 割込み）止めて吐き出し，再開する．
   ループモードで吐き出しを挟む場合，取りこぼし区間は網羅に入らないだけで誤りにはならない．
3. バッファはキャッシュを通らない別名で読み出し，USB-Serial/JTAG で PC へ送る
   （`trace_host.py` の形式: 16 進 + CRC-32）．OpenOCD（JTAG）での読み出しは未確認．
4. PC で `etrace_decode.py --json` を ELF と合わせて実行し，アドレスごとの実行回数を得る．
   これを逆アセンブル（`objdump -d`）の命令アドレスと突き合わせれば命令カバレッジになる．
   分岐の taken / not-taken も復元できるので，分岐カバレッジも出せる．

注意: デコーダは ELF の命令を読むので，**実行したのと同じ ELF** が要る（ビルドし直すと
アドレスがずれて全件失敗する）．RAM 上で書き換えるコードや ELF に無いコード（ROM）を
通る区間はデコードが止まる（ROM 関数を呼ぶ区間はフィルタで外すか，ROM の ELF を足す）．

### 未確認

- FIFO あふれ時の lost パケットと `STALL_ENA` の効果（あふれを起こせなかった）．
- デバッガのトリガ（`mcontrol.action` = 2/3/4）での開始・停止．（OpenOCD でのバッファの読み出しとレジスタからの開始・停止は 14 章で確認した）
- PSRAM への出力．core1 の TRACE1．
- 例外（ecall や不正命令）のトラップパケット（`interrupt` = 0，`tval` つき）の形．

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

## 12. OpenOCD（USB-Serial/JTAG 経由のデバッガ）

Espressif 版 OpenOCD v0.12.0-esp32-20260424 の `board/esp32p4-builtin.cfg` で，
M5Stamp P4 の USB-Serial/JTAG（コンソールと同じ USB ケーブル）からつながる．
実測はすべて 2026-12-05〜06，2 台つないだうちの 2 台目に対して行った．
起動例と gcov での使い方は `arch/riscv_gcc/gcov/README.md` の 3.1 節と 6 章．

| 項目 | 内容 | 確度 | 根拠 |
|---|---|---|---|
| 2 台からの選び方 | `adapter serial <MAC>`（USB のシリアル番号 = MAC．`udevadm info` の `ID_SERIAL_SHORT`）と `adapter usb location 1-1.2` の両方が効く．片方だけ偽にすると，どちらも接続に失敗し，他方のボードへはつながらない | [確定] | 実測（偽の serial で「No device matches the serial string」，偽の location で「could not find or open device」） |
| つながった先の確認 | JTAG で eFuse の MAC（`0x5012D044` から 2 語）を読む．`0xa0ea9548 0x30ed` = 30:ED:A0:EA:95:48 | [確定] | 実測．番地は OpenOCD の `target/esp32p4.cfg`（`_ESP_EFUSE_MAC_ADDR_REG`） |
| 接続時の影響 | 接続しただけでは止まらない（`running` のまま） | [確定] | 実測 |
| コンソールとの同時使用 | できる．接続中もコンソールの送受信，esptool での書き込みができた．書き込み時のリセットは「Hart unexpectedly reset」と出て，OpenOCD はそのまま使えた | [確定] | 実測 |
| halt 中のコンソール入力 | 失われない．halt 中に送った文字は resume 後に処理された | [確定] | 実測 |
| halt 中の SYSTIMER | **止まらない**．5.06 秒の halt で SYSTIMER は PC の時計と同じだけ進んだ（5,177ms / 5,174ms） | [確定] | 実測 |
| halt 中の割込み | 入らず，後から追いつかない（1ms 周期で 5.17 秒の間に 108 回）．ATK2 では halt を挟むとハードウェアカウンタだけが進む | [確定] | 実測 |
| halt で WDT を止める | halt のたびに TG0/TG1/RTC/スーパー WDT を止める処理が走る | [資料] | OpenOCD `target/esp_common.cfg`（halted イベント），`target/esp32p4.cfg`（`esp32p4_wdt_disable`）．走っていることはログでも見えた |
| 読み出し速度 | 既定（`sysbus progbuf abstract`）で約 23KB/s（10KB 0.44 秒，100KB 4.3 秒）．`progbuf` にすると停止中約 93KB/s（100KB 1.1 秒）だが動作中は読めない | [確定] | 実測 |
| 動作中の読み出し | 既定ではシステムバス経由で，動作中でも読める | [確定] | 実測 |
| キャッシュとの整合 | 停止中にシステムバス経由と progbuf 経由で読んだ値は一致した（5 回．値が変わり続ける領域で） | [確定] | 実測 |

## 13. gcov カバレッジ

riscv32-esp-elf GCC 14.2 の gcov 計装で，ベアメタル方式（`-fprofile-info-section`）の
カバレッジが取れる．仕組みと手順は `arch/riscv_gcc/gcov/README.md`．

| 項目 | 内容 | 確度 | 根拠 |
|---|---|---|---|
| `gcov_info` の構造 | version 語は `B42*`（14.2）．`merge[]` は 9 個で `gcov_info` は 64 バイト | [確定] | `.data..LPBX0` の大きさ，2 経路の .gcda のバイト一致（実測） |
| libgcov | `libgcov.a` はファイル出力付き．`__gcov_merge_add` が `_gcov.o` を引き込み，`-nostdlib` ではリンクできない．マージ関数を空の定義で与えると `_gcov_info_to_gcda.o`（`abort` と `strlen` だけが要る）だけで済む | [確定] | `nm libgcov.a`，リンクのマップ（実測） |
| 取り出し | OpenOCD でカウンタを読む方法と，`__gcov_info_to_gcda()` で USB-Serial/JTAG に流す方法の 2 通り．同じ瞬間の .gcda はバイト単位で一致した | [確定] | 実測（試験プログラム，行・分岐と条件の 2 通りのビルド） |
| 条件カバレッジ | `-fcondition-coverage` が使える．パスカバレッジは GCC 15 からで使えない | [確定] | 実測（`gcov -g`） |
| ATK2 への適用 | フェーズ 3 の sample1 を `-O2` で計装して実機で起動し，OpenOCD で読んだ API の呼出し回数が送ったコマンドと合った | [確定] | 実測 |
| 容量 | ロード領域（179KB）に対し，ATK2 sample1 は `-O0` の行・分岐で 57%，`-O0` の条件込みで 126%（あふれる），`-Os` / `-O2` の条件込みで 34% / 41% | [確定] | 実測（`arch/riscv_gcc/gcov/README.md` 8 章） |
| 計装したコードのフラッシュ実行 | 2 本目のフラッシュのセグメント（0x40010020〜）に計装した関数を置いて実行できた | [確定] | 実測（試験プログラムのみ） |
| `-Os` の ATK2 | 計装と無関係に，`kernel/task.c` の構造体コピーが `memcpy` になり未定義でリンクできない | [確定] | 実測（フェーズ 3 のコミット 730ebf9） |

## 14. カバレッジ（フェーズ 5: gcov とトレースエンコーダを ATK2 に当てる）

C は gcov，アセンブリはトレースエンコーダで測り，1 つのレポートにする．手順と
道具は `arch/riscv_gcc/esp32p4/coverage/README.md`．ここには実機で確かめた事実を書く．
実測はすべて 2026-12-06，2 台目（MAC 30:ED:A0:EA:95:48）．

### 14.1 OpenOCD からのトレースの操作

| 項目 | 内容 | 確度 |
|---|---|---|
| レジスタへのアクセス | トレースのレジスタ（`0x3FF04000`〜）は OpenOCD の既定のメモリアクセス（システムバス）で，CPU が動作中でも読み書きできる | [確定] |
| 書き込み先の読み出し | L2MEM のトレースの書き込み先を動作中にシステムバス経由で読み，`MEM_CURRENT_ADDR` までを追いかけて読むと，ループモードで何周しても 1 本の列としてデコードできる（580KB を 50 秒，欠番 0）．37KB を 1.1 秒で読めた | [確定] |
| リセットから `_start` まで | `reset halt` → `bp <_start> 2 hw` → `resume` で，ブートローダの後の `_start` で止まる．止めたままトレースを設定して `ON` を書くと，止まっている間に開始のパケット（16 バイト）が書かれ，再開後はスタートアップの最初の命令から記録される（`.bss` のゼロ埋めのループの回数が `.bss` の語数 5,864 と一致） | [確定] |
| OpenOCD のリセットと USB | OpenOCD の `reset halt` では USB は再接続されず，ROM のバナーとブートローダのログがシリアルに出る（esptool の RTS リセットでは失われる．5 章） | [確定] |
| `reset halt` の失敗 | カーネルが core1 を止めた後の `reset halt` が 1 回だけ失敗した（`dmstatus=0x0`，止まらない）．すぐに繰り返すと成功した | [確定]（1 回） |
| ループモードの `MEM_FULL` | `INTR_ENA` を 0 にしたままループモードで一周しても，`INTR_RAW` の `MEM_FULL` は 0 のままだった（6 章の実験では `INTR_ENA` を 1 にしていて立った）．追いかけ読みでは使わない | [確定]（`INTR_ENA` = 0 のとき） |

### 14.2 OpenOCD は core1 のリセットを解除する

Espressif 版 OpenOCD の `target/esp32p4.cfg`（130〜141 行）は，cpu1 の examine の前に
`HP_SYS_CLKRST_HP_RST_EN0` の `RST_EN_CORE1_GLOBAL` を 0 にし，core1 のクロックを入れる．
そのため OpenOCD を（既定の 2 コアの設定で）つないで `reset halt` した後は core1 が ROM を
実行していて，ATK2 は起動時に `core1: was running at boot, stopped` を出す（esptool で
リセットした通常の起動では `held in reset at boot`．9 章 C0）．[確定] 実測と OpenOCD の
スクリプト．カバレッジでは `chip_config.c` の core1 停止処理の分岐がこの影響を受ける．

### 14.3 トレースの量

アドレスのフィルタを `prc_support.S` と `start.S`（`[__asm_text_start, __asm_text_end)`，
2,338 バイト）に絞った sample1 で，

| 実行 | 秒 | バイト | 速さ |
|---|---:|---:|---:|
| アイドル（タスクを起動しない） | 2.9 | 23,808 | 8.1KB/s |
| コマンド一通り（`sample1_full.txt`） | 10.0 | 159,760 | 15.6KB/s |
| Task1 を起動して `6`（20 秒の待ち） | 22.1 | 382,000 | 16.9KB/s |

書き込み先（352KB）は 20〜40 秒で一周する．OpenOCD の読み出し（23〜33KB/s）の方が
速いので，ループモードで追いかけて読む方式にした（1 回のポーリング = 0.5 秒で進んだ
量の最大は 31KB）．[確定]

### 14.4 エンコーダが書き込みを止めたまま戻らなくなった

OpenOCD を `-c "set ESP_ONLYCPU 1"`（core1 を扱わない設定）で起動して使った後，
トレースを開始しても書き込み位置（`MEM_CURRENT_ADDR`）が進まず，`FIFO_STATUS` の
`FIFO_EMPTY` が 0 のままになった（開始直後に 4 バイトだけ書かれた例と 0 バイトの例）．
[確定] 次のどれでも戻らなかった:

- エンコーダのリセット（`RST_EN_CORETRACE0` を 1 にして 0 に戻す．レジスタは既定値に戻る）
- esptool の RTS によるリセット，OpenOCD の `reset halt`（デジタル系のリセット）
- OpenOCD を既定の設定で起動し直す，カーネルを使わない 6 章の実験プログラム

**RWDT のステージ 0 の動作を RESET_RTC（4）にしたチップ全体のリセット**（リセット要因
16 `LP WDT resets chip`）の後は，元どおり動いた（`trace_ocd.py chip-reset`）．

あわせて分かったこと: トレースのレジスタと `HP_SYS_CLKRST` のレジスタは，esptool の
RTS リセットの後も前の値のままだった（`TRACE_MEM_START_ADDR` 等が前回の設定値，
`SOC_CLK_CTRL0` のトレースのクロックのビットが 1）．チップ全体のリセットの後は
既定値（クロックのビットは 0）．[確定]

原因は確かめていない．**推測**: `ESP_ONLYCPU` の下でのリセットか，core1 の状態が
関係する．ただし，既定の設定で core1 をリセット保持・クロック停止にしてからトレースを
開始しても詰まらなかったので，「core1 が止まっていること」だけでは起きない．
対策として，`trace_ocd.py` は設定の前にエンコーダをリセットし，開始の 1 秒後に
書き込み位置が進まなければ止まる（`cov_run.py` も同じ）．

### 14.5 範囲内の 1 命令だけの実行は報告されない

フィルタの範囲の外の関数から範囲内へ戻り，その 1 命令（`call`）ですぐまた範囲の外へ
出ると，その命令は報告されない．範囲に入ったときの同期パケットは，次に範囲に戻った
命令の番地から始まる．[確定] `prc_support.S` の C2ISR の後の `call exit_isr2`
（`jalr a3` で ISR を呼び，戻った直後の命令）が，gcov では `kernel_exit_isr2` が
941 回呼ばれているのに，トレースでは 0 回だった．同期パケットは `call` の次の
`csrci` の番地（`int_entry_3+0x56`）を報告していた．

`cov_report.py` は「範囲に戻った番地の直前が call で，範囲を出る直前に報告された命令でも
ない」ときにその call を数える（戻り番地へはその call からしか戻れないため）．推定した
回数は 7 回の実行すべてで `kernel_exit_isr2` の回数と一致した．
（フェーズ 6 でこの規則が二重に数える場合が見つかり，影の戻り番地スタックに変えた．15.3 節）

### 14.6 gcov の stamp と `-frandom-seed`

| 項目 | 内容 | 確度 |
|---|---|---|
| 既定の stamp | 同じソース・同じオプション・同じ出力パスでも，コンパイルのたびに `.gcno` の stamp（9 バイト目から）と `.o` が違う | [確定] |
| `-frandom-seed=<文字列>` | stamp が `0xffffffff` になり，`.gcno` と `.o` がバイト単位で一致する（`kernel/task.c` を 2 回ずつ） | [確定] |
| 別の build ディレクトリ・arxml のスタックサイズだけ違う | カーネル側の 18 翻訳単位とも，`.gcno` の違いは cwd の記録だけ（`gcov-dump` の出力で比較） | [確定] |
| `OsPostTaskHook` を false | `kernel/osctl.c` の `.gcno` だけが違う（`Os_Cfg.h` の `CFG_USE_POSTTASKHOOK`） | [確定] |
| `OsStackMonitoring` を false | フェーズ 5 の時点では pass3（`kernel/kernel_check.tf` の `PEEK`）が `non-value is referred` で止まり，ビルドできなかった．原因は `--gc-sections` で `kernel_ostk` が消えることで，フェーズ 4 で直した（b8d51b3．11.4 節） | [確定] |

### 14.7 計測の確かさ（sample1）

- トラップの入口の回数（トレース）= C2ISR の出口処理の回数 + プロテクションフックの
  回数（gcov）が，7 回の実行すべてで一致（例: 942 = 941 + 1，192 = 192 + 0）．
  トレースとカウンタは，止めてから両方を読むので同じ瞬間の値．
- 割込みの出口でのディスパッチの命令は，タスクを起動した実行で 833 回，起動しない
  実行で 0 回．CPU 例外の入口は `x` を送った回数と一致．
- トレースの有無で sample1 の出力は時刻に依存する値以外同じ．5 秒ごとの行の間隔
  （3 区間）は PC の時刻でトレースあり 15.011 秒，なし 15.026 秒．
- USB-Serial/JTAG へのダンプ（`gcov_dump()`）と OpenOCD で読んだ .gcda は，ShutdownOS の
  後の同じ状態で 18 ファイルともバイト単位で一致．

## 15. AKTSP 全体のカバレッジ（フェーズ 6，2026-12-06）

14 章の仕組みを AKTSP の SC1 の全テスト群（フェーズ 4 と同じ 13 群）に当てた．手順は
`arch/riscv_gcc/esp32p4/coverage/README.md` 8 章と aktsp 側の README．実機 2 台
（MAC 30:ED:A0:EA:98:86 と 30:ED:A0:EA:95:48．それぞれ OpenOCD を 1 つずつ）で分担した．

### 15.1 規模と合否 [確定]

- 281 回の実行（ブロック）．フェーズ 4 の 249 ブロックより多いのは，計装でロード領域に
  入らなくなったブロックを分けたため（syssrv 127 → 146，illegal_terminate_task 58 → 64，
  add_merge 10 → 14，add_hwcounter_3 3 → 6）．ActivateTask_modistarc_0003 はフェーズ 4 と同じく
  計装なしでも入らず，実行していない（測れなかったのはこの 1 件だけ）．
- 281 回とも `cov ok`（トレースの欠番 0，復元の誤り 0，FIFO のあふれ 0，gcov の読み出しの
  終了コード 0）．トレースは合計 3,023,840 バイト，1 回の読み出しの最大 24,560 バイト．
- テストの合否はフェーズ 4（計装なし）と全件一致: 11,246 PASS / 1 FAIL
  （ShutdownOS_E_002_0005．11.5 節）．`compare_results.py`（aktsp 側）で，テストごとの判定を
  比べて差 0 件．
- 実行の時間（実機）: syssrv 992 秒（1 台目），illegal_terminate_task 436 秒（2 台目）など．

### 15.2 YAML 1 個でも入らないテスト（`COV_SPLIT`）[確定]

add_hwcounter_3 の 3 件と add_merge の IncrementCounter_N_004 系 3 件は，テスト 1 件でも
ロード領域（`sram_low`，183,248 バイト）に入らなかった．計装する翻訳単位を半分ずつにした
2 つのビルドにした（README 8.2 節）．ロード領域の使用量:

| ビルド | ロード領域 |
|---|---:|
| add_hwcounter_3 `c1` / `c2` | 172,916 / 178,540 バイト |
| add_merge IncrementCounter `c1` | 178,058〜178,082 バイト |
| add_merge IncrementCounter `c2`（条件カバレッジなし） | 179,720〜179,748 バイト |

IncrementCounter の `c2` は `-fcondition-coverage` 付きではまだ入らなかったので外した
（`make.log` に `-fcondition-coverage` が 0 回）．この 3 件の後半の翻訳単位の条件は数えていない．

### 15.3 トレースの call の推定が二重に数えていた [確定（原因の説明は推定）]

14.5 節の推定（「範囲に戻った番地の直前が call で，範囲を出る直前に報告された命令でもない
なら，その call を 1 回数える」）は，AKTSP で gcov より多く数えた．

- 事実: 新設の検査（`cov_check.py`．README 8.3 節）で，281 回中 43 回が不一致だった．
  42 回は `call call_protectionhk_main`（CPU 例外の入口．トレース 673 回に対し gcov 606 回．
  例: syssrv/b068 で 2 対 1），1 回は `call exit_isr2`（illegal_terminate_c2isr/b001 で 70 対 42）．
  合計では `jalr a3`（ISR の呼出し）も 7,791 → 6,898 回に減った．
- 推定の原因: call で範囲を出た後，範囲の外の処理中に割込み・例外が入り，範囲内の
  トラップ処理を通って `mret` で範囲の外へ戻ると，「範囲を出る直前に報告された命令」が
  `mret` に置き換わる．その後で call の戻り番地に戻ったとき，元の call が報告済みだった
  ことを忘れて，もう 1 回数えていた．
- 直し方: 範囲を call で出るたびに戻り番地を積み（影の戻り番地スタック），範囲に戻った番地が
  積んだ戻り番地なら普通の戻り，そうでなく直前の call 自身の戻り番地が積んであれば
  「その call に戻って報告されずにまた出た」として 1 回数える．
- 直した後: 281 回とも I・P・H・B の検査が一致（P は合計 606 = 606）．sample1 の 2 回では
  `jalr a3` が 881 → 880，941 → 940（= 割込みの回数．トラップの入口の回数は CPU 例外 1 回を含む）
  に変わり，ほかの命令の回数は同じ．命令カバレッジ（実行したかどうか）は sample1 も AKTSP も
  変わらない（AKTSP 796/821 のまま）．
- 陽性対照: `cov_check.py --negative`（実行 i のトレースと実行 i+1 の gcov）で 195 回が不一致．
  トレースから 4KB を切り取ると欠番 1 と I・H の不一致が出る．

### 15.4 OpenOCD で `_start` に止まらなかった [確定（原因は未確認）]

1 台目の syssrv の実行中に 1 回，`reset halt` の後の `_start` のブレークポイントで 10 秒
止まらなかった．その後の `rbp all` が「動作中」で失敗し，残ったブレークポイントのため以後の
ブロックがすべて `Duplicate Breakpoint` で失敗した．`cov_session.py` の `arm()` を，毎回
`halt` + `rbp all` から始め，失敗したら 1 秒待って 3 回までやり直すようにして，syssrv を全部
流し直した．やり直し後の 281 回では，やり直し（`arm_retries`）もチップのリセットも 0 回．
止まらなかった原因は分からない（その 1 回の前にも，1 ブロックが約 10 秒かかったことが
1 回あった．同じ現象かどうかは未確認）．

### 15.5 起動の回数と core1 [確定]

- 起動（`call main`）= シリアルの `AKTSP: boot` 行 = `target_initialize` の回数
  （強制マージは最後に 1 回多い）が 281 回とも一致（合計 4,083 行）．`StartOS` の回数は
  起動後に呼んだ StartOS（エラー）も含むので使えない（syssrv/b064aa で 10 対 1）．
- `chip_config.c` の core1 停止処理で「core1 が動いていた」分岐は 3,963 回の起動のうち
  275 回．`chip_config.c` を計装したブロックの数（281 − `COV_SPLIT=2` の 6）と同じで，
  各ブロックの最初の起動（OpenOCD の `reset halt` の後．14.2 節）だけが該当する．

### 15.6 結果

| | AKTSP 全体 | AKTSP + sample1 | sample1 だけ（14.7 節） |
|---|---:|---:|---:|
| C 行 | 1,575/1,631 (96.6%) | 1,656/1,740 (95.2%) | 1,183/1,727 (68.5%) |
| C 分岐 | 720/777 (92.7%) | 733/791 (92.7%) | 415/789 (52.6%) |
| C 条件 | 703/784 (89.7%) | 722/798 (90.5%) | 413/780 (52.9%) |
| C 関数 | 102/106 | 115/127 | 96/127 |
| アセンブリ 命令 | 796/821 (97.0%) | 796/821 (97.0%) | 652/760 (85.8%) |

- AKTSP のビルドは `OMIT_HW_COUNTER = true` なので `target_hw_counter.c` が無く，
  `esp32p4_intc.c` もリンクされない（275 回とも `.gcda` が無い．残りの 6 回は
  `COV_SPLIT=2` でもともと計装していない）．この 2 つは AKTSP の分母に入っていない．
- 陽性対照（テスト群を外すと，その群だけが通る所が未実行になる）: マージの 4 群
  （syssrv，modistarc，cpu_exception_merge，add_merge）だけで足すと `return_main` が 0 回
  （全体では 3,802 回），スタックモニタリングの 3 群を外すと `stack_monitoring_error` が 0 回
  （全体では 397 回）．
- 同じブロック（syssrv/b000a）を 2 台で 1 回ずつ流して足すと，C の行・関数・アセンブリの
  回数がちょうど 2 倍（関数の合計 29,010 + 29,010 = 58,020．不一致 0）．

### 15.7 未実行の分類

A = 構成・作りの上で到達しない，B = 到達しうるがテストが無い，C = 計測の性質．
「0 回だった」ことは確定．A・B・C の判定の根拠は各行に書いた（[推定] は未確認）．

アセンブリ（未実行 25 命令）:

| 区分 | 命令数 | 場所 | 根拠 |
|---|---:|---|---|
| A | 4 | `prc_support.S` 330〜332（カーネルが使わない CLIC の線の割込み → `default_int_handler`） | cfg が割り当てた線しか許可しない [推定: ほかの線は来ない] |
| A | 1 | `prc_support.S` 657（`stack_monitoring_error` の `call` の後の `j 1b`） | `call_protectionhk_main` から戻らない |
| A | 1 | `prc_support.S` 903（`return_main` の `call main` の後） | `main` から戻らない |
| A | 1 | `start.S` 97（`call main` の後） | 同上 |
| A | 1 | `start.S` 93（`jalr software_init_hook`） | `software_init_hook` を定義していない（弱いシンボルが 0 で飛ばす） |
| B | 1 | `prc_support.S` 628（32 ビット命令の例外の次へ進める） | テストの例外は `RAISE_CPU_EXCEPTION` = `unimp`（16 ビットの `c.unimp`．前の `bne` が 281 回とも同じ側）．フェーズ 7 で通した（16 章） |
| B | 14 | `prc_support.S` 634〜636（`exc_fatal`．命令の取り出しの例外） | そのテストが無い．フェーズ 7 で通した（16 章） |
| B | 1 | `prc_support.S` 638（`exc_before_start`．StartOS 前の例外） | そのテストが無い．フェーズ 7 で通した（16 章） |
| C | 1 | `prc_support.S` 859 の `unimp`（`stack_change_and_call_func_1` の `ret` の後の詰め物） | 命令ではなく整列の詰め物が一覧に入っている |

C の行（未実行 56 行）:

| 区分 | 行数 | 場所 | 根拠 |
|---|---:|---|---|
| A | 4 | `prc_config.c` `default_int_handler` | 上のアセンブリの A と同じ |
| A | 7 | `esp32p4_usj.c` `esp32p4_usj_puts` | 立ち上げ用プログラム（`bringup/`）専用で，カーネルから呼ばない（grep） |
| A | 1 | `osctl_manage.c` 273（`ShutdownOS` の `internal_shutdownos` の後の `}`） | 戻らない |
| B | 7 | `alarm.c` 136〜152（自動起動のアラーム） | AKTSP の生成した構成に自動起動のアラームが無い（例: syssrv/b000a の `alminib_table` の autosta は 0）．sample1 を足すと 5 行通る |
| B | 10 | `scheduletable.c` 143〜166（自動起動のスケジュールテーブル） | 同上（sample1 にも無い） |
| B | 3 | `osctl_manage.c` 173〜175（StartOS の不正なアプリケーションモード） | そのテストが無い |
| B | 5 | `counter.c` 165，167，226，228，431（ハードウェアカウンタの再設定中に満了時刻を過ぎたときの強制割込みなど） | 時刻の競合で起きる経路．[推定] 起こすには，カウンタの値を台本どおりに返す atypical_hwcounter_test（フェーズ 4 で対象外）が要る |
| B | 14 | `target_config.c` 135〜136（`target_exit` の無限ループ），`TermHwSerial`，`RxHwSerialInt` | AKTSP は入力を送らず，強制マージでは `return_main` で戻る．sample1 を足すと 8 行通る |
| C | 2 | `esp32p4_usj.c` 74〜75（USB の送信の詰まり） | 計測中はホストが常に読んでいた．16.7 節では，到達しうるがテストが無いものとして分岐・条件を B に数えた |
| C | 1 | `osctl_manage.c` 135（`if` の閉じ括弧） | [推定] gcov の行の割り当て（前後の行と分岐は通っている） |
| C | 2 | `scheduletable.c` 200，378（複数行の検査式の 2 行目） | 1 行目の条件は両方の結果が出ているのに 2 行目が 0．[推定] gcov の行の割り当て |

C の分岐（57 個）と条件（81 個）の未実行は，16.7 節で 1 件ずつ分類した．以下はフェーズ 6 の時点の
見立て（16.7 節で確かめた）: `ASSERT` の失敗側（`prc_config.c` 127・129，`task.c` 180・351，`queue.h` 134，
`interrupt.c` 144 など），カーネルが先に検査した値の再検査（`x_disable_int` / `x_enable_int` の
不正な番号，`target_is_int_controllable` の偽），`diff_tick` / `add_tick`（`counter.h`）の
カウンタの折り返しの片側，上の B のハードウェアカウンタの経路．

## 16. CPU 例外の残りの経路と未実行の分類（フェーズ 7，2026-12-06）

フェーズ 6 の AKTSP で通らなかった `prc_support.S` の CPU 例外の 3 か所（628，634〜636，638）を
通す試験を足し，C の未実行の分岐（57）と条件（81）を 1 件ずつ分けた．

### 16.1 置き場所

| 対象 | 置き場所 | 理由 |
|---|---|---|
| 628（32 ビット命令の例外の次へ進める） | AKTSP のターゲット依存部の選択肢 `CPU_EXC_INSN32=1`（`aktsp_target_lib.c`，`gen_build.sh`）＋ atk2 の `exc_test` の `ill32` | 共通の YAML を変えずに cpu_exception の 2 群（merge 9 件，notmerge 53 件）を 32 ビット命令で流せる．命令ごとの mcause / mtval と再開した番地は exc_test で 1 つずつ見る |
| 634〜636（`exc_fatal`） | atk2 の `exc_test` の `fetch` | フックが `PRO_IGNORE` でも OS が終わる．AKTSP の cpu_exception の YAML は「フックの後に続く」前提で，ターゲット依存の YAML を置く場所が無い |
| 638（`exc_before_start`） | atk2 の `exc_test` の `before_main` / `before_return` | 戻らず何も出ないので，AKTSP のログの判定では扱えない．デバッガで止めて CPU の状態で判定する |

詳細は `target/m5stamp_esp32p4_gcc/exc_test/README.md`．

### 16.2 StartOS の前の例外がカーネルの入口を通らなかった（移植の不具合）[確定]

- 現象（実機 1 台目，直す前の版）: `main` の中で c.unimp を実行すると，pc は ROM の中
  （0x4fc05362 等．止めるたびに変わる），`mtvec` = 0x4fc00b03（ブートローダが残した ROM の入口），
  CSR の `mcause` = 0x30000002，`mepc` = c.unimp の番地，カーネルの `prc_exc_mcause` = 0．
  リセットはされない（21 秒見た．RWDT は `hardware_init_hook` で止めてある）．
  エミュレータでも pc は ROM の中（0x4fc00f32）．
- 原因: `mtvec` / `mtvt` を設定するのが `prc_initialize`（StartOS の中の `target_initialize` から）
  だけだった．`doc/porting.txt` は StartOS の前の CPU 例外を依存部で扱うこと（既定は無限ループ）を
  求めている．
- `ENABLE_RETURN_MAIN` で 2 回目の StartOS の前（`before_return`）は，直す前から
  `exc_before_start` に来ていた（1 回目で `mtvec` が設定済み）．
- 修正（a3265ac）: `start.S` が `.bss` のゼロ埋めの後に `mtvec` / `mtvt` を `kernel_trap_entry` に
  する（弱参照．カーネルの無いプログラムでは飛ばす）．直した後は pc = `exc_before_start`，
  `mtvec` = 0x4ff00083，`prc_exc_mcause` = 0x30000002，`prc_exc_mepc` = c.unimp の番地．
- 1 回目の修正は効かなかった: `trap_entry` は `prc_rename.h` で `kernel_trap_entry` に
  付け替わるのに，`start.S` がそれを include していなかったので弱参照が 0 に解決し，
  設定を飛ばしていた（試験は ROM の入口のまま FAIL）．`prc_rename.h` を include して直した．
  この試験が「直したつもり」を検出した実例．

### 16.3 期待する動作と結果 [確定]

（exc_test の 5 つの場合．期待する動作は exc_test/README.md の表）
- 実機（1 台目，cov_run.py でカバレッジつき）: 5 つとも PASS．トレースの回数:
  `ill32` で 628 が 3 回（csr0，cycle，ecall），`fetch` で 634〜636 が 1 回，
  `fetch_shutdown`（対照）で 634〜636 が 0 回，`before_main` / `before_return` で 638 が 1 回．
- エミュレータ: 5 つとも PASS．違いは 1 つ: `csrrw x0, 0x000, x0`（0x00001073．存在しない CSR）が
  実機では不正命令の例外（mcause 2，mtval 0x1073）だが，エミュレータでは例外にならない．
  `cycle` への書き込み（0xc0001073）は両方とも例外．実機を正とし，AKTSP の
  `CPU_EXC_INSN32` は 0xc0001073 を使う．
- AKTSP の `CPU_EXC_INSN32=1`: cpu_exception_merge 9/9，notmerge 4 ブロック 53 件とも実機・
  エミュレータで PASS．逆アセンブルで 0xc0001073 を確認．

### 16.4 戻らない経路の判定

- 戻らない場合（`before_*`）は，出力が止まった後に OpenOCD で止めて，pc が
  `exc_before_start`，カーネルが保存した `mcause` の例外コード・`mepc` が起こした命令，
  `kerflg` = FALSE，`mtvec` = `kernel_trap_entry | 3` を見る（`cov_run.py --peek`，`run.json` の
  `halt_regs` / `halt_mem`）．加えて，最初の `main` の出力の後に ROM の `rst:` 行が無いこと．
- 終わる場合（`fetch`）は `ShutdownHook` の ercd（23 = E_OS_PROTECTION_FATAL）と
  `Kernel Exit...` の後，pc が `kernel_target_exit` の中．
- トレースは自分への `j`（`exc_before_start`）を 1 回と数える（ループの回数ではない）．

### 16.5 陽性対照 [確定]

- 判定: 実機のログ・状態を 1 か所ずつ変えた 5 通りがすべて FAIL，元は PASS（exc_test/README.md）．
- 直す前の版の `before_main` は実機・エミュレータとも FAIL（16.2）．
- AKTSP の `CPU_EXC_INSN32`: atk2 の写しで 628（32 ビット命令のときに再開番地をさらに 2 進める `addi`）を消すと
  cpu_exception_merge が `## Unexpected check point 2.` で 0/9，同じ写しでも 16 ビット
  （既定）なら 9/9 PASS．32 ビット命令の経路を実際に通していることの確認．

### 16.6 カバレッジ

| | フェーズ 6（AKTSP 281） | フェーズ 7 AKTSP 281 | + `CPU_EXC_INSN32` 5 | + exc_test 5（全部） |
|---|---:|---:|---:|---:|
| C 行 | 1,575/1,631 | 1,575/1,631 | 1,575/1,631 | 1,610/1,740（AKTSP の分母では 1,575/1,631） |
| C 分岐 | 720/777 | 720/777 | 720/777 | 725/791（同 720/777） |
| C 条件 | 703/784 | 703/784 | 703/784 | 708/798（同 703/784） |
| C 関数 | 102/106 | 102/106 | 102/106 | 108/127（同 102/106） |
| アセンブリ 命令 | 796/821（未実行 25） | 802/827（未実行 25） | 803/827（未実行 24） | 818/827（未実行 9） |
| `prc_support.S` 628 | 0 | 0 | 9 | 12 |
| 634〜636 | 0 | 0 | 0 | 1（各命令） |
| 638 | 0 | 0 | 0 | 2 |

- フェーズ 7 の AKTSP は 281 ブロックすべて `cov ok`．合否はフェーズ 6 と全件同じ（11,246 PASS /
  1 FAIL（ShutdownOS_E_002_0005），差 0 件．`compare_results.py`．陽性対照: フェーズ 6 側の
  1 ブロックのログに `##` の行を入れると差 1 件で失敗する）．`cov_check.py` は 281 回とも
  不一致 0，陽性対照（実行 i のトレースと i+1 の gcov）は 195 回で不一致（フェーズ 6 と同じ）．
- `start.S` が 6 命令増えた（`mtvec` / `mtvt` の設定）．6 命令とも 281 回すべてで実行
  （22/24 → 28/30）．C の数値はフェーズ 6 と同じ．
- 未実行の 9 命令はフェーズ 6 の A・C のまま: `prc_support.S` 330〜332（4．使わない線の割込み），
  657，903，`start.S` 113（`software_init_hook`），117（`main` から戻った後），859（詰め物）．
- `CPU_EXC_INSN32` の cpu_exception の 2 群では，例外の入口（615〜627）の回数が 16 ビットの版と
  同じ 9 回で，628 だけが 0 → 9 になる．
- add_merge の IncrementCounter_N_004 系 3 件の `c2` は，フェーズ 6 と同じく条件カバレッジ付きでは
  ロード領域に入らず（`.data` が 0x4ff2cc60 で `sram_low` の外），条件カバレッジなしで作り直した
  （coverage/README 8.2 節の手順．`make.log` に `-fcondition-coverage` が 0 回）．
- 既知の現象の再発: 1 台目の syssrv b030b と b035a で `cov_session.arm` が 1 回やり直していた
  （`run.json` の `arm_retries` = 1．`armed` までが 11.3 秒，AKTSP のほかの 279 回は 0.4 秒以下）．
  10 秒の待ちを 1 回使い切ってやり直したことになる．[推定] 15.4 節の「`_start` で止まらない」と
  同じもの（`arm` はやり直しの原因の文を残さないので，確かめられない）．どちらも 2 回目で止まり，
  判定は PASS，`cov_check.py` も一致．エンコーダが止まる現象（14.4 節）と `cov NG` は 0 件．
  core1 は全ブロックで起動時に止め直している（ログの `core1: was running at boot, stopped`）．

### 16.7 未実行の分岐・条件の分類

`cov_report.py` が未実行の分岐・条件を 1 件ずつ `summary.json` の `uncovered_branches` /
`uncovered_conditions` に出すようにした（それまでの `uncovered.txt` は実行した行のものだけで，
未実行の行の 12 + 12 件が漏れていた）．フェーズ 6 の 281 回で作り直すと 57 / 81 件で，
summary の（全体 - 通った数）と一致し，ほかの数値は変わらない．分類は
`classify.py`（`/home/honda/TOPPERS/atk2_p4_coverage_aktsp/report_phase7/` に置いた）が
(ファイル, 行) ごとの規則で全件に当て，規則の無い件があれば失敗する（規則を 1 つ消すと
その 2 件が `UNCLASSIFIED` で失敗することを確かめた）．1 件ずつの一覧は同じ場所の
`classification_p6.tsv`（フェーズ 6）/ `classification_p7_aktsp.tsv`（フェーズ 7 の AKTSP 281）/ `classification_p7_all.tsv`（全部）．

A = 構成・作りの上で到達しない，B = 到達しうるがテストが無い，C = 計測の性質．
「0 回だった」ことは確定．[推定] は根拠を逆アセンブルや実行で確かめていないもの．

| 区分 | 分岐 | 条件 | 内容 | 場所 |
|---|---:|---:|---|---|
| A | 9 | 9 | ASSERT の失敗側 | prc_config.c 127, prc_config.c 129, prc_config.h 201, prc_config.h 216, prc_config.h 223, queue.h 134, interrupt.c 144, task.c 180, task.c 351 |
| A | 7 | 7 | カーネル・cfg が先に検査した値の再検査（不正な INTNO，線が 0，制御できない INTNO） | prc_config.h 235, prc_config.h 239, prc_config.h 251, prc_config.h 255, interrupt_manage.c 412, interrupt_manage.c 450, target_config.c 170 |
| A | 4 | 4 | `esp32p4_usj_puts`（bringup/ 専用） | esp32p4_usj.c 114, esp32p4_usj.c 115 |
| A | 1 | 1 | GetFaultyContext のどの文脈でもない側 [推定] | osctl_manage.c 301 |
| B | 11 | 11 | nontesry_test（P4 で未実施）にあるもの: 自動起動のアラーム・スケジュールテーブル，StartOS の不正なモード，StartOS 前のエラー | alarm.c 135, alarm.c 136, interrupt_manage.c 222, interrupt_manage.c 263, osctl_manage.c 168, scheduletable.c 142, scheduletable.c 143, scheduletable.c 153 |
| B | 1 | 1 | OsIsrInterruptSource = DISABLE の C2ISR | prc_config.c 133 |
| B | 4 | 1 | カウンタの折り返し（呼び出し元ごとの add_tick / diff_tick） | alarm.c 235, counter.c 303, scheduletable.c 548, scheduletable.c 606 |
| B | 2 | 8 | 満了キューの挿入位置の条件の組合せ [推定] | counter.c 123, counter.c 133, counter.c 122, counter.c 131 |
| B | 4 | 6 | HW カウンタの時刻の競合・先頭でない削除・満了の無い割込み [推定] | counter.c 163, counter.c 196, counter.c 224, counter.c 430 |
| B | 1 | 1 | スケジュールテーブルの最初の満了点のオフセット 0 [推定] | scheduletable.c 663 |
| B | 5 | 5 | USB-Serial/JTAG（ホストが読まない・居ない）とシリアル受信 | esp32p4_usj.c 73, esp32p4_usj.c 98, target_config.c 203 |
| C | 2 | 17 | 形の違い（別の構成のビルドでは両方通っている） | counter.h 214, alarm.c 233, counter.h 236, counter.h 261, counter_manage.c 165, counter_manage.c 220, scheduletable.c 599 |
| C | 6 | 9 | 判定の無い行に，展開した先や同じ判定の分岐が付いている | prc_config.c 132, chip_config.h 113, counter.h 247 [推定], counter.h 268 [推定], queue.h 89, queue.h 123, counter.c 188, counter.c 189, counter.c 300, counter.c 375 |
| C | 0 | 1 | CHECK_ID の行に前後の検査の条件がまとめられた [推定] | alarm.c 221 |
| 計 | 57 | 81 | | |

[推定] は分岐 12 件，条件 18 件（1 件ずつの一覧の estimate 列）．
exc_test と `CPU_EXC_INSN32` を足しても，AKTSP の分母（フェーズ 6 と同じファイル）の未実行の
分岐・条件は 57 / 81 のまま 1 件も変わらない（1〜3 はアセンブリの経路で，C の分岐・条件は
AKTSP で通っていた所しか通らない．1 件ずつの集合の差を取って 0）．exc_test を足すと
分母に `target_hw_counter.c`，`esp32p4_intc.c`，`prc_sil.h` の 9 + 9 件が加わる（A 5 + 5，
B 3 + 3，C 1 + 1．分類は `classification_p7_all.tsv`）．

C の「形の違い」: `cov_report.py` は同じ (ファイル, 行) の分岐を，分岐の個数（形）が同じ
翻訳単位どうしでしか足さない．インライン関数（`add_tick` / `diff_tick` / `get_curval`）や
構成で畳まれる判定（`is_hwcnt`）は，ビルドによって形が違い，ある形では両方通っていても
別の形の分が未実行に残る．呼び出し元ごとの未実行（例: `get_reltick` の `add_tick` の折り返し）は
呼び出し元の行の B として数えた．

B のテストの案（追加はしていない）:
- AKTSP の `additional_test/sc1/nontesry_test` を P4 で流す（自動起動のアラーム・スケジュール
  テーブル，StartOS の不正なモード，StartOS 前の Suspend/ResumeAllInterrupts のエラー）．
  判定は nios2 用の gdb スクリプトなので，exc_test と同じくデバッガで止めて変数を読む形に置き換える．
- OsIsrInterruptSource = DISABLE の C2ISR を持つ構成で，EnableInterruptSource までは起動しないこと．
- カウンタの折り返しをまたぐ GetAlarm / SetRelAlarm / スケジュールテーブルの満了点（最大値の近くから
  始める IncrementCounter の繰り返し）．
- 時刻の競合で起きる HW カウンタの経路（counter.c 163，224，430）: atypical_hwcounter_test の
  台本どおりに値を返すカウンタを P4 用に作る．
- USB-Serial/JTAG: ホストが読まない間の送信（詰まりと捨て続け）と，ホスト無しの起動．
  シリアル入力（RxHwSerialInt）．

## 更新履歴

- 2026-12-05: フェーズ 0（1〜5 章）．
- 2026-12-05: フェーズ 1（4 章の WDT を確定，5 章のコンソール，7 章のエミュレータ）．
- 2026-12-05: フェーズ 2（1〜3 章を実機で確定，7 章に CLIC とタイマの再現度）．
- 2026-12-05: フェーズ 3（5 章の CPU クロックと core1 を確定，8〜10 章を追加）．
- 2026-12-05: 6 章（トレースエンコーダ）を実機で確認．
- 2026-12-06: フェーズ 4（11 章．AKTSP で見つけた不具合と，MEXSTATUS・mret と mil の挙動）．
- 2026-12-06: OpenOCD と gcov の章を追加（gcov の実験ブランチでは 8・9 章だった）．
- 2026-12-06: フェーズ 5（gcov とトレースの実験ブランチを統合し，ATK2 のカバレッジを実機で取った）．
- 2026-12-06: フェーズ 4 とフェーズ 5 の統合で，フェーズ 5 の 11〜13 章を 12〜14 章に振り直した．
- 2026-12-06: フェーズ 6（15 章．AKTSP 全体のカバレッジ，トレースの call の推定の二重計数の修正）．
- 2026-12-06: フェーズ 7（16 章．CPU 例外の残りの経路の試験 exc_test，StartOS 前の例外の不具合の修正，未実行の分岐・条件の分類）．
