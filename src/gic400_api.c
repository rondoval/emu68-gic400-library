// SPDX-License-Identifier: MPL-2.0 OR GPL-2.0+
#include <stddef.h>
#include <exec/memory.h>
#include <strutil.h>
#include <gic400_private.h>

#define __NOLIBBASE__
#include <devtree.h>

static const char gic_dispatcher_name[] = "ARM GIC-400 dispatcher";

/* forward declarations */
extern ULONG gic400_exec_dispatcher(void); /* file-scope asm, see gic400_dispatch.c */
static void gic400_disable_irq(struct GIC_Base *gicBase, u32 irq);

static s32 gic400_validate_irq(struct GIC_Base *gicBase, u32 irq)
{
    if (!gicBase)
    {
        Kprintf("[gic] %s: NULL GIC base\n", __func__);
        return GIC400_ERR_NOT_READY;
    }

    if (gicBase->max_irqs == 0)
    {
        Kprintf("[gic] %s: controller reports zero IRQs\n", __func__);
        return GIC400_ERR_NOT_READY;
    }

    if (irq >= gicBase->max_irqs)
    {
        Kprintf("[gic] %s: IRQ %lu is out of range (max %lu)\n", __func__, irq, gicBase->max_irqs);
        return GIC400_ERR_INVALID_IRQ;
    }

    return 0;
}

/**
 * gic400_validate_priority() - Refuse a priority the GIC would never signal.
 * @gicBase: library base.
 * @priority: the priority a caller asked for.
 *
 * Only the high bits of a priority count: how many depends on the GIC and on whether
 * it is accessed secure or not, four on the Pi 4 and CM4 (see GICC_PMR_ALLOW_ALL).
 * So every value from the lowest level up lands on that level, which the GIC always
 * masks. The cut-off is read from the hardware at init (see lowest_priority), so this
 * holds on any GIC.
 *
 * Return: 0, or GIC400_ERR_INVALID_ARGUMENT.
 */
static s32 gic400_validate_priority(struct GIC_Base *gicBase, UBYTE priority)
{
    if (priority >= gicBase->lowest_priority)
    {
        Kprintf("[gic] %s: priority 0x%02lx is never signalled (lowest level 0x%02lx)\n", __func__,
                (ULONG)priority, gicBase->lowest_priority);
        return GIC400_ERR_INVALID_ARGUMENT;
    }

    return 0;
}

