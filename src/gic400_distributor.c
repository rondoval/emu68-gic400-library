// SPDX-License-Identifier: MPL-2.0 OR GPL-2.0+
#include <gic400_private.h>

/* gicd_print_info: Log distributor ID and capability registers.
 * Args: none.
 * Returns: void.
 */
#ifdef TRACE
void gicd_print_info(struct GIC_Base *gicBase)
{
    u32 iidr = gicBase->gicd_iidr;
    KprintfT("[gic] Distributor: Implementer=0x%03lx, Revision=%ld, Variant=%ld, ProductID=0x%02lx\n",
            GICD_IIDR_IMPLEMENTER(iidr), GICD_IIDR_REVISION(iidr), GICD_IIDR_VARIANT(iidr), GICD_IIDR_PRODUCT_ID(iidr));

    u32 typer = gicBase->gicd_typer;
    KprintfT("[gic] Distributor: ITLinesNumber=%ld, CPUNumber=%ld, SecurityExtensions=%ld, LSPIs=%ld\n",
            (GICD_TYPER_IT_LINES_NUMBER(typer) + 1) * 32,
            GICD_TYPER_CPUS_NUMBER(typer) + 1,
            GICD_TYPER_SECURITY_EXTN(typer),
            GICD_TYPER_LSPI(typer));
}
#endif /* TRACE (gicd_print_info) */

/* gicd_enable_group: Enable forwarding of pending interrupts from the Distributor to the CPU interface
 */
void gicd_enable(struct GIC_Base *gicBase)
{
    // set enable bit in GICD_CTLR
    u32 reg = mmio_read32(GICD_CTLR);
    reg |= 1;
    mmio_write32(reg, GICD_CTLR);
}

/**
 * gicd_disable() - Stop the distributor forwarding pending interrupts to the CPU interfaces.
 * @gicBase: library base.
 *
 * Only gic400_shutdown() calls this, and nothing calls that on Emu68: the distributor is
 * shared with Emu68, so this would stop Emu68's own interrupts as well. Kept for a port
 * where the library owns the GIC alone.
 */
void gicd_disable(struct GIC_Base *gicBase)
{
    // clear enable bit in GICD_CTLR
    u32 reg = mmio_read32(GICD_CTLR);
    reg &= ~1u;
    mmio_write32(reg, GICD_CTLR);
}

/* gicd_is_enabled: Check enable bit for an IRQ in ISENABLER.
 * Args: irq - interrupt number.
 * Returns: TRUE when enabled, otherwise FALSE.
 */
BOOL gicd_is_enabled(struct GIC_Base *gicBase, u32 irq)
{
    // read enabled status from GICD_ISENABLER
    u32 reg_index = irq >> 5;
    u32 bit_offset = irq & 0x1F;
    u32 reg = mmio_read32(GICD_ISENABLER(reg_index));
    return (reg & ((u32)1 << bit_offset)) != 0;
}

/* gicd_enable_irq: Set enable bit for an IRQ in ISENABLER.
 * Args: irq - interrupt number.
 * Returns: void.
 */
void gicd_enable_irq(struct GIC_Base *gicBase, u32 irq)
{
    // set enable bit in GICD_ISENABLER
    u32 reg_index = irq >> 5;
    u32 bit_offset = irq & 0x1F;
    mmio_write32((u32)1 << bit_offset, GICD_ISENABLER(reg_index));
}

/* gicd_disable_irq: Clear enable bit for an IRQ via ICENABLER.
 * Args: irq - interrupt number.
 * Returns: void.
 */
void gicd_disable_irq(struct GIC_Base *gicBase, u32 irq)
{
    // set disable bit in GICD_ICENABLER
    u32 reg_index = irq >> 5;
    u32 bit_offset = irq & 0x1F;
    mmio_write32((u32)1 << bit_offset, GICD_ICENABLER(reg_index));
}

