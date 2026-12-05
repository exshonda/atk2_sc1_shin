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
| しきい値レジスタ | **メモリマップド** `CLIC_INT_THRESH_REG` = `0x20800008`，[31:24] がしきい値（8bit） | [資料] | VND `soc/clic_reg.h:61-67` |
| しきい値の CSR | v1.x には `mintthresh` CSR（0x347）が**無い**．CSR で書くと不正命令例外 | [資料] | IDF `riscv/include/esp_private/interrupt_clic.h:50-58`，FMP3 `chip_design.md:40-42` |
| レベルのビット数 | `NLBITS` = 3（8 レベル）．レベルは `clicintctl` の上位 3bit | [資料] | VND `soc/clic_reg.h:13` |
| 下位 5bit | `clicintctl` の下位 5bit は HW が 1 に固定する．しきい値も下位 5bit を 1 で埋めないと，**同じレベルの割込みがマスクされずに通る**（マスクは「しきい値以下」で判定） | [資料] | FMP3 開発記録（clic-fixes RESULT §2-1，ipmmask-deep RESULT §3-2） |
| しきい値の反映 | 書いた直後には効かない．1 回読み戻す必要がある | [資料] | FMP3 `idf_riscv_intr_impl.md:94` |
| 外部割込みの番号 | CLIC の線番号 16 から（`CLIC_EXT_INTR_NUM_OFFSET` = 16）．0〜15 は内部（msip = 3，mtimer = 7） | [資料] | VND `soc/clic_reg.h:14`，FMP3 `esp32p4.h:88-98` |
| `mtvec` / `mtvt` | `mtvec` の MODE = 3 で CLIC モード．`mtvt` は CSR 0x307．FMP3 は SHV = 0（ハードウェアベクタを使わず，ソフトウェアで振り分け） | [資料] | IDF `interrupt_clic.h:32,46`，FMP3 `chip_kernel_impl.c:156-157` |
| `mintstatus` | v1.x では CSR **0x346**（標準仕様の 0xFB1 ではない）．mil は [31:24] | [資料] | IDF `interrupt_clic.h:55-58,88` |
| ネスト | 割込み受付で mil がそのレベルになり，それ以下はハードウェアでマスクされる．FMP3 は出口で `mcause.mpil` を 0 にして mil = 0 を保ち，ネストの保護はしきい値で行う | [資料] | FMP3 `chip_support.S:166-193` |

**v3.x との違い**: IDF は `CONFIG_ESP32P4_SELECTS_REV_LESS_V3` が無いとき（v3.x）は
標準の CLIC として扱う（`mintthresh` CSR 0x347，`mintstatus` 0xFB1）．
IDF `interrupt_clic.h:60-66`．

**フェーズ 2 で実機確認すること**: しきい値の位置と書式，下位 5bit の埋め，読み戻しの要否，
ネストの挙動．

## 2. 割込みマトリクス

| 項目 | 内容 | 確度 | 根拠 |
|---|---|---|---|
| マッピングレジスタ | core0: `0x500D6000`，core1: `0x500D6800`．割込み源ごとに 4 バイト（`+4 × 割込み源番号`），[5:0] に CPU 割込み番号 | [資料] | VND `soc/reg_base.h:102,198-199`，`soc/interrupt_core0_reg.h:17-24` |
| [5:0] に書く値 | **CLIC の通し番号（16〜47）か，外部割込みの番号（0〜31）かが資料で食い違う．** FMP3 は通し番号と記録 | [要確認] | FMP3 `idf_riscv_intr_impl.md:111-122` |
| 切り離す値 | IDF は CPU 割込み番号 6 へ向けて切る（`INT_MUX_DISABLED_INTNO`）．FMP3 は「線 22（外部の 6 番）」と記録．上の食い違いと同根 | [要確認] | IDF `esp_hw_support/intr_alloc.c:885-886,945`，FMP3 `clic-intr-shim README:337-347` |
| 使えない線 | 線 16（外部 0）は USB-Serial/JTAG が使う（FMP3 の場合） | [資料] | FMP3 `chip_design.md:71-72` |
| 割込み源の番号 | `soc/interrupts.h` の列挙型．**行を数えると 1 ずれる**（明示的な代入が混ざる）ので，値はコンパイルで確かめること．主な値: LP_WDT = 1，USB_SERIAL_JTAG = 22，UART0 = 31，TG0_WDT_LEVEL = 48，SYSTIMER_TARGET0/1/2 = 53/54/55，ETS_MAX = 136 | [資料] | VND `soc/interrupts.h`（ホストの gcc で値を出力して確認，2026-12-05） |
| v1.x での番号 | 列挙型は v1.x と v3.x で共通．v1.x では末尾の番号が実在しないだけ（ETS_MAX のコメント） | [資料] | VND `soc/interrupts.h:162` |

