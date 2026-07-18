#ifndef PCI_H
#define PCI_H

#include <stdint.h>

typedef struct {
    uint8_t bus;
    uint8_t device;
    uint8_t function;
    uint16_t vendor_id;
    uint16_t device_id;
    uint8_t class_code;
    uint8_t subclass;
    uint8_t prog_if;
} pci_device_t;

uint32_t pci_config_read32(uint8_t bus, uint8_t device, uint8_t function, uint8_t offset);
uint16_t pci_config_read16(uint8_t bus, uint8_t device, uint8_t function, uint8_t offset);

// Scans every bus/device/function slot (256*32*8), calling back once for
// each slot whose vendor ID isn't the "no device present" sentinel 0xFFFF.
// Flat brute-force scan rather than following each device's header-type bit
// to skip absent functions/buses - simpler and, at 65536 config reads worst
// case, still trivially fast against real hardware/QEMU's config space.
typedef void (*pci_found_callback_t)(const pci_device_t *dev);
void pci_scan(pci_found_callback_t callback);

#endif
