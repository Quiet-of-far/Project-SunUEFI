// SPDX-License-Identifier: BSD-2-Clause-Patent
#include "ProductSplash.h"
#include "ProductSplashAssets.h"

typedef struct {
  EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop;
  PIANO_SPLASH_ALIVE Alive;
  PIANO_SPLASH_REPORT *Report;
} CANVAS;
STATIC EFI_GRAPHICS_OUTPUT_BLT_PIXEL Color(UINT8 R,UINT8 G,UINT8 B) {
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL P={B,G,R,0};return P;
}
STATIC EFI_STATUS Rect(CANVAS *C,EFI_GRAPHICS_OUTPUT_BLT_PIXEL P,UINT32 X,UINT32 Y,UINT32 W,UINT32 H) {
  if(!W||!H)return EFI_SUCCESS;
  if(X>=C->Report->Width||Y>=C->Report->Height||W>C->Report->Width-X||H>C->Report->Height-Y)return EFI_BAD_BUFFER_SIZE;
  if(!C->Alive())return EFI_ABORTED;
  ++C->Report->DrawCalls;
  EFI_STATUS S=C->Gop->Blt(C->Gop,&P,EfiBltVideoFill,0,0,X,Y,W,H,0);
  if(!C->Alive())return EFI_ABORTED;
  return S==EFI_SUCCESS?S:EFI_ERROR(S)?S:EFI_DEVICE_ERROR;
}
// All coordinates use the theme's 1600 x 1068 design grid. Round shared
// boundaries the same way so adjacent runs meet even on smaller GOP modes.
STATIC EFI_STATUS Mask(CANVAS *C, CONST SATURN_MASK *Image, UINT32 X, UINT32 Y, BOOLEAN Mirror) {
  CONST UINT8 *Data = Image->Runs;
  UINT32 Width = C->Report->Width, Height = C->Report->Height;
  for (UINT32 Row = 0; Row < Image->Height; ++Row) {
    UINT32 Top = (Y + Row) * Height / 1068;
    UINT32 Bottom = (Y + Row + 1) * Height / 1068;
    for (UINT32 Column = 0; Column < Image->Width;) {
      UINT8 Run = *Data++;
      UINT32 Count = Run & 15;
      if (!Count) Count = *Data++;
      UINT32 Start = X + (Mirror ? Image->Width - Column - Count : Column);
      Column += Count;
      UINT8 Gray = (Run >> 4) * 17;
      if (!Gray || Top == Bottom) continue;
      UINT32 Left = Start * Width / 1600;
      UINT32 Right = (Start + Count) * Width / 1600;
      EFI_STATUS Status = Rect(C, Color(Gray, Gray, Gray), Left, Top, Right - Left, Bottom - Top);
      if (Status != EFI_SUCCESS) return Status;
    }
  }
  return EFI_SUCCESS;
}

EFI_STATUS PianoProductDrawSplash(EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop,PIANO_SPLASH_ALIVE Alive,PIANO_SPLASH_REPORT *R) {
  if(!Gop||!Gop->Blt||!Gop->Mode||!Gop->Mode->Info||!Alive||!R)return EFI_INVALID_PARAMETER;
  if(!Alive())return EFI_ABORTED;
  *R=(PIANO_SPLASH_REPORT){0};R->Width=Gop->Mode->Info->HorizontalResolution;R->Height=Gop->Mode->Info->VerticalResolution;
  if(R->Width<480||R->Height<320||R->Width>8192||R->Height>8192)return R->Status=EFI_UNSUPPORTED;
  R->LogoSize = R->Width * SaturnLaunch.Width / 1600;
  R->LogoX = R->Width * 618 / 1600;
  R->LogoY = R->Height * 320 / 1068;
  R->HintY = R->Height * 790 / 1068;
  R->KeysY = R->Height * 946 / 1068;
  CANVAS C = {Gop, Alive, R};
  EFI_STATUS S = Rect(&C, Color(0,0,0), 0, 0, R->Width, R->Height);
  if (S == EFI_SUCCESS) S = Mask(&C, &SaturnWing, 32, 220, FALSE);
  if (S == EFI_SUCCESS) S = Mask(&C, &SaturnWing, 1264, 220, TRUE);
  if (S == EFI_SUCCESS) S = Mask(&C, &SaturnLaunch, 618, 320, FALSE);
  if (S == EFI_SUCCESS) S = Mask(&C, &SaturnCredit, 630, 790, FALSE);
#ifndef PIANO_EARLY_SPLASH
  // F12 and Esc are available only once the firmware owns input.
  if (S == EFI_SUCCESS) S = Mask(&C, &SaturnKeys, 400, 946, FALSE);
#endif
  R->Status = S;
  return S;
}
