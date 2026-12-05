/*
 *  トレース実験プログラム用の追加リンカスクリプト（esp32p4_l2mem.ld の後に読む）
 *
 *  トレースのバッファ（trace_main.c の TRACE_BUF_ADDR から
 *  TRACE_BUF_MAX + TRACE_GUARD バイト）が .bss・スタックと重ならないこと，
 *  L2 キャッシュの領域（0x4FFA0000〜）に入らないことを検査する．
 */
ASSERT(_kernel_stack_top <= 0x4FF80000, "stack overlaps the trace buffer at 0x4FF80000")
ASSERT(0x4FF80000 + 0x10000 + 0x100 + 0x10 <= 0x4FFA0000, "trace buffer overlaps the L2 cache")
