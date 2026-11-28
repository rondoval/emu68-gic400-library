// SPDX-License-Identifier: MPL-2.0 OR GPL-2.0+
#ifndef _GIC400_PRIVATE_H
#define _GIC400_PRIVATE_H

#include <exec/libraries.h>

#define __NOLIBBASE__
#define EXEC_BASE_NAME SysBase /* a local in every function, from gicBase->sysBase */

#ifdef __INTELLISENSE__
#include <clib/exec_protos.h>
#else
#include <proto/exec.h>
#endif

#include <exec/types.h>
#include <exec/semaphores.h>
#include <exec/interrupts.h>
#include <types.h>
#include <iomem.h>
#include "debug.h"
#include <hardware/intbits.h>
#include <libraries/gic400.h>

#if defined(__INTELLISENSE__)
#define asm(x)
#define __attribute__(x)
#endif

/* These are overriden by cmake */
#ifndef LIBRARY_NAME
#define LIBRARY_NAME "gic400.library"
#endif

#ifndef LIBRARY_IDSTRING
#define LIBRARY_IDSTRING "gic400.library 1.0 (26.10.2025)"
#endif

#ifndef LIBRARY_VERSION
#define LIBRARY_VERSION 1
#endif

#ifndef LIBRARY_REVISION
#define LIBRARY_REVISION 0
#endif

#ifndef LIBRARY_PRIORITY
#define LIBRARY_PRIORITY 126
#endif

/* GIC Base structure */
struct GIC_Base
{
    struct Library libNode;
    ULONG segList;
    struct ExecBase *sysBase;

    struct SignalSemaphore semaphore;

    u32 gicd_iidr;
    u32 gicd_typer;
    u32 gicc_iidr;

    APTR gic_base_distributor;
    APTR gic_base_cpuif;
    u32 max_irqs;
    u32 lowest_priority; /* the GIC's lowest priority level as callers see it (0xF0 on the
                          * Pi 4 and CM4): never signalled, so AddIntServerEx() and
                          * SetIntPriority() refuse it and anything above */
    struct Interrupt **handlers;
    u32 handler_count;

    struct Interrupt dispatcher_interrupt;
};

/* GIC Distributor and CPU interface identification helpers. */
#define GICD_IIDR_PRODUCT_ID(value) (((value) >> 24) & 0xFF)
#define GICD_IIDR_VARIANT(value) (((value) >> 16) & 0x0F)
#define GICD_IIDR_REVISION(value) (((value) >> 12) & 0x0F)
#define GICD_IIDR_IMPLEMENTER(value) ((value) & 0x0FFF)

#define GICD_TYPER_IT_LINES_NUMBER(value) ((value) & 0x1F)
#define GICD_TYPER_CPUS_NUMBER(value) (((value) >> 5) & 0x07)
#define GICD_TYPER_SECURITY_EXTN(value) (((value) >> 10) & 0x01)
#define GICD_TYPER_LSPI(value) (((value) >> 11) & 0x1F)

#define GICC_IIDR_PRODUCT_ID(value) (((value) >> 20) & 0x0FFF)
#define GICC_IIDR_ARCHITECTURE(value) (((value) >> 16) & 0x0F)
#define GICC_IIDR_REVISION(value) (((value) >> 12) & 0x0F)
#define GICC_IIDR_IMPLEMENTER(value) ((value) & 0x0FFF)

/* Bit definitions for GICC_CTLR */
#define GICC_CTLR_ENABLE_GRP1 (1UL << 0)
#define GICC_CTLR_FIQ_BYPASS_DIS_GRP1 (1UL << 5)
#define GICC_CTLR_IRQ_BYPASS_DIS_GRP1 (1UL << 6)
#define GICC_CTLR_EOI_MODE_NS (1UL << 9)

#define GICC_CTLR_FLAG(value, mask) ((u32)(((value) & (mask)) != 0))