/* gicd_is_pending: Check pending bit for an IRQ in ISPENDR.
 * Args: irq - interrupt number.
 * Returns: TRUE when the pending bit is set, otherwise FALSE.
 */
BOOL gicd_is_pending(struct GIC_Base *gicBase, u32 irq)
{
    // read pending status from GICD_ISPENDR
    u32 reg_index = irq >> 5;
    u32 bit_offset = irq & 0x1F;
    u32 reg = mmio_read32(GICD_ISPENDR(reg_index));
    return (reg & ((u32)1 << bit_offset)) != 0;
}

/* gicd_set_pending: Set pending bit for an IRQ in ISPENDR.
 * Args: irq - interrupt number.
 * Returns: void.
 */
void gicd_set_pending(struct GIC_Base *gicBase, u32 irq)
{
    // set pending bit in GICD_ISPENDR
    u32 reg_index = irq >> 5;
    u32 bit_offset = irq & 0x1F;
    mmio_write32((u32)1 << bit_offset, GICD_ISPENDR(reg_index));
}

/* gicd_clear_pending: Clear pending bit for an IRQ in ISPENDR.
 * Args: irq - interrupt number.
 * Returns: void.
 */
void gicd_clear_pending(struct GIC_Base *gicBase, u32 irq)
{
    // clear pending bit in GICD_ICPENDR
    u32 reg_index = irq >> 5;
    u32 bit_offset = irq & 0x1F;
    mmio_write32((u32)1 << bit_offset, GICD_ICPENDR(reg_index));
}

/* gicd_get_irq_status: Report SPI active status from SPISR.
 * Args: irq - interrupt number.
 * Returns: TRUE when pending in SPISR, otherwise FALSE.
 */
BOOL gicd_get_irq_status(struct GIC_Base *gicBase, u32 irq)
{
    // read SPI status from GICD_SPISR
    if (irq < 32)
        return FALSE; // SGI and PPI are not handled here

    u32 spi_irq = irq - 32;
    u32 reg_index = spi_irq >> 5;
    u32 bit_offset = spi_irq & 0x1F;
    u32 reg = mmio_read32(GICD_SPISR(reg_index));
    return (reg & ((u32)1 << bit_offset)) != 0;
}

/* gicd_is_active: Check active bit for an IRQ in ISACTIVER.
 * Args: irq - interrupt number.
 * Returns: TRUE when the active bit is set, otherwise FALSE.
 */
BOOL gicd_is_active(struct GIC_Base *gicBase, u32 irq)
{
    // read active status from GICD_ISACTIVER
    u32 reg_index = irq >> 5;
    u32 bit_offset = irq & 0x1F;
    u32 reg = mmio_read32(GICD_ISACTIVER(reg_index));
    return (reg & ((u32)1 << bit_offset)) != 0;
}

void gicd_set_active(struct GIC_Base *gicBase, u32 irq)
{
    u32 reg_index = irq >> 5;
    u32 bit_offset = irq & 0x1F;
    mmio_write32((u32)1 << bit_offset, GICD_ISACTIVER(reg_index));
}

void gicd_clear_active(struct GIC_Base *gicBase, u32 irq)
{
    u32 reg_index = irq >> 5;
    u32 bit_offset = irq & 0x1F;
    mmio_write32((u32)1 << bit_offset, GICD_ICACTIVER(reg_index));
}

/* gicd_get_priority: Fetch per-IRQ priority value.
 * Args: irq - interrupt number.
 * Returns: priority byte read from IPRIORITYR.
 */
u8 gicd_get_priority(struct GIC_Base *gicBase, u32 irq)
{
    // read priority from GICD_IPRIORITYR
    u32 reg_index = irq >> 2;
    u32 byte_offset = irq & 0x03;
    u32 reg = mmio_read32(GICD_IPRIORITYR(reg_index));
    return (reg >> (byte_offset * 8)) & 0xFF;
}

/* gicd_set_priority: Program per-IRQ priority value.
 * On the Pi 4 and CM4 only the high four bits are kept (see GICC_PMR_ALLOW_ALL).
 * Args: irq - interrupt number; priority - byte to store.
 * Returns: void.
 */
