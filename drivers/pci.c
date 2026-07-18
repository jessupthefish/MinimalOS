#include "pci.h"
#include "io.h"

#define PCI_CONFIG_ADDRESS 0xCF8
#define PCI_CONFIG_DATA    0xCFC

static uint32_t pci_address(uint8_t bus, uint8_t device, uint8_t function, uint8_t offset) {
    return (1u << 31) | ((uint32_t)bus << 16) | ((uint32_t)device << 11) |
           ((uint32_t)function << 8) | (offset & 0xFC);
}

uint32_t pci_config_read32(uint8_t bus, uint8_t device, uint8_t function, uint8_t offset) {
    outl(PCI_CONFIG_ADDRESS, pci_address(bus, device, function, offset));
    return inl(PCI_CONFIG_DATA);
}

uint16_t pci_config_read16(uint8_t bus, uint8_t device, uint8_t function, uint8_t offset) {
    uint32_t val = pci_config_read32(bus, device, function, offset);
    return (uint16_t)((val >> ((offset & 2) * 8)) & 0xFFFF);
}

void pci_scan(pci_found_callback_t callback) {
    for (uint32_t bus = 0; bus < 256; bus++) {
        for (uint32_t device = 0; device < 32; device++) {
            for (uint32_t function = 0; function < 8; function++) {
                uint16_t vendor_id = pci_config_read16((uint8_t)bus, (uint8_t)device, (uint8_t)function, 0x00);
                if (vendor_id == 0xFFFF) continue;

                pci_device_t dev;
                dev.bus = (uint8_t)bus;
                dev.device = (uint8_t)device;
                dev.function = (uint8_t)function;
                dev.vendor_id = vendor_id;
                dev.device_id = pci_config_read16((uint8_t)bus, (uint8_t)device, (uint8_t)function, 0x02);

                uint32_t class_reg = pci_config_read32((uint8_t)bus, (uint8_t)device, (uint8_t)function, 0x08);
                dev.class_code = (uint8_t)((class_reg >> 24) & 0xFF);
                dev.subclass = (uint8_t)((class_reg >> 16) & 0xFF);
                dev.prog_if = (uint8_t)((class_reg >> 8) & 0xFF);

                callback(&dev);
            }
        }
    }
}