/* GICC_PMR value that lets every interrupt through except those at the lowest level.
 * An interrupt is signalled only if its priority value is lower than the mask.
 *
 * On the Pi 4 and CM4 only the high four bits of a priority or of the mask count,
 * which gives 16 levels: 0x00, 0x10 ... 0xF0. That is down to the hardware and the
 * way the Pi boots. Their GIC-400 stores five bits of each priority (32 levels), and
 * the Pi's firmware hands the ARM cores over in the non-secure state, so every access
 * to the GIC is non-secure; the GIC maps those onto the 16 lowest-priority of its 32
 * levels. The low four bits of a value written are ignored and read back as 0, so
 * this mask reads back as 0xF0, and an interrupt given 0xF0-0xFF is never signalled.
 */
#define GICC_PMR_ALLOW_ALL 0xFF

/* CPU Interface */
#define GICC_CTLR (gicBase->gic_base_cpuif + 0x000) // CPU Interface Control Register
#define GICC_PMR (gicBase->gic_base_cpuif + 0x004)  // Interrupt Priority Mask Register

#define GICC_BPR (gicBase->gic_base_cpuif + 0x008)   // Binary Point Register
#define GICC_IAR (gicBase->gic_base_cpuif + 0x00C)   // Interrupt Acknowledge Register
#define GICC_EOIR (gicBase->gic_base_cpuif + 0x010)  // End of Interrupt Register
#define GICC_RPR (gicBase->gic_base_cpuif + 0x014)   // Running Priority Register
#define GICC_HPPIR (gicBase->gic_base_cpuif + 0x018) // Highest Priority Pending Interrupt Register

#define GICC_ABPR (gicBase->gic_base_cpuif + 0x01C)   // Aliased Binary Point Register
#define GICC_AIAR (gicBase->gic_base_cpuif + 0x020)   // Aliased Interrupt Acknowledge Register
#define GICC_AEOIR (gicBase->gic_base_cpuif + 0x024)  // Aliased End of Interrupt Register
#define GICC_AHPPIR (gicBase->gic_base_cpuif + 0x028) // Aliased Highest Priority Pending Interrupt Register

#define GICC_APR(n) (gicBase->gic_base_cpuif + 0x0D0 + (n) * 4)   // Active Priority Register
#define GICC_NSAPR(n) (gicBase->gic_base_cpuif + 0x0E0 + (n) * 4) // Non-secure Active Priority Register
#define GICC_IIDR (gicBase->gic_base_cpuif + 0x0FC)               // CPU Interface Implementer Identification Register
#define GICC_DIR (gicBase->gic_base_cpuif + 0x1000)               // Deactivate Interrupt Register

/* Distributor */
#define GICD_CTLR (gicBase->gic_base_distributor + 0x000)                    // Distributor Control Register
#define GICD_TYPER (gicBase->gic_base_distributor + 0x004)                   // Interrupt Controller Type Register
#define GICD_IIDR (gicBase->gic_base_distributor + 0x008)                    // Distributor Implementer ID Register
#define GICD_IGROUPR(n) (gicBase->gic_base_distributor + 0x080 + (n) * 4)    // Interrupt Group Registers
#define GICD_ISENABLER(n) (gicBase->gic_base_distributor + 0x100 + (n) * 4)  // Interrupt Set-Enable Registers
#define GICD_ICENABLER(n) (gicBase->gic_base_distributor + 0x180 + (n) * 4)  // Interrupt Clear-Enable Registers
#define GICD_ISPENDR(n) (gicBase->gic_base_distributor + 0x200 + (n) * 4)    // Interrupt Set-Pending Registers
#define GICD_ICPENDR(n) (gicBase->gic_base_distributor + 0x280 + (n) * 4)    // Interrupt Clear-Pending Registers
#define GICD_ISACTIVER(n) (gicBase->gic_base_distributor + 0x300 + (n) * 4)  // Interrupt Set-Active Registers
#define GICD_ICACTIVER(n) (gicBase->gic_base_distributor + 0x380 + (n) * 4)  // Interrupt Clear-Active Registers
#define GICD_IPRIORITYR(n) (gicBase->gic_base_distributor + 0x400 + (n) * 4) // Interrupt Priority Registers
#define GICD_ITARGETSR(n) (gicBase->gic_base_distributor + 0x800 + (n) * 4)  // Interrupt Processor Targets Registers
#define GICD_ICFGR(n) (gicBase->gic_base_distributor + 0xC00 + (n) * 4)      // Interrupt Configuration Registers
#define GICD_SPISR(n) (gicBase->gic_base_distributor + 0xD04 + (n) * 4)      // Shared Peripheral Interrupt Status Registers
#define GICD_COMPONENT_ID (gicBase->gic_base_distributor + 0xFF0)            // Component ID Register
#define GICD_PERIPHERAL_ID (gicBase->gic_base_distributor + 0xFE0)           // Peripheral ID Register
// TODO SGIR(n)
// TODO CPENDSGIR(n)
// TODO SPENDSGIR(n)

