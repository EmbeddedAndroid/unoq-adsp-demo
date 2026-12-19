PHDRS { text PT_LOAD; }
SECTIONS
{
	. = BASE;
	.start : { *(.start) } :text
	/DISCARD/ : { *(.comment) *(.note*) *(.hexagon.attributes) }
}
