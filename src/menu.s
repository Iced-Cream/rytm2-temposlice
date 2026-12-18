| SPDX-License-Identifier: GPL-2.0-or-later
| TempoSlice: the TEMPO SLC submenu's labels (menu.c). A
| label is a functor invoker that returns a std::string into %a0, as
| stock's are (and drive-loader's page.s): the functor's address is the
| first stack argument; std::string(%a0, text, allocator) is 0x401bcff0.
        .text

        .macro  LABEL name, text
        .globl  \name
        .align  2
\name:
        link.w  %a6,#-4
        move.l  %d2,-(%sp)
        move.l  %a0,%d2
        pea     -1(%a6)                 | the allocator
        pea     \text
        move.l  %d2,-(%sp)
        jsr     STRING_INIT
        lea     12(%sp),%sp
        move.l  %d2,%d0
        movea.l %d2,%a0
        move.l  -8(%a6),%d2
        unlk    %a6
        rts
        .endm

        LABEL   gs_sub_editor_label, gs_t_editor
        LABEL   gs_sub_auto_label, gs_t_auto

