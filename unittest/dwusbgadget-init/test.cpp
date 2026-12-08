// SPDX-License-Identifier: GPL-3.0-or-later
#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <unordered_map>

using u8 = uint8_t;
using u16 = uint16_t;
using u32 = uint32_t;
using boolean = bool;
#define TRUE true
#define FALSE false
#define LOGPANIC(...) assert (false && "LOGPANIC")
#define ASSERT_STATIC(expr) static_assert (expr, #expr)
#define DESCRIPTOR_DEVICE 1

struct CTimer
{
	static CTimer *Get (void) { static CTimer t; return &t; }
	void MsDelay (unsigned) {}
};

// Minimal DWC2 register addresses and bitfields matching include/circle/usb/dwhci.h.
constexpr u32 ARM_USB_POWER = 0xE00U;
constexpr u32 DWHCI_CORE_AHB_CFG = 0x008U;
constexpr u32 DWHCI_CORE_AHB_CFG_GLOBALINT_MASK = 1U << 0;
constexpr u32 DWHCI_CORE_RESET = 0x010U;
constexpr u32 DWHCI_CORE_RESET_IN_TOKEN_QUEUE_FLUSH = 1U << 6;
constexpr u32 DWHCI_CORE_INT_STAT = 0x014U;
constexpr u32 DWHCI_CORE_INT_STAT_GLOBAL_OUT_NAK_EFF = 1U << 7;
constexpr u32 DWHCI_CORE_RX_FIFO_SIZ = 0x024U;
constexpr u32 DWHCI_CORE_NPER_TX_FIFO_SIZ = 0x028U;
constexpr u32 DWHCI_CORE_DFIFO_CFG = 0x05CU;
constexpr unsigned DWHCI_CORE_DFIFO_CFG_FIFO_CFG__SHIFT = 0U;
constexpr unsigned DWHCI_CORE_DFIFO_CFG_EPINFO_BASE__SHIFT = 16U;
constexpr u32 DWHCI_CORE_DEV_TX_FIFO (unsigned i) { return 0x104U + i * 4U; }
constexpr u32 DWHCI_DEV_CFG = 0x800U;
constexpr u32 DWHCI_DEV_CFG_DEV_SPEED__MASK = 3U;
constexpr unsigned DWHCI_DEV_CFG_DEV_SPEED__SHIFT = 0U;
constexpr u32 DWHCI_DEV_CFG_DEV_SPEED_HS = 0U;
constexpr u32 DWHCI_DEV_CFG_DEV_SPEED_FS = 1U;
constexpr u32 DWHCI_DEV_CTRL = 0x804U;
constexpr u32 DWHCI_DEV_CTRL_SOFT_DISCONNECT = 1U << 1;
constexpr u32 DWHCI_DEV_CTRL_SET_GLOBAL_OUT_NAK = 1U << 9;
constexpr u32 DWHCI_DEV_CTRL_CLEAR_GLOBAL_OUT_NAK = 1U << 10;
constexpr u32 DWHCI_DEV_EACH_EP_INT = 0x838U;
constexpr u32 DWHCI_DEV_EACH_EP_INT_MASK = 0x83CU;
constexpr u32 DWHCI_DEV_EACH_IN_EP_INT_MASK (unsigned i) { return 0x840U + i * 4U; }
constexpr u32 DWHCI_DEV_EACH_OUT_EP_INT_MASK (unsigned i) { return 0x880U + i * 4U; }
constexpr u32 DWHCI_DEV_IN_EP_COMMON_INT_MASK = 0x810U;
constexpr u32 DWHCI_DEV_IN_EP_COMMON_INT_MASK_FIFO_UNDERRUN = 1U << 8;
constexpr u32 DWHCI_DEV_IN_EP_CTRL (unsigned i) { return 0x900U + i * 0x20U; }
constexpr u32 DWHCI_DEV_IN_EP_INT (unsigned i) { return 0x908U + i * 0x20U; }
constexpr u32 DWHCI_DEV_IN_EP_XFER_SIZ (unsigned i) { return 0x910U + i * 0x20U; }
constexpr u32 DWHCI_DEV_IN_EP_DMA_ADDR (unsigned i) { return 0x914U + i * 0x20U; }
constexpr u32 DWHCI_DEV_OUT_EP_CTRL (unsigned i) { return 0xB00U + i * 0x20U; }
constexpr u32 DWHCI_DEV_OUT_EP_INT (unsigned i) { return 0xB08U + i * 0x20U; }
constexpr u32 DWHCI_DEV_OUT_EP_XFER_SIZ (unsigned i) { return 0xB10U + i * 0x20U; }
constexpr u32 DWHCI_DEV_OUT_EP_DMA_ADDR (unsigned i) { return 0xB14U + i * 0x20U; }
constexpr u32 DWHCI_DEV_EP_CTRL_SET_NAK = 1U << 27;
constexpr u32 DWHCI_DEV_EP_CTRL_EP_DISABLE = 1U << 30;
constexpr u32 DWHCI_DEV_EP_CTRL_EP_ENABLE = 1U << 31;
constexpr u32 DWHCI_DEV_OUT_EP_INT_EP_DISABLED = 1U << 1;

