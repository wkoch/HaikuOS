#!/bin/bash
# Linux live or installed. No sudo, network access or raw serial numbers.
set -eu
cd /sys
for field in product_name bios_version; do
    file=class/dmi/id/$field
    if [[ -r $file ]]; then echo "$field $(cat "$file")"; fi
done
for d in bus/pci/devices/*; do
    [[ -r $d/vendor ]] || continue
    echo "PCI $(cat "$d/vendor"):$(cat "$d/device") class=$(cat "$d/class") driver=$(basename "$(readlink "$d/driver" || echo none)")"
done
for d in bus/usb/devices/*; do
    [[ -r $d/idVendor ]] || continue
    echo "USB $(cat "$d/idVendor"):$(cat "$d/idProduct")"
done
for d in bus/acpi/devices/*; do
    [[ -r $d/hid ]] || continue
    echo "ACPI $(cat "$d/hid")"
done
for d in bus/i2c/devices/*; do
    [[ -r $d/name ]] || continue
    echo "I2C $(cat "$d/name")"
done
