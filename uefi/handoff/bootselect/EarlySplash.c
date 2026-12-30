// SPDX-License-Identifier: BSD-2-Clause-Patent
// Draw only into the inherited Piano framebuffer; no clocks, GPIOs or MMIO.
#include "../../components/product-support/Library/ProductBootManagerLib/ProductSplash.h"
#include "../../components/product-support/Library/ProductBootManagerLib/ProductSplashAssets.h"
#include "BootSelect.h"
#include "EarlyKeys.h"
#include "BootRequest.h"

// The freestanding renderer may lower aggregate initialization/copies to these
// routines. Volatile byte loops prevent recursive compiler substitutions.
void *memset(void *Target,int Value,unsigned long Bytes) {
  volatile unsigned char *P=Target;
  for(unsigned long I=0;I<Bytes;++I)P[I]=(unsigned char)Value;
  return Target;
}
void *memcpy(void *Target,const void *Source,unsigned long Bytes) {
  volatile unsigned char *To=Target;const unsigned char *From=Source;
  for(unsigned long I=0;I<Bytes;++I)To[I]=From[I];
  return Target;
}

STATIC BOOLEAN EFIAPI Alive(VOID) {return TRUE;}
STATIC EFI_STATUS EFIAPI Fill(EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop,EFI_GRAPHICS_OUTPUT_BLT_PIXEL *Pixel,
  EFI_GRAPHICS_OUTPUT_BLT_OPERATION Operation,UINTN SourceX,UINTN SourceY,
  UINTN X,UINTN Y,UINTN Width,UINTN Height,UINTN Delta) {
  (VOID)Gop;
  if(!Pixel || Operation!=EfiBltVideoFill || SourceX || SourceY || Delta ||
     !Width || !Height || X>=FRAME_WIDTH || Y>=FRAME_HEIGHT ||
     Width>FRAME_WIDTH-X || Height>FRAME_HEIGHT-Y)return EFI_INVALID_PARAMETER;
  UINT32 Color=(UINT32)Pixel->Blue|((UINT32)Pixel->Green<<8)|((UINT32)Pixel->Red<<16);
  volatile UINT32 *Frame=(volatile UINT32 *)(UINTN)FRAME_BASE;
  // With the MMU off, a pair of pixels must start on an 8-byte boundary.
  UINT64 Pair=Color|((UINT64)Color<<32);
  UINTN End=X+Width;
  for(UINTN Row=Y;Row<Y+Height;++Row) {
    volatile UINT32 *Line=Frame+Row*FRAME_WIDTH;
    UINTN Column=X;
    if(Column&1)Line[Column++]=Color;
    // The framebuffer and stride are 16-byte aligned. Keep even the first
    // paired store aligned and never write past the end of a scanline.
    if((Column&2) && End-Column>=2) {
      *(volatile UINT64 *)(Line+Column)=Pair;
      Column+=2;
    }
#if defined(__aarch64__)
    for(;Column+16<=End;Column+=16)
      __asm__ volatile(
        "stp %0, %0, [%1]\n"
        "stp %0, %0, [%1, #16]\n"
        "stp %0, %0, [%1, #32]\n"
        "stp %0, %0, [%1, #48]"
        ::"r"(Pair),"r"(Line+Column):"memory");
#endif
    for(;Column+1<End;Column+=2)
      *(volatile UINT64 *)(Line+Column)=Pair;
    if(Column<End)Line[Column]=Color;
  }
  return EFI_SUCCESS;
}

STATIC VOID FlushFrame(VOID) {
#if defined(__aarch64__)
  UINT64 Sctlr,Ctr;
  __asm__ volatile("mrs %0, sctlr_el1\n mrs %1, ctr_el0":"=r"(Sctlr),"=r"(Ctr));
  if(Sctlr&(1ULL<<2)) {
    UINT64 Line=4ULL<<((Ctr>>16)&15),End=FRAME_BASE+(UINT64)FRAME_WIDTH*FRAME_HEIGHT*4;
    for(UINT64 Address=FRAME_BASE;Address<End;Address+=Line)
      __asm__ volatile("dc cvac, %0"::"r"(Address):"memory");
  }
  __asm__ volatile("dsb sy":::"memory");
#endif
}
STATIC int CanDraw(VOID) {
#if defined(__aarch64__)
  UINT64 El,Sctlr;__asm__ volatile("mrs %0, CurrentEL":"=r"(El));
  if(El!=4)return 0;
  __asm__ volatile("mrs %0, sctlr_el1":"=r"(Sctlr));
  if(Sctlr&1)return 0;
#endif
  return 1;
}

