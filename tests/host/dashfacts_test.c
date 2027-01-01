/* dashfacts_test.c - the dashboard's words for the PC's processor and sound card (apps/dash/facts.c; make host-test;
 * 2027-01-01, the dashboard's D1): brand strings tidied of their marks, "CPU", "Processor", the maker and their own
 * clock, GLOS's measure after them in MHz or GHz; CPUs with no brand string by their family and model; a 486 with no
 * CPUID; a long name cut at a word; glos audio's card by its driver's word, off, or not said. "dashfacts_test: 0
 * failures" when all held. */
#include <stdio.h>
#include <string.h>

#include "../../apps/dash/facts.h"

static int fails;

static void cpu(const char *name, unsigned family, unsigned mhz, const char *want)
{
    char got[64];
    facts_cpu(name, family, mhz, got, sizeof got);
    if (strcmp(got, want)) {
        printf("dashfacts_test: cpu \"%s\" %u MHz: \"%s\", not \"%s\"\n", name ? name : "(null)", mhz, got, want);
        fails++;
    }
}

static void audio(const char *text, const char *want)
{
    char got[64];
    facts_audio(text, got, sizeof got);
    if (strcmp(got, want)) {
        printf("dashfacts_test: audio \"%s\": \"%s\", not \"%s\"\n", text ? text : "(null)", got, want);
        fails++;
    }
}

int main(void)
{
    char small[8];
    cpu("Intel Pentium II", 6, 350, "Pentium II 350 MHz");                   /* (the host's made-up one) */
    cpu("Intel(R) Pentium(R) III CPU family      1400MHz", 6, 1396, "Pentium III 1.4 GHz");
    cpu("Intel(R) Pentium(R) 4 CPU 3.06GHz", 15, 3058, "Pentium 4 3.06 GHz");
    cpu("Intel(R) Core(TM)2 CPU          6600  @ 2.40GHz", 6, 2400, "Core2 6600 2.4 GHz");
    cpu("Mobile Intel(R) Pentium(R) 4 - M CPU 2.00GHz", 15, 1995, "Mobile Pentium 4 - M 2 GHz");
    cpu("Intel(R) Pentium(R) M processor 1.70GHz", 6, 1700, "Pentium M 1.7 GHz");
    cpu("AMD Athlon(tm) 64 X2 Dual Core Processor 4200+", 15, 2210, "Athlon 64 X2 Dual Core 4200+ 2.21 GHz");
    cpu("AMD Athlon(tm) XP 2000+", 6, 1667, "Athlon XP 2000+ 1.67 GHz");
    cpu("AMD-K6(tm) 3D processor", 5, 450, "AMD-K6 3D 450 MHz");
    cpu("GenuineIntel family 6 model 5", 6, 300, "Pentium II 300 MHz");      /* (no brand string: its family's name) */
    cpu("GenuineIntel family 6 model 8", 6, 733, "Pentium III 733 MHz");
    cpu("GenuineIntel family 5 model 4", 5, 233, "Pentium MMX 233 MHz");
    cpu("GenuineIntel family 5 model 2", 5, 100, "Pentium 100 MHz");
    cpu("AuthenticAMD family 5 model 8", 5, 350, "K6-2 350 MHz");
    cpu("CyrixInstead family 5 model 2", 5, 0, "Cyrix 6x86");
    cpu("GenuineIntel family 4 model 8", 4, 0, "486");
    cpu("UMC UMC UMC  family 4 model 1", 4, 0, "UMC UMC UMC family 4");      /* (a maker not known) */
    cpu("a 486 or earlier (no CPUID)", 4, 0, "486");
    cpu("", 5, 90, "Pentium 90 MHz");
    cpu(NULL, 4, 0, "486");
    cpu("Intel(R) Xeon(R) CPU E5-2690 v4 Extra Long Model Name Here", 6, 2600, "Xeon E5-2690 v4 Extra Long 2.6 GHz");
    facts_cpu("Intel Pentium II", 6, 350, small, sizeof small);
    if (strcmp(small, "Pentium")) {
        printf("dashfacts_test: cut to its room: \"%s\"\n", small);
        fails++;
    }
    audio("audio on rate=22050 period=512 periods=40 irqs=88 card=sb16 errors=0 kicks=0\n", "Sound Blaster 16");
    audio("audio idle rate=22050 period=512 periods=0 irqs=0 card=es1371 errors=0 kicks=0\nblaster virtual A220 I5 D1\n",
          "Ensoniq AudioPCI");
    audio("midi fm\naudio on rate=44100 period=512 periods=1 irqs=1 card=crystal errors=0 kicks=0\n", "Crystal CS423x");
    audio("audio on rate=44100 period=512 periods=1 irqs=1 card=newcard errors=0 kicks=0\n", "newcard");
    audio("audio off\nmidi fm\n", "none");
    audio("midi fm\n", "not known");
    audio("", "not known");
    audio(NULL, "not known");
    audio("audio on rate=22050\nstream 1 app=2 card=sb16\n", "not known");
    printf("dashfacts_test: %d failures\n", fails);
    return fails != 0;
}