/* API function prototypes */
LONG AddIntServerEx(ULONG irq asm("d0"), UBYTE priority asm("d1"), BOOL edge asm("d2"), struct Interrupt *interrupt asm("a1"), struct GIC_Base *gicBase asm("a6"));
LONG RemIntServerEx(ULONG irq asm("d0"), struct Interrupt *interrupt asm("a1"), struct GIC_Base *gicBase asm("a6"));
LONG GetIntStatus(ULONG irq asm("d0"), BOOL *pending asm("a1"), BOOL *active asm("a2"), BOOL *enabled asm("a3"), struct GIC_Base *gicBase asm("a6"));
LONG EnableInt(ULONG irq asm("d0"), struct GIC_Base *gicBase asm("a6"));
LONG DisableInt(ULONG irq asm("d0"), struct GIC_Base *gicBase asm("a6"));
LONG SetIntPriority(ULONG irq asm("d0"), UBYTE priority asm("d1"), struct GIC_Base *gicBase asm("a6"));
LONG GetIntPriority(ULONG irq asm("d0"), struct GIC_Base *gicBase asm("a6"));
LONG SetIntTriggerEdge(ULONG irq asm("d0"), struct GIC_Base *gicBase asm("a6"));
LONG SetIntTriggerLevel(ULONG irq asm("d0"), struct GIC_Base *gicBase asm("a6"));
LONG RouteIntToCpu(ULONG irq asm("d0"), UBYTE cpu asm("d1"), struct GIC_Base *gicBase asm("a6"));
LONG UnrouteIntFromCpu(ULONG irq asm("d0"), UBYTE cpu asm("d1"), struct GIC_Base *gicBase asm("a6"));
LONG QueryIntRoute(ULONG irq asm("d0"), struct GIC_Base *gicBase asm("a6"));
LONG SetIntPending(ULONG irq asm("d0"), struct GIC_Base *gicBase asm("a6"));
LONG ClearIntPending(ULONG irq asm("d0"), struct GIC_Base *gicBase asm("a6"));
LONG SetIntActive(ULONG irq asm("d0"), struct GIC_Base *gicBase asm("a6"));
LONG ClearIntActive(ULONG irq asm("d0"), struct GIC_Base *gicBase asm("a6"));
LONG SetPriorityMask(UBYTE mask asm("d0"), struct GIC_Base *gicBase asm("a6"));
LONG GetPriorityMask(struct GIC_Base *gicBase asm("a6"));
LONG GetRunningPriority(struct GIC_Base *gicBase asm("a6"));
LONG GetHighestPending(struct GIC_Base *gicBase asm("a6"));
LONG GetControllerInfo(struct GICInfo *info asm("a1"), struct GIC_Base *gicBase asm("a6"));

/* Internal function prototypes and macros */
s32 gic400_init(struct GIC_Base *gicBase);
void gic400_shutdown(struct GIC_Base *gicBase);