static s32 gic400_parse_devicetree(struct GIC_Base *gicBase)
{
    struct ExecBase *SysBase = gicBase->sysBase;
    APTR DeviceTreeBase = OpenResource((CONST_STRPTR) "devicetree.resource");
    if (DeviceTreeBase == NULL)
    {
        Kprintf("[gic] %s: Failed to open devicetree.resource\n", __func__);
        return GIC400_ERR_DEVTREE;
    }

    /* Raspberry Pi 5 / CM5 (BCM2712): Emu68 pre-maps the 40-bit GIC-400
     * (0x10_7fff_9000) into the 32-bit m68k address space and publishes the
     * mapped Distributor + CPU Interface addresses under /emu68/bcm2712-gic400. */
    APTR bcm2712_key = DT_OpenKey((CONST_STRPTR) "/emu68/bcm2712-gic400");
    if (bcm2712_key != NULL)
    {
        APTR prop = DT_FindProperty(bcm2712_key, (CONST_STRPTR) "reg");
        if (prop != NULL && DT_GetPropLen(prop) >= 4 * sizeof(u32))
        {
            const u32 *reg = DT_GetPropValue(prop);
            gicBase->gic_base_distributor = (APTR)reg[0];
            gicBase->gic_base_cpuif = (APTR)reg[2];
        }
        DT_CloseKey(bcm2712_key);

        if (gicBase->gic_base_distributor != NULL && gicBase->gic_base_cpuif != NULL)
        {
            KprintfT("[gic] %s: BCM2712 GIC-400 Distributor register base: %08lx\n", __func__,
                     gicBase->gic_base_distributor);
            KprintfT("[gic] %s: BCM2712 GIC-400 CPU Interface register base: %08lx\n", __func__,
                     gicBase->gic_base_cpuif);
            return 0;
        }
    }

    APTR root_key = DT_OpenKey((CONST_STRPTR) "/");
    if (root_key == NULL)
    {
        Kprintf("[gic] %s: Failed to open root key\n", __func__);
        return GIC400_ERR_DEVTREE;
    }

    const u32 gic_phandle = DT_GetPropertyValueULONG(DeviceTreeBase, root_key, "interrupt-parent", 1);

    APTR gic_key = DT_FindByPHandle(DeviceTreeBase, root_key, gic_phandle);
    if (gic_key == NULL)
    {
        Kprintf("[gic] %s: Failed to find GIC key for handle %08lx\n", __func__, gic_phandle);
        DT_CloseKey(root_key);
        return GIC400_ERR_DEVTREE;
    }

    CONST_STRPTR gic_compatible = DT_GetPropValue(DT_FindProperty(gic_key, (CONST_STRPTR) "compatible"));
    if (gic_compatible == NULL || _Strnicmp((STRPTR)gic_compatible, (STRPTR) "arm,gic", 7) != 0)
    {
        Kprintf("[gic] %s: GIC compatible string is not 'arm,gic-400': %s\n", __func__, gic_compatible);
        DT_CloseKey(root_key);
        return GIC400_ERR_DEVTREE;
    }

    /* "reg" of a GIC lists the Distributor first, then the CPU Interface */
    gicBase->gic_base_distributor = DT_GetBaseAddressVirtual(DeviceTreeBase, gic_key, 0);
    gicBase->gic_base_cpuif = DT_GetBaseAddressVirtual(DeviceTreeBase, gic_key, 1);
    DT_CloseKey(root_key);

    if (gicBase->gic_base_distributor == NULL || gicBase->gic_base_cpuif == NULL)
    {
        Kprintf("[gic] %s: Failed to get the Distributor or CPU Interface base address\n", __func__);
        return GIC400_ERR_DEVTREE;
    }

    KprintfT("[gic] %s: compatible: %s\n", __func__, gic_compatible);
    KprintfT("[gic] %s: Distributor register base: %08lx\n", __func__, gicBase->gic_base_distributor);
    KprintfT("[gic] %s: CPU Interface register base: %08lx\n", __func__, gicBase->gic_base_cpuif);

    return 0;
}

/* gic400_init: Initialize GIC state and install dispatcher.
 * Args: base - physical base address shared with Emu68.
 * Returns: 0 on success, negative GIC400_ERR_* on failure.
 */
