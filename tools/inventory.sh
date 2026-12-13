#!/bin/bash
# Run on the laptop under Linux. No sudo, network or serial numbers.
set -eu
shopt -s nullglob

read_field() {
    local value
    if [[ -r $1 ]] && IFS= read -r value <"$1"; then
        printf '%s' "${value#0x}"
    else
        printf '?'
    fi
}

driver_name() {
    local path
    path=$(readlink "$1/driver" || echo none)
    printf '%s' "${path##*/}"
}

cd /sys
for field in product_name bios_version; do
    echo "$field $(read_field "class/dmi/id/$field")"
done
echo "Linux $(uname -rm)"
for d in bus/pci/devices/*; do
    [[ -r $d/vendor ]] || continue
    echo "PCI $(read_field "$d/vendor"):$(read_field "$d/device") class=$(read_field "$d/class") subsystem=$(read_field "$d/subsystem_vendor"):$(read_field "$d/subsystem_device") driver=$(driver_name "$d")"
done
for d in bus/usb/devices/*; do
    [[ -r $d/idVendor ]] || continue
    echo "USB $(read_field "$d/idVendor"):$(read_field "$d/idProduct")"
done
for d in bus/acpi/devices/*; do
    [[ -r $d/hid ]] || continue
    echo "ACPI $(read_field "$d/hid") alias=$(read_field "$d/modalias") driver=$(driver_name "$d")"
done
for d in bus/i2c/devices/*; do
    [[ -r $d/name ]] || continue
    echo "I2C $(read_field "$d/name") alias=$(read_field "$d/modalias") driver=$(driver_name "$d")"
done
for d in bus/hid/devices/*; do
    # HID_ID has bus, manufacturer and product, unlike HID_UNIQ.
    [[ -r $d/uevent ]] || continue
    awk -F= -v driver="$(driver_name "$d")" '$1=="HID_ID" {print "HID", $2, "driver=" driver}' "$d/uevent"
done
for d in class/input/input*/id; do
    echo "INPUT $(read_field "$d/bustype"):$(read_field "$d/vendor"):$(read_field "$d/product")"
done
for codec in /proc/asound/card*/codec#*; do
    [[ -r $codec && -f $codec ]] || continue
    awk '/^(Codec|Vendor Id|Subsystem Id):/ {print "HDA", $0}' "$codec"
done