STATIC VOID DrawBrand(VOID) {
  EFI_GRAPHICS_OUTPUT_MODE_INFORMATION Info={0};
  Info.HorizontalResolution=FRAME_WIDTH;Info.VerticalResolution=FRAME_HEIGHT;
  Info.PixelFormat=PixelBlueGreenRedReserved8BitPerColor;Info.PixelsPerScanLine=FRAME_WIDTH;
  EFI_GRAPHICS_OUTPUT_PROTOCOL_MODE Mode={0};Mode.Info=&Info;Mode.SizeOfInfo=sizeof(Info);
  EFI_GRAPHICS_OUTPUT_PROTOCOL Gop={0};Gop.Mode=&Mode;Gop.Blt=Fill;
  PIANO_SPLASH_REPORT Report;
  if(PianoProductDrawSplash(&Gop,Alive,&Report)!=EFI_SUCCESS)return;
}

STATIC VOID Rect(UINT32 X,UINT32 Y,UINT32 W,UINT32 H,UINT32 Rgb) {
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL P={(UINT8)Rgb,(UINT8)(Rgb>>8),(UINT8)(Rgb>>16),0};
  Fill(NULL,&P,EfiBltVideoFill,0,0,X,Y,W,H,0);
}

// The inherited framebuffer is exactly twice the logical artwork resolution.
STATIC VOID DrawMask(CONST SATURN_MASK *Image, UINT32 X, UINT32 Y, int Mirror, int Invert) {
  CONST UINT8 *Data = Image->Runs;
  for (UINT32 Row = 0; Row < Image->Height; ++Row) {
    for (UINT32 Column = 0; Column < Image->Width;) {
      UINT8 Run = *Data++;
      UINT32 Count = Run & 15;
      if (!Count) Count = *Data++;
      UINT32 Left = Mirror ? Image->Width - Column - Count : Column;
      Column += Count;
      UINT32 Gray = (Run >> 4) * 17;
      // The two unselected labels were rasterized over the dark tile.
      if (!Gray || ((Image == &SaturnHyper || Image == &SaturnUp) && Gray == 17)) continue;
      if (Invert) Gray = 255 - Gray;
      Rect(2 * (X + Left), 2 * (Y + Row), 2 * Count, 2, Gray * 0x010101);
    }
  }
}

STATIC VOID DrawButtons(unsigned Target, int HaveKeys) {
  for (unsigned I = 0; I < 2; ++I) {
    int Selected = (Target != 0) == (I != 0);
    UINT32 Y = 865 + I * 214;
    for (UINT32 Row = 0; Row < 180; ++Row) {
      UINT32 Inset = (Row < 90 ? 89 - Row : Row - 90) * 50 / 90;
      UINT32 Left = 795 + Inset, Width = 1610 - 2 * Inset;
      Rect(Left, Y + Row, Width, 1, Selected ? 0xffffff : 0x545459);
      if (!Selected && Row >= 3 && Row < 177)
        Rect(Left + 3, Y + Row, Width - 6, 1, 0x090909);
      if (Selected) {
        for (UINT32 Offset = 12 - (Row % 12); Offset < Width - 3; Offset += 12)
          Rect(Left + Offset, Y + Row, 3, 1, 0xf0f0f0);
      }
    }
    DrawMask(I ? &SaturnArch : &SaturnHyper, 438, 450 + I * 100, 0, Selected);
    if (HaveKeys) DrawMask(I ? &SaturnDown : &SaturnUp, 1038, 458 + I * 100, 0, Selected);
  }
}

STATIC VOID DrawCountdown(unsigned Previous, unsigned Remaining) {
  if (Previous == Remaining) return;
  for (UINT32 I = 0; I < 30; ++I) {
    if ((I < Previous) == (I < Remaining) && Previous) continue;
    UINT32 Color = I < Remaining ? 0xeeeeee : 0x363638;
    for (UINT32 Row = 0; Row < 14; ++Row)
      Rect(1202 + I * 27 - Row / 3, 1551 + Row, 17, 1, Color);
  }
}

