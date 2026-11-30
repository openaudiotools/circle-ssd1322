//
// ssd1322display.cpp
//
// SSD1322 4-bit grayscale OLED driver for Circle (4-wire SPI)
// Copyright (C) 2026  Open Audio Tools contributors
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
//
#include <ssd1322/ssd1322display.h>
#include <circle/timer.h>
#include <circle/util.h>
#include <assert.h>

enum TSSD1322Command : u8
{
	EnableGrayScaleTable	= 0x00,
	SetColumnAddress	= 0x15,
	WriteRAM		= 0x5C,
	SetRowAddress		= 0x75,
	SetRemap		= 0xA0,
	SetStartLine		= 0xA1,
	SetDisplayOffset	= 0xA2,
	NormalDisplay		= 0xA6,
	SetFunctionSelect	= 0xAB,
	DisplayOff		= 0xAE,
	DisplayOn		= 0xAF,
	SetPhaseLength		= 0xB1,
	SetClockDivider		= 0xB3,
	DisplayEnhancementA	= 0xB4,
	SetGPIO			= 0xB5,
	SetSecondPrecharge	= 0xB6,
	SelectDefaultGrayTable	= 0xB9,
	SetPrechargeVoltage	= 0xBB,
	SetVCOMH		= 0xBE,
	SetContrastCurrent	= 0xC1,
	MasterContrast		= 0xC7,
	SetMuxRatio		= 0xCA,
	DisplayEnhancementB	= 0xD1,
	SetCommandLock		= 0xFD
};

CSSD1322Display::CSSD1322Display (CSPIMaster *pSPIMaster,
				  unsigned nDCPin, unsigned nResetPin,
				  unsigned nChipSelect, unsigned nClockSpeed,
				  unsigned nCPOL, unsigned nCPHA)
:	CDisplay (I8),
	m_pSPIMaster (pSPIMaster),
	m_nChipSelect (nChipSelect),
	m_nClockSpeed (nClockSpeed),
	m_nCPOL (nCPOL),
	m_nCPHA (nCPHA),
	m_DCPin (nDCPin, GPIOModeOutput),
	m_nColumnOffset (28),
	m_nRotation (0)
{
	assert (m_pSPIMaster != nullptr);

	m_ResetPin.AssignPin (nResetPin);
	m_ResetPin.SetMode (GPIOModeOutput, FALSE);

	memset (m_Framebuffer, 0, sizeof m_Framebuffer);
}

CSSD1322Display::~CSSD1322Display (void)
{
	Off ();
}

boolean CSSD1322Display::Initialize (void)
{
	HardwareReset ();

	// Remap byte 1: bit 4 = COM scan direction, bit 1 = nibble remap,
	// bit 2 = column address remap. Byte 2 = dual COM line mode.
	// TODO: the 180 degree value is unverified on hardware.
	const u8 ucRemap = m_nRotation == 180 ? 0x06 : 0x14;

	struct TInitStep
	{
		u8 Command;
		u8 nParams;
		u8 Params[2];
	};

	const TInitStep InitSequence[] =
	{
		{SetCommandLock,	 1, {0x12}},		// unlock
		{DisplayOff,		 0, {}},
		{SetClockDivider,	 1, {0x91}},
		{SetMuxRatio,		 1, {Height - 1}},
		{SetDisplayOffset,	 1, {0x00}},
		{SetStartLine,		 1, {0x00}},
		{SetRemap,		 2, {ucRemap, 0x11}},
		{SetGPIO,		 1, {0x00}},
		{SetFunctionSelect,	 1, {0x01}},		// internal VDD regulator
		{DisplayEnhancementA,	 2, {0xA0, 0xFD}},
		{SetContrastCurrent,	 1, {0x9F}},
		{MasterContrast,	 1, {0x0F}},
		{SelectDefaultGrayTable, 0, {}},
		{SetPhaseLength,	 1, {0xE2}},
		{DisplayEnhancementB,	 2, {0x82, 0x20}},
		{SetPrechargeVoltage,	 1, {0x1F}},
		{SetSecondPrecharge,	 1, {0x08}},
		{SetVCOMH,		 1, {0x07}},
		{NormalDisplay,		 0, {}},
	};

	for (const TInitStep &Step : InitSequence)
	{
		if (!WriteCommand (Step.Command, Step.Params, Step.nParams))
		{
			return FALSE;
		}
	}

	Clear ();

	return WriteCommand (DisplayOn);
}

void CSSD1322Display::On (void)
{
	WriteCommand (DisplayOn);
}

void CSSD1322Display::Off (void)
{
	WriteCommand (DisplayOff);
}

void CSSD1322Display::SetContrast (u8 ucContrast)
{
	WriteCommand (SetContrastCurrent, &ucContrast, 1);
}

void CSSD1322Display::Clear (TRawColor nColor)
{
	u8 ucByte = (nColor & 0x0F) * 0x11;
	memset (m_Framebuffer, ucByte, sizeof m_Framebuffer);

	Flush (0, Width - 1, 0, Height - 1);
}

