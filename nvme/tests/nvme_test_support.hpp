#pragma once

#include <astia/arch/cpu.hpp>
#include <astia/dev/pci_irq.hpp>
#include <astia/hw/pci.hpp>
#include <astia/log.hpp>
#include <astia/mm/dma_buffer.hpp>
#include <astia/module.hpp>

#include <cassert>
#include <cstdlib>

namespace astia::arch {
    void cpu::relax() noexcept {}

    void cpu::full_fence() noexcept {}

    void cpu::halt() {}

    void cpu::interrupts() {}

    void cpu::nointerrupts() {}

    bool cpu::check_interrupts() {
        return false;
    }

    bool cpu::in_interrupt() {
        return false;
    }

    u32 cpu::current_index() {
        return 0;
    }
} // namespace astia::arch

namespace nvme_test {
    inline unsigned    dma_release_count = 0;
    inline const void* released_dma[8192]{};
    inline unsigned    released_dma_count        = 0;
    inline bool        host_dma                  = false;
    inline astia::u64  bar_mapped                = 0;
    inline astia::u64  bar_size                  = 0x4000;
    inline unsigned    bus_master_enables        = 0;
    inline unsigned    bus_master_disables       = 0;
    inline unsigned    bar_maps                  = 0;
    inline unsigned    bar_unmaps                = 0;
    inline unsigned    msix_disables             = 0;
    inline bool        map_bar_result            = true;
    inline bool        unmap_bar_result          = true;
    inline bool        disable_msix_result       = true;
    inline bool        disable_bus_master_result = true;
    inline bool (*before_disable_check)()        = nullptr;
    inline unsigned            event_sequence    = 0;
    inline unsigned            dma_release_sequence[8192]{};
    inline unsigned            bus_master_disable_sequence = 0;
    inline astia::hw::pci_bar* mapped_bar                  = nullptr;

    inline void reset_release_tracking() {
        released_dma_count = 0;
        mapped_bar         = nullptr;
    }
}

namespace astia::mm {
    dma_buffer::dma_buffer(dma_buffer&&) noexcept {}

    dma_buffer& dma_buffer::operator=(dma_buffer&&) noexcept {
        return *this;
    }

    dma_buffer::~dma_buffer() {
        release();
    }

    bool dma_buffer::allocate(usz pages, bool zero, u64) {
        if (!nvme_test::host_dma || pages == 0)
            return false;

        const usz size = pages * astia::mm::page_size;

        auto* memory =
            static_cast<unsigned char*>(std::aligned_alloc(astia::mm::page_size, size));
        if (memory == nullptr)
            return false;

        if (zero) {
            for (usz i = 0; i < size; ++i) {
                memory[i] = 0;
            }
        }

        _physical = reinterpret_cast<astia::u64>(memory);
        _address  = memory;
        _pages    = pages;

        return true;
    }

    void dma_buffer::release() {
        if (_address != nullptr) {
            std::free(_address);

            _physical = 0;
            _address  = nullptr;
            _pages    = 0;
        }

        for (unsigned i = 0; i < nvme_test::released_dma_count; ++i) {
            if (nvme_test::released_dma[i] == this)
                return;
        }

        assert(nvme_test::released_dma_count <
               sizeof nvme_test::released_dma / sizeof nvme_test::released_dma[0]);

        nvme_test::dma_release_sequence[nvme_test::released_dma_count] =
            ++nvme_test::event_sequence;
        nvme_test::released_dma[nvme_test::released_dma_count++] = this;

        ++nvme_test::dma_release_count;
    }

    void dma_buffer::swap(dma_buffer&) noexcept {}
}

namespace astia::hw {
    pci_msix_route::~pci_msix_route() {}

    bool pci_enable_bus_master(pci_device& device) {
        device.command |= 1u << 2;
        device.bus_master_enabled = true;

        ++nvme_test::bus_master_enables;

        return true;
    }

    bool pci_disable_bus_master(pci_device& device) {
        ++nvme_test::bus_master_disables;

        if (nvme_test::before_disable_check != nullptr &&
            !nvme_test::before_disable_check())
            return false;

        if (!nvme_test::disable_bus_master_result)
            return false;

        device.command &= ~(1u << 2);
        device.bus_master_enabled = false;

        nvme_test::bus_master_disable_sequence = ++nvme_test::event_sequence;

        return true;
    }

