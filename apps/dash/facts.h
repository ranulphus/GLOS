/* The words for the PC's facts in the dashboard's footer (docs/v1/apps/dashboard-plan.md 2.1): its processor and its
 * sound card, from what GLOS's SYS STAT gives (SYSTEM, AUDIO: dash.c asks), made here alone, with nothing of GLOS's
 * (the host's dashfacts_test holds them to it). */
#ifndef DASH_FACTS_H
#define DASH_FACTS_H

#include <stddef.h>

/* The processor in a few words: name is SYSTEM's cpu_name (CPUID's brand string, tidied of its marks, "CPU",
   "Processor", the maker and its clock; or "GenuineIntel family 6 model 5" and the like as its family's name;
   "a 486 or earlier (no CPUID)" a 486; "" by family), then the clock GLOS measured (mhz; 0: none) as "350 MHz" or
   "1.4 GHz": "Pentium II 350 MHz", "Pentium 4 3.06 GHz", "Athlon 64 X2 Dual Core 4200+ 2.2 GHz". */
void facts_cpu(const char *name, unsigned family, unsigned mhz, char *out, size_t room);
/* The sound card by glos audio's lines (STAT AUDIO's text: "audio on ... card=sb16 ..."): "Sound Blaster 16",
   "Ensoniq AudioPCI", ... (the driver's word where it isn't known); "none" ("audio off"); "not known" (NULL or no
   audio line: an older GLOS). */
void facts_audio(const char *text, char *out, size_t room);

#endif