void CSSD1322Display::SetPixel (unsigned nPosX, unsigned nPosY, TRawColor nColor)
{
	if (   nPosX >= Width
	    || nPosY >= Height)
	{
		return;
	}

	u8 *pByte = &m_Framebuffer[nPosY][nPosX / 2];
	if (nPosX & 1)
	{
		*pByte = (*pByte & 0xF0) | (nColor & 0x0F);
	}
	else
	{
		*pByte = (*pByte & 0x0F) | ((nColor & 0x0F) << 4);
	}

	Flush (nPosX, nPosX, nPosY, nPosY);
}

void CSSD1322Display::SetArea (const TArea &rArea, const void *pPixels,
			       TAreaCompletionRoutine *pRoutine, void *pParam)
{
	assert (rArea.x1 <= rArea.x2 && rArea.x2 < Width);
	assert (rArea.y1 <= rArea.y2 && rArea.y2 < Height);
	assert (pPixels != nullptr);

	const u8 *pFrom = (const u8 *) pPixels;
	for (unsigned y = rArea.y1; y <= rArea.y2; y++)
	{
		for (unsigned x = rArea.x1; x <= rArea.x2; x++)
		{
			u8 ucGray = *pFrom++ & 0x0F;
			u8 *pByte = &m_Framebuffer[y][x / 2];

			*pByte = x & 1 ? (*pByte & 0xF0) | ucGray
				       : (*pByte & 0x0F) | (ucGray << 4);
		}
	}

	Flush (rArea.x1, rArea.x2, rArea.y1, rArea.y2);

	if (pRoutine)
	{
		(*pRoutine) (pParam);
	}
}

boolean CSSD1322Display::WriteFrame (const void *pFrame)
{
	assert (pFrame != nullptr);
	memcpy (m_Framebuffer, pFrame, sizeof m_Framebuffer);

	return Flush (0, Width - 1, 0, Height - 1);
}

boolean CSSD1322Display::Flush (unsigned x1, unsigned x2, unsigned y1, unsigned y2)
{
	// One controller column address covers 4 pixels (2 bytes)
	unsigned nCol1 = x1 / 4;
	unsigned nCol2 = x2 / 4;

	const u8 Cols[] = {(u8) (m_nColumnOffset + nCol1), (u8) (m_nColumnOffset + nCol2)};
	const u8 Rows[] = {(u8) y1, (u8) y2};

	if (   !WriteCommand (SetColumnAddress, Cols, sizeof Cols)
	    || !WriteCommand (SetRowAddress, Rows, sizeof Rows)
	    || !WriteCommand (WriteRAM))
	{
		return FALSE;
	}

	unsigned nBytesPerRow = (nCol2 - nCol1 + 1) * 2;
	if (nBytesPerRow == Width / 2)
	{
		// Full rows are contiguous in the framebuffer
		return WriteData (m_Framebuffer[y1], nBytesPerRow * (y2 - y1 + 1));
	}

	u8 Buffer[nBytesPerRow * (y2 - y1 + 1)];
	u8 *pTo = Buffer;
	for (unsigned y = y1; y <= y2; y++)
	{
		memcpy (pTo, &m_Framebuffer[y][nCol1 * 2], nBytesPerRow);
		pTo += nBytesPerRow;
	}

	return WriteData (Buffer, sizeof Buffer);
}

void CSSD1322Display::HardwareReset (void)
{
	m_ResetPin.Write (HIGH);
	CTimer::SimpleMsDelay (1);
	m_ResetPin.Write (LOW);
	CTimer::SimpleMsDelay (10);
	m_ResetPin.Write (HIGH);
	CTimer::SimpleMsDelay (100);
}

boolean CSSD1322Display::WriteCommand (u8 ucCommand, const u8 *pParams, unsigned nParams)
{
	assert (m_pSPIMaster != nullptr);

	m_pSPIMaster->SetClock (m_nClockSpeed);
	m_pSPIMaster->SetMode (m_nCPOL, m_nCPHA);

	// Command byte with D/C low, its parameters with D/C high
	m_DCPin.Write (LOW);
	if (m_pSPIMaster->Write (m_nChipSelect, &ucCommand, 1) != 1)
	{
		return FALSE;
	}

	if (nParams == 0)
	{
		return TRUE;
	}

	assert (pParams != nullptr);

	return WriteData (pParams, nParams);
}

boolean CSSD1322Display::WriteData (const void *pData, unsigned nLength)
{
	assert (m_pSPIMaster != nullptr);

	m_pSPIMaster->SetClock (m_nClockSpeed);
	m_pSPIMaster->SetMode (m_nCPOL, m_nCPHA);

	m_DCPin.Write (HIGH);

	return m_pSPIMaster->Write (m_nChipSelect, pData, nLength) == (int) nLength;
}
