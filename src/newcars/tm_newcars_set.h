#pragma once
/* The sets of files (newcars.pack) this program can use. The number stands in newcars.stamp (tools/newcars_setup.py).
 * EC33A3C8 is of Calypso 1.1.4, for which this code was written. 396D5A60 (1.1.3) is taken as well: the same files by name, with older models and paints, fewer
 * large pictures and without the announcer's four lines (he then says nothing about the new cars). */
#define TM_NEWCARS_SET_OK(set) ((set) == 0x396D5A60u || (set) == 0xEC33A3C8u)