s32 gic400_init(struct GIC_Base *gicBase)
{
    if (!gicBase)
        return GIC400_ERR_NOT_READY;
    struct ExecBase *SysBase = gicBase->sysBase;

    s32 ret = gic400_parse_devicetree(gicBase);
    if (ret < 0)
        return ret;

    gicBase->gicd_iidr = mmio_read32(GICD_IIDR);
    gicBase->gicd_typer = mmio_read32(GICD_TYPER);
    gicBase->gicc_iidr = mmio_read32(GICC_IIDR);

    gicBase->max_irqs = (GICD_TYPER_IT_LINES_NUMBER(gicBase->gicd_typer) + 1) * 32;
    /* IDs 1020-1023 are never real interrupts (GICv2: 1020/1021 reserved,
     * 1022/1023 spurious); the dispatcher relies on max_irqs <= 1020 to
     * reject the spurious IDs with its single range check. */
    if (gicBase->max_irqs > 1020)
        gicBase->max_irqs = 1020;

    gicBase->handler_count = 0;
    gicBase->handlers = NULL;
    u32 handler_bytes = gicBase->max_irqs * sizeof(struct Interrupt *);
    gicBase->handlers = AllocMem(handler_bytes, MEMF_CLEAR);
    if (!gicBase->handlers)
    {
        Kprintf("[gic] %s: Failed to allocate handler table (%lu bytes)\n", __func__, handler_bytes);
        return GIC400_ERR_NO_MEMORY;
    }

#ifdef TRACE
    gicc_print_info(gicBase->gicc_iidr);
    gicd_print_info(gicBase);
#endif

    Disable();

    /* The distributor keeps its state across a 68k reset, so after a C:Reboot the lines
     * the previous boot's drivers registered are still enabled and routed to CPU 0.
     * Unroute them all before CPU 0's interface comes back on. */
    for (u32 irq = 0; irq < gicBase->max_irqs; irq++)
    {
        gicd_set_cpu(gicBase, irq, 0, FALSE);
    }

    gicc_set_priority_mask(GICC_PMR_ALLOW_ALL);

    /* Writing 0xFF to GICC_PMR sets it to the largest priority value the GIC supports,
     * and the GIC never signals an interrupt with that value. Read back, in the view
     * callers use, it is the cut-off for priorities: 0xF0 on the Pi 4 and CM4. */
    u8 lowest_priority = 0;
    gicc_get_priority_mask(gicBase, &lowest_priority);
    gicBase->lowest_priority = lowest_priority;

    u32 ctlr = gicc_get_ctlr();

    /* Emu68 switches CPU 0's interface on when the Pi boots and off whenever the 68k
     * executes RESET (C:Reboot); this is what switches it back on after that. */
    ctlr &= ~GICC_CTLR_EOI_MODE_NS;        // GICC_EOIR does both priority drop and deactivate
    ctlr |= GICC_CTLR_ENABLE_GRP1;         // enable CPU interface
    ctlr |= GICC_CTLR_FIQ_BYPASS_DIS_GRP1; // disable bypassing of FIQ for Group 1
    ctlr |= GICC_CTLR_IRQ_BYPASS_DIS_GRP1; // disable bypassing of IRQ for Group 1

    gicc_set_ctlr(ctlr);

    ctlr = gicc_get_ctlr();
#ifdef TRACE
    gicc_log_ctlr((CONST_STRPTR) "Final", ctlr);
#endif

    /* Emu68 has already switched the distributor on when the Pi booted. Setting the
     * bit here as well means the library does not depend on that. */
    gicd_enable(gicBase);

    gicBase->dispatcher_interrupt.is_Node.ln_Type = NT_INTERRUPT;
    gicBase->dispatcher_interrupt.is_Node.ln_Pri = 100;
    gicBase->dispatcher_interrupt.is_Node.ln_Name = (char *)gic_dispatcher_name;
    gicBase->dispatcher_interrupt.is_Data = gicBase;
    gicBase->dispatcher_interrupt.is_Code = (APTR)gic400_exec_dispatcher;
    AddIntServer(INTB_EXTER, &gicBase->dispatcher_interrupt);
    KprintfT("[gic] dispatcher installed on INTB_EXTER\n");
    Enable();

    return 0;
}

/**
 * gic400_shutdown() - Remove every server and the dispatcher, and switch the distributor off.
 * @gicBase: library base.
 *
 * Nothing calls this on Emu68: the library is never expunged (see LibExpunge()),
 * because the distributor is shared with Emu68, which takes interrupts of its own
 * through it. It is kept for a port to a board where gic400.library owns the GIC
 * alone; there LibExpunge() would call it once the open count is 0.
 */
void gic400_shutdown(struct GIC_Base *gicBase)
{
    if (!gicBase)
        return;
    struct ExecBase *SysBase = gicBase->sysBase;

    Disable();

    RemIntServer(INTB_EXTER, &gicBase->dispatcher_interrupt);
    gicd_disable(gicBase);

    for (u32 irq = 0; irq < gicBase->max_irqs; irq++)
    {
        if (gicBase->handlers[irq] != NULL)
        {
            gic400_disable_irq(gicBase, irq);
            gicBase->handlers[irq] = NULL;
            Kprintf("[gic] warning: removed handler for IRQ %ld during shutdown\n", irq);
        }
    }
    gicBase->handler_count = 0;

    Enable();
    KprintfT("[gic] dispatcher removed from INTB_EXTER\n");

    if (gicBase->handlers)
    {
        u32 handler_bytes = gicBase->max_irqs * sizeof(struct Interrupt *);
        FreeMem(gicBase->handlers, handler_bytes);
        gicBase->handlers = NULL;
    }
}

/* gic400_enable_irq: Configure group 0 SPI and enable it.
 * Args:
 *  irq - interrupt number
 *  priority - priority byte to assign
 *  edge - TRUE for edge-triggered, FALSE for level-triggered
 */
static void gic400_enable_irq(struct GIC_Base *gicBase, u32 irq, u8 priority, BOOL edge)
{
    Kprintf("[gic] Enabling IRQ %ld with priority %lu\n", irq, priority);

    gicd_disable_irq(gicBase, irq); // disable IRQ before configuration

    gicd_set_priority(gicBase, irq, priority); // set priority
    gicd_set_cpu(gicBase, irq, 0, TRUE);       // route to CPU0
    gicd_set_cpu(gicBase, irq, 1, FALSE);
    gicd_set_cpu(gicBase, irq, 2, FALSE);
    gicd_set_cpu(gicBase, irq, 3, FALSE);
    gicd_set_trigger(gicBase, irq, edge); // set level-triggered

    gicd_enable_irq(gicBase, irq); // enable IRQ
}