void gicd_set_priority(struct GIC_Base *gicBase, u32 irq, u8 priority)
{
    // write priority to GICD_IPRIORITYR
    u32 reg_index = irq >> 2;
    u32 byte_offset = irq & 0x03;
    u32 reg = mmio_read32(GICD_IPRIORITYR(reg_index));
    reg &= ~((u32)0xFF << (byte_offset * 8));
    reg |= ((u32)priority & 0xFF) << (byte_offset * 8);
    mmio_write32(reg, GICD_IPRIORITYR(reg_index));
}

/* gicd_is_cpu_enabled: Check CPU target bit for an IRQ.
 * Args: irq - interrupt number; cpu - CPU index.
 * Returns: TRUE when the CPU is targeted, otherwise FALSE.
 */
BOOL gicd_is_cpu_enabled(struct GIC_Base *gicBase, u32 irq, u8 cpu)
{
    // read target from GICD_ITARGETSR and check if cpu bit is set
    if (irq < 32)
        return FALSE; // SGI and PPI are not handled here

    u32 reg_index = irq >> 2;
    u32 byte_offset = irq & 0x03;
    u32 reg = mmio_read32(GICD_ITARGETSR(reg_index));
    u8 target = (reg >> (byte_offset * 8)) & 0xFF;
    return (target & ((u8)1 << cpu)) != 0;
}

u8 gicd_get_cpu_mask(struct GIC_Base *gicBase, u32 irq)
{
    u32 reg_index = irq >> 2;
    u32 byte_offset = irq & 0x03;
    u32 reg = mmio_read32(GICD_ITARGETSR(reg_index));
    return (u8)((reg >> (byte_offset * 8)) & 0xFF);
}

/* gicd_set_cpu: Set or clear CPU target bit for an IRQ.
 * Args: irq - interrupt number; cpu - CPU index; enable - TRUE to set.
 * Returns: void.
 */
void gicd_set_cpu(struct GIC_Base *gicBase, u32 irq, u8 cpu, BOOL enable)
{
    // write target to GICD_ITARGETSR
    if (irq < 32)
        return; // SGI and PPI are not handled here

    u32 reg_index = irq >> 2;
    u32 byte_offset = irq & 0x03;
    u32 reg = mmio_read32(GICD_ITARGETSR(reg_index));
    u8 target = (reg >> (byte_offset * 8)) & 0xFFu;
    if (enable)
        target |= (u8)(1u << cpu);
    else
        target &= (u8)~(1u << cpu);
    reg &= ~(0xFFu << (byte_offset * 8));
    reg |= (u32)target << (byte_offset * 8);
    mmio_write32(reg, GICD_ITARGETSR(reg_index));
}

/* gicd_set_trigger: Configure trigger mode for an IRQ.
 * Args: irq - interrupt number; edge - TRUE for edge triggered.
 * Returns: void.
 */
void gicd_set_trigger(struct GIC_Base *gicBase, u32 irq, BOOL edge)
{
    // write trigger mode to GICD_ICFGR
    if (irq < 16)
        return; // SGIs have fixed configuration

    u32 reg_index = irq >> 4;
    u32 bit_offset = (irq & 0x0F) * 2;
    u32 reg = mmio_read32(GICD_ICFGR(reg_index));
    if (edge)
        reg |= (u32)2 << bit_offset; // 10b for edge-triggered
    else
        reg &= ~((u32)2 << bit_offset); // 00b for level-triggered
    mmio_write32(reg, GICD_ICFGR(reg_index));

    reg = mmio_read32(GICD_ICFGR(reg_index));
    BOOL is_edge = ((reg >> bit_offset) & 0x02) != 0;
    if (is_edge != edge)
    {
        Kprintf("[gic] Failed to set GICD IRQ %lu trigger to %s\n", irq, edge ? "edge" : "level");
    }
}
