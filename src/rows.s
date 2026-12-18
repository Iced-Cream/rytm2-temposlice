| SPDX-License-Identifier: GPL-2.0-or-later
| TempoSlice: the sound setup menu rows' labels. A label is a functor
| invoker that returns a std::string (into %a0), as stock's MACHINE label
| 0x400ee184 does and smpl-machines' SMPL MACH row does.
        .text

        .macro  LABEL name, text
        .globl  \name
        .align  2
\name:
        link.w  %a6,#-4
        move.l  %d2,-(%sp)
        pea     -1(%a6)                 | the allocator
        pea     \text
        move.l  %a0,%d2
        move.l  %a0,-(%sp)
        jsr     STRING_INIT
        lea     12(%sp),%sp
        move.l  %d2,%d0
        move.l  -8(%a6),%d2
        unlk    %a6
        rts
        .endm

        LABEL   gs_row_menu_label_s, gs_row_menu_text