/* gic400_disable_irq: Disable a configurable SPI.
 * Args: irq - interrupt number to disable.
 */
static void gic400_disable_irq(struct GIC_Base *gicBase, u32 irq)
{
    Kprintf("[gic] Disabling IRQ %ld\n", irq);

    gicd_disable_irq(gicBase, irq);       // disable IRQ
    gicd_set_cpu(gicBase, irq, 0, FALSE); // unroute from CPU0
}

/* GetIntStatus: Retrieve status of given IRQ.
 * Args: irq - interrupt number; pending/active/enabled - optional outputs.
 * Returns: 0 on success, negative GIC400_ERR_* on failure.
 */
LONG GetIntStatus(ULONG irq asm("d0"), BOOL *pending asm("a1"), BOOL *active asm("a2"), BOOL *enabled asm("a3"), struct GIC_Base *gicBase asm("a6"))
{
    LONG ret = gic400_validate_irq(gicBase, irq);
    if (ret < 0)
        return ret;

    if (pending)
        *pending = gicd_is_pending(gicBase, irq);
    if (active)
        *active = gicd_is_active(gicBase, irq);
    if (enabled)
        *enabled = gicd_is_enabled(gicBase, irq);

    return 0;
}

LONG EnableInt(ULONG irq asm("d0"), struct GIC_Base *gicBase asm("a6"))
{
    LONG ret = gic400_validate_irq(gicBase, irq);
    if (ret < 0)
        return ret;

    gicd_enable_irq(gicBase, irq);
    return 0;
}

LONG DisableInt(ULONG irq asm("d0"), struct GIC_Base *gicBase asm("a6"))
{
    LONG ret = gic400_validate_irq(gicBase, irq);
    if (ret < 0)
        return ret;

    gicd_disable_irq(gicBase, irq);
    return 0;
}

LONG SetIntPriority(ULONG irq asm("d0"), UBYTE priority asm("d1"), struct GIC_Base *gicBase asm("a6"))
{
    LONG ret = gic400_validate_irq(gicBase, irq);
    if (ret < 0)
        return ret;
    ret = gic400_validate_priority(gicBase, priority);
    if (ret < 0)
        return ret;

    gicd_set_priority(gicBase, irq, priority);
    return 0;
}

/* GetIntPriority: Return the priority byte for an IRQ or a negative GIC400_ERR_*. */
LONG GetIntPriority(ULONG irq asm("d0"), struct GIC_Base *gicBase asm("a6"))
{
    LONG ret = gic400_validate_irq(gicBase, irq);
    if (ret < 0)
        return ret;

    return (LONG)gicd_get_priority(gicBase, irq);
}

LONG SetIntTriggerEdge(ULONG irq asm("d0"), struct GIC_Base *gicBase asm("a6"))
{
    LONG ret = gic400_validate_irq(gicBase, irq);
    if (ret < 0)
        return ret;

    gicd_set_trigger(gicBase, irq, TRUE);
    return 0;
}

LONG SetIntTriggerLevel(ULONG irq asm("d0"), struct GIC_Base *gicBase asm("a6"))
{
    LONG ret = gic400_validate_irq(gicBase, irq);
    if (ret < 0)
        return ret;

    gicd_set_trigger(gicBase, irq, FALSE);
    return 0;
}

static s32 gic400_validate_cpu_target(const char *caller, u32 irq, u8 cpu)
{
#ifndef DEBUG
    (void)caller; /* only referenced by debug logging */
#endif
    if (cpu >= 8)
    {
        Kprintf("[gic] %s: CPU index %lu is out of range\n", caller, (ULONG)cpu);
        return GIC400_ERR_INVALID_ARGUMENT;
    }

    if (irq < 32)
    {
        Kprintf("[gic] %s: IRQ %lu targets SGI/PPI and cannot be rerouted\n", caller, irq);
        return GIC400_ERR_NOT_ROUTABLE;
    }

    return 0;
}