マッピングは cfg から静的に生成する方針（指示書 3.3）．実行時に割り当てる仕組みは作らない．

## 3. SYSTIMER

| 項目 | 内容 | 確度 | 根拠 |
|---|---|---|---|
| ベース | `0x500E2000` | [資料] | VND `soc/reg_base.h:116` |
| クロック | XTAL（40MHz）を固定の 2.5 分周 → **16MHz** | [資料] | IDF `esp_hw_support/port/esp32p4/systimer.c:10` |
| アラーム割込み源 | `ETS_SYSTIMER_TARGET0/1/2_INTR_SOURCE` = 53 / 54 / 55 | [資料] | 2 章の表 |
| 64bit カウンタの読み方 | `UNIT_OP` で値の取り込み（snapshot）を指示 → valid フラグを待つ → 下位・上位を読む | [資料] | IDF `hal/esp32p4/include/hal/systimer_ll.h:100-125` |

FMP3 は SYSTIMER ではなく CLINT の `mtime`/`mtimecmp`（線 7）を使っていた．`mtime` は
CPU クロックで進むので，CPU クロックが変わると時間がずれる（FMP3 `esp32p4.h:27-31`）．
ATK2 は指示書どおり SYSTIMER を使う．

## 4. ウォッチドッグ

| WDT | 誰がどうするか | 確度 | 根拠 |
|---|---|---|---|
| RWDT（LP_WDT，RTC WDT） | ROM が起動時の保護として有効にする．ブートローダはこの保護を外したうえで，`CONFIG_BOOTLOADER_WDT_ENABLE=y`（既定）なら**改めて 9000ms で有効にしたままアプリに渡す**．アプリが止める必要がある | [資料]＋実測 | IDF `bootloader_support/src/bootloader_init.c:70-93`，`bootloader/Kconfig.projbuild:306-309` |
| MWDT0（TIMG0） | ROM の保護をブートローダが外す．アプリは触らなくてよい | [資料] | IDF `bootloader_init.c:95-99` |
| MWDT1（TIMG1） | ブートローダは触らない．ROM が有効にするという記録は無い | [要確認] | — |
| スーパー WDT（SWD） | ブートローダが自動給餌（auto-feed）を有効にして渡す．アプリは触らなくてよい | [資料] | IDF `bootloader_support/src/esp32p4/bootloader_esp32p4.c:89-94,134` |

**実測（2026-12-05）**: 空の `main` で無限ループさせると，約 10 秒周期でリセットが
繰り返された（アプリに渡ってからリセットまで約 9.3 秒）．リセット要因の表示は
`rst:0x7 (HP_SYS_HP_WDT_RESET)` とブートローダの `CPU has been reset by WDT`．
周期は RWDT の 9000ms と合うが，**表示だけではどの WDT かを断定できない**．
フェーズ 1 で RWDT を止める処理を入れ，止めたときにリセットが消え，外すと戻ることで
原因を確定させる．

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
- ブートローダが渡す CPU クロック: FMP3 の記録では 90MHz（CPLL 360MHz ÷ 4）のままで，
  アプリが 360MHz に上げている．[資料] FMP3 stage5 README:45-101．フェーズ 1 で確かめる．
- **core1 はブートローダから渡った時点で既に動いている**（`Multicore bootloader`）．
  LP_AON の boot 番地は再起動をまたいで残るので，core1 が前回の番地へ飛ぶことがある．
  シングルコアの ATK2 でも core1 を止めておく必要がある．[資料] FMP3 stage6:154-221
- **コンソール**: M5Stamp P4 の USB は USB-Serial/JTAG で，UART0 のピンは PC に
  つながっていない．ブートローダのログは USB-Serial/JTAG に出す設定にした
  （`CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG=y`）．アプリの出力先はフェーズ 1 で決める．

## 6. トレースエンコーダ・7. esp-emulator

フェーズ 0 の調査範囲外．記録だけ残す．

- esp-emulator: 2026-08-14 の評価（v0.39.0）では，P4 は 2nd stage ブートローダの
  直後にバスフォルトが続出して使えなかった（`exshonda/fmp3_esp_idf_dev`
  `.steering/20260814-esp-emulator-eval/README.md`）．`--skip-bootloader` は未検証．
  2026-12-04 に v1.4.0 が出ているので，フェーズ 1 で入れ直して試す．

## 更新履歴

- 2026-12-05: フェーズ 0（1〜5 章）．