unsigned PianoEarlyChoose(unsigned DefaultTarget,int KeysAllowed,const PIANO_ANDROID_BOOT *Android) {
  if(!CanDraw())return DefaultTarget;
  UINT64 Frequency=PianoEarlyFrequency();
  if(Frequency<1000000 || Frequency>2000000000ULL) {
    if(DefaultTarget){DrawBrand();FlushFrame();}
    return DefaultTarget;
  }
  PIANO_EARLY_KEYS Keys;
  UINT8 Stable=0,Candidate=0,Now=0;
  int HaveKeys=KeysAllowed && PianoEarlyKeysStart(&Keys);
  if(HaveKeys && !PianoEarlyKeysSample(&Keys,&Stable))HaveKeys=0;
  Candidate=Stable;
  unsigned Selected=DefaultTarget,Segments=30,Shown=30,Samples=0;
  Rect(0, 0, FRAME_WIDTH, FRAME_HEIGHT, 0);
  DrawMask(&SaturnWing, 32, 300, 0, 0);
  DrawMask(&SaturnWing, 1264, 300, 1, 0);
  DrawMask(&SaturnMark, 676, 120, 0, 0);
  DrawButtons(Selected, HaveKeys);
  DrawCountdown(0, Segments);
  if (HaveKeys) DrawMask(&SaturnConfirm, 700, 950, 0, 0);
  FlushFrame();
  // Count the full three seconds after the first frame has reached memory.
  UINT64 Start=PianoEarlyCounter(),Deadline=Start+Frequency*3,LastPoll=Start,PowerPressed=0;
  // ABL's power-on key may still be held. Initial held keys never select or
  // confirm. Require fresh debounced edges after the initial snapshot.
  for(;;) {
    UINT64 NowTicks=PianoEarlyCounter();
    if(NowTicks>=Deadline)break;
    Segments=(unsigned)(((Deadline-NowTicks)*10+Frequency-1)/Frequency);
    if (Segments != Shown) {
      DrawCountdown(Shown, Segments);
      Shown = Segments;
      FlushFrame();
    }
    if(HaveKeys && NowTicks-LastPoll>=Frequency/50) {
      LastPoll=NowTicks;
      if(!PianoEarlyKeysSample(&Keys,&Now)) {
        HaveKeys = 0;
        DrawButtons(Selected, HaveKeys);
        Rect(1400, 1900, 400, 88, 0);
        FlushFrame();
        continue;
      }
      if(Now!=Candidate) {Candidate=Now;Samples=1;continue;}
      if(Samples<2)++Samples;
      if(Samples<2 || Stable==Now)continue;
      UINT8 Pressed=Now&~Stable,Released=Stable&~Now;
      // Chords remain reserved for the OEM paths. ABL already owns power-on
      // Recovery/Fastboot detection, and we never emit a direction for a chord.
      if(!(Now&PIANO_EARLY_KEY_POWER) &&
         (Now&(PIANO_EARLY_KEY_UP|PIANO_EARLY_KEY_DOWN))!=
             (PIANO_EARLY_KEY_UP|PIANO_EARLY_KEY_DOWN)) {
        if(Pressed&(PIANO_EARLY_KEY_UP|PIANO_EARLY_KEY_DOWN)) {
          unsigned Next=(Pressed&PIANO_EARLY_KEY_UP)?PIANO_BOOT_REQUEST_NONE:PIANO_BOOT_REQUEST_LINUX;
          if((Next!=0)!=(Selected!=0))DrawButtons(Next, HaveKeys);
          Selected=Next;
          DrawCountdown(Shown,30);
          Shown=30;
          FlushFrame();
          Deadline=PianoEarlyCounter()+Frequency*3;
        }
      }
      if(Pressed&PIANO_EARLY_KEY_POWER)PowerPressed=NowTicks;
      if((Released&PIANO_EARLY_KEY_POWER) && PowerPressed &&
         NowTicks-PowerPressed<Frequency && !(Now&(PIANO_EARLY_KEY_UP|PIANO_EARLY_KEY_DOWN)))break;
      Stable=Now;
    }
    __asm__ volatile("yield");
  }
  // The UEFI menu can enter this same Android image later. Linux uses a
  // separate device tree. Only clear the picker for immediate Android entry.
  if (Android && PianoAndroidConsole(Android) && !Selected) {
    Rect(0,0,FRAME_WIDTH,FRAME_HEIGHT,0);
    FlushFrame();
    return Selected;
  }
  if (Selected) DrawBrand();
  else Rect(1190, 1551, 820, 14, 0);
  FlushFrame();
  return Selected;
}