LONG RouteIntToCpu(ULONG irq asm("d0"), UBYTE cpu asm("d1"), struct GIC_Base *gicBase asm("a6"))
{
    LONG ret = gic400_validate_irq(gicBase, irq);
    if (ret < 0)
        return ret;
    ret = gic400_validate_cpu_target(__func__, irq, cpu);
    if (ret < 0)
        return ret;

    gicd_set_cpu(gicBase, irq, cpu, TRUE);
    return 0;
}

LONG UnrouteIntFromCpu(ULONG irq asm("d0"), UBYTE cpu asm("d1"), struct GIC_Base *gicBase asm("a6"))
{
    LONG ret = gic400_validate_irq(gicBase, irq);
    if (ret < 0)
        return ret;
    ret = gic400_validate_cpu_target(__func__, irq, cpu);
    if (ret < 0)
        return ret;

    gicd_set_cpu(gicBase, irq, cpu, FALSE);
    return 0;
}

/* QueryIntRoute: Return CPU target mask for an SPI or a negative GIC400_ERR_*. */
LONG QueryIntRoute(ULONG irq asm("d0"), struct GIC_Base *gicBase asm("a6"))
{
    LONG ret = gic400_validate_irq(gicBase, irq);
    if (ret < 0)
        return ret;
    if (irq < 32)
    {
        Kprintf("[gic] %s: IRQ %lu targets SGI/PPI and cannot be rerouted\n", __func__, irq);
        return GIC400_ERR_NOT_ROUTABLE;
    }

    return (LONG)gicd_get_cpu_mask(gicBase, irq);
}

LONG SetIntPending(ULONG irq asm("d0"), struct GIC_Base *gicBase asm("a6"))
{
    LONG ret = gic400_validate_irq(gicBase, irq);
    if (ret < 0)
        return ret;

    gicd_set_pending(gicBase, irq);
    return 0;
}

LONG ClearIntPending(ULONG irq asm("d0"), struct GIC_Base *gicBase asm("a6"))
{
    LONG ret = gic400_validate_irq(gicBase, irq);
    if (ret < 0)
        return ret;

    gicd_clear_pending(gicBase, irq);
    return 0;
}

LONG SetIntActive(ULONG irq asm("d0"), struct GIC_Base *gicBase asm("a6"))
{
    LONG ret = gic400_validate_irq(gicBase, irq);
    if (ret < 0)
        return ret;

    gicd_set_active(gicBase, irq);
    return 0;
}

LONG ClearIntActive(ULONG irq asm("d0"), struct GIC_Base *gicBase asm("a6"))
{
    LONG ret = gic400_validate_irq(gicBase, irq);
    if (ret < 0)
        return ret;

    gicd_clear_active(gicBase, irq);
    return 0;
}

LONG SetPriorityMask(UBYTE mask asm("d0"), struct GIC_Base *gicBase asm("a6"))
{
    if (!gicBase)
    {
        Kprintf("[gic] %s: NULL GIC base\n", __func__);
        return GIC400_ERR_NOT_READY;
    }

    gicc_set_priority_mask(mask);
    return 0;
}

/* GetPriorityMask: Return current CPU interface priority mask or a negative GIC400_ERR_*. */
LONG GetPriorityMask(struct GIC_Base *gicBase asm("a6"))
{
    if (!gicBase)
    {
        Kprintf("[gic] %s: NULL GIC base\n", __func__);
        return GIC400_ERR_NOT_READY;
    }

    u8 mask = 0;
    gicc_get_priority_mask(gicBase, &mask);
    return (LONG)mask;
}

/* GetRunningPriority: Return the currently running priority or a negative GIC400_ERR_*. */
LONG GetRunningPriority(struct GIC_Base *gicBase asm("a6"))
{
    if (!gicBase)
    {
        Kprintf("[gic] %s: NULL GIC base\n", __func__);
        return GIC400_ERR_NOT_READY;
    }

    return (LONG)gicc_get_running_priority();
}

/* GetHighestPending: Return IRQID of highest priority pending interrupt or a negative GIC400_ERR_*. */
LONG GetHighestPending(struct GIC_Base *gicBase asm("a6"))
{
    if (!gicBase)
    {
        Kprintf("[gic] %s: NULL GIC base\n", __func__);
        return GIC400_ERR_NOT_READY;
    }

    return (LONG)gicc_get_highest_pending();
}