#define gicc_set_ctlr(ctlr_value) mmio_write32((ctlr_value), GICC_CTLR)
#define gicc_get_ctlr() mmio_read32(GICC_CTLR)
#define gicc_set_priority_mask(priority_value) mmio_write32((priority_value), GICC_PMR)
#define gicc_acknowledge_interrupt() mmio_read32(GICC_IAR)
#define gicc_end_interrupt(irq_value) mmio_write32((irq_value), GICC_EOIR)
#define gicc_deactivate_interrupt(irq_value) mmio_write32((irq_value), GICC_DIR)
#define gicc_get_running_priority() (mmio_read32(GICC_RPR) & 0xFF)
#define gicc_get_highest_pending() (mmio_read32(GICC_HPPIR) & 0x3FF)

#ifdef TRACE
static inline void gicc_print_info(u32 gicc_iidr)
{
    KprintfT("[gic] Controller: Implementer=0x%03lx, Revision=%ld, Architecture=%ld, ProductID=0x%03lx\n",
            GICC_IIDR_IMPLEMENTER(gicc_iidr),
            GICC_IIDR_REVISION(gicc_iidr),
            GICC_IIDR_ARCHITECTURE(gicc_iidr),
            GICC_IIDR_PRODUCT_ID(gicc_iidr));
}

static inline void gicc_log_ctlr(CONST_STRPTR label, u32 ctlr)
{
    KprintfT("[gic] %s GICC_CTLR=0x%08lx: enable_grp1=%ld, fiq_bypass_dis_grp1=%ld, irq_bypass_dis_grp1=%ld, eoi_mode_ns=%ld\n",
            label,
            ctlr,
            GICC_CTLR_FLAG(ctlr, GICC_CTLR_ENABLE_GRP1),
            GICC_CTLR_FLAG(ctlr, GICC_CTLR_FIQ_BYPASS_DIS_GRP1),
            GICC_CTLR_FLAG(ctlr, GICC_CTLR_IRQ_BYPASS_DIS_GRP1),
            GICC_CTLR_FLAG(ctlr, GICC_CTLR_EOI_MODE_NS));
}
#endif /* TRACE (gicc_print_info / gicc_log_ctlr) */

static inline void gicc_get_priority_mask(struct GIC_Base *gicBase, u8 *priority)
{
    if (!gicBase || !priority)
        return;

    *priority = mmio_read32(GICC_PMR) & 0xFF;
}

#ifdef TRACE
void gicd_print_info(struct GIC_Base *gicBase);
#endif
void gicd_enable(struct GIC_Base *gicBase);
void gicd_disable(struct GIC_Base *gicBase);
BOOL gicd_get_irq_status(struct GIC_Base *gicBase, u32 irq);
BOOL gicd_is_pending(struct GIC_Base *gicBase, u32 irq);
void gicd_set_pending(struct GIC_Base *gicBase, u32 irq);
void gicd_clear_pending(struct GIC_Base *gicBase, u32 irq);
BOOL gicd_is_active(struct GIC_Base *gicBase, u32 irq);
BOOL gicd_is_enabled(struct GIC_Base *gicBase, u32 irq);
void gicd_enable_irq(struct GIC_Base *gicBase, u32 irq);
void gicd_disable_irq(struct GIC_Base *gicBase, u32 irq);
u8 gicd_get_priority(struct GIC_Base *gicBase, u32 irq);
void gicd_set_priority(struct GIC_Base *gicBase, u32 irq, u8 priority);
BOOL gicd_is_cpu_enabled(struct GIC_Base *gicBase, u32 irq, u8 cpu);
void gicd_set_cpu(struct GIC_Base *gicBase, u32 irq, u8 cpu, BOOL enable);
void gicd_set_trigger(struct GIC_Base *gicBase, u32 irq, BOOL edge);
void gicd_set_active(struct GIC_Base *gicBase, u32 irq);
void gicd_clear_active(struct GIC_Base *gicBase, u32 irq);
u8 gicd_get_cpu_mask(struct GIC_Base *gicBase, u32 irq);

#endif /* _GIC400_PRIVATE_H */
