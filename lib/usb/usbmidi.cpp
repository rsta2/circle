//
// usbmidi.c
//
// Ported from the USPi driver which is:
// 	Copyright (C) 2016  J. Otto <joshua.t.otto@gmail.com>
//
// Circle - A C++ bare metal environment for Raspberry Pi
// Copyright (C) 2017-2026  R. Stange <rsta2@gmx.net>
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with this program.  If not, see <http://www.gnu.org/licenses/>.

// Refer to "Universal Serial Bus Device Class Specification for MIDI Devices"

#include <circle/usb/usbmidi.h>
#include <circle/devicenameservice.h>
#include <circle/logger.h>
#include <circle/debug.h>
#include <circle/util.h>
#include <assert.h>

static const char FromMIDI[] = "umidi";
static const char DevicePrefix[] = "umidi";

CNumberPool CUSBMIDIDevice::s_DeviceNumberPool (1);

// This handy table from the Linux driver encodes the mapping between MIDI
// packet Code Index Number values and encapsulated packet lengths.
static const unsigned cin_to_length[] = {
	0, 0, 2, 3, 3, 1, 2, 3, 3, 3, 3, 3, 2, 2, 3, 1
};

#ifdef USB_MIDI_CHECK_INCOMING

static inline boolean IsMIDIDataByte (u8 uchByte)
{
	return uchByte < 0x80;
}

static boolean IsValidEventPacket (const u8 *pPacket)
{
	assert (pPacket != 0);

	u8 nCIN = pPacket[0] & 0x0F;
	if (cin_to_length[nCIN] == 0)
	{
		return FALSE;
	}

	switch (nCIN)
	{
	case 0x2:	// 2-byte system common
		return    (pPacket[1] == 0xF1 || pPacket[1] == 0xF3)
		       && IsMIDIDataByte (pPacket[2]);

	case 0x3:	// 3-byte system common
		return    pPacket[1] == 0xF2
		       && IsMIDIDataByte (pPacket[2])
		       && IsMIDIDataByte (pPacket[3]);

	case 0x8:	// note off
	case 0x9:	// note on
	case 0xA:	// poly key pressure
	case 0xB:	// control change
	case 0xE:	// pitch bend
		return    (pPacket[1] >> 4) == nCIN
		       && IsMIDIDataByte (pPacket[2])
		       && IsMIDIDataByte (pPacket[3]);

	case 0xC:	// program change
	case 0xD:	// channel pressure
		return    (pPacket[1] >> 4) == nCIN
		       && IsMIDIDataByte (pPacket[2]);

	default:
		return TRUE;
	}
}

#endif

CUSBMIDIDevice::CUSBMIDIDevice (CDevice *pParent)
:	CDevice (pParent),
	m_pPacketHandler (0),
	m_pSendEventsHandler (0),
	m_bAllSoundOff (FALSE),
	m_nDeviceNumber (s_DeviceNumberPool.AllocateNumber (TRUE, FromMIDI))
{
	CDeviceNameService::Get ()->AddDevice (DevicePrefix, m_nDeviceNumber, this, FALSE);
}

CUSBMIDIDevice::~CUSBMIDIDevice (void)
{
	CDeviceNameService::Get ()->RemoveDevice (DevicePrefix, m_nDeviceNumber, FALSE);

	s_DeviceNumberPool.FreeNumber (m_nDeviceNumber);
}

static void ProxyHandler (unsigned nCable, u8 *pPacket, unsigned nLength,
			  unsigned nDevice, void *pParam)
{
	assert (pParam);
	((TMIDIPacketHandler *) pParam) (nCable, pPacket, nLength);
}

void CUSBMIDIDevice::RegisterPacketHandler (TMIDIPacketHandler *pPacketHandler)
{
	assert (pPacketHandler);
	RegisterPacketHandler (ProxyHandler, (void *) pPacketHandler);
}

void CUSBMIDIDevice::RegisterPacketHandler (TMIDIPacketHandlerEx *pPacketHandler, void *pParam)
{
	m_pPacketHandlerParam = pParam;

	assert (m_pPacketHandler == 0);
	m_pPacketHandler = pPacketHandler;
	assert (m_pPacketHandler != 0);
}

boolean CUSBMIDIDevice::SendEventPackets (const u8 *pData, unsigned nLength)
{
	if (   !m_pSendEventsHandler
	    || !pData
	    || nLength == 0
	    || (nLength % EventPacketSize) != 0)
	{
		return FALSE;
	}

	return (*m_pSendEventsHandler) (pData, nLength, m_pSendEventsParam);
}