LONG GetControllerInfo(struct GICInfo *info asm("a1"), struct GIC_Base *gicBase asm("a6"))
{
    if (!gicBase)
    {
        Kprintf("[gic] %s: NULL GIC base\n", __func__);
        return GIC400_ERR_NOT_READY;
    }
    if (!info)
    {
        Kprintf("[gic] %s: NULL info pointer\n", __func__);
        return GIC400_ERR_INVALID_ARGUMENT;
    }

    u32 typer = gicBase->gicd_typer;

    info->distributorIIDR = gicBase->gicd_iidr;
    info->distributorTyper = typer;
    info->cpuInterfaceIIDR = gicBase->gicc_iidr;
    info->maxIrqs = gicBase->max_irqs;
    info->cpuCount = (UBYTE)(GICD_TYPER_CPUS_NUMBER(typer) + 1);
    info->securityExtensions = (UBYTE)GICD_TYPER_SECURITY_EXTN(typer);
    info->lspiCount = (UBYTE)GICD_TYPER_LSPI(typer);

    return 0;
}


/* AddIntServerEx: Register interrupt server for given SPI.
 * Args:
 *  irq - interrupt number
 *  priority - priority byte, 0 the highest. On the Pi 4 and CM4 only its high four
 *             bits count: their GIC-400 keeps five priority bits and is accessed
 *             non-secure, which costs one more (see GICC_PMR_ALLOW_ALL). The lowest
 *             level, 0xF0-0xFF there, is never signalled and is refused.
 *  edge - TRUE for edge-triggered, FALSE for level-triggered
 *  interrupt - Exec interrupt descriptor
 * Returns: 0 on success, negative GIC400_ERR_* on failure.
 */
LONG AddIntServerEx(ULONG irq asm("d0"), UBYTE priority asm("d1"), BOOL edge asm("d2"), struct Interrupt *interrupt asm("a1"), struct GIC_Base *gicBase asm("a6"))
{
    if (!gicBase)
        return GIC400_ERR_NOT_READY;
    struct ExecBase *SysBase = gicBase->sysBase;
    if (!interrupt || !interrupt->is_Code)
    {
        Kprintf("[gic] Invalid interrupt server for IRQ %ld\n", irq);
        return GIC400_ERR_INVALID_ARGUMENT;
    }
    LONG ret = gic400_validate_irq(gicBase, irq);
    if (ret < 0)
        return ret;
    ret = gic400_validate_priority(gicBase, priority);
    if (ret < 0)
        return ret;

    Disable();

    struct Interrupt *existing = gicBase->handlers[irq];
    if (existing)
    {
        if (existing == interrupt)
        {
            Kprintf("[gic] IRQ %ld is already registered\n", irq);
            Enable();
            return 0;
        }

        Enable();
        Kprintf("[gic] IRQ %ld already has a different server registered\n", irq);
        return GIC400_ERR_ALREADY_REGISTERED;
    }

    gicBase->handlers[irq] = interrupt;
    gicBase->handler_count++;
    gic400_enable_irq(gicBase, irq, priority, edge);

    Enable();
    return 0;
}

/* RemIntServerEx: Remove interrupt server for given SPI.
 * Args: irq - interrupt number; interrupt - handler to remove.
 * Returns: 0 on success, negative GIC400_ERR_* on failure.
 */
LONG RemIntServerEx(ULONG irq asm("d0"), struct Interrupt *interrupt asm("a1"), struct GIC_Base *gicBase asm("a6"))
{
    if (!gicBase)
        return GIC400_ERR_NOT_READY;
    struct ExecBase *SysBase = gicBase->sysBase;
    if (!interrupt)
    {
        Kprintf("[gic] Invalid interrupt server for IRQ %ld\n", irq);
        return GIC400_ERR_INVALID_ARGUMENT;
    }
    LONG ret = gic400_validate_irq(gicBase, irq);
    if (ret < 0)
        return ret;

    Disable();

    struct Interrupt *current = gicBase->handlers[irq];
    if (!current)
    {
        Kprintf("[gic] No handler registered for IRQ %ld\n", irq);
        Enable();
        return GIC400_ERR_NOT_FOUND;
    }
    if (current != interrupt)
    {
        Kprintf("[gic] IRQ %ld registered with a different server\n", irq);
        Enable();
        return GIC400_ERR_INVALID_ARGUMENT;
    }

    gic400_disable_irq(gicBase, irq);

    gicBase->handlers[irq] = NULL;
    if (gicBase->handler_count > 0)
        gicBase->handler_count--;

    Enable();
    return 0;
}
