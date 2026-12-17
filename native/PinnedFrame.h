#ifndef PROBOOK_PINNED_FRAME_H
#define PROBOOK_PINNED_FRAME_H

#include <KernelExport.h>
#include <PCI.h>
#include <new>
#include "RenoirStage.h"
#include "RenoirDma.h"

namespace ProBookGPU {

// Keep this second area separate so no PTE can alias the contiguous table.
// The table is a candidate only. No root address is installed in the device.
template<class Job, class Check>
status_t WithTable(const Job& s, const pci_module_info* pci, Check check, uint32 lock = B_CONTIGUOUS)
{
    using Table = decltype(Job::table);
    void* memory = nullptr;
    area_id area = create_area("probook contiguous table",&memory,B_ANY_KERNEL_ADDRESS,
        sizeof(Table),lock,B_KERNEL_READ_AREA | B_KERNEL_WRITE_AREA);
    if (area < B_OK)
        return area;
    physical_entry range{};
    uint32 count = 1;
    status_t status = get_memory_map_etc(B_CURRENT_TEAM,memory,sizeof(Table),&range,&count);
    if (status == B_OK) {
        Table* table = new(memory) Table{};
        if (count != 1 || range.size != sizeof(Table) || !pci->ram_address
            || !DMA::BuildTable(s,range.address,*table,pci->ram_address))
            status = B_BAD_DATA;
        else
            status = check(*table,range.address);
        table->~Table();
    }
    delete_area(area);
    return status;
}

// Fixed sizes. The scatter list and encoder stay outside the mapped pages.
// The callback must finish using the buffers before it returns.
template<class Job, class Check>
status_t WithFrame(uint64_t base, uint32 lock, MemoryCheck& result, Check check)
{
    static_assert(B_PAGE_SIZE == Job::kPage, "requires 4 KiB pages");
    static_assert(sizeof(Job) % alignof(physical_entry) == 0, "unaligned map");
    constexpr size_t used = sizeof(Job) + Job::kBacking*sizeof(physical_entry);
    constexpr size_t bytes = (used+B_PAGE_SIZE-1) & ~(size_t(B_PAGE_SIZE)-1);
    void* data = nullptr;
    result = {};
    area_id area = create_area("probook gpu staging", &data, B_ANY_KERNEL_ADDRESS,
        bytes, lock, B_KERNEL_READ_AREA | B_KERNEL_WRITE_AREA);
    if (area < B_OK)
        return area;
    Job* stage = new(data) Job(base);
    physical_entry* ranges = (physical_entry*)((uint8*)data+sizeof(Job));
    uint32 count = Job::kBacking;
    status_t status = get_memory_map_etc(B_CURRENT_TEAM, data, Job::kBacking*Job::kPage,
        ranges, &count);
    if (status == B_OK && (count > Job::kBacking || !stage->Prepare(ranges, count, result)))
        status = B_BAD_DATA;
    if (status == B_OK)
        status = check(*stage);
    stage->~Job();
    delete_area(area);
    if (status != B_OK)
        result = {};
    return status;
}

}
#endif
