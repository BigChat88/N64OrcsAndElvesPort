# RGB565 -> RGBA5551 on the RSP, so that the CPU can go on with the game while
# the picture is copied to the display buffer.
#include <rsp_queue.inc>

    .set noreorder
    .set at

#define LINE 640                /* bytes: 320 pixels */

    .data

RSPQ_BeginOverlayHeader
    RSPQ_DefineCommand BlitCmd_Rows, 12     # 0x0: out | in | rows
RSPQ_EndOverlayHeader

RSPQ_EmptySavedState

    .align 4
MASKS:  .half 0xFFC0, 0x001F, 2, 1, 0, 0, 0, 0

    .bss
    .align 4
PIXELS: .ds.b LINE

    .text

#define kRG   $v31.e0
#define kB    $v31.e1
#define kTwo  $v31.e2
#define kA    $v31.e3

    # a0: display buffer (command id in the top byte), a1: engine frame, a2: rows
    .func BlitCmd_Rows
BlitCmd_Rows:
    li t0, %lo(MASKS)
    lqv $v31, 0,t0
    move s1, a1
    move s2, a0
row:
    move s0, s1
    li s4, %lo(PIXELS)
    jal DMAIn
    li t0, DMA_SIZE(LINE, 1)

    li s3, %lo(PIXELS)
    li s5, %lo(PIXELS) + LINE
pixels:
    lqv $v01, 0x00,s3
    lqv $v02, 0x10,s3
    lqv $v03, 0x20,s3
    lqv $v04, 0x30,s3
    vand $v05, $v01, kB
    vand $v06, $v02, kB
    vand $v07, $v03, kB
    vand $v08, $v04, kB
    vand $v01, $v01, kRG
    vand $v02, $v02, kRG
    vand $v03, $v03, kRG
    vand $v04, $v04, kRG
    vmudn $v05, $v05, kTwo      # blue moves up one bit, green loses its lowest
    vmudn $v06, $v06, kTwo
    vmudn $v07, $v07, kTwo
    vmudn $v08, $v08, kTwo
    vor $v01, $v01, $v05
    vor $v02, $v02, $v06
    vor $v03, $v03, $v07
    vor $v04, $v04, $v08
    vor $v01, $v01, kA
    vor $v02, $v02, kA
    vor $v03, $v03, kA
    vor $v04, $v04, kA
    sqv $v01, 0x00,s3
    sqv $v02, 0x10,s3
    sqv $v03, 0x20,s3
    sqv $v04, 0x30,s3
    addiu s3, 0x40
    blt s3, s5, pixels
    nop

    move s0, s2
    li s4, %lo(PIXELS)
    jal DMAOut
    li t0, DMA_SIZE(LINE, 1)

    addiu a2, -1
    addiu s1, LINE
    bgtz a2, row
    addiu s2, LINE
    j RSPQ_Loop
    nop
    .endfunc
