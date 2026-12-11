// The reference for tests/host/softopl_test.c: ymfm's ymf262 itself (third_party/ymfm, unchanged), built by g++,
// behind a C interface. The host's part ymfm leaves to its user is the timers (ymfm_set_timer, in the chip's input
// clocks): counted here as kernel/drv/softopl.c counts them, in samples (288 clocks), a timer firing when the
// sample that ends its count has been generated (checked after each).
#include "ymfm_opl.h"

namespace {

class host : public ymfm::ymfm_interface
{
public:
	void ymfm_set_timer(uint32_t tnum, int32_t duration_in_clocks) override
	{
		if (duration_in_clocks < 0) {
			armed[tnum] = false;
			return;
		}
		armed[tnum] = true;
		left[tnum] = uint32_t(duration_in_clocks) / 288;
		if (uint32_t(duration_in_clocks) % 288 != 0 || left[tnum] == 0)
			odd = true;                 // (never: a whole number of samples, at least one)
	}

	void tick()
	{
		for (uint32_t t = 0; t < 2; t++)
			if (armed[t] && --left[t] == 0) {
				armed[t] = false;
				m_engine->engine_timer_expired(t);
			}
	}

	bool armed[2] = { false, false };
	uint32_t left[2] = { 0, 0 };
	bool odd = false;
};

struct oracle
{
	oracle() : chip(intf) { chip.reset(); }
	host intf;
	ymfm::ymf262 chip;
};

}

extern "C" {

void *oracle_new(void) { return new oracle; }
void oracle_free(void *o) { delete static_cast<oracle *>(o); }
void oracle_write(void *o, unsigned port, unsigned char data) { static_cast<oracle *>(o)->chip.write(port, data); }
unsigned char oracle_status(void *o) { return static_cast<oracle *>(o)->chip.read_status(); }
int oracle_odd(void *o) { return static_cast<oracle *>(o)->intf.odd; }

void oracle_render(void *o, short *stereo, unsigned frames)
{
	oracle &r = *static_cast<oracle *>(o);
	ymfm::ymf262::output_data out;
	for (unsigned i = 0; i < frames; i++) {
		r.chip.generate(&out, 1);
		stereo[2 * i] = short(out.data[0]);        // A, left
		stereo[2 * i + 1] = short(out.data[1]);    // B, right
		r.intf.tick();
	}
}

}