boolean CUSBMIDIDevice::SendPlainMIDI (unsigned nCable, const u8 *pData, unsigned nLength,
				       unsigned nChunkSize)
{
	assert (nCable <= 15);
	assert (pData != 0);
	assert (nLength > 0);
	assert (nChunkSize % 4 == 0);

	if (   nCable > 15
	    || pData == 0
	    || nLength == 0
	    || (nChunkSize % EventPacketSize) != 0)
	{
		return FALSE;
	}

	u8 StackBuffer[256];
	u8 *pHeapBuffer = nullptr;
	u8 *pBufferStart = StackBuffer;
	size_t nBufferSize = static_cast<size_t> (nLength) * EventPacketSize;	// worst case
	if (nBufferSize > sizeof (StackBuffer))
	{
		pHeapBuffer = new u8[nBufferSize];
		if (!pHeapBuffer)
		{
			return FALSE;
		}
		pBufferStart = pHeapBuffer;
	}

	size_t nBufferValid = 0;
	u8 *pBuffer = pBufferStart;

	unsigned nState = 0;
	unsigned nPacketLength = 0;
	u8 *pSysExStart = 0;
	while (nLength--)
	{
		u8 uchByte = *pData++;
		switch (nState)
		{
		case 0:					// handle MIDI status code
			if (uchByte < 0x80)		// data byte where status expected
			{
				CLogger::Get ()->Write (FromMIDI, LogWarning,
							"Invalid MIDI status byte (0x%X)",
							(unsigned) uchByte);
				delete [] pHeapBuffer;
				return FALSE;
			}
			else if (uchByte < 0xF0)	// channel voice message
			{
				*pBuffer++ = (nCable << 4) | (uchByte >> 4);
				nBufferValid++;
				nPacketLength = cin_to_length[uchByte >> 4];
				nState = 1;
			}
			else				// system common / real-time messages
			{
				switch (uchByte)
				{
				case 0xF0:		// sysex
					pSysExStart = pBuffer;
					*pBuffer++ = (nCable << 4) | 4;
					nBufferValid++;
					nPacketLength = 0;
					nState = 2;
					goto StateSysEx;

				case 0xF1:		// time code
				case 0xF3:		// song select
					*pBuffer++ = (nCable << 4) | 2;
					nBufferValid++;
					nPacketLength = 2;
					nState = 1;
					break;

				case 0xF2:		// song position pointer
					*pBuffer++ = (nCable << 4) | 3;
					nBufferValid++;
					nPacketLength = 3;
					nState = 1;
					break;

				case 0xF6:		// tune request
					*pBuffer++ = (nCable << 4) | 5;
					nBufferValid++;
					nPacketLength = 1;
					nState = 1;
					break;

				case 0xF8:		// timing clock
				case 0xFA:		// start
				case 0xFB:		// continue
				case 0xFC:		// stop
				case 0xFE:		// active sensing
				case 0xFF:		// reset
					*pBuffer++ = (nCable << 4) | 0xF;
					nBufferValid++;
					nPacketLength = 1;
					nState = 1;
					break;

				default:
					CLogger::Get ()->Write (FromMIDI, LogWarning,
								"Unsupported MIDI status code (0x%X)",
								(unsigned) uchByte);
					delete [] pHeapBuffer;
					return FALSE;
				}
			}
			// fall through

		case 1:					// copy MIDI data bytes
			*pBuffer++ = uchByte;
			nBufferValid++;
			if (--nPacketLength == 0)
			{
				while ((nBufferValid & 3) != 0)		// padding
				{
					*pBuffer++ = 0;
					nBufferValid++;
				}

				nState = 0;
			}
			break;

		StateSysEx:				// handle sysex message
		case 2:
			if (nPacketLength == 3)		// current event packet full?
			{
				pSysExStart = pBuffer;	// start next packet
				*pBuffer++ = (nCable << 4) | 4;
				nBufferValid++;
				nPacketLength = 0;
			}

			*pBuffer++ = uchByte;		// copy sysex data bytes
			nBufferValid++;
			nPacketLength++;

			if (uchByte == 0xF7)		// end of sysex message?
			{
				*pSysExStart = (nCable << 4) | (nPacketLength + 4);	// set CIN

				while (nPacketLength++ < 3)	// padding
				{
					*pBuffer++ = 0;
					nBufferValid++;
				}

				nState = 0;
			}
			break;

		default:
			assert (0);
			break;
		}
	}

	if (nState != 0)
	{
		CLogger::Get ()->Write (FromMIDI, LogWarning, "Incomplete MIDI message");
		delete [] pHeapBuffer;

		return FALSE;
	}

	//debug_hexdump (pBufferStart, nBufferValid, FromMIDI);

	boolean bResult = TRUE;
	if (nChunkSize == 0)
	{
		bResult = SendEventPackets (pBufferStart, nBufferValid);
	}
	else
	{
		for (pBuffer = pBufferStart; nBufferValid > 0; pBuffer += nChunkSize, nBufferValid -= nChunkSize)
		{
			if (nChunkSize > nBufferValid)
			{
				nChunkSize = nBufferValid;
			}

			if (!SendEventPackets (pBuffer, nChunkSize))
			{
				bResult = FALSE;
				break;
			}
		}
	}

	delete [] pHeapBuffer;

	return bResult;
}

void CUSBMIDIDevice::SetAllSoundOffOnUSBError (boolean bEnable)
{
	m_bAllSoundOff = bEnable;
}

boolean CUSBMIDIDevice::CallPacketHandler (u8 *pData, unsigned nLength)
{
	assert (pData);
	assert (nLength % EventPacketSize == 0);

	boolean bResult = FALSE;

	u8 *pEnd = pData + nLength;
	for (u8 *pPacket = pData; pPacket < pEnd; pPacket += EventPacketSize)
	{
		// Ignore packets with reserved CIN 0 or 1 (length 0), including
		// Cable Number == Code Index Number == 0 padding packets.
		unsigned nPacketLength = cin_to_length[pPacket[0] & 0x0F];
		if (   nPacketLength != 0
#ifdef USB_MIDI_CHECK_INCOMING
		    && IsValidEventPacket (pPacket)
#endif
		   )
		{
			if (m_pPacketHandler != 0)
			{
				unsigned nCable = pPacket[0] >> 4;
				(*m_pPacketHandler) (nCable, pPacket+1, nPacketLength,
						     m_nDeviceNumber, m_pPacketHandlerParam);
			}

			bResult = TRUE;
		}
	}

	return bResult;
}

void CUSBMIDIDevice::RegisterSendEventsHandler (TSendEventsHandler *pHandler, void *pParam)
{
	m_pSendEventsParam = pParam;

	assert (!m_pSendEventsHandler);
	m_pSendEventsHandler = pHandler;
	assert (m_pSendEventsHandler);
}

boolean CUSBMIDIDevice::GetAllSoundOffOnUSBError (void) const
{
	return m_bAllSoundOff;
}
