#ifndef FADAL_PCI_H
#define FADAL_PCI_H
#include <fadal/types.h>
u32  pci_read32(u8 bus, u8 dev, u8 fn, u8 off);
void pci_write32(u8 bus, u8 dev, u8 fn, u8 off, u32 v);
/* finds first device matching vendor and one of the device ids; returns 1 and fills bdf */
int  pci_find(u16 vendor, const u16 *ids, int nids, u8 *bus, u8 *dev, u8 *fn);
void pci_enable(u8 bus, u8 dev, u8 fn);       /* memory + I/O + bus master */
#endif
