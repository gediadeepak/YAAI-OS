ENTRY(_start)
PHDRS { code PT_LOAD FLAGS(5); }
SECTIONS {
  . = 0x0000400000000000;
  .text : { *(.text*) *(.rodata*) } :code
  /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}
