// SPDX-License-Identifier: MPL-2.0 OR GPL-2.0+

#include <exec/memory.h>
#include <exec/resident.h>

#include <gic400_private.h>

LONG __attribute__((used, section(".text.entry"))) doNotExecute(void);
LONG __attribute__((used, section(".text.entry"))) doNotExecute(void)
{
    return -1;
}

extern const UBYTE endOfCode;
static const char libraryName[] = LIBRARY_NAME;
static const char libraryIdString[] = LIBRARY_IDSTRING;
static const APTR initTable[4];

const struct Resident gicResident __attribute__((used, section(".text.modhdr"))) = {
    RTC_MATCHWORD,
    (struct Resident *)&gicResident,
    (APTR)&endOfCode,
    RTF_AUTOINIT | RTF_COLDSTART,
    LIBRARY_VERSION,
    NT_LIBRARY,
    LIBRARY_PRIORITY,
    (APTR)&libraryName,
    (APTR)&libraryIdString,
    (APTR)initTable,
};

/**
 * LibExpunge() - Refuse to leave memory.
 * @gicBase: library base (A6).
 *
 * The library never leaves memory, open or not. A low-memory flush (Avail FLUSH) calls
 * this for every library that has no openers, Emu68's own copy included when no driver
 * has it open. The GIC is shared with Emu68, which switches the distributor on at boot
 * and takes interrupts of its own through it, so tearing it down here would stop those
 * as well as every driver's (GH #17). Nor could Emu68's copy come back: Emu68 starts it
 * directly, not through exec's list of ROM modules, so a later OpenLibrary() would only
 * look in LIBS:. On a board where this library owned the GIC alone, an expunge would
 * call gic400_shutdown().
 *
 * Return: 0, nothing to unload.
 */
static ULONG LibExpunge(struct GIC_Base *gicBase asm("a6"))
{
    (void)gicBase;
    return 0;
}

/**
 * freeLibraryBase() - Give back the memory MakeLibrary() allocated for a base.
 * @gicBase: the base. The block holds the function table below it and the data above.
 */
static void freeLibraryBase(struct GIC_Base *gicBase)
{
    struct ExecBase *SysBase = gicBase->sysBase;
    ULONG size = (ULONG)gicBase->libNode.lib_NegSize + gicBase->libNode.lib_PosSize;
    FreeMem((APTR)((ULONG)gicBase - gicBase->libNode.lib_NegSize), size);
}

/**
 * findOtherCopy() - Look for another gic400.library already in the system.
 * @SysBase: exec.library.
 *
 * Called from LibInit(), before exec adds this copy to its library list, so a node of
 * that name is always another copy: typically Emu68's own, when this one comes from a
 * Kickstart image or was started by hand. Each copy takes over the whole GIC (it
 * unroutes every line and installs a dispatcher of its own), so a second one must not
 * start.
 *
 * Return: the copy already in the list, or NULL.
 */
static struct Library *findOtherCopy(struct ExecBase *SysBase)
{
    Forbid();
    struct Library *other = (struct Library *)FindName(&SysBase->LibList, (CONST_STRPTR)libraryName);
    Permit();
    return other;
}

/**
 * LibInit() - Set up the library and take over the GIC.
 * @base: the base MakeLibrary() built (D0).
 * @seglist: the segment list, 0 for a copy in ROM (A0).
 * @SysBase: exec.library (A6).
 *
 * Return: @base, or NULL when another copy is running or the GIC cannot be set up.
 */
static struct Library *LibInit(struct Library *base asm("d0"), ULONG seglist asm("a0"), struct ExecBase *SysBase asm("a6"))
{
    struct GIC_Base *gicBase = (struct GIC_Base *)base;

    gicBase->segList = seglist;
    gicBase->sysBase = SysBase;
    gicBase->libNode.lib_Revision = (UWORD)LIBRARY_REVISION;

    /* Check before touching the hardware: a second init would unroute every line of the
     * copy already running. */
    struct Library *other = findOtherCopy(SysBase);
    if (other != NULL)
    {
        Kprintf("[gic] %s: gic400.library %ld.%ld is already running, this copy does not start\n", __func__,
                (LONG)other->lib_Version, (LONG)other->lib_Revision);
        freeLibraryBase(gicBase);
        return NULL;
    }

    s32 res = gic400_init(gicBase);
    if (res != 0)
    {
        Kprintf("[gic] %s: Failed to initialize GIC-400 library\n", __func__);
        freeLibraryBase(gicBase);
        return NULL;
    }

    InitSemaphore(&gicBase->semaphore);

    return base;
}

/**
 * LibOpen() - Count an opener.
 * @version: the version asked for, already checked by exec (D0).
 * @gicBase: library base (A6).
 *
 * Return: @gicBase.
 */
static struct GIC_Base *LibOpen(ULONG version asm("d0"), struct GIC_Base *gicBase asm("a6"))
{
    (void)version;
    gicBase->libNode.lib_OpenCnt++;
    return gicBase;
}

/**
 * LibClose() - Count a closer. The library stays in memory (see LibExpunge()).
 * @gicBase: library base (A6).
 *
 * Return: 0, nothing to unload.
 */
static ULONG LibClose(struct GIC_Base *gicBase asm("a6"))
{
    gicBase->libNode.lib_OpenCnt--;
    return 0;
}

static ULONG LibNull(void)
{
    return 0;
}

static const APTR funcTable[] = {
    (APTR)LibOpen,
    (APTR)LibClose,
    (APTR)LibExpunge,
    (APTR)LibNull,
    (APTR)AddIntServerEx,
    (APTR)RemIntServerEx,
    (APTR)GetIntStatus,
    (APTR)EnableInt,
    (APTR)DisableInt,
    (APTR)SetIntPriority,
    (APTR)GetIntPriority,
    (APTR)SetIntTriggerEdge,
    (APTR)SetIntTriggerLevel,
    (APTR)RouteIntToCpu,
    (APTR)UnrouteIntFromCpu,
    (APTR)QueryIntRoute,
    (APTR)SetIntPending,
    (APTR)ClearIntPending,
    (APTR)SetIntActive,
    (APTR)ClearIntActive,
    (APTR)SetPriorityMask,
    (APTR)GetPriorityMask,
    (APTR)GetRunningPriority,
    (APTR)GetHighestPending,
    (APTR)GetControllerInfo,
    (APTR)-1};

static const APTR initTable[4] = {
    (APTR)sizeof(struct GIC_Base),
    (APTR)funcTable,
    NULL,
    (APTR)LibInit};