constexpr unsigned RX_FIFO_SIZE = 256U;
constexpr unsigned NPER_TX_FIFO_SIZE = 64U;
constexpr unsigned DEDICATED_TX_FIFO_SIZE = 128U;
constexpr unsigned TOTAL_FIFO_SIZE = 1024U;

static struct THW
{
	std::unordered_map<u32, u32> Regs;
	unsigned EachEPIntWrites = 0;
	u32 LastEachEPIntWrite = 0;
	unsigned EachEPIntMaskWrites = 0;
	u32 LastEachEPIntMaskWrite = 0xFFFFFFFFU;
	unsigned OutEPDisableWrites[8] {};
	bool SawSetGlobalOutNakWithPreservedBits = false;
	bool SawClearGlobalOutNakWithPreservedBits = false;
	bool IrqDisabledAtOnSuspend = false;
	bool IrqDisabledAtDeleteEP0 = false;
	bool IrqEnabledAfterPnP = false;
	unsigned OnSuspendCalls = 0;
	unsigned DeleteEP0Calls = 0;
	unsigned InitCoreCalls = 0;
	unsigned AddEndpointsCalls = 0;
} g_HW;

static void PeripheralEntry (void) {}
static void PeripheralExit (void) {}

class CDWHCIRegister
{
public:
	CDWHCIRegister (u32 nAddr, u32 nValue = 0) : m_nAddr (nAddr), m_nValue (nValue) {}
	u32 Read (void)
	{
		auto it = g_HW.Regs.find (m_nAddr);
		m_nValue = (it != g_HW.Regs.end ()) ? it->second : 0U;
		return m_nValue;
	}
	void Write (void)
	{
		if (m_nAddr == DWHCI_DEV_EACH_EP_INT)
		{
			++g_HW.EachEPIntWrites;
			g_HW.LastEachEPIntWrite = m_nValue;
		}
		else if (m_nAddr == DWHCI_DEV_EACH_EP_INT_MASK)
		{
			++g_HW.EachEPIntMaskWrites;
			g_HW.LastEachEPIntMaskWrite = m_nValue;
		}
		else if (m_nAddr == DWHCI_DEV_CTRL)
		{
			if ((m_nValue & DWHCI_DEV_CTRL_SET_GLOBAL_OUT_NAK)
			    && (m_nValue & DWHCI_DEV_CTRL_SOFT_DISCONNECT))
			{
				g_HW.SawSetGlobalOutNakWithPreservedBits = true;
			}
			if ((m_nValue & DWHCI_DEV_CTRL_CLEAR_GLOBAL_OUT_NAK)
			    && (m_nValue & DWHCI_DEV_CTRL_SOFT_DISCONNECT))
			{
				g_HW.SawClearGlobalOutNakWithPreservedBits = true;
			}
			// Simulate write-only strobe bits clearing while preserving SOFT_DISCONNECT.
			m_nValue &= ~(DWHCI_DEV_CTRL_SET_GLOBAL_OUT_NAK
				      | DWHCI_DEV_CTRL_CLEAR_GLOBAL_OUT_NAK);
		}
		else if (m_nAddr >= DWHCI_DEV_OUT_EP_CTRL (0)
			 && m_nAddr <= DWHCI_DEV_OUT_EP_CTRL (7)
			 && ((m_nAddr - DWHCI_DEV_OUT_EP_CTRL (0)) % 0x20U) == 0)
		{
			unsigned ep = (m_nAddr - DWHCI_DEV_OUT_EP_CTRL (0)) / 0x20U;
			if (m_nValue & DWHCI_DEV_EP_CTRL_EP_DISABLE)
			{
				++g_HW.OutEPDisableWrites[ep];
			}
		}
		g_HW.Regs[m_nAddr] = m_nValue;
	}
	void Set (u32 nVal) { m_nValue = nVal; }
	void Or (u32 nMask) { m_nValue |= nMask; }
	void And (u32 nMask) { m_nValue &= nMask; }
	void ClearAll (void) { m_nValue = 0; }
	u32 Get (void) const { return m_nValue; }

private:
	u32 m_nAddr;
	u32 m_nValue;
};

struct TUSBDeviceDescriptor { u8 bMaxPacketSize0; };

class CDWUSBGadget;
class CDWUSBGadgetEndpoint
{
public:
	virtual ~CDWUSBGadgetEndpoint (void)
	{
		g_HW.IrqDisabledAtDeleteEP0 =
			(g_HW.Regs[DWHCI_CORE_AHB_CFG] & DWHCI_CORE_AHB_CFG_GLOBALINT_MASK) == 0;
		++g_HW.DeleteEP0Calls;
	}
};

class CDWUSBGadgetEndpoint0 : public CDWUSBGadgetEndpoint
{
public:
	CDWUSBGadgetEndpoint0 (unsigned, CDWUSBGadget *pGadget);
};

