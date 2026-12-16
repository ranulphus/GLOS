/* A sound card's driver as a loadable one (docs/v1/loadable-drivers-plan.md K4): its glos_kmod and its start, built
 * once a driver (the Makefile's SND_KMODS: -DSND_<NAME>, its turn KMOD_ORDER) and linked with its driver's objects
 * into build/kmod/<name>.o. A start probes its card as mixer.c's chain did and, claimed, hands the mixer the card
 * (mixer_card_set): 0; -1 when its card isn't here. */
#include "kcfg.h"
#include "kmod.h"
#include "mixer.h"

static int start(void)
{
#if defined(SND_CRYSTAL)                        /* (OPTi's 82C929 first: its codec answers Crystal's look too; opti.c
                                                   works it through crystal.c, so the two are one module) */
    char v[96];
    v[0] = 0;
    kcfg_get("sound", "crystal", v, sizeof v);
    if (opti_init(boot_info()) == 0) {
        mixer_card_set(&opti_card);
        return 0;
    }
    if (crystal_init(v) == 0) {
        mixer_card_set(&crystal_card);
        return 0;
    }
    return -1;
#elif defined(SND_CMI8738)
    if (cmi8738_init() != 0)
        return -1;
    mixer_card_set(&cmi8738_card);
    return 0;
#elif defined(SND_ES1371)
    if (es1371_init() != 0)
        return -1;
    mixer_card_set(&es1371_card);
    return 0;
#elif defined(SND_ICH97)
    if (ich97_init() != 0)
        return -1;
    mixer_card_set(&ich97_card);
    return 0;
#elif defined(SND_VIA686)
    if (via686_init() != 0)
        return -1;
    mixer_card_set(via686_is8233() ? &via8233_card : &via686_card);
    return 0;
#elif defined(SND_HDA)
    if (hda_init() != 0)
        return -1;
    mixer_card_set(&hda_card);
    return 0;
#else
#error "snd_kmod.c: which driver (SND_<NAME>)?"
#endif
}

const struct kmod glos_kmod = { KMOD_MAGIC, KMOD_ABI, KMOD_SOUND, KMOD_ORDER, 0, KMOD_NAME, start, 0 };
