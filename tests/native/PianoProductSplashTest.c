// SPDX-License-Identifier: BSD-2-Clause-Patent
#include "../../uefi/components/product-support/Library/ProductBootManagerLib/ProductSplash.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
STATIC EFI_GRAPHICS_OUTPUT_BLT_PIXEL *Pixels;
STATIC UINT32 Width,Height,Calls,FailAt,LoseAt;
STATIC BOOLEAN Live;
STATIC EFI_STATUS Inject;
STATIC BOOLEAN EFIAPI Alive(VOID){return Live;}
STATIC EFI_STATUS EFIAPI Blt(EFI_GRAPHICS_OUTPUT_PROTOCOL *G,EFI_GRAPHICS_OUTPUT_BLT_PIXEL *P,
 EFI_GRAPHICS_OUTPUT_BLT_OPERATION Op,UINTN Sx,UINTN Sy,UINTN X,UINTN Y,UINTN W,UINTN H,UINTN Delta){
 (VOID)G;assert(Live);assert(P);assert(Op==EfiBltVideoFill);assert(!Sx&&!Sy&&!Delta);
 assert(X<Width&&Y<Height&&W&&H&&W<=Width-X&&H<=Height-Y);
 ++Calls;if(Calls==LoseAt)Live=FALSE;if(Calls==FailAt)return Inject;
 for(UINTN Row=Y;Row<Y+H;++Row)for(UINTN Col=X;Col<X+W;++Col)Pixels[Row*Width+Col]=*P;
 return EFI_SUCCESS;
}
STATIC VOID Preview(CONST CHAR8 *Path){
 FILE *F=fopen(Path,"wb");assert(F);assert(fprintf(F,"P6\n%u %u\n255\n",Width,Height)>0);
 for(UINTN I=0;I<(UINTN)Width*Height;++I){UINT8 Rgb[3]={Pixels[I].Red,Pixels[I].Green,Pixels[I].Blue};assert(fwrite(Rgb,1,3,F)==3);}
 assert(!fclose(F));
}
STATIC VOID Reset(UINT32 W,UINT32 H){
 free(Pixels);Width=W;Height=H;Pixels=calloc((UINTN)W*H,sizeof(*Pixels));assert(Pixels);
 Calls=FailAt=LoseAt=0;Live=TRUE;Inject=EFI_DEVICE_ERROR;
}
int main(int Argc,char **Argv){
 EFI_GRAPHICS_OUTPUT_MODE_INFORMATION Info={0};EFI_GRAPHICS_OUTPUT_PROTOCOL_MODE Mode={0};
 EFI_GRAPHICS_OUTPUT_PROTOCOL Gop={0};PIANO_SPLASH_REPORT R;
 Mode.Info=&Info;Mode.SizeOfInfo=sizeof(Info);Gop.Mode=&Mode;Gop.Blt=Blt;
 Reset(3200,2136);Info.HorizontalResolution=Width;Info.VerticalResolution=Height;
 assert(PianoProductDrawSplash(&Gop,Alive,&R)==EFI_SUCCESS);
 assert(R.LogoSize==728 && R.LogoX==1236 && R.LogoY==640);
 assert(R.DrawCalls==Calls && Calls<20000);
 assert(Pixels[0].Red==0 && Pixels[0].Blue==0 && Pixels[0].Green==0);
 UINT32 Mark=0, Credit=0, Keys=0;
 for(UINT32 Y=0;Y<Height;++Y)for(UINT32 X=0;X<Width;++X){
   EFI_GRAPHICS_OUTPUT_BLT_PIXEL Pixel=Pixels[Y*Width+X];
   assert(Pixel.Red==Pixel.Green && Pixel.Green==Pixel.Blue);
   if(!Pixel.Red)continue;
   if(X>=R.LogoX && X<R.LogoX+R.LogoSize && Y>=R.LogoY && Y<R.HintY)++Mark;
   if(Y>=R.HintY && Y<R.KeysY)++Credit;
   if(Y>=R.KeysY)++Keys;
 }
 assert(Mark>30000 && Credit>3000);
#ifdef PIANO_EARLY_SPLASH
 assert(!Keys);
#else
 assert(Keys>8000);
#endif
 if(Argc==2)Preview(Argv[1]);
 for(UINT32 Case=0;Case<4;++Case){
   Reset(800,600);Info.HorizontalResolution=Width;Info.VerticalResolution=Height;
   if(Case==0){assert(PianoProductDrawSplash(&Gop,Alive,&R)==EFI_SUCCESS);continue;}
   if(Case==1){FailAt=20;Inject=EFI_WARN_UNKNOWN_GLYPH;assert(PianoProductDrawSplash(&Gop,Alive,&R)==EFI_DEVICE_ERROR);assert(Calls==20);}
   if(Case==2){FailAt=20;Inject=EFI_NOT_READY;assert(PianoProductDrawSplash(&Gop,Alive,&R)==EFI_NOT_READY);assert(Calls==20);}
   if(Case==3){LoseAt=20;assert(PianoProductDrawSplash(&Gop,Alive,&R)==EFI_ABORTED);assert(Calls==20);}
 }
 Reset(480,320);Info.HorizontalResolution=Width;Info.VerticalResolution=Height;
 assert(PianoProductDrawSplash(&Gop,Alive,&R)==EFI_SUCCESS);
 Info.HorizontalResolution=400;Calls=0;assert(PianoProductDrawSplash(&Gop,Alive,&R)==EFI_UNSUPPORTED);assert(!Calls);
 Live=FALSE;Info.HorizontalResolution=480;assert(PianoProductDrawSplash(&Gop,Alive,&R)==EFI_ABORTED);assert(!Calls);
 assert(PianoProductDrawSplash(NULL,Alive,&R)==EFI_INVALID_PARAMETER);
 free(Pixels);puts("Actual GOP Saturn pixels, hints, scaled modes and failure/EBS fences passed");return 0;
}