class CDWUSBGadget
{
public:
	enum TPnPEvent { PnPEventSuspend, PnPEventConfigured, PnPEventUnknown };
	enum TState { StateSuspended, StateConfigured };
	enum TDeviceSpeed { HighSpeed, FullSpeed };
	static constexpr unsigned NumberOfInEPs = 3;
	static constexpr unsigned NumberOfOutEPs = 3;
	static constexpr unsigned RxFifoSize = 256;
	static constexpr unsigned TxFifoSize = 128;

	boolean UpdatePlugAndPlay (void);
	void InitCoreDevice (void);

	boolean m_bPnPEvent[PnPEventUnknown] {};
	CDWUSBGadgetEndpoint *m_pEP[8] {};
	TState m_State = StateConfigured;
	TDeviceSpeed m_DeviceSpeed = FullSpeed;
	TUSBDeviceDescriptor m_DevDesc {64};

private:
	const void *GetDescriptor (u16, u16, size_t *pLen) { *pLen = sizeof m_DevDesc; return &m_DevDesc; }
	void OnSuspend (void)
	{
		g_HW.IrqDisabledAtOnSuspend =
			(g_HW.Regs[DWHCI_CORE_AHB_CFG] & DWHCI_CORE_AHB_CFG_GLOBALINT_MASK) == 0;
		++g_HW.OnSuspendCalls;
	}
	boolean InitCore (void) { ++g_HW.InitCoreCalls; return TRUE; }
	void AddEndpoints (void) { ++g_HW.AddEndpointsCalls; }
	void CreateDevice (void) {}
	boolean FlushTxFIFO (unsigned, unsigned = 10) { return TRUE; }
	void FlushRxFIFO (void) {}
	void EnableDeviceInterrupts (void) {}
	boolean WaitForBit (CDWHCIRegister *, u32, boolean, unsigned) { return TRUE; }
};

CDWUSBGadgetEndpoint0::CDWUSBGadgetEndpoint0 (unsigned, CDWUSBGadget *pGadget)
{
	pGadget->m_pEP[0] = this;
}

#include "pnp.inc"
#include "initcoredevice.inc"

int main (void)
{
	// 1. UpdatePlugAndPlay(PnPEventSuspend) disables global USB IRQ before OnSuspend/delete EP0.
	g_HW = THW {};
	g_HW.Regs[DWHCI_CORE_AHB_CFG] = DWHCI_CORE_AHB_CFG_GLOBALINT_MASK;
	CDWUSBGadget Gadget;
	Gadget.m_pEP[0] = new CDWUSBGadgetEndpoint ();
	Gadget.m_bPnPEvent[CDWUSBGadget::PnPEventSuspend] = TRUE;

	assert (Gadget.UpdatePlugAndPlay ());
	assert (g_HW.OnSuspendCalls == 1);
	assert (g_HW.DeleteEP0Calls == 1);
	assert (g_HW.IrqDisabledAtOnSuspend);
	assert (g_HW.IrqDisabledAtDeleteEP0);
	assert (g_HW.InitCoreCalls == 1);
	assert (g_HW.AddEndpointsCalls == 1);
	assert ((g_HW.Regs[DWHCI_CORE_AHB_CFG] & DWHCI_CORE_AHB_CFG_GLOBALINT_MASK) != 0);
	delete Gadget.m_pEP[0];
	Gadget.m_pEP[0] = nullptr;

	// 2. InitCoreDevice() clears DEACHINTMSK (+0x03C), preserves DCTL bits, and does not
	//    issue duplicate EP_DISABLE writes on enabled OUT endpoints.
	g_HW = THW {};
	g_HW.Regs[DWHCI_DEV_EACH_EP_INT_MASK] = 0xFFFFFFFFU;
	g_HW.Regs[DWHCI_DEV_CTRL] = DWHCI_DEV_CTRL_SOFT_DISCONNECT;
	g_HW.Regs[DWHCI_DEV_OUT_EP_CTRL (1)] = DWHCI_DEV_EP_CTRL_EP_ENABLE;

	Gadget.InitCoreDevice ();
	assert (g_HW.EachEPIntWrites == 1 && g_HW.LastEachEPIntWrite == ~0U);
	assert (g_HW.EachEPIntMaskWrites == 1 && g_HW.LastEachEPIntMaskWrite == 0U);
	assert (g_HW.SawSetGlobalOutNakWithPreservedBits);
	assert (g_HW.SawClearGlobalOutNakWithPreservedBits);
	assert ((g_HW.Regs[DWHCI_DEV_CTRL] & DWHCI_DEV_CTRL_SOFT_DISCONNECT) != 0);
	assert (g_HW.OutEPDisableWrites[1] == 1);
	assert (g_HW.OutEPDisableWrites[0] == 0 && g_HW.OutEPDisableWrites[2] == 0);

	puts ("PASS CDWUSBGadget suspend IRQ ordering and InitCoreDevice register fixes");
	return 0;
}