    bool pci_disable_msix(pci_device&) {
        ++nvme_test::msix_disables;

        return nvme_test::disable_msix_result;
    }

    bool pci_msix_request(pci_device*, arch::interrupt_vector_handler, void*,
                          pci_msix_route*) {
        return false;
    }

    bool pci_msix_program(pci_msix_route*) {
        return false;
    }

    bool pci_msix_enable(pci_msix_route*) {
        return false;
    }

    bool pci_msix_unmask(pci_msix_route*) {
        return true;
    }

    bool pci_msix_disable(pci_msix_route*) {
        return true;
    }

    bool pci_msix_release(pci_msix_route*) {
        return true;
    }

    mmio_mapping::~mmio_mapping() {
        (void) release();
    }

    mmio_mapping::mmio_mapping(mmio_mapping&& other) noexcept
        : physical_(other.physical_), mapped_base_(other.mapped_base_),
          virtual_base_(other.virtual_base_), offset_(other.offset_),
          mapped_bytes_(other.mapped_bytes_), length_(other.length_), kind_(other.kind_) {
        other.physical_     = 0;
        other.mapped_base_  = 0;
        other.virtual_base_ = 0;
        other.offset_       = 0;
        other.mapped_bytes_ = 0;
        other.length_       = 0;
        other.kind_         = mapping_kind::none;
    }

    mmio_mapping& mmio_mapping::operator=(mmio_mapping&& other) noexcept {
        if (this != &other) {
            (void) release();

            physical_     = other.physical_;
            mapped_base_  = other.mapped_base_;
            virtual_base_ = other.virtual_base_;
            offset_       = other.offset_;
            mapped_bytes_ = other.mapped_bytes_;
            length_       = other.length_;
            kind_         = other.kind_;

            other.physical_     = 0;
            other.mapped_base_  = 0;
            other.virtual_base_ = 0;
            other.offset_       = 0;
            other.mapped_bytes_ = 0;
            other.length_       = 0;
            other.kind_         = mapping_kind::none;
        }

        return *this;
    }

    bool mmio_mapping::release() {
        if (mapped_base_ == 0)
            return true;

        ++nvme_test::bar_unmaps;

        if (!nvme_test::unmap_bar_result)
            return false;

        if (nvme_test::mapped_bar != nullptr)
            nvme_test::mapped_bar->mapped_valid = false;

        nvme_test::mapped_bar = nullptr;

        physical_     = 0;
        mapped_base_  = 0;
        virtual_base_ = 0;
        offset_       = 0;
        mapped_bytes_ = 0;
        length_       = 0;
        kind_         = mapping_kind::none;

        return true;
    }

    optional<mmio_mapping> mmio_mapping::map_pci(u64 physical, usz length, bool) {
        mmio_mapping mapping{};

        mapping.physical_     = physical;
        mapping.mapped_base_  = nvme_test::bar_mapped;
        mapping.virtual_base_ = nvme_test::bar_mapped;
        mapping.mapped_bytes_ = length;
        mapping.length_       = length;
        mapping.kind_         = mapping_kind::pci;

        return mapping;
    }

    optional<mmio_mapping> pci_bar::map() const {
        if (io || !nvme_test::map_bar_result || mapped_valid ||
            nvme_test::bar_mapped == 0 || nvme_test::bar_size == 0)
            return error_t::ebusy;

        auto& bar = const_cast<pci_bar&>(*this);

        bar.mapped_valid      = true;
        nvme_test::mapped_bar = &bar;

        ++nvme_test::bar_maps;

        return mmio_mapping::map_pci(address, nvme_test::bar_size, prefetchable);
    }
}

namespace astia::dev {
    // Host tests never route a real PCI interrupt: the controller sees no
    // source and stays on its direct/polling path.
    irq* pci_irq_for(astia::hw::pci_device&) {
        return nullptr;
    }
} // namespace astia::dev

namespace astia::log::detail {
    void prefix(record_builder&, level, const char*, u32) {}

    void emit(level, const char*, u32) {}
} // namespace astia::log::detail
