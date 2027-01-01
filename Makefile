# GLOS (Graphics Library Operating System, for DOS). See PRD.md.
#
#   make                build/kernel/GLOSK.BIN (the kernel), build/ow/GLOSLDR.SYS (the loader GLOS's own boot code
#                       starts, with no DOS) and build/glos/COMMAND.COM (no GLOS.EXE since hosted mode's end, step
#                       7c: docs/v1/native-dos.md)
#   make check-deps     RetroGPU's checkout is there (RETROGPU: its harness and HAL, built from its main)
#   make host-test      kernel code's host tests (in the dev container)
#   make ssh-test       the SSH layer on host sockets against OpenSSH's ssh (M3)
#   make loopa-m2       M2's exit: HX tools with and without GLOS (JOBS=3 at once)
#   make loopa-hostile  M2's exit: hostile programs killed with the hotkey
#   make loopa-sched    the scheduler's self-test threads beside the VM (M3)
#   make loopa-api      API 2.0's conformance: APITEST's cases (tests/api; phase B, docs/v1/phase-b.md)
#   make loopa-thr      an app's own threads: THRTEST (tests/api/thrtest.c; phase B step 4)
#   make loopa-net      the NE2000s: DHCP, TCP echo, refused under a packet driver
#   make loopa-ssh      ssh from the host into GLOS in Loop A (runs on the host)
#   make loopa-m3       M3's exit: the ssh suite (agent, capture, SFTP, glos shot, VECCHK)
#   make loopa-dpmi     the DPMI host: DPMIMINI, DPMICONF-32 against CWSDPMI and HDPMI32i,
#                       MGA-Glide's HELLOs (M4a's exit: make loopa-m4a)
#   make loopa-m4b      loopa-dpmi, djtst205 against CWSDPMI (loopa-djtst), MGA-Glide's DJGPP
#                       tools (loopa-dpmitools)
#   make loopa-m4c      loopa-m4b, HDPMI's regression tests against HDPMI32i (loopa-hdpmireg) and
#                       lDebugX on ecm's dpmimini (loopa-ecm)
#   make loopa-m4d      loopa-m4c, DPMICONF-16 against HDPMI16/16i (loopa-dpmi16), and TPX on RTM
#                       compiling and running a program (loopa-tpx; BORLAND_DIR, make m4d-inputs)
#   make loopa-sess     exclusive sessions: what SESSTEST leaves behind, from GLOS's shell and
#                       as agent jobs (runs on the host)
#   make loopa-display  the desktop's screen (M6): the 2D library's test card at 8, 16 and 32 bits on the S3
#                       and the G200, a screenshot of each against the host's own rendering
#   make loopa-desk     the desktop (M6): the demonstration's windows, task bar and pointer composed on the
#                       real screen at each depth, against the host's composition
#   make loopa-win      windows, input and the API (M6): apps with windows on the real screen, driven with
#                       glos key and glos mouse; the keyboard three ways; a busy app beside one that draws
#   make fonts          kernel/gfx/fonts again from TrueType fonts (tools/mkfont.py; on the host)
#   make loopa-apps     GLOS apps (M6): APPTESTs at once, beside a busy one, a session, a crash; kills;
#                       a program GLOS's shell starts that becomes an app (runs on the host)
#   make loopa-gpu      the GPU lock and apps' VRAM (M8): GPUTESTs drawing with the engine beside the desktop
#   make loopa-audio    GLOS's mixer (M8): AUDTESTs through the SB16, recorded
#   make loopa-glwin    DOS-GL's conformance EXEs (DOSGL_DIR) full-screen on plain DOS and windowed on GLOS
#   make loopa-sdlwin   DOS-GL's SDL examples (DOSGL_DIR) in GLOS windows, sound through the mixer
#   make loopa-games    Fifth Wheel (FIFTHWHEEL_DIR), PrBoom-plus and Duke3D (DOSPORTS_DIR) on plain DOS and windowed
#   make loopa-m8       M8's exit: loopa-gpu, loopa-audio, loopa-glwin, loopa-sdlwin and loopa-games
#   make gui-goldens    the toolkit's and the apps' pictures, drawn on the host (M9; tests/gui/*.txt)
#   make tour-pictures  the welcome tour's pictures (help/*.PNG, committed) cut again from the host's drawing
#   make floppy         GLOS's setup floppy, build/floppy/glos1440.img (docs/floppy.md; tools/floppy/install.py)
#   make loopa-gui      GUITEST's scripts on the desktop against them (M9)
#   make loopa-config   GLOS.CFG's settings over ssh, kept and written by the kernel (M9)
#   make loopa-console  programs started by apps, console jobs, the shell's events, stats, watches (M9)
#   make loopa-native   the native apps' scripts on the desktop against the host's goldens (M9)
#   make loopa-control  every setting changed from the Control Panel by keys (M9)
#   make loopa-m9       M9's exit: gui, config, console, native and control
#   make loopa-m10      M10's exit: time, netapp, https, sshc, pkg, vnc and gui (step G's scripts)
#   make loopa-time     the clock: SNTP, the zone, the RTC and DOS, names (M10)
#   make loopa-netapp   apps' TCP connections and sockets (NETTEST) against the host (M10)
#   make loopa-https    HTTPS: FETCH, certificates checked, GitHub and a FreeDOS mirror (M10)
#   make sshc-test      the SSH and SFTP client against OpenSSH's sshd on the host (M10)
#   make loopa-sshc     the terminal's ssh, sftp, ssh-keygen against OpenSSH in a container (M10)
#   make loopa-pkg      packages: a signed one installed, upgraded, removed; refusals; FreeDOS's (M10)
#   make loopa-vnc      VNC through an SSH tunnel (vncdotool), and glos rec's frames against glos shot (M10)
#   make gate           M4e's exit: the baseline matrix under GLOS and with direct mode forced, a kill and
#                       an ssh probe for every program (tools/gate/run.py; on the host; hours)
#   make survey-tools   build/dj/IFTEST.EXE (DJGPP) for tools/survey/survey.py
include config.mk
-include config.local.mk

DEV      := $(RETROGPU)/tools/dev
# (A recipe's $(DEV) $(MAKE) passes RETROGPU= on the inner make's command line: tools/dev keeps only LOOPA_/MGA_/
# BOX86_ variables, and a snapshot's container (RETROGPU=/srv/bulk/rgpu-snap/X) has no $(HOME)/RetroGPU, so the
# inner make's own default would find no HAL headers.)
CFG_SRCS := sdk/config/cfg.c sdk/config/tz.c sdk/config/region.c sdk/config/mask.c   # GLOS.CFG's schema, time zones, the region's formats
                                        # and templates (mask.c: parity plan V1), shared everywhere
CP_SRCS := sdk/config/cp.c sdk/config/cp_tables.c       # DOS code pages (M10): libglos's and the host's
.DEFAULT_GOAL := all

codepages:
	$(Q)python3 tools/mkcp.py > sdk/config/cp_tables.c
BUILD_ID := $(shell git describe --always --dirty 2>/dev/null || echo unknown)
Q ?= @

OWBIN  := $(WATCOM)/binl64
OWENV  := env WATCOM=$(WATCOM) INCLUDE=$(WATCOM)/h PATH=$(OWBIN):$(PATH)
WCC16  := $(OWENV) $(OWBIN)/wcc
WLINK  := $(OWENV) $(OWBIN)/wlink

.PHONY: shlib glosbench loopa-qemu-serial loopa-qemu-cache loopa-qemu-net census rbil fat-test fat-test-run softopl-test softopl-test-run floppy native-floppy usb-stick cd-image loopa-smoke loopa-floppy loopa-ndos loopa-nboot native-loader loopa-joy loopa-cache sshc-test apps gui-goldens gui-goldens-run loopa-gui loopa-native loopa-native-a loopa-native-b loopa-config loopa-console loopa-control loopa-m9 loopa-time loopa-netapp loopa-https loopa-sshc loopa-pkg loopa-vnc loopa-m10 loopa-apps loopa-display loopa-desk loopa-win loopa-gpu loopa-audio loopa-glwin loopa-sdlwin loopa-games loopa-m8 dosgl-inputs games-inputs fonts all dos-tests kernel host-test ssh-test loopa-m2 loopa-hostile loopa-sched loopa-net loopa-ssh loopa-m3 loopa-dpmi loopa-m4a loopa-djtst loopa-dpmitools loopa-m4b loopa-hdpmireg loopa-ecm loopa-m4c loopa-dpmi16 loopa-tpx loopa-m4d loopa-sess gate djtst m4c-inputs m4d-inputs check-deps clean help survey-tools
all: build/kernel/GLOSK.BIN build/glos/COMMAND.COM build/ow/GLOSLDR.SYS     # (the loader, GLOS's only start: in
                                                # every install)
all: shlib                                      # (the shared toolkit, built and checked; SHARED_APPS link its stub)

help:
	@sed -n '3,/^[^#]/p' Makefile | grep '^#' | sed 's/^# //'

# RetroGPU's checkout beside this one: its harness and HAL, used from its main as they are (no pin, no copy:
# the owner's decision 2026-11-02, before alpha everything is on main trunk; PRD D27). Until 2026-11-08 they were
# MGA-Glide's, and DOS-GL a checkout of its own.
check-deps:
	@[ -f "$(RETROGPU)/hal/include/mga/hal.h" ] && [ -x "$(RETROGPU)/tools/dev" ] \
	  || { echo "No RetroGPU checkout at RETROGPU=$(RETROGPU): clone github.com/ranulphus/RetroGPU there"; exit 1; }

# ---- Host tests: kernel code built 32-bit for Linux (in the dev container,
# which has the 32-bit C library) --------------------------------------------
# TinySSH's crypto (third_party/tinyssh; THIRD_PARTY.md): the SSH algorithms only.
TINYSSH_SRCS := $(filter-out %_lib25519.c %_lib1305.c,$(wildcard third_party/tinyssh/*.c)) \
                $(foreach t,int8 int16 int32 int64 uint8 uint16 uint32 uint64,third_party/tinyssh/cryptoint/$(t)_optblocker.c)
# ML-KEM-768 (third_party/mlkem, README.GLOS; THIRD_PARTY.md): the CRYSTALS reference and GLOS's glue, for the
# SSH key exchange mlkem768x25519-sha256.
MLKEM_SRCS := $(addprefix third_party/mlkem/,kem.c indcpa.c polyvec.c poly.c ntt.c cbd.c reduce.c verify.c fips202.c \
                symmetric-shake.c mlkem768.c)
MLKEM_TVECS := b59ac4d2b429b1f8c3b8a5542fb638179da2fd8b1212891d2f976e70e219fed1
# The SSH and SFTP client's sources (sdk/sshc; M10 step D; built below for DJGPP and the host).
SSHC_SRCS := sdk/sshc/sshc.c sdk/sshc/keys.c sdk/sshc/sftpc.c kernel/ssh/sshbuf.c kernel/ssh/sshkeys.c
SSHC_FLAGS := -Iinclude -Ikernel/ssh -Ithird_party/tinyssh -Ithird_party/tinyssh/cryptoint -Ithird_party/mlkem
HOST_TESTS := pmm_test:kernel/mm/pmm.c heap_test:kernel/mm/heap.c powermath_test:kernel/drv/powermath.c k8pstate_test:kernel/drv/k8pstate.c v86dec_test:kernel/vm/v86dec.c \
              cache_test:kernel/drv/cstore.c umapage_test:kernel/mm/umapage.c \
              vpic_test:kernel/vm/vpic.c vpit_test:kernel/vm/vpit.c vcom_test:kernel/vm/vcom.c png_test:kernel/lib/png.c uhci_test:kernel/drv/uhcitd.c \
              hid_test:kernel/drv/hidparse.c xpad_test:kernel/drv/xpad.c ata_test:kernel/drv/ata.c isapnp_test:kernel/drv/isapnp.c share_test:kernel/ndos/share.c exe_test:kernel/ndos/exe.c started_test:kernel/ndos/started.c xmrecv_test:loader/xmrecv.c mcb_test:kernel/ndos/mcb.c psp_test:kernel/ndos/psp.c dtime_test:kernel/ndos/dtime.c \
              usbkbd_test:kernel/drv/usbkbd.c handle_test:kernel/app/handle.c \
              tsync_test:kernel/app/tsync.c region_test:sdk/config/region.c theme_test:kernel/wm/theme.c \
              clip_test:kernel/app/clipstore.c dnd_test:kernel/wm/dnd.c notes_test:kernel/wm/notes.c \
              assoc_test:sdk/config/assoc.c sched_test:sdk/config/sched.c kdata_test:kernel/core/kdata.c \
              mixgain_test:kernel/drv/mixgain.c fm_test:kernel/drv/fm.c midiq_test:kernel/drv/midiq.c \
              regex_test:sdk/gui/regex.c piece_test:sdk/gui/piece.c popmenu_test:kernel/wm/popmenu.c drvwords_test:kernel/wm/drvwords.c \
              crashwords_test:kernel/wm/crashwords.c updwords_test:kernel/wm/updwords.c shellwords_test:kernel/wm/shellwords.c \
              vdma_test:kernel/vm/vdma.c radeon_test:kernel/gfx/radeon.c \
              iso_test:kernel/fs/iso.c msc_test:kernel/drv/msc.c \
              ohci_test:kernel/drv/ohcitd.c ehci_test:kernel/drv/ehcitd.c ems_test:kernel/vm/ems.c vds_test:kernel/vm/vds.c usbser_test:kernel/drv/usbser.c line_test:kernel/drv/lineassign.c \
              cdda_test:kernel/drv/cdda.c cue_test:kernel/drv/cue.c \
              pcialloc_test:kernel/drv/pcialloc.c kslots_test:kernel/mm/kslots.c pstate_test:kernel/wm/pstate.c \
               hwmon_test:kernel/drv/hwmchip.c mask_test:sdk/config/mask.c shlib_kernel_test:kernel/lib/png.c
host-test:
	$(Q)$(DEV) $(MAKE) -s RETROGPU=$(RETROGPU) host-test-run
# N1a's FAT reader against mkfs.fat's, mtools' and fat_format's volumes (docs/v1/native-dos.md): fat-test alone.
fat-test:
	$(Q)$(DEV) $(MAKE) -s RETROGPU=$(RETROGPU) fat-test-run
fat-test-run:
	@mkdir -p build/host
	@$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -Wno-format-truncation -Iinclude -o build/host/fat_test tests/host/fat_test.c kernel/fs/fat.c \
	  kernel/disk/mbr.c kernel/disk/fatfmt.c kernel/disk/mbrboot.S kernel/disk/fdboot.S $(CP_SRCS) \
	  && tests/host/fat_test.sh build/host/fat_test build/host/fat
	@$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -Iinclude -Ikernel/fs -o build/host/fatchk_test tests/host/fatchk_test.c \
	  kernel/fs/fatchk.c kernel/fs/fat.c $(CP_SRCS) && sh tests/host/fatchk_test.sh build/host/fatchk_test build/host/fatchk
	@$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -Iinclude -Ikernel/fs -o build/host/fatdefrag_test \
	  tests/host/fatdefrag_test.c kernel/fs/fatdefrag.c kernel/fs/fat.c $(CP_SRCS) \
	  && sh tests/host/fatdefrag_test.sh build/host/fatdefrag_test build/host/fatchk_test build/host/fatdefrag
# The soft OPL3 (kernel/drv/softopl.c; docs/v1/soft-fm-plan.md, SF1) against ymfm's ymf262 itself (third_party/ymfm,
# unchanged: the reference only, never in the kernel), built by g++: every sample and status byte the same.
# softopl-test alone.
SOFTOPL_YMFM := $(addprefix third_party/ymfm/,ymfm_opl.cpp ymfm_adpcm.cpp ymfm_pcm.cpp)
softopl-test:
	$(Q)$(DEV) $(MAKE) -s RETROGPU=$(RETROGPU) softopl-test-run
softopl-test-run:
	@mkdir -p build/host/ymfm
	@set -e; for f in $(SOFTOPL_YMFM); do \
	  $(HOST_CXX) -m32 -O2 -w -c -o build/host/ymfm/$$(basename $$f .cpp).o $$f; done
	@$(HOST_CXX) -m32 -O2 -g -Wall -Wextra -Werror -isystem third_party/ymfm -c -o build/host/ymfm/softopl_oracle.o \
	  tests/host/softopl_oracle.cpp
	@$(HOST_CC) -m32 -O2 -g -Wall -Wextra -Werror -Ikernel/include -Iinclude -o build/host/softopl_test \
	  tests/host/softopl_test.c kernel/drv/softopl.c kernel/drv/fm.c kernel/drv/fmbank.c kernel/drv/fmtab.c \
	  $(patsubst third_party/ymfm/%.cpp,build/host/ymfm/%.o,$(SOFTOPL_YMFM)) build/host/ymfm/softopl_oracle.o -lstdc++ \
	  && build/host/softopl_test
# (loadable drivers, K0: a driver built as the kernel builds one, for kmod_test to link and run)
KMOD_SAMPLE_CFLAGS := -m32 -O1 -ffreestanding -fno-pic -fno-pie -fno-common -fno-asynchronous-unwind-tables \
                      -fno-stack-protector -mgeneral-regs-only -Ikernel/include
# (The real guide, HELP.DAT, made here: helpdat_test checks the tour's pictures in it, and a checkout's old one, left by
# `git clean` as build/ is ignored, was read instead when `make all` (which leaves the programs alone) came first.)
host-test-run: build/host/libpdfbr32.a build/apps/HELP.DAT
	@mkdir -p build/host
	@set -e; for t in $(HOST_TESTS); do n=$${t%%:*}; src=$${t#*:}; \
	  $(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -Ikernel/include -Iinclude -o build/host/$$n tests/host/$$n.c $$src; \
	  build/host/$$n; done
	@$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -Ikernel/include -Iinclude -I$(MGAHAL)/include -o build/host/timing_test \
	  tests/host/timing_test.c kernel/gfx/timing.c $(MGAHAL)/src/mode/edid.c && build/host/timing_test
	@$(HOST_CC) $(KMOD_SAMPLE_CFLAGS) -c -o build/host/kmod_sample.o tests/host/kmod_sample.c
	@$(HOST_CC) $(KMOD_SAMPLE_CFLAGS) -DKMOD_SAMPLE_BAD_ABI -c -o build/host/kmod_sample_abi.o tests/host/kmod_sample.c
	@python3 -c 'import struct; open("build/host/kmod_kernel.bin","wb").write(b"\0"*16 + b"ASUM" + struct.pack("<I", 0x12345678) + b"\xAA"*101)'
	@python3 tools/mkpack.py pack build/host/kmod_pack.bin sample:net:1:build/host/kmod_sample.o >/dev/null
	@cp build/host/kmod_kernel.bin build/host/kmod_kernel_pack.bin
	@python3 tools/mkpack.py append build/host/kmod_kernel_pack.bin build/host/kmod_pack.bin build/host/kmod_kernel.bin >/dev/null
	@$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -Ikernel/include -Iinclude -o build/host/kmod_test \
	  tests/host/kmod_test.c kernel/lib/kmodlink.c loader/inflate.c && build/host/kmod_test build/host/kmod_sample.o \
	  build/host/kmod_sample_abi.o build/host/kmod_kernel_pack.bin
	@$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -Ikernel/include -Iinclude -o build/host/vsb_test \
	  tests/host/vsb_test.c kernel/vm/vsb.c kernel/vm/vdma.c && build/host/vsb_test
	@$(HOST_CC) -m32 -O2 -g -Wall -Wextra -Werror -Ikernel/include -Iinclude -o build/host/softfm_test \
	  tests/host/softfm_test.c kernel/drv/softfm.c -lm && build/host/softfm_test
	@$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -Itests/host/lptstub -Itests/host/devstub -Ikernel/include -Iinclude \
	  -o build/host/lpt_test tests/host/lpt_test.c kernel/drv/lpt.c && build/host/lpt_test
	@$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -Ikernel/include -Iinclude -o build/host/prtfmt_test \
	  tests/host/prtfmt_test.c sdk/gui/prtfmt.c $(CP_SRCS) && build/host/prtfmt_test
	@$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -Ikernel/include -Iinclude -o build/host/vtext_test \
	  tests/host/vtext_test.c kernel/vm/vtext.c $(CP_SRCS) && build/host/vtext_test
	@$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -Ikernel/include -Iinclude -o build/host/vvga_test \
	  tests/host/vvga_test.c kernel/vm/vvga.c sdk/vga/vgapix.c && build/host/vvga_test
	@$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -Wno-format-truncation -Ikernel/include -Iinclude -o build/host/fsv_test \
	  tests/host/fsv_test.c kernel/fs/fsv.c kernel/fs/iso.c kernel/fs/fat.c kernel/disk/fatfmt.c kernel/disk/mbr.c \
	  kernel/disk/mbrboot.S kernel/disk/fdboot.S $(CP_SRCS) && build/host/fsv_test
	@$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -Ikernel/include -Iinclude -o build/host/names_test \
	  tests/host/names_test.c kernel/ndos/names.c kernel/ndos/fucase.c kernel/fs/fat.c $(CP_SRCS) && build/host/names_test
	@$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -Wno-format-truncation -Ikernel/include -Iinclude -o build/host/files_test \
	  tests/host/files_test.c kernel/ndos/files.c kernel/ndos/share.c kernel/ndos/psp.c kernel/fs/fsv.c kernel/fs/iso.c kernel/fs/fat.c \
	  kernel/disk/fatfmt.c kernel/disk/mbr.c kernel/disk/mbrboot.S kernel/disk/fdboot.S $(CP_SRCS) && build/host/files_test
	@$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -Ikernel/include -Iinclude -o build/host/path_test \
	  tests/host/path_test.c kernel/ndos/path.c kernel/ndos/names.c kernel/ndos/fucase.c kernel/fs/fat.c $(CP_SRCS) && build/host/path_test
	@$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -Wno-format-truncation -Ikernel/include -Iinclude -o build/host/find_test \
	  tests/host/find_test.c kernel/ndos/find.c kernel/ndos/names.c kernel/ndos/fucase.c kernel/fs/fsv.c kernel/fs/iso.c kernel/fs/fat.c kernel/disk/fatfmt.c \
	  kernel/disk/mbr.c kernel/disk/mbrboot.S kernel/disk/fdboot.S $(CP_SRCS) && build/host/find_test
	@$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -Wno-format-truncation -Ikernel/include -Iinclude -o build/host/dos21_test \
	  tests/host/dos21_test.c kernel/ndos/dos21.c kernel/ndos/files.c kernel/ndos/share.c kernel/ndos/psp.c kernel/ndos/exe.c \
	  kernel/ndos/mcb.c kernel/ndos/path.c kernel/ndos/find.c kernel/ndos/names.c kernel/ndos/fucase.c kernel/ndos/dtime.c \
	  kernel/fs/fsv.c kernel/fs/iso.c kernel/fs/fat.c kernel/disk/fatfmt.c kernel/disk/mbr.c kernel/disk/mbrboot.S kernel/disk/fdboot.S \
	  $(CP_SRCS) && build/host/dos21_test
	@$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -Wno-format-truncation -Ikernel/include -Iinclude -o build/host/fcb_test \
	  tests/host/fcb_test.c kernel/ndos/dos21.c kernel/ndos/files.c kernel/ndos/share.c kernel/ndos/psp.c kernel/ndos/exe.c \
	  kernel/ndos/mcb.c kernel/ndos/path.c kernel/ndos/find.c kernel/ndos/names.c kernel/ndos/fucase.c kernel/ndos/dtime.c \
	  kernel/fs/fsv.c kernel/fs/iso.c kernel/fs/fat.c kernel/disk/fatfmt.c kernel/disk/mbr.c kernel/disk/mbrboot.S kernel/disk/fdboot.S \
	  $(CP_SRCS) && build/host/fcb_test
	@$(HOST_CC) -m32 -O2 -g -Wall -Ithird_party/tinyssh -Ithird_party/tinyssh/cryptoint -o build/host/crypto_kat \
	  tests/host/crypto_kat.c $(TINYSSH_SRCS) && build/host/crypto_kat
	@$(HOST_CC) -m32 -O2 -g -Wall -Wextra -Werror -Ithird_party/mlkem -o build/host/mlkem_tvecs tests/host/mlkem_tvecs.c \
	  $(MLKEM_SRCS) && got=$$( (build/host/mlkem_tvecs || echo FAIL) | sha256sum | cut -c1-64) \
	  && [ "$$got" = "$(MLKEM_TVECS)" ] && echo "mlkem_tvecs: PASS (10000 vectors, the reference's)" \
	  || { echo "mlkem_tvecs: FAIL ($$got)"; exit 1; }
	@$(HOST_CC) -m32 -O2 -g -Wall -Wextra -Werror -Ikernel/include -Iinclude -Ithird_party/tinyssh -Ithird_party/tinyssh/cryptoint \
	  -o build/host/secstore_test tests/host/secstore_test.c kernel/core/secstore.c $(TINYSSH_SRCS) && build/host/secstore_test
	@$(HOST_CC) -m32 -O2 -g -Wall -Wextra -Werror -Ikernel/ssh -Ithird_party/tinyssh -Ithird_party/tinyssh/cryptoint \
	  -o build/host/sshpw_test tests/host/sshpw_test.c kernel/ssh/sshkeys.c kernel/ssh/sshbuf.c kernel/ssh/sshpw.c \
	  $(TINYSSH_SRCS) && build/host/sshpw_test
	@$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -Ikernel/include -Iinclude -o build/host/gfx_test \
	  tests/host/gfx_test.c tests/host/qdev.c $(GFX_SRCS) kernel/lib/png.c && build/host/gfx_test
	@$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -DRGDESK_HOST_TEST -Ikernel/include -Iinclude \
	  -I$(RETROGPU)/hal/include -I$(RETROGPU)/tests/hal -o build/host/rgdesk_test tests/host/rgdesk_test.c \
	  kernel/gfx/rgdesk.c $(RETROGPU)/tests/hal/sw2d.c $(GFX_SRCS) kernel/lib/png.c && build/host/rgdesk_test
	@$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -Ikernel/include -Iinclude -o build/host/wm_test \
	  tests/host/wm_test.c tests/host/qdev.c $(WM_SRCS) kernel/wm/theme.c $(GFX_SRCS) kernel/lib/png.c && build/host/wm_test
	@$(HOST_CC) -m32 -O1 -g -pthread -Wall -Wextra -Werror -Wno-unused-parameter -Wno-format-truncation -Ikernel/include -Iinclude \
	  -DGLOSSHIM_NO_MAIN \
	  -o build/host/gui_test tests/host/gui_test.c tests/host/glosshim.c $(filter-out sdk/gui/field.c,$(GUI_SRCS)) \
	  $(GFX_SRCS) kernel/lib/png.c $(CFG_SRCS) $(CP_SRCS) && build/host/gui_test
	@$(HOST_CC) -m32 -O1 -g -pthread -Wall -Wextra -Werror -Wno-unused-parameter -Wno-format-truncation -Ikernel/include -Iinclude \
	  -DGLOSSHIM_NO_MAIN \
	  -o build/host/rich_test tests/host/rich_test.c tests/host/glosshim.c $(GUI_SRCS) \
	  $(GFX_SRCS) kernel/lib/png.c $(CFG_SRCS) $(CP_SRCS) && build/host/rich_test
	@# (gui_reveal and gui_widget's ext: docs/v1/toolkit-parity-plan.md, step P1)
	@$(HOST_CC) -m32 -O1 -g -pthread -Wall -Wextra -Werror -Wno-unused-parameter -Wno-format-truncation -Ikernel/include -Iinclude \
	  -DGLOSSHIM_NO_MAIN \
	  -o build/host/reveal_test tests/host/reveal_test.c tests/host/glosshim.c $(GUI_SRCS) \
	  $(GFX_SRCS) kernel/lib/png.c $(CFG_SRCS) $(CP_SRCS) && build/host/reveal_test
	@# (perf11: the tour's text wrapped in a line's length, as it wrapped before; the wizard's too, draw.c's gui_wrap_text)
	@$(HOST_CC) -m32 -O1 -g -pthread -Wall -Wextra -Werror -Wno-unused-parameter -Wno-format-truncation -Ikernel/include -Iinclude \
	  -DGLOSSHIM_NO_MAIN \
	  -o build/host/tour_test tests/host/tour_test.c tests/host/glosshim.c $(filter-out sdk/gui/tour.c,$(GUI_SRCS)) \
	  $(GFX_SRCS) kernel/lib/png.c $(CFG_SRCS) $(CP_SRCS) && build/host/tour_test
	@# (perf11: a picture view's ring alone damaged as its window gains or loses the keyboard)
	@$(HOST_CC) -m32 -O1 -g -pthread -Wall -Wextra -Werror -Wno-unused-parameter -Wno-format-truncation -Ikernel/include -Iinclude \
	  -DGLOSSHIM_NO_MAIN \
	  -o build/host/viewfocus_test tests/host/viewfocus_test.c tests/host/glosshim.c $(GUI_SRCS) \
	  $(GFX_SRCS) kernel/lib/png.c $(CFG_SRCS) $(CP_SRCS) && build/host/viewfocus_test
	@# (2026-12-19: what a change damages, drawn alone, is the window drawn whole: tests/host/damagecheck.h)
	@$(HOST_CC) -m32 -O1 -g -pthread -Wall -Wextra -Werror -Wno-unused-parameter -Wno-format-truncation -Ikernel/include -Iinclude \
	  -DGLOSSHIM_NO_MAIN \
	  -o build/host/damage_test tests/host/damage_test.c tests/host/glosshim.c $(GUI_SRCS) \
	  $(GFX_SRCS) kernel/lib/png.c $(CFG_SRCS) $(CP_SRCS) && build/host/damage_test
	@# (a television's keys, the dashboard plan's 8.1 and 8.2: the focus by direction, pads as keys; sdk/gui/nav.c)
	@$(HOST_CC) -m32 -O1 -g -pthread -Wall -Wextra -Werror -Wno-unused-parameter -Wno-format-truncation -Ikernel/include -Iinclude \
	  -DGLOSSHIM_NO_MAIN \
	  -o build/host/nav_test tests/host/nav_test.c tests/host/glosshim.c $(GUI_SRCS) \
	  $(GFX_SRCS) kernel/lib/png.c $(CFG_SRCS) $(CP_SRCS) && build/host/nav_test
	@# (checks and their marks: docs/v1/toolkit-parity-plan.md 3, step V3)
	@$(HOST_CC) -m32 -O1 -g -pthread -Wall -Wextra -Werror -Wno-unused-parameter -Wno-format-truncation -Ikernel/include -Iinclude \
	  -DGLOSSHIM_NO_MAIN \
	  -o build/host/check_test tests/host/check_test.c tests/host/glosshim.c $(GUI_SRCS) \
	  $(GFX_SRCS) kernel/lib/png.c $(CFG_SRCS) $(CP_SRCS) && build/host/check_test
	@# (the standard Help menu and About's second form: docs/v1/toolkit-parity-plan.md 6, step S7; FONTS.DAT and
	@# ICONS.DAT beside it, as C:\GLOS's: the large text size, the window's icon)
	@rm -rf build/host/helpmenu-drives && mkdir -p build/host/helpmenu-drives/C/GLOS \
	  && cp sdk/gui/fonts/FONTS.DAT sdk/gui/fonts/ICONS.DAT build/host/helpmenu-drives/C/GLOS/
	@$(HOST_CC) -m32 -O1 -g -pthread -Wall -Wextra -Werror -Wno-unused-parameter -Wno-format-truncation -Ikernel/include -Iinclude \
	  -DGLOSSHIM_NO_MAIN \
	  -o build/host/helpmenu_test tests/host/helpmenu_test.c tests/host/glosshim.c $(GUI_SRCS) \
	  $(GFX_SRCS) kernel/lib/png.c $(CFG_SRCS) $(CP_SRCS) && GLOS_HOST_DRIVES=build/host/helpmenu-drives build/host/helpmenu_test
	@# (data binding: docs/v1/toolkit-parity-plan.md 4, steps B1-B3)
	@$(HOST_CC) -m32 -O1 -g -pthread -Wall -Wextra -Werror -Wno-unused-parameter -Wno-format-truncation -Ikernel/include -Iinclude \
	  -DGLOSSHIM_NO_MAIN \
	  -o build/host/bind_test tests/host/bind_test.c tests/host/glosshim.c $(GUI_SRCS) \
	  $(GFX_SRCS) kernel/lib/png.c $(CFG_SRCS) $(CP_SRCS) && build/host/bind_test
	@# (the grid's model calls: docs/v1/toolkit-parity-plan.md 2, steps G1-G3)
	@$(HOST_CC) -m32 -O1 -g -pthread -Wall -Wextra -Werror -Wno-unused-parameter -Wno-format-truncation -Ikernel/include -Iinclude \
	  -DGLOSSHIM_NO_MAIN \
	  -o build/host/grid_test tests/host/grid_test.c tests/host/glosshim.c $(GUI_SRCS) \
	  $(GFX_SRCS) kernel/lib/png.c $(CFG_SRCS) $(CP_SRCS) && build/host/grid_test
	@# (owner-drawn items: docs/v1/toolkit-parity-plan.md 6, step S5)
	@$(HOST_CC) -m32 -O1 -g -pthread -Wall -Wextra -Werror -Wno-unused-parameter -Wno-format-truncation -Ikernel/include -Iinclude \
	  -DGLOSSHIM_NO_MAIN \
	  -o build/host/owner_test tests/host/owner_test.c tests/host/glosshim.c $(GUI_SRCS) \
	  $(GFX_SRCS) kernel/lib/png.c $(CFG_SRCS) $(CP_SRCS) && build/host/owner_test
	@# (styles in resource files and the property grid: docs/v1/toolkit-parity-plan.md 6, step S6)
	@$(HOST_CC) -m32 -O1 -g -pthread -Wall -Wextra -Werror -Wno-unused-parameter -Wno-format-truncation -Ikernel/include -Iinclude \
	  -DGLOSSHIM_NO_MAIN \
	  -o build/host/res_test tests/host/res_test.c tests/host/glosshim.c $(GUI_SRCS) \
	  $(GFX_SRCS) kernel/lib/png.c $(CFG_SRCS) $(CP_SRCS) && build/host/res_test
	@# (styles' scopes: docs/v1/toolkit-parity-plan.md 6, step S1; FONTS.DAT and SMOOTH.DAT beside it, as C:\GLOS's)
	@rm -rf build/host/style-drives && mkdir -p build/host/style-drives/C/GLOS \
	  && cp sdk/gui/fonts/FONTS.DAT sdk/gui/fonts/SMOOTH.DAT build/host/style-drives/C/GLOS/
	@$(HOST_CC) -m32 -O1 -g -pthread -Wall -Wextra -Werror -Wno-unused-parameter -Wno-format-truncation -Ikernel/include -Iinclude \
	  -DGLOSSHIM_NO_MAIN \
	  -o build/host/style_test tests/host/style_test.c tests/host/glosshim.c $(GUI_SRCS) \
	  $(GFX_SRCS) kernel/lib/png.c $(CFG_SRCS) $(CP_SRCS) && GLOS_HOST_DRIVES=build/host/style-drives build/host/style_test
	@# (the scaled fonts against the PDF Viewer's drawing: docs/v1/toolkit-parity-plan.md 1, step R1; PDFFONTS.DAT,
	@# FONTS.DAT and SMOOTH.DAT beside it, and again without PDFFONTS.DAT; 2027-01-01, and with none of them: a NULL
	@# font in the text calls, the built-in size alone)
	@rm -rf build/host/rtext-drives build/host/rtext-bare build/host/rtext-none \
	  && mkdir -p build/host/rtext-drives/C/GLOS build/host/rtext-bare/C/GLOS build/host/rtext-none/C/GLOS \
	  && cp sdk/gui/fonts/FONTS.DAT sdk/gui/fonts/SMOOTH.DAT build/host/rtext-drives/C/GLOS/ \
	  && cp sdk/gui/fonts/FONTS.DAT sdk/gui/fonts/SMOOTH.DAT build/host/rtext-bare/C/GLOS/ \
	  && python3 tools/mkpdffonts.py --pack apps/pdf/fonts build/host/rtext-drives/C/GLOS/PDFFONTS.DAT
	@$(HOST_CC) -m32 -O1 -g -pthread -Wall -Wextra -Werror -Wno-unused-parameter -Wno-format-truncation -Ikernel/include -Iinclude \
	  -DGLOSSHIM_NO_MAIN \
	  -o build/host/rtext_test tests/host/rtext_test.c tests/host/glosshim.c $(GUI_SRCS) \
	  $(GFX_SRCS) kernel/lib/png.c $(CFG_SRCS) $(CP_SRCS) apps/shared/pdfdraw.c apps/shared/pdffont.c apps/shared/psfont.c \
	  apps/shared/pdf.c apps/shared/pdfcrypt.c loader/inflate.c build/host/libpdfbr32.a -lm \
	  && GLOS_HOST_DRIVES=build/host/rtext-drives build/host/rtext_test \
	  && GLOS_HOST_DRIVES=build/host/rtext-bare build/host/rtext_test nofaces \
	  && GLOS_HOST_DRIVES=build/host/rtext-none build/host/rtext_test nofonts
	@# (the rich-text view's incremental layout: docs/v1/toolkit-parity-plan.md 1, step R3. Random changes to a gui_rdoc
	@# and a gui_rtext shown: each one's damage drawn alone is the window drawn whole, and the layout it left is the one
	@# made whole; with the scaled fonts, and again with the bitmap faces alone)
	@$(HOST_CC) -m32 -O1 -g -pthread -Wall -Wextra -Werror -Wno-unused-parameter -Wno-format-truncation -Ikernel/include -Iinclude \
	  -DGLOSSHIM_NO_MAIN \
	  -o build/host/richlay_test tests/host/richlay_test.c tests/host/glosshim.c $(GUI_SRCS) \
	  $(GFX_SRCS) kernel/lib/png.c $(CFG_SRCS) $(CP_SRCS) \
	  && GLOS_HOST_DRIVES=build/host/rtext-drives build/host/richlay_test \
	  && GLOS_HOST_DRIVES=build/host/rtext-bare build/host/richlay_test 120
	@# (the toolkit's MDI: docs/v1/toolkit-parity-plan.md 5, step M2. A child's frame against the window manager's own:
	@# kernel/wm/wm.c linked beside the shim's frame.c and theme.c, at 8, 16 and 32 bits; ICONS.DAT beside it)
	@rm -rf build/host/mditest-drives && mkdir -p build/host/mditest-drives/C/GLOS \
	  && cp sdk/gui/fonts/FONTS.DAT sdk/gui/fonts/SMOOTH.DAT sdk/gui/fonts/ICONS.DAT build/host/mditest-drives/C/GLOS/
	@$(HOST_CC) -m32 -O1 -g -pthread -Wall -Wextra -Werror -Wno-unused-parameter -Wno-format-truncation -Ikernel/include -Iinclude \
	  -DGLOSSHIM_NO_MAIN \
	  -o build/host/mdi_test tests/host/mdi_test.c tests/host/glosshim.c $(GUI_SRCS) kernel/wm/wm.c \
	  $(GFX_SRCS) kernel/lib/png.c $(CFG_SRCS) $(CP_SRCS) \
	  && for b in 8 16 32; do GLOS_HOST_DRIVES=build/host/mditest-drives build/host/mdi_test $$b || exit 1; done
	@$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -o build/host/backup_test tests/host/backup_test.c apps/shared/backup.c \
	  && rm -rf build/host/bk && mkdir -p build/host/bk && build/host/backup_test build/host/bk
	@$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -Wno-unused-parameter -Itests/host/kstub -Ikernel/include -Iinclude \
	  -o build/host/cfg_test tests/host/cfg_test.c kernel/wm/shellwords.c $(CFG_SRCS) && build/host/cfg_test
	@# (the games dashboard's words for the PC's processor and sound card: apps/dash/facts.c, D1)
	@$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -o build/host/dashfacts_test tests/host/dashfacts_test.c apps/dash/facts.c \
	  && build/host/dashfacts_test
	@$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -Wno-unused-parameter -Itests/host/kstub -Ikernel/include -Iinclude \
	  -o build/host/cnq_test tests/host/cnq_test.c kernel/drv/k8pstate.c && build/host/cnq_test
# (SETUP's fields' checks, parity plan V5: with cfg.c, and with the copy SETUP links, its schema's rows SETUP_CFG_KEEP)
	@python3 tools/cfgstrip.py sdk/config/cfg.c build/host/cfg_setup.c --keep $(SETUP_CFG_KEEP) > /dev/null
	@set -e; for c in sdk/config/cfg.c build/host/cfg_setup.c; do \
	  $(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -Iinclude -o build/host/setupfld_test tests/host/setupfld_test.c \
	  setup/fields.c $$c sdk/config/tz.c; build/host/setupfld_test $$c; done
	@$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -Ikernel/include -Iinclude -o build/host/fslist_test \
	  tests/host/fslist_test.c kernel/app/fslist.c $(CP_SRCS) && build/host/fslist_test
	@$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -Iinclude -o build/host/tz_test tests/host/tz_test.c sdk/config/tz.c \
	  && build/host/tz_test
	@$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -Iinclude -o build/host/cp_test tests/host/cp_test.c $(CP_SRCS) \
	  && build/host/cp_test
	@$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -Itests/host/devstub -Ikernel/include -Iinclude -o build/host/dev_test \
	  tests/host/dev_test.c kernel/drv/dev.c && build/host/dev_test
	@$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -Itests/host/ne2kstub -Ikernel/include -Iinclude -o build/host/ne2k_test \
	  tests/host/ne2k_test.c kernel/drv/ne2k.c && build/host/ne2k_test
	@$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -Ikernel/include -o build/host/keymap_test tests/host/keymap_test.c \
	  && build/host/keymap_test
	@$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -Isdk/gui -o build/host/vt_test tests/host/vt_test.c sdk/gui/vt.c \
	  && build/host/vt_test
	@$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -o build/host/oscfilt_test tests/host/oscfilt_test.c \
	  apps/shared/oscfilt.c && build/host/oscfilt_test
	@$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -Ithird_party/tinyssh -Ithird_party/tinyssh/cryptoint \
	  -o build/host/termsig_test tests/host/termsig_test.c apps/shared/termsig.c third_party/tinyssh/crypto_hash_sha256.c \
	  && build/host/termsig_test
	@$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -o build/host/inflate_test tests/host/inflate_test.c loader/inflate.c \
	  && build/host/inflate_test `python3 tests/host/inflate_cases.py build/host/inflate build/kernel/GLOSK.BIN`
	@$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -o build/host/unpack32_test tests/host/unpack32_test.c loader/unpack32.c \
	  third_party/lzma/LzmaDec.c \
	  && build/host/unpack32_test `python3 tests/host/unpack32_cases.py build/host/unpack32 build/kernel/GLOSK.IMG`
	@$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -Ikernel/include -Iinclude -o build/host/helpdat_test \
	  tests/host/helpdat_test.c apps/help/helpdat.c loader/inflate.c $(LIBGLOS_GFX) \
	  && python3 tests/host/helpdat_cases.py build/host/helpdat \
	  && build/host/helpdat_test build/host/helpdat build/apps/HELP.DAT
	@$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -o build/host/pciids_test tests/host/pciids_test.c apps/shared/pciids.c \
	  loader/inflate.c && build/host/pciids_test apps/control/pciids/PCIIDS.DAT apps/control/usbids/USBIDS.DAT
	@$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -o build/host/deflate_test tests/host/deflate_test.c \
	  apps/shared/deflate.c loader/inflate.c \
	  && build/host/deflate_test `python3 tests/host/deflate_cases.py make build/host/deflate` \
	  && python3 tests/host/deflate_cases.py check build/host/deflate
	@$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -Wno-format-truncation -Iinclude -o build/host/arc_test tests/host/arc_test.c \
	  $(ARC_SRCS) && build/host/arc_test `python3 tests/host/arc_cases.py build/host/arc`
	@$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -Wno-format-truncation -Iinclude -o build/host/arcw_test tests/host/arcw_test.c \
	  $(ARC_SRCS) && build/host/arcw_test build/host/arc && python3 tests/host/arcw_check.py build/host/arc
	@$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -o build/host/wave_test tests/host/wave_test.c apps/shared/wave.c \
	  && build/host/wave_test `python3 tests/host/wave_cases.py build/host/wave` \
	  && python3 tests/host/wave_cases.py check build/host/wave
	@$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -o build/host/mod_test tests/host/mod_test.c apps/shared/mod.c -lm \
	  && build/host/mod_test `python3 tests/host/mod_cases.py build/host/mod`
	@$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -o build/host/s3m_test tests/host/s3m_test.c apps/shared/s3m.c -lm \
	  && build/host/s3m_test `python3 tests/host/s3m_cases.py build/host/s3m`
	@$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -o build/host/xm_test tests/host/xm_test.c apps/shared/xm.c -lm \
	  && build/host/xm_test `python3 tests/host/xm_cases.py build/host/xm`
	@$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -o build/host/smf_test tests/host/smf_test.c apps/shared/smf.c \
	  && build/host/smf_test `python3 tests/host/smf_cases.py build/host/smf`
	@$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -o build/host/song_test tests/host/song_test.c apps/shared/song.c \
	  apps/shared/smf.c && build/host/song_test build/host/smf
	@$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -o build/host/irc_test tests/host/irc_test.c apps/shared/irc.c \
	  && build/host/irc_test
	@$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -o build/host/url_test tests/host/url_test.c apps/shared/url.c \
	  && build/host/url_test
	@$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -o build/host/html_test tests/host/html_test.c apps/shared/html.c \
	  apps/shared/url.c && build/host/html_test
	@$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -o build/host/gemtext_test tests/host/gemtext_test.c \
	  apps/shared/gemtext.c apps/shared/html.c apps/shared/url.c && build/host/gemtext_test
	@mkdir -p build/host/gamecases && $(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -o build/host/gamelib_test \
	  tests/host/gamelib_test.c apps/shared/gamedb.c apps/shared/gamelib.c && build/host/gamelib_test build/host/gamecases
	@$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -Wl,-z,noexecstack -o build/host/fatimg_test tests/host/fatimg_test.c \
	  apps/shared/fatimg.c kernel/disk/fatfmt.c kernel/disk/fdboot.S \
	  && tests/host/fatimg_test.sh build/host/fatimg_test build/host/fatimg
	@mkdir -p build/host/diskjob && $(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -o build/host/diskjob_test \
	  tests/host/diskjob_test.c apps/shared/diskjob.c kernel/disk/fatfmt.c kernel/disk/fdboot.S \
	  && build/host/diskjob_test build/host/diskjob
	@$(HOST_CC) -m32 -O2 -g -Wall -Wextra -Werror -o build/host/ski_test tests/host/ski_test.c apps/shared/skimount.c \
	  apps/shared/skirun.c apps/shared/skitable.c && build/host/ski_test
	@$(HOST_CC) -m32 -O2 -g -Wall -Wextra -Werror -o build/host/hv_test tests/host/hv_test.c apps/shared/hvarena.c \
	  apps/shared/hvgame.c apps/shared/hvarenas.c apps/shared/hvnet.c && build/host/hv_test
	@$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -o build/host/pdf_test tests/host/pdf_test.c apps/shared/pdf.c apps/shared/pdfnav.c \
	  apps/shared/pdfcrypt.c loader/inflate.c build/host/libpdfbr32.a -lm \
	  && build/host/pdf_test `python3 tests/host/pdf_cases.py build/host/pdfcases`
	@$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -Iinclude -o build/host/pdfdraw_test tests/host/pdfdraw_test.c apps/shared/pdfdraw.c \
	  apps/shared/pdffont.c apps/shared/psfont.c sdk/gui/ttf.c apps/shared/pdf.c apps/shared/pdfcrypt.c loader/inflate.c \
	  build/host/libpdfbr32.a -lm && build/host/pdfdraw_test build/host/pdfcases apps/pdf/fonts
	@$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -Iinclude -o build/host/ttf_test tests/host/ttf_test.c sdk/gui/ttf.c \
	  && build/host/ttf_test apps/pdf/fonts
	@$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -Iinclude -o build/host/psfont_test tests/host/psfont_test.c apps/shared/psfont.c -lm \
	  && build/host/psfont_test `python3 tests/host/psfont_cases.py build/host/pscases`
	@mkdir -p build/host/packed && $(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -o build/host/packed_test \
	  tests/host/packed_test.c $(SOURCE_SRCS) -lm && build/host/packed_test tests/host/sndfix build/host/packed
	@mkdir -p build/host/sessions && $(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -Wno-format-truncation \
	  -o build/host/sessions_test tests/host/sessions_test.c apps/shared/sessions.c \
	  && build/host/sessions_test build/host/sessions
	@mkdir -p build/host/sesslog && $(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -Wno-format-truncation \
	  -o build/host/sesslog_test tests/host/sesslog_test.c apps/shared/sesslog.c \
	  && build/host/sesslog_test build/host/sesslog
	@$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -o build/host/telnet_test tests/host/telnet_test.c \
	  apps/shared/telnet.c && build/host/telnet_test
	@$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -o build/host/letters_test tests/host/letters_test.c \
	  kernel/disk/letters.c && build/host/letters_test
	@$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -o build/host/disk_test tests/host/disk_test.c kernel/disk/mbr.c \
	  kernel/disk/fatfmt.c kernel/disk/mbrboot.S kernel/disk/fdboot.S \
	  && tests/host/disk_test.sh build/host/disk_test build/host/disk
	@$(MAKE) -s fat-test-run
	@$(MAKE) -s softopl-test-run
	@$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -Ikernel/include -o build/host/endask_test tests/host/endask_test.c \
	  kernel/app/endask.c && build/host/endask_test
	@$(HOST_CC) -m32 -O2 -g -Wall -Wextra -Werror -o build/host/digest_test tests/host/digest_test.c sdk/shell/digest.c \
	  && build/host/digest_test
	@$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -Iinclude -o build/host/shell_test tests/host/shell_test.c sdk/shell/shell.c sdk/shell/digest.c \
	  kernel/fs/fat.c kernel/fs/fatchk.c $(CP_SRCS) \
	  && tests/host/shell_test.sh build/host/shell_test build/host/shell
	@$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -o build/host/edit_test tests/host/edit_test.c sdk/shell/edit.c \
	  && build/host/edit_test > build/host/edit.out && diff -u tests/shell/edit.out build/host/edit.out \
	  && echo "edit_test: 0 failures"
	@$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -Ikernel/include -o build/host/ipconf_test tests/host/ipconf_test.c kernel/net/ipconf.c \
	  && build/host/ipconf_test > build/host/ipconf.out && diff -u tests/host/ipconf.out build/host/ipconf.out \
	  && echo "ipconf_test: 0 failures"
	@$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -Ikernel/include -o build/host/ping_test tests/host/ping_test.c kernel/net/pingfmt.c \
	  && build/host/ping_test > build/host/ping.out && diff -u tests/host/ping.out build/host/ping.out \
	  && echo "ping_test: 0 failures"
	@$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -Ikernel/include -o build/host/tab_test tests/host/tab_test.c kernel/net/tabfmt.c \
	  && build/host/tab_test > build/host/tab.out && diff -u tests/host/tab.out build/host/tab.out \
	  && echo "tab_test: 0 failures"
	@$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -Ikernel/include -o build/host/dns_test tests/host/dns_test.c kernel/net/dnsfmt.c \
	  && build/host/dns_test > build/host/dns.out && diff -u tests/host/dns.out build/host/dns.out \
	  && echo "dns_test: 0 failures"
	@$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -Ikernel/include -o build/host/route_test tests/host/route_test.c kernel/net/routefmt.c \
	  && build/host/route_test > build/host/route.out && diff -u tests/host/route.out build/host/route.out \
	  && echo "route_test: 0 failures"
	@$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -Wno-format-truncation -Iinclude -Isdk/gui -o build/host/editapp_test tests/host/editapp_test.c \
	  apps/edit/ed.c sdk/gui/vt.c $(CP_SRCS) && sh tests/host/editapp_test.sh build/host/editapp_test build/host/editapp
	@$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -o build/host/calc_test tests/host/calc_test.c apps/calc/calcmath.c -lm \
	  && build/host/calc_test
	@$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -Iinclude -o build/host/lex_test tests/host/lex_test.c apps/notepad/lexers.c \
	  && build/host/lex_test
	@$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -o build/host/paint_test tests/host/paint_test.c apps/paint/paintdoc.c \
	  && build/host/paint_test
	@$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -Wno-unused-parameter -Wno-format-truncation -Iinclude -Ithird_party/stb \
	  -o build/host/paint_ora_test tests/host/paint_ora_test.c apps/paint/paintora.c apps/paint/paintdoc.c apps/shared/picfile.c \
	  $(ARC_SRCS) -lm && build/host/paint_ora_test build/host
	@$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -Wno-format-truncation -o build/host/bench_test tests/host/bench_test.c apps/bench/benchrec.c -lm \
	  && build/host/bench_test
	@# The shared toolkit (docs/v1/shared-toolkit-plan.md; steps S0, S1): the library and the stub built (make shlib, with
	@# DJGPP's tools); the tree held to its lists and structures (sdk/gui/exports.list, imports.list, abi.txt; the imports
	@# against build/sdk's objects when they are built and fresh) and the library's link to the plan; the check's own
	@# cases on copies (tests/host/shlib: the lists', the link's, the fallbacks', the stub's); GUI.SHL's header read
	@# with include/glos/shlib.h and doctored copies refused, its sizes printed, and the library's start filling an
	@# older app's slots with fallbacks (tests/host/shlib_test.c, with sdk/gui/shlib.c).
	@# (S5) The test library 1.(n+1) (make shlib-next) checked by shlib_test.py too: its file, its link (1.n's slots and
	@# places where they were, its new export's slot past them, its new import's fallback), its stub; and the stub
	@# itself on the host (tests/host/shlib_stub_test.c, sdk/gui/stub.c compiled in, GLOS's MAP a stand-in with the
	@# kernel's version rule), built twice: with the tree's guishl.h (1.n) and the test library's (1.(n+1)).
	@$(MAKE) -s shlib shlib-next build/dj/SHLTEST.EXE build/dj/SHLNEXT.EXE
	@python3 tools/mkshlib.py --check && python3 tests/host/shlib/shlib_test.py build/host/shlib
	@# (S6) tools/symcrash.py naming a crash report's addresses in the library from GUI.COF (--lib, or found in the
	@# build by the report's lib line's stamp) beside the program's own, on made-up reports.
	@python3 tests/host/symcrash_test.py build/sdk
	@# (S9) tools/pkg/pkg.py: a package's GUI.SHL needs read from its programs' stubs (SHLTEST's 1.n, SHLNEXT's
	@# 1.(n+1)) into its zip's GLOSPKG.INI (make) and its index line (index); PKG's side is pkg-toolkit.txt's.
	@python3 tests/host/pkgtool_test.py
	@$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -Iinclude -o build/host/shlib_test tests/host/shlib_test.c \
	  sdk/gui/shlib.c && build/host/shlib_test build/sdk/GUI.SHL
	@# (lazy-map) ... and through real thunks: the generated thunks/gui_quit.s four times, with ELF's names (the leading
	@# underscore off), the function's renamed host_thunk_a ... _d, each bound to a slot of the test's own, and its word
	@# made global for the test to look at.
	@for t in a b c d; do sed -e 's/\b_\([_A-Za-z]\)/\1/g' -e "s/gui_quit/host_thunk_$$t/g" \
	  -e "s/^\(__gui_word_host_thunk_$$t\):/\t.globl \1\n\1:/" $(SHLIB_DIR)/thunks/gui_quit.s \
	  > build/host/shlib_thunk_$$t.s || exit 1; done
	@$(HOST_CC) -m32 -no-pie -pthread -Wa,--noexecstack -O1 -g -Wall -Wextra -Werror -Iinclude -Itests/host/shlib \
	  -I$(SHLIB_DIR) -o build/host/shlib_stub_test tests/host/shlib_stub_test.c build/host/shlib_thunk_[abcd].s \
	  && build/host/shlib_stub_test build/sdk/GUI.SHL=bound build/sdk/next/GUI.SHL=bound
	@$(HOST_CC) -m32 -no-pie -pthread -Wa,--noexecstack -O1 -g -Wall -Wextra -Werror -Iinclude -Itests/host/shlib \
	  -I$(SHLNEXT_DIR)/shlib -o build/host/shlib_stub_next_test tests/host/shlib_stub_test.c \
	  build/host/shlib_thunk_[abcd].s \
	  && build/host/shlib_stub_next_test build/sdk/GUI.SHL=refused build/sdk/next/GUI.SHL=bound

# The toolkit (sdk/gui, M9) and the apps on the host, against tests/host/glosshim.c: each test script
# (tests/gui/NAME.txt) run at 8, 16 and 32 bits, its shots written to build/host/gui/ (the goldens Loop A's
# gui suites compare with). `make gui-goldens` (in the dev container).
# (sdk/gui/abi.c isn't the toolkit's: the structures' layouts for tools/mkshlib.py, docs/v1/shared-toolkit-plan.md 5.4;
# shlib.c and stub.c are the shared toolkit's, DJGPP's alone: plan 7, make shlib)
GUI_SRCS := $(filter-out sdk/gui/abi.c sdk/gui/shlib.c sdk/gui/stub.c,$(wildcard sdk/gui/*.c))
# (the window manager's frames and the built-in themes, kernel/wm/frame.c and theme.c: MDI children's frames, parity
# plan M2, as the window manager draws its windows'; wm_frame.o and wm_theme.o, linked only by a program with an MDI
# area, mdi.o naming them. The host's builds have them in tests/host/glosshim.c, which includes both.)
GUI_WM_SRCS := kernel/wm/frame.c kernel/wm/theme.c
GUI_WM_DEPS := $(GUI_WM_SRCS) kernel/include/frame.h kernel/include/wm.h kernel/include/theme.h kernel/include/gfx.h \
               kernel/include/types.h
GUI_HOST := $(HOST_CC) -m32 -O1 -g -pthread -Wall -Wextra -Werror -Wno-unused-parameter -Wno-format-truncation -Ikernel/include -Iinclude
build/host/guitest: tests/dos/guitest.c $(GUI_SRCS) sdk/gui/guiint.h sdk/gui/vlistint.h sdk/gui/menuint.h sdk/gui/richint.h include/glos/gui.h include/glos/api.h include/glos/glos.h \
                    tests/host/glosshim.c kernel/include/keymap.h kernel/include/wmmenu.h $(CFG_SRCS) $(CP_SRCS) include/glos/config.h include/glos/tz.h \
                    $(GUI_WM_DEPS) \
                    $(LIBGLOS_GFX) kernel/wm/theme.c kernel/include/theme.h
	@mkdir -p build/host
	$(Q)$(GUI_HOST) -Dmain=app_main -c -o build/host/guitest-app.o tests/dos/guitest.c
	$(Q)$(GUI_HOST) -o $@ build/host/guitest-app.o tests/host/glosshim.c $(GUI_SRCS) $(LIBGLOS_GFX) kernel/lib/png.c \
	  $(CFG_SRCS) $(CP_SRCS)
# The native apps (apps/NAME/NAME.c, M9): on the host for their goldens, as GUITEST.
APPS := notepad calc images term files monitor control paint mixer recorder player studio pdf games chat web disks help ski bench \
        controls reports dash
APP_MARK_term := --system               # (N6g.6b: the Terminal the system VM's: its ROM fonts (the VGA BIOS's),
                                        # its machines' screens; GLOS's machines run what it starts)
# (TERM is a terminal alone since S2c: the shell is the kernel's, a session opened as a job. On the host the
# shim runs the same interpreter and line editor for it: tests/host/shimshell.c.)
APP_HOST_FLAGS := -Ithird_party/stb
define app_host
build/host/$(1): $$(wildcard apps/$(1)/*.c apps/$(1)/*.h) $$(GUI_SRCS) sdk/gui/guiint.h sdk/gui/vlistint.h sdk/gui/menuint.h sdk/gui/richint.h include/glos/gui.h include/glos/api.h include/glos/glos.h tests/host/glosshim.c \
                 $$(LIBGLOS_GFX) kernel/wm/theme.c kernel/include/theme.h $$(GUI_WM_DEPS) \
                 kernel/include/keymap.h $$(CFG_SRCS) $$(CP_SRCS) include/glos/config.h include/glos/tz.h sdk/config/assoc.c $$(APP_HOST_LIBS_$(1))
	@mkdir -p build/host
	$$(Q)$$(GUI_HOST) $$(APP_HOST_FLAGS) $$(APP_CFLAGS_$(1)) -Dmain=app_main -c -o build/host/$(1)-app.o apps/$(1)/$(1).c
	$$(Q)$$(GUI_HOST) $$(APP_HOST_FLAGS) $$(APP_CFLAGS_$(1)) -o $$@ build/host/$(1)-app.o $$(filter-out apps/$(1)/$(1).c,$$(wildcard apps/$(1)/*.c)) \
	  tests/host/glosshim.c $$(GUI_SRCS) $$(LIBGLOS_GFX) kernel/lib/png.c $$(CFG_SRCS) $$(CP_SRCS) sdk/config/assoc.c $$(APP_HOST_LIBS_$(1)) -lm
endef
# The terminal's ssh (M10): the client for the host too, 32-bit as the rest, its crypto without -Werror.
APP_HOST_LIBS_term = tests/host/shimshell.c sdk/shell/shell.c sdk/shell/digest.c sdk/shell/edit.c apps/shared/sessions.c \
  apps/shared/termsig.c apps/shared/rpane.c tests/host/remoteshim.c $(ARC_SRCS) sdk/vga/vgapix.c build/host/libsshc32.a
APP_LIBS_term = apps/shared/sessions.c apps/shared/termsig.c apps/shared/rpane.c apps/shared/remote.c $(ARC_SRCS) \
  build/sdk/libsshc.a build/sdk/libgui.a      # (= not :=: ARC_SRCS is below; libgui again: the pane's tasks)
APP_DEPS_term := build/sdk/gloswrap.opt tools/wrapcheck.py      # (2026-12-14: the Files pane's worker thread)
APP_LINK_term := @build/sdk/gloswrap.opt -Wl,-Map,build/apps/TERM.map -Wl,--cref
APP_AFTER_term := python3 tools/wrapcheck.py sdk/libglos/wrap.list build/apps/TERM.map
APP_CFLAGS_term := -Ithird_party/tinyssh -Ithird_party/tinyssh/cryptoint     # (2026-12-14: termsig's SHA-256,
                                        # libsshc's: the Files pane's SFTP)
# Archives read and ZIPs written (Files' folders, phase E): the reader and writer, the packer, the loader's unpacker.
# (7z archives: the LZMA SDK's reader, third_party/lzma, unchanged; arc7z.c is ours between it and arc.c)
LZMA_SRCS := $(addprefix third_party/lzma/,7zArcIn.c 7zDec.c LzmaDec.c Lzma2Dec.c Bcj2.c Bra.c Bra86.c Delta.c 7zBuf.c 7zStream.c)
ARC_SRCS := apps/shared/arc.c apps/shared/arc7z.c apps/shared/lzh.c apps/shared/deflate.c loader/inflate.c $(LZMA_SRCS) \
            apps/shared/fatimg.c
# Pictures read and written: one code in the viewer and the editor (apps/shared/picfile.c).
# (... and folders on other computers over SFTP, phase F: apps/shared/remote.c on the SSH client's library.)
APP_HOST_LIBS_files := $(ARC_SRCS) apps/shared/picfile.c apps/shared/thumbs.c apps/shared/remote.c apps/shared/sessions.c \
    build/host/libsshc32.a apps/shared/drives.c apps/shared/endflow.c
APP_LIBS_files := $(ARC_SRCS) apps/shared/picfile.c apps/shared/thumbs.c apps/shared/remote.c apps/shared/sessions.c \
    build/sdk/libsshc.a apps/shared/drives.c apps/shared/endflow.c
APP_HOST_LIBS_images := apps/shared/picfile.c apps/shared/thumbs.c
APP_HOST_LIBS_paint := apps/shared/picfile.c $(ARC_SRCS)     # (its layered pictures: OpenRaster's ZIPs)
APP_LIBS_images := apps/shared/picfile.c apps/shared/thumbs.c
APP_LIBS_paint := apps/shared/picfile.c $(ARC_SRCS)
# Sound in memory and WAV files (the Sound Recorder's takes, phase F).
APP_HOST_LIBS_recorder := apps/shared/wave.c
APP_LIBS_recorder := apps/shared/wave.c
# Sound files as they are played (the Player, phase F): WAV piece by piece, MOD modules.
SOURCE_SRCS := apps/shared/source.c apps/shared/wave.c apps/shared/mod.c apps/shared/s3m.c apps/shared/xm.c \
               apps/shared/packed.c apps/shared/packedv.c
APP_HOST_LIBS_player := $(SOURCE_SRCS) apps/shared/smf.c apps/shared/midiplay.c
APP_LIBS_player := $(SOURCE_SRCS) apps/shared/smf.c apps/shared/midiplay.c
# Songs as MIDI Studio holds them (phase F), read from and written as MIDI files, and played as the Player plays them.
APP_HOST_LIBS_studio := apps/shared/song.c apps/shared/smf.c apps/shared/midiplay.c
APP_LIBS_studio := apps/shared/song.c apps/shared/smf.c apps/shared/midiplay.c
# Chat (phase F): IRC, and its connection: a thread with TLS on GLOS (so the lock round the C library, as every
# program with threads); on the host, where there is no network, a stand-in (Chat's suite talks to CHAT -demo).
APP_HOST_LIBS_chat := apps/shared/irc.c apps/shared/ircnet_none.c
APP_LIBS_chat := apps/shared/irc.c apps/shared/ircnet.c build/sdk/libtls.a build/sdk/libbearssl.a
APP_DEPS_chat := build/sdk/gloswrap.opt tools/wrapcheck.py
APP_LINK_chat := @build/sdk/gloswrap.opt -Wl,-Map,build/apps/CHAT.map -Wl,--cref
APP_AFTER_chat := python3 tools/wrapcheck.py sdk/libglos/wrap.list build/apps/CHAT.map
# The Web Reader (phase F): HTML read, URLs, pictures as Images has them; pages fetched on a thread by GLOS's HTTP
# client (TLS: BearSSL), so the lock round the C library; on the host, where there is no network, a stand-in (its
# suite reads pages from the test drive).
WEB_SRCS := apps/shared/html.c apps/shared/url.c apps/shared/picfile.c apps/shared/gemtext.c
APP_HOST_LIBS_web := $(WEB_SRCS) apps/shared/webget_none.c
APP_LIBS_web := $(WEB_SRCS) apps/shared/webget.c apps/shared/smallweb.c build/sdk/libhttp.a build/sdk/libtls.a build/sdk/libbearssl.a
APP_DEPS_web := build/sdk/gloswrap.opt tools/wrapcheck.py
APP_LINK_web := @build/sdk/gloswrap.opt -Wl,-Map,build/apps/WEB.map -Wl,--cref
APP_AFTER_web := python3 tools/wrapcheck.py sdk/libglos/wrap.list build/apps/WEB.map
# The skiing game (phase F): its mountains, runs and tables (whole numbers: the same on every build).
SKI_SRCS := apps/shared/skimount.c apps/shared/skirun.c apps/shared/skitable.c
APP_HOST_LIBS_ski := $(SKI_SRCS)
APP_LIBS_ski := $(SKI_SRCS)
# Help (phase F): the user guide's pages (help/*.MD) as one file beside the programs, held to the guide's rules
# as it is made (tools/mkhelp.py: a link that goes nowhere, a page not in the contents, stops the build). (Parity plan
# S9) Its pictures (help/*.PNG) packed into it too, each shown by a page (the tour's, TOUR.MD's); HELP.EXE unpacks
# them (apps/help/helpdat.c, loader/inflate.c).
HELP_PAGES := $(wildcard help/*.MD)
HELP_PICTURES := $(wildcard help/*.PNG)
APP_DEPS_help := build/apps/HELP.DAT
APP_LIBS_help := loader/inflate.c
APP_HOST_LIBS_help := loader/inflate.c
build/apps/HELP.DAT: $(HELP_PAGES) $(HELP_PICTURES) tools/mkhelp.py
	@mkdir -p build/apps
	$(Q)python3 tools/mkhelp.py $@ $(HELP_PAGES) $(HELP_PICTURES)
# The tour's pictures (help/*.PNG; S9), committed: GLOS's own screens as the host draws them (the GUI goldens' shots and
# the window manager's demonstration desktop), cut and made smaller by tools/mktourpics.py. `make tour-pictures` (the
# dev container's, as gui-goldens) makes them again when the look they show changes; then they are committed, and the
# tour's scripts' pictures (help-tour.txt) change with them.
.PHONY: tour-pictures tour-pictures-run
tour-pictures:
	$(Q)$(DEV) $(MAKE) -s RETROGPU=$(RETROGPU) tour-pictures-run
tour-pictures-run: gui-goldens-run build/host/wm-desk-32.png
	$(Q)python3 tools/mktourpics.py
# The games dashboard's mock screens (docs/v1/apps/dashboard-plan.md, step D0: a proposal, nothing of it shipped): a
# host-only prototype, tests/host/dashmock.c, drawn by the real toolkit on the shim, its scripts tests/host/dashmock/.
# `make dash-mock` (the dev container's, as gui-goldens) draws the Library and the Store at 640x480x8 (the flat look),
# 800x600x16 and 1024x768x32 (the full one) into build/host/dashmock-shots/, and tests/host/dashmock/pack.py writes them,
# packed, into docs/v1/apps/dashboard-mock/ (committed: the plan shows them). Not in APPS, not in gui-goldens or Loop
# A's suites, never built for GLOS: nothing of it is in GLOS's image.
DASHMOCK_SCREENS := 640:480:8:flat 800:600:16:full 1024:768:32:full
.PHONY: dash-mock dash-mock-run
dash-mock:
	$(Q)$(DEV) $(MAKE) -s RETROGPU=$(RETROGPU) dash-mock-run
build/host/dashmock: tests/host/dashmock.c apps/dash/look.c apps/dash/look.h $(GUI_SRCS) sdk/gui/guiint.h include/glos/gui.h include/glos/api.h \
                     include/glos/glos.h tests/host/glosshim.c $(LIBGLOS_GFX) kernel/wm/theme.c kernel/include/theme.h \
                     $(GUI_WM_DEPS) kernel/include/keymap.h $(CFG_SRCS) $(CP_SRCS) include/glos/config.h include/glos/tz.h \
                     sdk/config/assoc.c
	@mkdir -p build/host
	$(Q)$(GUI_HOST) -Dmain=app_main -c -o build/host/dashmock-app.o tests/host/dashmock.c
	$(Q)$(GUI_HOST) -o $@ build/host/dashmock-app.o apps/dash/look.c tests/host/glosshim.c $(GUI_SRCS) $(LIBGLOS_GFX) \
	  kernel/lib/png.c $(CFG_SRCS) $(CP_SRCS) sdk/config/assoc.c -lm
dash-mock-run: build/host/dashmock build/apps/PDFFONTS.DAT
	@rm -rf build/host/dashmock-shots && mkdir -p build/host/dashmock-shots
	@set -e; for z in $(DASHMOCK_SCREENS); do set -- $$(echo $$z | tr : ' '); w=$$1 h=$$2 b=$$3 look=$$4; \
	  for t in library store; do d=build/host/dashmock-shots/$$t-$${w}x$${h}x$$b; mkdir -p $$d; \
	    rm -rf build/host/dashmock-drives; cp -r tests/gui/drives build/host/dashmock-drives; \
	    cp sdk/gui/fonts/SMOOTH.DAT sdk/gui/fonts/FONTS.DAT sdk/gui/fonts/ICONS.DAT build/apps/PDFFONTS.DAT \
	      build/host/dashmock-drives/C/GLOS/; \
	    { echo "screen $$w $$h"; [ $$look = flat ] || echo "config display font_smoothing on"; \
	      cat tests/host/dashmock/$$t.txt; } > $$d/script.txt; \
	    GLOS_HOST_DRIVES=build/host/dashmock-drives build/host/dashmock $$d/script.txt $$d $$b > $$d/run.log \
	      || { echo "dash-mock: $$t at $${w}x$${h}x$$b:"; cat $$d/run.log; exit 1; }; \
	    grep -qx "DASHMOCK look $${w}x$${h}x$$b $$look" $$d/run.log \
	      || { echo "dash-mock: $$t at $${w}x$${h}x$$b: not the $$look look"; cat $$d/run.log; exit 1; }; \
	  done; done
	$(Q)python3 tests/host/dashmock/pack.py build/host/dashmock-shots docs/v1/apps/dashboard-mock
# GLOS's own wallpapers (owner, 2026-11-26): four synthwave scenes at 1600 by 1200, drawn by tools/mkwalls.py from
# nothing (no outside picture), into GLOS's WALLS folder; the desktop's default stays the theme's colour.
WALL_NAMES := SUNSET.PNG NIGHTCTY.PNG NEONROAD.PNG STARGRID.PNG
WALLS := $(addprefix build/glos/WALLS/,$(WALL_NAMES))
$(WALLS) &: tools/mkwalls.py
	@mkdir -p build/glos/WALLS
	$(Q)python3 tools/mkwalls.py build/glos/WALLS > /dev/null
apps: $(WALLS)
# Disk Tools (phase F): FAT volumes read and added to, the sector jobs; new volumes and partition tables by the
# kernel's own code (kernel/disk: with its boot code, as bytes).
DISKS_SRCS := apps/shared/fatimg.c apps/shared/diskjob.c kernel/disk/fatfmt.c kernel/disk/mbr.c kernel/disk/fdboot.S \
              kernel/disk/mbrboot.S
# (... and backups on another computer over SFTP: apps/shared/backup.c's sets, apps/disks/bknet.c's computer.)
DISKS_NET := apps/shared/backup.c apps/shared/remote.c apps/shared/sessions.c
APP_HOST_LIBS_disks := $(DISKS_SRCS) $(DISKS_NET) build/host/libsshc32.a apps/shared/drives.c
APP_LIBS_disks := $(DISKS_SRCS) $(DISKS_NET) build/sdk/libsshc.a apps/shared/drives.c
APP_DEPS_disks := build/sdk/gloswrap.opt tools/wrapcheck.py kernel/disk/disk.h
APP_LINK_disks := @build/sdk/gloswrap.opt -Wl,-Map,build/apps/DISKS.map -Wl,--cref
APP_MARK_disks := --system              # (N6g.6b: FS's sectors, format and defrag: the system VM's always)
APP_AFTER_disks := python3 tools/wrapcheck.py sdk/libglos/wrap.list build/apps/DISKS.map
# The Games Library's games (phase F): the known games, the library's file and scan; pictures as Images has them.
GAMES_SRCS := apps/shared/gamedb.c apps/shared/gamelib.c apps/shared/picfile.c apps/shared/thumbs.c
APP_HOST_LIBS_games := $(GAMES_SRCS)
APP_LIBS_games := $(GAMES_SRCS)
# PDF files read and drawn (the PDF Viewer, phase F); its stand-in fonts as one file beside the program. (Its TrueType
# reader is the toolkit's since the parity plan's R1: sdk/gui/ttf.c, in libgui.a and GUI.SHL.)
PDF_SRCS := apps/shared/pdf.c apps/shared/pdfnav.c apps/shared/pdfcrypt.c apps/shared/pdfdraw.c apps/shared/pdffont.c \
            apps/shared/psfont.c apps/shared/picfile.c loader/inflate.c
APP_HOST_LIBS_pdf := $(PDF_SRCS) build/host/libpdfbr32.a
APP_LIBS_pdf := $(PDF_SRCS) build/sdk/libbearssl.a build/sdk/libgui.a     # (libgui.a again: ttf.o for pdffont.c)
# A locked PDF's hashes and AES (apps/shared/pdfcrypt.c) are BearSSL's: the DOS program links build/sdk/libbearssl.a;
# the host's program and tests are 32-bit, and take the few files of it they use, built so.
PDF_BR := hash/md5 hash/sha2small hash/sha2big symcipher/aes_big_cbcdec symcipher/aes_big_cbcenc symcipher/aes_big_dec \
          symcipher/aes_big_enc symcipher/aes_common codec/dec32be codec/dec32le codec/enc32be codec/enc32le codec/dec64be \
          codec/enc64be
PDF_BR_OBJS := $(addprefix build/host/pdfbr32/,$(addsuffix .o,$(notdir $(PDF_BR))))
build/host/libpdfbr32.a: $(addprefix third_party/bearssl/src/,$(addsuffix .c,$(PDF_BR)))
	@mkdir -p build/host/pdfbr32
	$(Q)echo "  CC      $@"
	$(Q)for f in $(PDF_BR); do \
	    $(HOST_CC) -m32 -O2 -Ithird_party/bearssl/inc -Ithird_party/bearssl/src -c -o build/host/pdfbr32/$$(basename $$f).o \
	      third_party/bearssl/src/$$f.c || exit 1; \
	  done
	$(Q)ar rcs $@ $(PDF_BR_OBJS)
APP_DEPS_pdf := build/apps/PDFFONTS.DAT build/sdk/gloswrap.opt tools/wrapcheck.py
# (the next page drawn ahead on a worker's thread: the C library under libglos's lock)
APP_LINK_pdf := @build/sdk/gloswrap.opt -Wl,-Map,build/apps/PDF.map -Wl,--cref
APP_AFTER_pdf := python3 tools/wrapcheck.py sdk/libglos/wrap.list build/apps/PDF.map
# The Control Panel's Devices page and the Task Manager's: the PCI devices' names (tools/mkpciids.py made the file
# from the PCI ID Project's list; THIRD_PARTY.md), beside the program, and the words for the rest (devname.c).
# (Custom Resolutions, display modes M5: RetroGPU's HAL's EDID editing and timing formulas, as the kernel links them)
# (The Startup lists, the Control Panel's and the Task Manager's: [desktop] start and start_off as one list.)
DEVNAME_SRCS := apps/shared/pciids.c apps/shared/devname.c loader/inflate.c apps/shared/drives.c \
                apps/shared/usbtree.c   # (drives.c: U7's drives under their devices; usbtree.c: USB_LIST's tree, 2.36)
# (The Updates page's Restart now: GLOS asked to end as the Start menu asks it, apps/shared/endflow.c, FILES' too.)
APP_LIBS_control := $(DEVNAME_SRCS) $(RETROGPU)/hal/src/mode/edid.c $(RETROGPU)/hal/src/mode/timing.c \
                    apps/shared/startup.c apps/shared/endflow.c
APP_HOST_LIBS_control := $(DEVNAME_SRCS) $(RETROGPU)/hal/src/mode/edid.c \
                         $(RETROGPU)/hal/src/mode/timing.c apps/shared/startup.c apps/shared/endflow.c
APP_LIBS_monitor := apps/shared/startup.c $(DEVNAME_SRCS)
APP_HOST_LIBS_monitor := apps/shared/startup.c $(DEVNAME_SRCS)
APP_CFLAGS_control := -I$(RETROGPU)/hal/include
# (2026-12-20: the Desktop page's picture made by a toolkit task, a worker's thread: libglos's lock of its own, so
# that its static copy, make shared-statics, has it as well as the shared link)
APP_DEPS_control := build/apps/PCIIDS.DAT build/apps/USBIDS.DAT build/sdk/gloswrap.opt tools/wrapcheck.py
APP_LINK_control := @build/sdk/gloswrap.opt -Wl,-Map,build/apps/CONTROL.map -Wl,--cref
APP_AFTER_control := python3 tools/wrapcheck.py sdk/libglos/wrap.list build/apps/CONTROL.map
APP_DEPS_monitor := build/apps/PCIIDS.DAT build/apps/USBIDS.DAT
build/apps/PCIIDS.DAT: apps/control/pciids/PCIIDS.DAT
	@mkdir -p build/apps
	$(Q)cp $< $@
build/apps/USBIDS.DAT: apps/control/usbids/USBIDS.DAT
	@mkdir -p build/apps
	$(Q)cp $< $@
# Controls (docs/v1/toolkit-parity-plan.md 7, step P1): every widget on show, with the code that made its page, cut out
# of its sources at build time between their marks by tools/mksnips.py (so the reference can't drift from what runs);
# its Dialogs page's background work has a thread, so the C library's lock and the map's check, as Notepad's.
CONTROLS_SRCS := $(wildcard apps/controls/*.c)
build/controls/snips.h: $(CONTROLS_SRCS) tools/mksnips.py
	@mkdir -p build/controls
	$(Q)python3 tools/mksnips.py $@ $(CONTROLS_SRCS) > /dev/null
build/host/controls build/apps/CONTROLS.EXE: build/controls/snips.h
APP_CFLAGS_controls := -Ibuild/controls
APP_DEPS_controls := build/sdk/gloswrap.opt tools/wrapcheck.py
APP_LINK_controls := @build/sdk/gloswrap.opt -Wl,-Map,build/apps/CONTROLS.map -Wl,--cref
APP_AFTER_controls := python3 tools/wrapcheck.py sdk/libglos/wrap.list build/apps/CONTROLS.map
build/apps/PDFFONTS.DAT: $(wildcard apps/pdf/fonts/*.TTF) tools/mkpdffonts.py
	@mkdir -p build/apps
	$(Q)python3 tools/mkpdffonts.py --pack apps/pdf/fonts $@
build/host/libsshc32.a: $(SSHC_SRCS) sdk/sshc/random.c $(TINYSSH_SRCS) $(MLKEM_SRCS) include/glos/sshc.h include/glos/sftpc.h
	@mkdir -p build/host/sshc32
	$(Q)echo "  CC      $@"
	$(Q)rm -f $@ build/host/sshc32/*.o
	$(Q)for f in $(SSHC_SRCS) sdk/sshc/random.c $(TINYSSH_SRCS); do \
	    $(HOST_CC) -m32 -O1 -g $(SSHC_FLAGS) -c -o build/host/sshc32/$$(basename $$f .c).o $$f || exit 1; \
	  done
	$(Q)for f in $(MLKEM_SRCS); do \
	    $(HOST_CC) -m32 -O1 -g $(SSHC_FLAGS) -c -o build/host/sshc32/mk_$$(basename $$f .c).o $$f || exit 1; \
	  done
	$(Q)ar rcs $@ build/host/sshc32/*.o
$(foreach a,$(APPS),$(eval $(call app_host,$(a))))
# PKG on the host (not one of APPS: its window's #host-only GUI scripts, tests/gui/pkg-*.txt), as app_host builds the
# APPS, with its network made up (tests/host/pkgshim.c: http://HOST/PATH served from GLOS_HOST_DRIVES's net/HOST/PATH,
# slowly by the shim's clock, so that a script's keys land while the work runs; no TLS, so no https source is
# reached) and its own files' DOS paths taken to GLOS_HOST_DRIVES (tests/host/pkgshim.h, forced into pkg.c and
# sigcheck.c). Built with AddressSanitizer: a freed widget used, or the like, ends the run.
PKG_HOST_FLAGS := -fsanitize=address -fno-omit-frame-pointer -Ithird_party/stb -Ithird_party/bearssl/inc -Ikernel/ssh \
                  -Ithird_party/tinyssh -Ithird_party/tinyssh/cryptoint -Iapps/shared
build/host/pkg: $(wildcard apps/pkg/*.c apps/pkg/*.h) apps/shared/sigcheck.c apps/shared/sigcheck.h tests/host/pkgshim.c \
                tests/host/pkgshim.h include/glos/shlib.h build/host/libsshc32.a build/host/libpdfbr32.a $(GUI_SRCS) \
                sdk/gui/guiint.h sdk/gui/vlistint.h sdk/gui/menuint.h include/glos/gui.h include/glos/api.h \
                include/glos/glos.h \
                include/glos/http.h include/glos/tls.h tests/host/glosshim.c $(LIBGLOS_GFX) kernel/wm/theme.c \
                kernel/include/theme.h $(GUI_WM_DEPS) kernel/include/keymap.h $(CFG_SRCS) $(CP_SRCS) include/glos/config.h \
                include/glos/tz.h sdk/config/assoc.c
	@mkdir -p build/host
	$(Q)$(GUI_HOST) $(PKG_HOST_FLAGS) -include tests/host/pkgshim.h -Dmain=app_main -c -o build/host/pkg-app.o apps/pkg/pkg.c
	$(Q)$(GUI_HOST) $(PKG_HOST_FLAGS) -include tests/host/pkgshim.h -c -o build/host/pkg-sigcheck.o apps/shared/sigcheck.c
	$(Q)$(GUI_HOST) $(PKG_HOST_FLAGS) -o $@ build/host/pkg-app.o build/host/pkg-sigcheck.o apps/pkg/win.c apps/pkg/zip.c \
	  tests/host/pkgshim.c tests/host/glosshim.c $(GUI_SRCS) $(LIBGLOS_GFX) kernel/lib/png.c $(CFG_SRCS) $(CP_SRCS) \
	  sdk/config/assoc.c build/host/libsshc32.a build/host/libpdfbr32.a -lm
# (The Control Panel's picture of the desktop is made by FILES' wallpaper code: apps/control/look.c. Its static copy
# too, make shared-statics: 2026-12-20, it had been left as it was when the header changed.)
build/host/control build/apps/CONTROL.EXE build/apps/static/CONTROL.EXE: apps/files/wallmake.h
# (U7's removable drives, apps/shared/drives.c: its header's users)
build/host/files build/apps/FILES.EXE build/host/disks build/apps/DISKS.EXE build/host/control build/apps/CONTROL.EXE \
build/host/monitor build/apps/MONITOR.EXE: apps/shared/drives.h
build/host/control build/apps/CONTROL.EXE build/host/monitor build/apps/MONITOR.EXE: apps/shared/usbtree.h
build/host/files build/apps/FILES.EXE build/host/control build/apps/CONTROL.EXE: apps/shared/endflow.h
GUI_SCRIPTS := $(wildcard tests/gui/*.txt)
# (A:, C:\HX, C:\OUT and C:\TEST are the Loop A machine's own, which the file manager's tree shows. A script's
# `#fixture NAME` lines: tests/gui/mkNAME.py makes more on the drives' copy for its runs alone, mkbig.py's C:\BIG,
# or takes some away, mknofaces.py's C:\GLOS\PDFFONTS.DAT. An `expect` line's %BITS% is 16 here, the run it is
# checked against; Loop A's native suite puts its case's depth there.)
gui-goldens:
	$(Q)$(DEV) $(MAKE) -s RETROGPU=$(RETROGPU) gui-goldens-run
gui-goldens-run: build/host/guitest $(addprefix build/host/,$(APPS)) build/host/pkg build/apps/PDFFONTS.DAT build/apps/HELP.DAT \
                 build/apps/PCIIDS.DAT build/apps/USBIDS.DAT
	@rm -rf build/host/gui build/host/gui-drives && mkdir -p build/host/gui
	@set -e; for t in $(GUI_SCRIPTS); do n=$$(basename $$t .txt); \
	  if head -1 $$t | grep -q '^#loopa-run-only'; then continue; fi; prog=$$(awk '$$1=="run"{print tolower($$2); exit}' $$t); \
	  prog=$${prog%.exe}; mkdir -p build/host/gui/$$n; for b in 8 16 32; do rm -rf build/host/gui-drives; \
	    cp -r tests/gui/drives build/host/gui-drives; rm -rf build/host/gui-remote; cp -r tests/gui/remote build/host/gui-remote; \
	    cp sdk/gui/fonts/SMOOTH.DAT sdk/gui/fonts/FONTS.DAT sdk/gui/fonts/ICONS.DAT build/apps/PDFFONTS.DAT build/apps/HELP.DAT build/apps/PCIIDS.DAT build/apps/USBIDS.DAT build/host/gui-drives/C/GLOS/; \
	    mkdir -p build/host/gui-drives/A build/host/gui-drives/C/HX build/host/gui-drives/C/OUT build/host/gui-drives/C/TEST; \
	    for f in $$(sed -n 's/^#fixture //p' $$t); do python3 -I tests/gui/mk$$f.py build/host/gui-drives; done; \
	    GLOS_HOST_DRIVES=build/host/gui-drives GLOS_HOST_REMOTE=build/host/gui-remote build/host/$$prog $$t build/host/gui/$$n $$b \
	      > build/host/gui/$$n-$$b.log \
	      || { echo "gui-goldens: $$n at $$b bits:"; cat build/host/gui/$$n-$$b.log; exit 1; }; done; \
	  grep -q '^#loopa-only' $$t || sed -n 's/^expect //p' $$t | sed 's/%BITS%/16/g' | while IFS= read -r e; do \
	    grep -qxF -- "$$e" build/host/gui/$$n-16.log || { echo "gui-goldens: $$n: no line '$$e'"; exit 1; }; done; \
	  echo "gui-goldens: $$n $$(grep -c ^SHOT build/host/gui/$$n-8.log) shots"; done

# (`make fonts` makes kernel/gfx/fonts again from FONT_DIR's TrueType files: on the host, with python3-pil.)
FONT_DIR ?= /usr/share/fonts/truetype/dejavu
# (M10 step G: Latin Extended-A, Greek, Cyrillic and the punctuation they need; the monospaced font has what code
# page 437 draws too, box drawing and blocks for the terminal and DOS programs' output.)
FONT_TEXT := 0x192,0x2C6-0x2C7,0x2D8-0x2DD,0x370-0x3FF,0x400-0x45F,0x2010-0x2027,0x2030-0x203A
FONT_SIGNS := 0x20AC,0x2116,0x2122,0x2190-0x2193
FONT_437 := 0x207F,0x20A7,0x20AC,0x2116,0x2122,0x2190-0x2193,0x2219-0x221A,0x221E,0x2229,0x2248,0x2261,0x2264-0x2265
FONT_437 := $(FONT_437),0x2310,0x2320-0x2321,0x23BA-0x23BD,0x2500-0x257F,0x2580-0x259F,0x25A0
# (And the toolkit's font smoothing, M10: the same glyphs anti-aliased, sdk/gui/fonts/SMOOTH.DAT, C:\GLOS's.)
# The FM driver's instruments and tables (kernel/drv/fmbank.c, fmtab.c) again, from tools/mkfmbank.py, where the
# instruments are written (Fifth Wheel's, extended: the owner's choice, 2026-11-26). Kept in the repository.
fmbank:
	$(Q)python3 -I tools/mkfmbank.py kernel/drv/fmbank.c kernel/drv/fmtab.c
fonts:
	@mkdir -p build/fonts sdk/gui/fonts
	$(Q)python3 tools/mkfont.py $(FONT_DIR)/DejaVuSans.ttf 11 ui --last 0x17F --ranges $(FONT_TEXT),$(FONT_SIGNS) \
	  --smooth build/fonts/ui.aa > kernel/gfx/fonts/ui.c
	$(Q)python3 tools/mkfont.py $(FONT_DIR)/DejaVuSans-Bold.ttf 11 bold --last 0x17F --ranges $(FONT_TEXT),$(FONT_SIGNS) \
	  --smooth build/fonts/bold.aa > kernel/gfx/fonts/bold.c
	$(Q)python3 tools/mkfont.py $(FONT_DIR)/DejaVuSansMono.ttf 11 mono --last 0x17F --ranges $(FONT_TEXT),$(FONT_437) \
	  --smooth build/fonts/mono.aa > kernel/gfx/fonts/mono.c
	$(Q)python3 tools/mkfont.py $(FONT_DIR)/DejaVuSans.ttf 9 small --last 0xFF > kernel/gfx/fonts/small.c   # (2026-12-14:
	# the tool windows' titles; ASCII and Latin-1 alone, 4.3 KB of the kernel's image)
	$(Q)for z in "0 9" "2 14"; do set -- $$z; \
	  python3 tools/mkfont.py $(FONT_DIR)/DejaVuSans.ttf $$2 ui --last 0x17F --ranges $(FONT_TEXT),$(FONT_SIGNS) \
	    --smooth build/fonts/ui$$1.aa --chunk build/fonts/ui$$1.fn --size $$1 || exit 1; \
	  python3 tools/mkfont.py $(FONT_DIR)/DejaVuSans-Bold.ttf $$2 bold --last 0x17F --ranges $(FONT_TEXT),$(FONT_SIGNS) \
	    --smooth build/fonts/bold$$1.aa --chunk build/fonts/bold$$1.fn --size $$1 || exit 1; \
	  python3 tools/mkfont.py $(FONT_DIR)/DejaVuSansMono.ttf $$2 mono --last 0x17F --ranges $(FONT_TEXT),$(FONT_437) \
	    --smooth build/fonts/mono$$1.aa --chunk build/fonts/mono$$1.fn --size $$1 || exit 1; done
	$(Q){ printf 'GLOSFN1\n'; cat build/fonts/ui0.fn build/fonts/bold0.fn build/fonts/mono0.fn \
	  build/fonts/ui2.fn build/fonts/bold2.fn build/fonts/mono2.fn; } > sdk/gui/fonts/FONTS.DAT
	$(Q){ printf 'GLOSAA1\n'; cat build/fonts/ui.aa build/fonts/bold.aa build/fonts/mono.aa \
	  build/fonts/ui0.aa build/fonts/bold0.aa build/fonts/mono0.aa \
	  build/fonts/ui2.aa build/fonts/bold2.aa build/fonts/mono2.aa; } > sdk/gui/fonts/SMOOTH.DAT
# GLOS's icons (docs/gui.md 1.11): the colour ones from Farm-Fresh (sdk/gui/icons/colour.list ->
# sdk/gui/fonts/ICONS.DAT, beside the programs as FONTS.DAT is) and the one-colour glyphs from Font Awesome Free
# (sdk/gui/icons/glyphs.list -> sdk/gui/glyphs.c, in the toolkit). Both kept in the repository. On the host,
# with python3-pil; the sets are pinned in tools/setup/versions.mk.
icons:
	$(Q)tools/setup/fetch.sh $(FARMFRESH_URL) $(FARMFRESH_SHA256) $(MGA_CACHE)/dl/$(notdir $(FARMFRESH_URL))
	$(Q)tools/setup/fetch.sh $(FONTAWESOME_URL) $(FONTAWESOME_SHA256) $(MGA_CACHE)/dl/$(notdir $(FONTAWESOME_URL))
	$(Q)python3 -I tools/mkicons.py $(MGA_CACHE)/dl/$(notdir $(FARMFRESH_URL)) $(MGA_CACHE)/dl/$(notdir $(FONTAWESOME_URL)) \
	  sdk/gui/icons sdk/gui/fonts/ICONS.DAT sdk/gui/glyphs.c

# The SSH layer (kernel/ssh) on host sockets against OpenSSH's client
# (tests/host/sshd_test.sh): native, on the host, which has ssh.
SSH_SRCS := kernel/ssh/ssh.c kernel/ssh/sshbuf.c kernel/ssh/sshkeys.c kernel/ssh/sshpw.c
build/host/sshd: tests/host/sshd.c $(SSH_SRCS) $(wildcard kernel/ssh/*.h) $(TINYSSH_SRCS) $(MLKEM_SRCS)
	@mkdir -p build/host
	$(Q)echo "  CC      $@"
	$(Q)gcc -O2 -g -Wall -Wextra -Ikernel/ssh -Ithird_party/tinyssh -Ithird_party/tinyssh/cryptoint -Ithird_party/mlkem \
	  -o $@ tests/host/sshd.c $(SSH_SRCS) $(TINYSSH_SRCS) $(MLKEM_SRCS)
ssh-test: build/host/sshd build/host/sshc_test
	$(Q)tests/host/sshd_test.sh build/host/sshd build/host/sshc_test
# ... and the post-quantum key exchange both ways against OpenSSH 10 in a container (tests/sshd-pq): make ssh-pq-test
ssh-pq-test: build/host/sshd build/host/sshc_test
	$(Q)tests/host/sshpq_test.sh build/host/sshd build/host/sshc_test

# ---- GLOSLDR.SYS: the 16-bit loader (Open Watcom, small model) with no DOS under it (docs/v1/native-dos.md, native
# boot): GLOS's boot sector loads it at 0060:0000h; its first 512 bytes (loader/nprelude.S) run the .EXE after them
# in place. (-dNATIVE: the loader's only build since GLOS.EXE, its DOS build, went at hosted mode's end, step 7c)
NATIVE_OBJS := build/ow/native/nstart.obj build/ow/native/main.obj build/ow/native/nlib.obj build/ow/native/fatro.obj \
               build/ow/native/letters.obj \
               build/ow/native/lowlevel.obj build/ow/native/stub.obj build/ow/native/cfg.obj build/ow/native/tz.obj \
               build/ow/native/inflate.obj build/ow/native/cp.obj build/ow/native/cp_tables.obj build/ow/native/xmrecv.obj
NATIVE_FILES := build/ow/native/nstart.obj,build/ow/native/main.obj,build/ow/native/nlib.obj,build/ow/native/fatro.obj,build/ow/native/letters.obj,build/ow/native/lowlevel.obj,build/ow/native/stub.obj,build/ow/native/cfg.obj,build/ow/native/tz.obj,build/ow/native/inflate.obj,build/ow/native/cp.obj,build/ow/native/cp_tables.obj,build/ow/native/xmrecv.obj
NWCC := $(WCC16) -bt=dos -ms -3 -os -s -zq -we -iinclude -dNATIVE
build/ow/native/main.obj: loader/main.c loader/inflate.h loader/xmrecv.h include/glos/bootinfo.h include/glos/config.h kernel/disk/letters.h build/build_id \
                          loader/unpack32.h build/ow/native/unpack32.inc
	@mkdir -p $(dir $@)
	$(Q)echo "  WCC16   $< (native)"
	$(Q)$(NWCC) -dGLOS_BUILD="\"$(BUILD_ID)\"" -dINFL_FAR=far -ibuild/ow/native -fo=$@ $<
build/ow/native/nlib.obj build/ow/native/inflate.obj build/ow/native/xmrecv.obj: build/ow/native/%.obj: loader/%.c loader/inflate.h loader/xmrecv.h kernel/fs/fat.h
	@mkdir -p $(dir $@)
	$(Q)echo "  WCC16   $< (native)"
	$(Q)$(NWCC) -dINFL_FAR=far -fo=$@ $<
# (FAT_READ_ONLY: the loader reads, and writes sectors in place; fat.c's writing half left out. Its own name, so that
# a tree's fat.obj from before the flag is never taken for it: make doesn't see a recipe's flags change)
build/ow/native/fatro.obj: kernel/fs/fat.c kernel/fs/fat.h
	@mkdir -p $(dir $@)
	$(Q)echo "  WCC16   $< (native)"
	$(Q)$(NWCC) -dFAT_READ_ONLY -fo=$@ $<
build/ow/native/letters.obj: kernel/disk/letters.c kernel/disk/letters.h
	@mkdir -p $(dir $@)
	$(Q)echo "  WCC16   $< (native)"
	$(Q)$(NWCC) -fo=$@ $<
build/ow/native/tz.obj build/ow/native/cp.obj build/ow/native/cp_tables.obj: build/ow/native/%.obj: sdk/config/%.c include/glos/config.h include/glos/cp.h
	@mkdir -p $(dir $@)
	$(Q)echo "  WCC16   $< (native)"
	$(Q)$(NWCC) -fo=$@ $<
# (the loader's cfg.c without the settings' labels and descriptions: its 64 KB DGROUP, tools/cfgstrip.py)
build/ow/native/cfg_native.c: sdk/config/cfg.c tools/cfgstrip.py
	@mkdir -p $(dir $@)
	$(Q)python3 tools/cfgstrip.py $< $@ > /dev/null
build/ow/native/cfg.obj: build/ow/native/cfg_native.c include/glos/config.h include/glos/tz.h
	$(Q)echo "  WCC16   sdk/config/cfg.c (native, no labels)"
	$(Q)$(NWCC) -isdk/config -fo=$@ $<
# (templates, sdk/config/mask.c: parity plan V1. Built by the loader's compiler in the ordinary build, so that it
# keeps to what 16-bit Open Watcom takes, but not linked: the loader asks nothing, nor SETUP, whose fields have no
# fixed shape: parity plan V5.)
build/ow/native/mask.obj: sdk/config/mask.c include/glos/config.h
	@mkdir -p $(dir $@)
	$(Q)echo "  WCC16   $< (native, not linked)"
	$(Q)$(NWCC) -za -fo=$@ $<
all: build/ow/native/mask.obj
build/ow/native/%.obj: loader/%.asm
	@mkdir -p $(dir $@)
	$(Q)echo "  WASM    $< (native)"
	$(Q)$(OWENV) $(OWBIN)/wasm -q -fo=$@ $<
build/ow/native/nprelude.bin: loader/nprelude.S
	@mkdir -p $(dir $@)
	$(Q)echo "  AS      $<"
	$(Q)$(HOST_CC) -m32 -c -o build/ow/native/nprelude.o $<
	$(Q)objcopy -O binary -j .text build/ow/native/nprelude.o $@
build/ow/native/GLOSN.EXE: $(NATIVE_OBJS)
	$(Q)echo "  WLINK   $@"
	$(Q)$(WLINK) system dos option quiet option map=build/ow/native/GLOSN.map option start=_nstart name $@ \
	  file $(NATIVE_FILES) library $(WATCOM)/lib286/dos/clibs.lib
# ---- the loader's 32-bit unpacker for an LZMA-packed kernel ("GLOL", loader/unpack32.h; 2026-12-24): a flat,
# position-independent blob (the same bytes linked at two bases, or the build stops), carried in GLOSLDR.SYS as a C
# array (build/ow/native/unpack32.inc, main.c's). The LZMA SDK's decoder (third_party/lzma/LzmaDec.c) is the apps'.
UNPACK32_SRCS := loader/unpack32.S loader/unpack32.c third_party/lzma/LzmaDec.c
UNPACK32_CFLAGS := -m32 -march=i486 -Os -ffreestanding -fPIE -fvisibility=hidden -fno-stack-protector -ffunction-sections \
                   -fno-asynchronous-unwind-tables -fno-tree-loop-distribute-patterns -mgeneral-regs-only -nostdinc \
                   -isystem $(shell $(HOST_CC) -m32 -print-file-name=include) -Iloader/freestanding -Ikernel/include/libc
build/unpack32/unpack32.bin: $(UNPACK32_SRCS) loader/unpack32.h loader/unpack32.ld third_party/lzma/LzmaDec.h
	@mkdir -p $(dir $@)
	$(Q)echo "  UNPACK32 $@"
	$(Q)$(HOST_CC) $(UNPACK32_CFLAGS) -Wall -Wextra -Werror -c -o build/unpack32/unpack32s.o loader/unpack32.S
	$(Q)$(HOST_CC) $(UNPACK32_CFLAGS) -Wall -Wextra -Werror -c -o build/unpack32/unpack32.o loader/unpack32.c
	$(Q)$(HOST_CC) $(UNPACK32_CFLAGS) -w -c -o build/unpack32/LzmaDec.o third_party/lzma/LzmaDec.c
	$(Q)for b in 0 0x00ABC000; do ld -m elf_i386 -static -nostdlib --gc-sections --no-warn-rwx-segments \
	  --defsym=UNPACK32_BASE=$$b -T loader/unpack32.ld \
	  -o build/unpack32/at$$b.elf build/unpack32/unpack32s.o build/unpack32/unpack32.o build/unpack32/LzmaDec.o \
	  && objcopy -O binary build/unpack32/at$$b.elf build/unpack32/at$$b.bin || exit 1; done
	$(Q)cmp -s build/unpack32/at0.bin build/unpack32/at0x00ABC000.bin \
	  || { echo "unpack32: not position-independent (its bytes differ linked at two bases)"; exit 1; }
	$(Q)cp build/unpack32/at0.bin $@
build/ow/native/unpack32.inc: build/unpack32/unpack32.bin
	$(Q)python3 -c "import sys; b = open(sys.argv[1], 'rb').read(); \
	  print('/* build/unpack32/unpack32.bin as bytes (the Makefile makes it) */'); \
	  print('#define UNPACK32_BIN_SIZE %du' % len(b)); \
	  print('static const unsigned char far unpack32_bin[%d] = {' % len(b)); \
	  [print(','.join(str(x) for x in b[i:i + 24]) + ',') for i in range(0, len(b), 24)]; print('};')" $< > $@

build/ow/GLOSLDR.SYS: build/ow/native/nprelude.bin build/ow/native/GLOSN.EXE
	$(Q)echo "  GLOSLDR $@"
	$(Q)cat build/ow/native/nprelude.bin build/ow/native/GLOSN.EXE > $@
native-loader: build/ow/GLOSLDR.SYS

# ---- DOS test programs (Open Watcom, small model): tests/dos/name.c -> build/ow/dos/NAME.EXE
define dos_test
build/ow/dos/$(1).EXE: tests/dos/$(2).c
	@mkdir -p build/ow/dos/obj
	$$(Q)echo "  WCC16   $$<"
	$$(Q)$$(WCC16) -bt=dos -ms -3 -os -zq -we -fo=build/ow/dos/obj/$(2).obj $$<
	$$(Q)$$(WLINK) system dos option quiet option stack=4k name $$@ file build/ow/dos/obj/$(2).obj
endef
$(eval $(call dos_test,HOSTILE,hostile))
$(eval $(call dos_test,XMSTEST,xmstest))
$(eval $(call dos_test,XMSBIG,xmsbig))
$(eval $(call dos_test,ECHOARGS,echoargs))
$(eval $(call dos_test,PCILIST,pcilist))
# SETUP.EXE (docs/v1/setup.md): GLOS's installer for plain DOS and GLOS's own media, in GLOS's look. The large
# model (its copy buffer and screens' tables far), 386 instructions. GLOS's own partition and format code
# (kernel/disk/mbr.c, fatfmt.c) built 16-bit for it (SETUP16: the boot code's bytes from bootcode.h, made from
# fdboot.S and mbrboot.S), so SETUP and DISK INSTALL lay disks out alike. Its typed fields are checked by GLOS's own
# checks (setup/fields.c; parity plan V5): sdk/config's cfg.c, as SET checks a setting (cfg_find, cfg_check), with
# the schema's rows of the settings SETUP asks for alone (SETUP_CFG_KEEP; tools/cfgstrip.py --keep: the whole
# schema was 9 KB more on the setup floppies), and tz.c, which cfg's classes' check calls, built for its large model
# with each function in a segment of its own (-zm) that the link leaves out when nothing calls it (eliminate).
SETUP_CFG_KEEP := net.hostname
SETUP_SRCS := setup/setup.c setup/tui.c setup/dosio.c setup/sha256.c setup/fatnew.c setup/fields.c
SETUP_KSRCS := kernel/disk/mbr.c kernel/disk/fatfmt.c
SETUP_OBJS := $(patsubst setup/%.c,build/ow/setup/obj/%.obj,$(SETUP_SRCS)) \
              $(patsubst kernel/disk/%.c,build/ow/setup/obj/k_%.obj,$(SETUP_KSRCS)) \
              build/ow/setup/obj/c_cfg.obj build/ow/setup/obj/c_tz.obj
build/ow/setup/bootcode.h: kernel/disk/fdboot.S kernel/disk/mbrboot.S tools/setup/bootcode.py
	@mkdir -p build/ow/setup
	$(Q)python3 tools/setup/bootcode.py $@ kernel/disk/fdboot.S kernel/disk/mbrboot.S
build/ow/setup/obj/%.obj: setup/%.c $(wildcard setup/*.h) kernel/disk/disk.h include/glos/config.h build/ow/setup/bootcode.h
	@mkdir -p build/ow/setup/obj
	$(Q)echo "  WCC16   $<"
	$(Q)$(WCC16) -bt=dos -ml -3 -os -zq -we -i=build/ow/setup -i=kernel/disk -i=include -fo=$@ $<
build/ow/setup/cfg_setup.c: sdk/config/cfg.c tools/cfgstrip.py Makefile
	@mkdir -p build/ow/setup
	$(Q)python3 tools/cfgstrip.py $< $@ --keep $(SETUP_CFG_KEEP) > /dev/null
build/ow/setup/obj/c_cfg.obj: build/ow/setup/cfg_setup.c include/glos/config.h include/glos/tz.h
	@mkdir -p build/ow/setup/obj
	$(Q)echo "  WCC16   sdk/config/cfg.c (SETUP: $(SETUP_CFG_KEEP))"
	$(Q)$(WCC16) -bt=dos -ml -3 -os -zq -we -zm -i=include -fo=$@ $<
build/ow/setup/obj/c_tz.obj: sdk/config/tz.c include/glos/tz.h
	@mkdir -p build/ow/setup/obj
	$(Q)echo "  WCC16   $< (SETUP)"
	$(Q)$(WCC16) -bt=dos -ml -3 -os -zq -we -zm -i=include -fo=$@ $<
build/ow/setup/obj/k_%.obj: kernel/disk/%.c kernel/disk/disk.h build/ow/setup/bootcode.h
	@mkdir -p build/ow/setup/obj
	$(Q)echo "  WCC16   $< (SETUP16)"
	$(Q)$(WCC16) -bt=dos -ml -3 -os -zq -we -za -dSETUP16 -i=build/ow/setup -i=kernel/disk -fo=$@ $<
build/ow/SETUP.EXE: $(SETUP_OBJS)
	$(Q)$(WLINK) system dos option quiet option stack=8k option eliminate name $@ $(foreach o,$(SETUP_OBJS),file $(o))
$(eval $(call dos_test,SHAREDOS,sharedos))
$(eval $(call dos_test,HOLDOPEN,holdopen))
$(eval $(call dos_test,FCOPY,fcopy))
$(eval $(call dos_test,SERTEST,sertest))
$(eval $(call dos_test,SERECHO,serecho))
$(eval $(call dos_test,PRNTEST,prntest))
$(eval $(call dos_test,SCRTEXT,scrtext))
$(eval $(call dos_test,CLOCKCHK,clockchk))
$(eval $(call dos_test,SBTEST,sbtest))
$(eval $(call dos_test,CONIN,conin))
$(eval $(call dos_test,MOUSEHND,mousehnd))
$(eval $(call dos_test,CDTEST,cdtest))
$(eval $(call dos_test,EMSTEST,emstest))
$(eval $(call dos_test,RUNOUT,runout))
$(eval $(call dos_test,SESSTEST,sesstest))
$(eval $(call dos_test,TIMECHK,timechk))
$(eval $(call dos_test,POLL16,poll16))
$(eval $(call dos_test,AGPPOKE,agppoke))
$(eval $(call dos_test,SHOTTEST,shottest))
$(eval $(call dos_test,TYPEIN,typein))
$(eval $(call dos_test,I2FTSR,i2ftsr))
$(eval $(call dos_test,FMTEST,fmtest))
$(eval $(call dos_test,NDOSTEST,ndostest))
$(eval $(call dos_test,DOSDIFF,dosdiff))
$(eval $(call dos_test,CONTEST,contest))
$(eval $(call dos_test,DIVTRAP,divtrap))
$(eval $(call dos_test,SHARETST,sharetst))
$(eval $(call dos_test,TIMERTST,timertst))
$(eval $(call dos_test,KBDTEST,kbdtest))
$(eval $(call dos_test,MOUSTST,moustst))
$(eval $(call dos_test,SCRDRAW,scrdraw))
$(eval $(call dos_test,VSYNC,vsync))
$(eval $(call dos_test,GFXTEST,gfxtest))
$(eval $(call dos_test,STUBTSR,stubtsr))
$(eval $(call dos_test,UMBRD,umbrd))
$(eval $(call dos_test,JOYTEST,joytest))
# CENSUS.EXE: the INT 21h census's resident counter (tools/census/census.c; docs/v1/native-dos.md). 8086 code
# (-0) so that its handlers touch no 32-bit register; no stack checks (-s): they run on their callers' stacks.
build/ow/dos/CENSUS.EXE: tools/census/census.c
	@mkdir -p build/ow/dos/obj
	$(Q)echo "  WCC16   $<"
	$(Q)$(WCC16) -bt=dos -ms -0 -os -s -zq -we -fo=build/ow/dos/obj/census.obj $<
	$(Q)$(WLINK) system dos option quiet option stack=2k name $@ file build/ow/dos/obj/census.obj
census: build/ow/dos/CENSUS.EXE
# DPMIMINI.COM: the smallest DPMI client, in assembly (M4a).
build/ow/dos/DPMIMINI.COM: tests/dos/dpmimini.asm
	@mkdir -p build/ow/dos/obj
	$(Q)echo "  WASM    $<"
	$(Q)$(OWENV) $(OWBIN)/wasm -q -fo=build/ow/dos/obj/dpmimini.obj $<
	$(Q)$(WLINK) format dos com option quiet name $@ file build/ow/dos/obj/dpmimini.obj
# GLOS's COMMAND.COM (docs/v1/shell.md, S4c): the real-mode program that programs shelling out are given; the
# shell itself is the kernel's (kernel/shell/cmdcom.c).
build/glos/COMMAND.COM: apps/command/command.asm
	@mkdir -p build/glos build/ow/dos/obj
	$(Q)echo "  WASM    $<"
	$(Q)$(OWENV) $(OWBIN)/wasm -q -fo=build/ow/dos/obj/command.obj $<
	$(Q)$(WLINK) format dos com option quiet name $@ file build/ow/dos/obj/command.obj
# DPMICONF-16 (tests/dos/dpmi16/): the 16-bit client's checks, C and WASM (M4d).
build/ow/dos/DPMI16.EXE: tests/dos/dpmi16/dpmi16.c tests/dos/dpmi16/dpmi16a.asm
	@mkdir -p build/ow/dos/obj
	$(Q)echo "  WCC16   tests/dos/dpmi16/dpmi16.c"
	$(Q)$(WCC16) -bt=dos -ms -3 -os -s -zq -we -fo=build/ow/dos/obj/dpmi16.obj tests/dos/dpmi16/dpmi16.c
	$(Q)echo "  WASM    tests/dos/dpmi16/dpmi16a.asm"
	$(Q)$(OWENV) $(OWBIN)/wasm -q -fpi87 -fo=build/ow/dos/obj/dpmi16a.obj tests/dos/dpmi16/dpmi16a.asm
	$(Q)$(WLINK) system dos option quiet option stack=4k name $@ \
	  file build/ow/dos/obj/dpmi16.obj,build/ow/dos/obj/dpmi16a.obj
DOS_TESTS := build/ow/dos/PCILIST.EXE build/ow/dos/SERTEST.EXE build/ow/dos/SERECHO.EXE build/ow/dos/PRNTEST.EXE build/ow/dos/HOSTILE.EXE build/ow/dos/XMSTEST.EXE build/ow/dos/XMSBIG.EXE build/ow/dos/ECHOARGS.EXE build/ow/dos/DPMIMINI.COM \
             build/ow/dos/RUNOUT.EXE build/ow/dos/DPMI16.EXE build/ow/dos/SESSTEST.EXE build/ow/dos/TIMECHK.EXE build/ow/dos/POLL16.EXE build/ow/dos/AGPPOKE.EXE \
             build/ow/dos/SHOTTEST.EXE build/ow/dos/TYPEIN.EXE build/ow/dos/CONIN.EXE build/ow/dos/MOUSEHND.EXE build/ow/dos/CDTEST.EXE build/ow/dos/EMSTEST.EXE build/ow/dos/HOLDOPEN.EXE build/ow/dos/FCOPY.EXE build/ow/dos/SHAREDOS.EXE build/ow/dos/CLOCKCHK.EXE build/ow/dos/SBTEST.EXE \
             build/ow/dos/I2FTSR.EXE build/ow/dos/STUBTSR.EXE build/ow/dos/UMBRD.EXE build/ow/dos/FMTEST.EXE \
             build/ow/dos/JOYTEST.EXE build/ow/dos/VSYNC.EXE build/ow/dos/SCRTEXT.EXE build/ow/dos/NDOSTEST.EXE build/ow/dos/DOSDIFF.EXE build/ow/dos/CONTEST.EXE build/ow/dos/DIVTRAP.EXE build/ow/dos/SHARETST.EXE build/ow/dos/TIMERTST.EXE build/ow/dos/KBDTEST.EXE build/ow/dos/MOUSTST.EXE build/ow/dos/SCRDRAW.EXE build/ow/dos/GFXTEST.EXE
dos-tests: $(DOS_TESTS)

# The 2D library (kernel/gfx; M6 step C) and its fonts: 1-bit bitmaps made from TrueType fonts by
# tools/mkfont.py, on the host (python3-pil), and kept in the repository so that the kernel's build needs
# neither. `make fonts` makes them again from FONT_DIR's files.
WM_SRCS := kernel/wm/wm.c kernel/wm/frame.c kernel/wm/demo.c
GFX_SRCS := kernel/gfx/gfx.c kernel/gfx/pal.c kernel/gfx/font.c kernel/gfx/region.c kernel/gfx/testcard.c \
            kernel/gfx/convert.c \
            kernel/gfx/fonts/ui.c kernel/gfx/fonts/bold.c kernel/gfx/fonts/mono.c kernel/gfx/fonts/small.c
# (S9's tour pictures, make tour-pictures: the window manager's demonstration desktop, as wm_test draws it in
# host-test-run)
build/host/wm-desk-32.png: tests/host/wm_test.c tests/host/qdev.c $(WM_SRCS) kernel/wm/theme.c $(GFX_SRCS) kernel/lib/png.c
	@mkdir -p build/host
	$(Q)$(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -Ikernel/include -Iinclude -o build/host/wm_test \
	  tests/host/wm_test.c tests/host/qdev.c $(WM_SRCS) kernel/wm/theme.c $(GFX_SRCS) kernel/lib/png.c \
	  && build/host/wm_test > /dev/null

# ---- GLOSK.BIN: the kernel (host gcc -m32, linked at C0100000h) -------------
KCFLAGS := -m32 -march=i486 -ffreestanding -fno-pic -fno-pie -fno-stack-protector \
           -fno-asynchronous-unwind-tables -fno-delete-null-pointer-checks -mgeneral-regs-only \
           -O2 -g -Wall -Wextra -Werror -nostdinc -Iinclude -Ikernel/include \
           -isystem $(shell $(HOST_CC) -m32 -print-file-name=include) -Ikernel/include/libc -Ikernel/net/port \
           -Ithird_party/lwip/src/include -Ithird_party/tinyssh -Ithird_party/tinyssh/cryptoint -Ithird_party/mlkem -Ikernel/ssh \
           -I$(RETROGPU)/hal/include
KSRCS := kernel/entry.S kernel/arch/stubs.S kernel/arch/cpu.c kernel/arch/mtrr.c kernel/arch/pmc.c \
         kernel/core/main.c kernel/core/timer.c kernel/core/starts.c kernel/core/update.c kernel/lib/sha256s.c \
         kernel/core/cpurate.c kernel/core/sched.c kernel/core/kmutex.c kernel/drv/pci.c kernel/drv/dev.c \
         kernel/drv/devlist.c kernel/drv/cstore.c kernel/drv/cache.c kernel/drv/ata.c kernel/drv/ide.c \
         kernel/drv/cdrom.c kernel/drv/cdda.c kernel/drv/cue.c kernel/drv/pcialloc.c kernel/drv/pcicard.c \
         kernel/drv/hwmon.c kernel/drv/hwmchip.c kernel/drv/power.c kernel/drv/powermath.c kernel/drv/k8pstate.c kernel/drv/cnq.c kernel/vm/ndm.c kernel/vm/vpit.c kernel/vm/vtext.c kernel/vm/vvga.c \
         kernel/vm/ndscreen.c kernel/vm/vgasave.c kernel/vm/ndcmd.c kernel/vm/vdos.c kernel/ndos/exe.c \
         kernel/ndos/dtime.c kernel/fs/fat.c kernel/fs/fatchk.c kernel/fs/fatdefrag.c kernel/fs/defragrun.c \
         kernel/fs/fsv.c kernel/fs/iso.c kernel/ndos/psp.c kernel/ndos/dos21.c kernel/ndos/files.c \
         kernel/ndos/share.c kernel/ndos/mcb.c kernel/ndos/path.c kernel/ndos/find.c kernel/ndos/names.c \
         kernel/ndos/fucase.c kernel/drv/nic.c kernel/core/kmod.c kernel/lib/kmodlink.c kernel/net/net.c \
         kernel/net/ipconf.c kernel/net/ping.c kernel/net/pingfmt.c kernel/net/nettab.c kernel/net/tabfmt.c \
         kernel/net/dnsq.c kernel/net/dnsfmt.c kernel/net/route.c kernel/net/routefmt.c kernel/net/sock.c \
         kernel/lib/libc.c kernel/core/random.c kernel/core/kat.c kernel/ssh/ssh.c kernel/ssh/sshbuf.c \
         kernel/ssh/sshkeys.c kernel/ssh/sshd.c kernel/ssh/sshpw.c kernel/ssh/sshauth.c kernel/drv/serial.c \
         kernel/lib/kprintf.c kernel/mm/pmm.c kernel/mm/heap.c kernel/mm/vmm.c kernel/mm/kslots.c \
         kernel/mm/umapage.c kernel/dbg/gdbstub.c kernel/dbg/gdbprog.c kernel/vm/v86.c kernel/vm/session.c \
         kernel/vm/v86dec.c kernel/vm/vpic.c kernel/vm/vcom.c kernel/vm/vdev.c kernel/vm/vcon.c kernel/vm/vkbc.c \
         kernel/vm/vmouse.c kernel/vm/vkeyb.c kernel/vm/mscdex.c kernel/vm/ems.c kernel/vm/vds.c kernel/vm/emsvm.c \
         kernel/vm/int15.c kernel/vm/vjoy.c kernel/vm/vdma.c kernel/vm/vsb.c kernel/vm/vsbdev.c kernel/drv/uhci.c \
         kernel/drv/usbser.c kernel/drv/usbline.c kernel/drv/usbnet.c kernel/drv/line.c kernel/drv/lineassign.c \
         kernel/drv/ehci.c kernel/drv/ess.c kernel/drv/isapnp.c kernel/drv/pnpbus.c kernel/drv/ac97.c \
         kernel/drv/uhcitd.c kernel/drv/msc.c kernel/drv/ohci.c kernel/drv/ohcitd.c kernel/drv/ehcitd.c \
         kernel/drv/hidparse.c kernel/drv/xpad.c kernel/drv/usbkbd.c kernel/vm/xms.c kernel/dos/agent.c \
         kernel/dos/watch.c kernel/dos/shot.c kernel/lib/png.c kernel/dos/dos.c kernel/dos/dosnat.c \
         kernel/ssh/sftp.c kernel/disk/bdisk.c kernel/disk/letters.c kernel/disk/mbr.c kernel/disk/mbrboot.S \
         kernel/disk/fatfmt.c kernel/disk/fdboot.S kernel/disk/diskcmd.c kernel/drv/uart.c kernel/net/slip.c \
         kernel/net/member.c kernel/drv/plip.c kernel/drv/lpt.c kernel/shell/shsess.c kernel/shell/cmdcom.c \
         kernel/shell/lcon.c kernel/shell/scon.c kernel/ndos/started.c kernel/dpmi/host.c kernel/dpmi/ldt.c \
         kernel/dpmi/mem.c kernel/dpmi/rmcall.c kernel/dpmi/int31.c kernel/dpmi/deliver.c kernel/dpmi/level.c \
         kernel/dpmi/dosx.c kernel/dpmi/shlib.c kernel/dbg/crash.c kernel/dbg/panicsave.c kernel/app/app.c \
         kernel/app/api.c kernel/app/api2.c kernel/app/api2win.c kernel/app/api2in.c kernel/app/api2thr.c \
         kernel/app/api2set.c kernel/app/api2clip.c kernel/app/api2fs.c kernel/app/api2shell.c \
         kernel/app/api2start.c kernel/app/api2job.c kernel/app/api2sys.c kernel/app/api2audio.c \
         kernel/app/api2net.c kernel/app/api2sess.c kernel/app/api2cap.c kernel/app/api2dbg.c kernel/app/api2sec.c \
         kernel/app/fslist.c kernel/app/clipstore.c kernel/app/tsync.c kernel/app/handle.c kernel/app/dev.c \
         kernel/app/clip.c kernel/app/stat.c kernel/app/endask.c kernel/app/endsess.c kernel/core/config.c kernel/core/kdata.c kernel/core/kfile.c \
         kernel/core/secrets.c kernel/core/secstore.c kernel/core/schedule.c kernel/core/services.c \
         kernel/core/clock.c $(GFX_SRCS) kernel/gfx/display.c kernel/gfx/rgdesk.c kernel/gfx/vdsrefuse.c \
         kernel/gfx/own.c kernel/gfx/radeon.c kernel/gfx/radeon_gpu.c \
         kernel/gfx/timing.c kernel/gfx/mgashim.c kernel/gfx/gpu.c kernel/drv/sb16.c kernel/drv/mixer.c \
         kernel/drv/mixgain.c kernel/drv/midi.c kernel/drv/midiq.c kernel/drv/fm.c kernel/drv/fmbank.c \
         kernel/drv/fmtab.c kernel/drv/softopl.c kernel/drv/softfm.c $(WM_SRCS) kernel/wm/theme.c kernel/wm/idle.c \
         kernel/wm/dnd.c kernel/wm/notes.c kernel/wm/popmenu.c kernel/wm/deskpop.c kernel/wm/desktray.c kernel/wm/deskdrv.c kernel/wm/drvwords.c kernel/wm/deskcrash.c kernel/wm/crashwords.c kernel/wm/deskupd.c kernel/wm/updwords.c \
         kernel/wm/desknoshell.c kernel/wm/shellwords.c kernel/wm/saver.c kernel/wm/deskshell.c kernel/wm/deskpass.c kernel/wm/desk.c kernel/wm/deskin.c \
         kernel/wm/deskapp.c kernel/wm/vnc.c kernel/wm/pstate.c kernel/wm/present.c
KOBJS := $(patsubst kernel/%,build/kernel/%.o,$(KSRCS)) build/kernel/kexports.o build/kernel/sdk_cfg.o build/kernel/sdk_tz.o build/kernel/sdk_region.o build/kernel/sdk_cp.o build/kernel/sdk_cp_tables.o build/kernel/sdk_assoc.o build/kernel/sdk_sched.o \
         build/kernel/sdk_shell_shell.o build/kernel/sdk_shell_edit.o build/kernel/sdk_shell_digest.o build/kernel/gui_vt.o \
         build/kernel/sdk_vgapix.o build/kernel/loader_inflate.o
# (kpackz, 2026-12-18) The loader's inflater, for the drivers' pack stored deflated (kernel/lib/kmodlink.c
# kpack_unpack): inflate_stream_r alone (INFL_R_ONLY: its 4 KB state kmalloc'd, not in the image).
build/kernel/loader_inflate.o: loader/inflate.c loader/inflate.h build/kflags
	@mkdir -p $(dir $@)
	$(Q)echo "  KCC     $<"
	$(Q)$(HOST_CC) $(KCFLAGS) -DINFL_R_ONLY -MMD -MP -c -o $@ $<
# The toolkit's xterm screen (sdk/gui/vt.c, the terminal widget's; toolkit 2, C8) for the prompt on the PC's own text screen (kernel/shell/lcon.c,
# S2d), at a text screen's sizes: 132 by 60 cells at most (two screens of them: about 127 KB, taken when the prompt
# starts).
KCFLAGS += -DVT_COLS_MAX=132 -DVT_ROWS_MAX=60
# (gui_vt.o, not term_vt.o as when it was apps/term/vt.c: an old build's term_vt.d names that file, and is not read)
build/kernel/gui_vt.o: sdk/gui/vt.c sdk/gui/vt.h build/kflags
	@mkdir -p $(dir $@)
	$(Q)echo "  KCC     $<"
	$(Q)$(HOST_CC) $(KCFLAGS) -MMD -MP -c -o $@ $<
# A machine's picture from its video memory (sdk/vga/vgapix.c; N6e): the same code the Terminal draws it with.
build/kernel/sdk_vgapix.o: sdk/vga/vgapix.c include/glos/vgapix.h build/kflags
	@mkdir -p $(dir $@)
	$(Q)echo "  KCC     $<"
	$(Q)$(HOST_CC) $(KCFLAGS) -MMD -MP -c -o $@ $<
# GLOS's shell and its line editor (sdk/shell; docs/v1/shell.md): the same code the Terminal app and the host's
# tests have.
build/kernel/sdk_shell_shell.o build/kernel/sdk_shell_edit.o build/kernel/sdk_shell_digest.o: build/kernel/sdk_shell_%.o: sdk/shell/%.c \
    sdk/shell/shell.h sdk/shell/edit.h sdk/shell/digest.h build/kflags
	@mkdir -p $(dir $@)
	$(Q)echo "  KCC     $<"
	$(Q)$(HOST_CC) $(KCFLAGS) -MMD -MP -c -o $@ $<
# GLOS.CFG's schema (sdk/config/cfg.c, include/glos/config.h; M9) and time zones (sdk/config/tz.c; M10): shared
# with the loader and the Control Panel.
build/kernel/sdk_cfg.o build/kernel/sdk_tz.o build/kernel/sdk_region.o build/kernel/sdk_cp.o build/kernel/sdk_cp_tables.o build/kernel/sdk_assoc.o build/kernel/sdk_sched.o: build/kernel/sdk_%.o: sdk/config/%.c include/glos/config.h include/glos/tz.h include/glos/region.h include/glos/cp.h build/kflags
	@mkdir -p $(dir $@)
	$(Q)echo "  KCC     $<"
	$(Q)$(HOST_CC) $(KCFLAGS) -MMD -MP -c -o $@ $<
# The Matrox HAL (RetroGPU's checkout, RETROGPU), the part without FPU code, with its port for this
# kernel (docs/milestones-m7.md step C). Its objects are built here; RetroGPU's tree is only read.
MGAHAL := $(RETROGPU)/hal
HAL_SRCS := $(addprefix $(MGAHAL)/src/,vram.c mode/edid.c mode/timing.c rg/settle.c rg/vramres.c) \
            $(MGAHAL)/port/glos.c                # (K5c: the Matrox's HAL is its module's, KMOD_MGA_SRCS)
HAL_OBJS := $(patsubst $(MGAHAL)/%.c,build/mgahal/%.o,$(HAL_SRCS))
build/mgahal/%.o: $(MGAHAL)/%.c $(wildcard $(MGAHAL)/include/mga/*.h $(MGAHAL)/include/mode/*.h \
                                 $(MGAHAL)/include/s3/*.h $(MGAHAL)/include/nvidia/mode.h \
                                 $(MGAHAL)/include/radeon/mode.h $(MGAHAL)/include/rage/mode.h kernel/include/*.h \
                                 $(MGAHAL)/include/rg/*.h $(MGAHAL)/include/savage/*.h $(MGAHAL)/include/nvidia/*.h \
                                 $(MGAHAL)/include/radeon/*.h $(MGAHAL)/include/rage/*.h) build/kflags
	@mkdir -p $(dir $@)
	$(Q)echo "  HAL     $<"
	$(Q)$(HOST_CC) $(KCFLAGS) -DMGA_GLOS=1 -MMD -MP -c -o $@ $<
# lwIP 2.2.0 (third_party/lwip, BSD-3; THIRD_PARTY.md): its own code, built
# with the kernel's flags but without -Werror.
LWIP_SRCS := $(wildcard third_party/lwip/src/core/*.c third_party/lwip/src/core/ipv4/*.c \
               third_party/lwip/src/apps/mdns/*.c third_party/lwip/src/apps/sntp/*.c) \
             third_party/lwip/src/netif/ethernet.c
LWIP_OBJS := $(patsubst third_party/lwip/src/%.c,build/lwip/%.o,$(LWIP_SRCS))
build/lwip/%.o: third_party/lwip/src/%.c $(wildcard kernel/net/port/*.h kernel/net/port/arch/*.h) build/kflags
	@mkdir -p $(dir $@)
	$(Q)echo "  LWIP    $<"
	$(Q)$(HOST_CC) $(filter-out -Werror -Wextra,$(KCFLAGS)) -c -o $@ $<
# API 2.0's VERSION names the build (git describe): its object made again when that changes (build/build_id).
build/kernel/app/api2.c.o: build/build_id
build/kernel/app/api2.c.o: KCFLAGS += -DGLOS_BUILD='"$(BUILD_ID)"'
# GLOS's own INT 21h is built for size: one large dispatcher whose work is done elsewhere (the file system, the
# cache, the disk), and the packed kernel has a floppy's room to fit (GLOSK.PAK: 607,232 bytes on a 720 KB disk
# until phase G dropped that size, 2026-11-25; the 1.2 MB disk's room is the ceiling now: docs/v1-route.md, G3).
build/kernel/ndos/dos21.c.o: KCFLAGS += -Os
# The shared libraries' loader (docs/v1/shared-toolkit-plan.md 9: a page of the image at most): once a program's
# start, its time DOS's reads.
build/kernel/dpmi/shlib.c.o: KCFLAGS += -Os
# The desktop's updates (deskupd.c) and its words for updates, crash reports and drives (updwords.c, crashwords.c,
# drvwords.c: pure, the host's tests' too): a look a minute, a notice's or a restart's few lines, never a hot path;
# built for size (2026-12-19, the update's restart as the Start menu's: 4.4 KB less, the image kept at 734 pages).
# (2026-12-20) The desktop with no shell (desknoshell.c, shellwords.c) and the crash reports' own (deskcrash.c) too.
# (2026-12-20, the 1200 KB setup floppy full: main at 2,369 of its 2,371 clusters) The desktop's other cold code too:
# its notices (deskshell.c), tray (desktray.c), pop-ups (deskpop.c: the task bar's menus, the switcher's strip), the
# desk's turn and its look at the start list (desk.c) and the notes (notes.c): drawn when they change, a few times a
# second at most, never per pixel or per packet (deskin.c, present.c, wm.c and frame.c stay -O2).
build/kernel/wm/updwords.c.o build/kernel/wm/deskupd.c.o build/kernel/wm/crashwords.c.o \
build/kernel/wm/drvwords.c.o build/kernel/wm/desknoshell.c.o build/kernel/wm/shellwords.c.o \
build/kernel/wm/deskcrash.c.o build/kernel/wm/deskshell.c.o build/kernel/wm/desktray.c.o \
build/kernel/wm/deskpop.c.o build/kernel/wm/desk.c.o build/kernel/wm/notes.c.o: KCFLAGS += -Os
# (2026-12-20, the 1.2 MB setup floppy at 2,369 of its 2,371 clusters, G3) The agent shell's sessions and commands
# (shsess.c), the disk tools' commands (diskcmd.c) and the settings (config.c): a person's typing, a command's few
# lines, a setting changed; never a hot path. Built for size.
build/kernel/shell/shsess.c.o build/kernel/disk/diskcmd.c.o build/kernel/core/config.c.o: KCFLAGS += -Os
build/kernel/%.o: kernel/% $(wildcard kernel/include/*.h include/glos/*.h) build/kflags
	@mkdir -p $(dir $@)
	$(Q)echo "  KCC     $<"
	$(Q)$(HOST_CC) $(KCFLAGS) -MMD -MP -c -o $@ $<
# (each object's headers, local ones too: kernel/app/appint.h, kernel/wm/deskint.h, the HAL's)
# Dependency files that name a HAL other than MGAHAL's (the vendored third_party/mgahal that went on 2026-11-02,
# MGA-Glide's checkout until 2026-11-08, or another RETROGPU): they and their objects are dropped once, so the next
# build makes them afresh from this one. Any of the HAL's headers or sources counts (its mode code's objects,
# build/mgahal/src/mode/, name hal/src/mode/*.c and hal/include/mode/: a gate after one with another RETROGPU tree
# stopped at "No rule to make target", 2026-12-03).
$(foreach d,$(shell grep -rlE 'third_party/mgahal/|/hal/(include|src)/' build --include='*.d' 2>/dev/null \
  | xargs -r grep -L '$(MGAHAL)/' 2>/dev/null),$(shell rm -f $(d) $(d:.d=.o)))
-include $(KOBJS:.o=.d) $(HAL_OBJS:.o=.d)
TINYSSH_OBJS := $(patsubst third_party/tinyssh/%.c,build/tinyssh/%.o,$(TINYSSH_SRCS))
build/tinyssh/%.o: third_party/tinyssh/%.c build/kflags
	@mkdir -p $(dir $@)
	$(Q)echo "  TINYSSH $<"
	$(Q)$(HOST_CC) $(filter-out -Werror -Wextra,$(KCFLAGS)) -c -o $@ $<
# (ML-KEM-768 for the SSH key exchange: indcpa_enc's 12 KB of locals static, README.GLOS)
MLKEM_OBJS := $(patsubst third_party/mlkem/%.c,build/mlkem/%.o,$(MLKEM_SRCS))
$(MLKEM_OBJS): $(wildcard third_party/mlkem/*.h) third_party/tinyssh/randombytes.h
build/mlkem/%.o: third_party/mlkem/%.c build/kflags
	@mkdir -p $(dir $@)
	$(Q)echo "  MLKEM   $<"
	$(Q)$(HOST_CC) $(KCFLAGS) -DMLKEM_STATIC_ENC -Ithird_party/mlkem -c -o $@ $<
build/kernel/glosk.elf: $(KOBJS) $(LWIP_OBJS) $(TINYSSH_OBJS) $(MLKEM_OBJS) $(HAL_OBJS) kernel/kernel.ld build/kflags
	$(Q)echo "  KLD     $@"
	$(Q)$(HOST_CC) $(KCFLAGS) -nostdlib -no-pie -Wl,-T,kernel/kernel.ld -Wl,--build-id=none \
	  -Wl,--no-warn-rwx-segments -o $@ $(KOBJS) $(LWIP_OBJS) $(TINYSSH_OBJS) $(MLKEM_OBJS) $(HAL_OBJS)
# The image alone, its sum written (tools/kernelsum.py) ...
build/kernel/GLOSK.IMG: build/kernel/glosk.elf tools/kernelsum.py
	$(Q)objcopy -O binary $< $@ && python3 tools/kernelsum.py $@
# ... and GLOSK.BIN: the image, then the loadable drivers' pack and its trailer (tools/mkpack.py; the loader stops
# at the image's end; the kernel reads the pack from its own file: docs/v1/loadable-drivers-plan.md).
build/kernel/GLOSK.BIN: build/kernel/GLOSK.IMG build/kernel/kpack.bin tools/mkpack.py
	$(Q)cp $< $@ && python3 tools/mkpack.py append $@ build/kernel/kpack.bin $< >/dev/null
kernel: build/kernel/GLOSK.BIN
# ... and packed (tools/packkernel.py): half the size, for a small disk, with the network cards' drivers alone in
# its pack (an install needs nothing else). The loader takes either as GLOSK.BIN.
build/kernel/GLOSK.PAK: build/kernel/GLOSK.IMG build/kernel/kpack-net.bin tools/packkernel.py tools/mkpack.py
	$(Q)python3 tools/packkernel.py --lzma $< $@ && python3 tools/mkpack.py append $@ build/kernel/kpack-net.bin $< >/dev/null

# ---- loadable drivers (docs/v1/loadable-drivers-plan.md): each an ELF relocatable object (ld -r of its sources,
# built with the kernel's flags and -fno-common), linked at the start against kernel/kexports.list's names.
build/kernel/kexports.c: kernel/kexports.list tools/mkexports.py
	@mkdir -p $(dir $@)
	$(Q)python3 tools/mkexports.py $< $@
build/kernel/kexports.o: build/kernel/kexports.c kernel/include/kmod.h build/kflags
	$(Q)echo "  KCC     $<"
	$(Q)$(HOST_CC) $(KCFLAGS) -c -o $@ $<
build/kmod/obj/%.o: kernel/% $(wildcard kernel/include/*.h include/glos/*.h) build/kflags
	@mkdir -p $(dir $@)
	$(Q)echo "  KMODCC  $<"
	$(Q)$(HOST_CC) $(KCFLAGS) -fno-common -MMD -MP -c -o $@ $<
# Each driver: build/kmod/NAME.o from its objects, and its pack entry NAME:KIND:ORDER (its turn among its kind's:
# today's probe order).
# The network cards (K3), in the turn nic.c's chain gave them when they were in the image: NAME:ORDER, each NAME's
# kernel/drv/NAME.c with its probe NAME_probe, and its descriptor kernel/drv/net_kmod.c built for it.
NET_KMODS := e1000:1 igb:2 rtl8169:3 rtl8139:4 e100:5 rhine:6 pcnet:7 tulip:8 bge:9 ne2k:10
define NET_KMOD
build/kmod/obj/drv/$(1)_kmod.o: kernel/drv/net_kmod.c kernel/include/kmod.h kernel/include/nic.h build/kflags
	@mkdir -p $$(dir $$@)
	$$(Q)echo "  KMODCC  $$@"
	$$(Q)$$(HOST_CC) $$(KCFLAGS) -fno-common -DKMOD_NAME='"$(1)"' -DKMOD_PROBE=$(1)_probe -DKMOD_ORDER=$(2) -c -o $$@ $$<
build/kmod/$(1).o: build/kmod/obj/drv/$(1).c.o build/kmod/obj/drv/$(1)_kmod.o
	$$(Q)echo "  KMODLD  $$@"
	$$(Q)ld -m elf_i386 -r -S -o $$@ $$^
endef
$(foreach k,$(NET_KMODS),$(eval $(call NET_KMOD,$(word 1,$(subst :, ,$(k))),$(word 2,$(subst :, ,$(k))))))
# The sound cards (K4), in mixer.c's chain's turn: NAME:ORDER:OBJECTS (its kernel/drv/OBJECT.c's, '+' between them),
# the descriptor kernel/drv/snd_kmod.c built for each with -DSND_<NAME>. The ESS AudioDrive (turn 2's place in the
# chain) and the Sound Blaster 16 stay built in: BLASTER's ISA cards, and the PnP look last of all.
SND_KMODS := crystal:1:crystal+opti cmi8738:3:cmi8738 es1371:4:es1371 ich97:5:ich97 via686:6:via686 hda:7:hda
define SND_KMOD
build/kmod/obj/drv/snd_$(1)_kmod.o: kernel/drv/snd_kmod.c kernel/include/kmod.h kernel/include/mixer.h build/kflags
	@mkdir -p $$(dir $$@)
	$$(Q)echo "  KMODCC  $$@"
	$$(Q)$$(HOST_CC) $$(KCFLAGS) -fno-common -DSND_$(4) -DKMOD_NAME='"$(1)"' -DKMOD_ORDER=$(2) -c -o $$@ $$<
build/kmod/$(1).o: $(foreach o,$(subst +, ,$(3)),build/kmod/obj/drv/$(o).c.o) build/kmod/obj/drv/snd_$(1)_kmod.o
	$$(Q)echo "  KMODLD  $$@"
	$$(Q)ld -m elf_i386 -r -S -o $$@ $$^
endef
$(foreach k,$(SND_KMODS),$(eval $(call SND_KMOD,$(word 1,$(subst :, ,$(k))),$(word 2,$(subst :, ,$(k))),$(word 3,$(subst :, ,$(k))),$(shell echo $(word 1,$(subst :, ,$(k))) | tr a-z A-Z))))
# The card families' 2D (K5, docs/v1/desktop-2d-plan.md): NAME:ORDER, each RetroGPU's attach and its family's 2D
# (KMOD_<NAME>_SRCS, DOS-GL's list of its files, built here with the kernel's flags into build/kmod/obj/rgpu: never by
# RetroGPU's own `make kmod-s3`, which writes into its tree) and GLOS's glue, kernel/gfx/NAME_kmod.c (its struct
# gfx_mod: start by PCI ids, attach, detach, the engine's limits). Linked when the PC's card is the family's.
GFX_KMODS := mga:0 s3:1 3dlabs:2 radeon:3 sis:4 nvidia:5 rage:6
# (K5c: the Matrox family, mga.c with RetroGPU's Matrox HAL; its turn first, as the kernel's Matrox came first before.
# vram.c stays the kernel's: radeon_gpu.c's too)
KMOD_MGA_SRCS := hal/src/pci.c hal/src/chip.c hal/src/fifo.c hal/src/engine.c hal/src/blit.c hal/src/cursor.c \
                 hal/src/clocks.c hal/src/crtc.c hal/src/rg/settle_mga.c hal/src/rg/vramres_mga.c
# (RetroGPU a30547b's split: the Matrox's settle and VRAM measure behind settle.c's and vramres.c's hooks, the kernel's;
# installed by the module's start, mga_display_init)
# (K5a, 2026-12-29: each family's own modes in its module: GLOS's kernel/gfx/NAME_own.c with RetroGPU's mode.c; the
# nvidia and rage modules own modes alone, no 2D yet)
KMOD_S3_SRCS := hal/src/rg/s3_attach.c hal/src/s3/chip.c hal/src/s3/cursor.c hal/src/s3/engine2d.c hal/src/s3/mode.c
KMOD_3DLABS_SRCS := hal/src/rg/3dlabs_attach.c hal/src/3dlabs/chip.c hal/src/3dlabs/wait.c hal/src/3dlabs/fifo.c \
                    hal/src/3dlabs/dma.c hal/src/3dlabs/width.c hal/src/3dlabs/engine2d.c hal/src/3dlabs/cursor.c \
                    hal/src/3dlabs/mode.c hal/src/3dlabs/mclk.c     # (12-21: GLOS's own modes, RetroGPU's kmod-3dlabs-modes)
KMOD_RADEON_SRCS := hal/src/rg/radeon_attach.c hal/src/radeon/chip.c hal/src/radeon/engine2d.c hal/src/radeon/nocp.c \
                    hal/src/radeon/mode.c
KMOD_NVIDIA_SRCS := hal/src/nvidia/mode.c
KMOD_RAGE_SRCS := hal/src/rage/mode.c hal/src/radeon/mode.c     # (the BIOS PLL table: the Radeon layout)
KMOD_SIS_SRCS := hal/src/rg/sis_attach.c hal/src/sis/chip.c hal/src/sis/queue.c hal/src/sis/engine2d.c \
                 hal/src/sis/cursor.c hal/src/sis/recover.c hal/src/sis/no3d.c
build/kmod/obj/rgpu/%.c.o: $(RETROGPU)/%.c build/kflags
	@mkdir -p $(dir $@)
	$(Q)echo "  KMODCC  $<"
	$(Q)$(HOST_CC) $(KCFLAGS) -DMGA_GLOS=1 -fno-common -MMD -MP -c -o $@ $<
build/kmod/obj/gfx/mga.c.o: KCFLAGS += -DMGA_GLOS=1 -DGLOS_RG_MGA_HOOKS=1
build/kmod/mga.o: $(KMOD_MGA_SRCS:%=build/kmod/obj/rgpu/%.o) build/kmod/obj/gfx/mga.c.o
	$(Q)echo "  KMODLD  $@"
	$(Q)ld -m elf_i386 -r -S -o $@ $^
-include $(KMOD_MGA_SRCS:%.c=build/kmod/obj/rgpu/%.c.d)
build/kmod/obj/gfx/s3_kmod.c.o: KCFLAGS += -DMGA_GLOS=1
build/kmod/obj/gfx/s3_own.c.o: KCFLAGS += -DMGA_GLOS=1
build/kmod/s3.o: $(KMOD_S3_SRCS:%=build/kmod/obj/rgpu/%.o) build/kmod/obj/gfx/s3_kmod.c.o build/kmod/obj/gfx/s3_own.c.o
	$(Q)echo "  KMODLD  $@"
	$(Q)ld -m elf_i386 -r -S -o $@ $^
-include $(KMOD_S3_SRCS:%.c=build/kmod/obj/rgpu/%.c.d)
build/kmod/obj/gfx/3dlabs_kmod.c.o: KCFLAGS += -DMGA_GLOS=1
build/kmod/3dlabs.o: $(KMOD_3DLABS_SRCS:%=build/kmod/obj/rgpu/%.o) build/kmod/obj/gfx/3dlabs_kmod.c.o
	$(Q)echo "  KMODLD  $@"
	$(Q)ld -m elf_i386 -r -S -o $@ $^
-include $(KMOD_3DLABS_SRCS:%.c=build/kmod/obj/rgpu/%.c.d)
build/kmod/obj/gfx/radeon_kmod.c.o: KCFLAGS += -DMGA_GLOS=1
build/kmod/obj/gfx/radeon_own.c.o: KCFLAGS += -DMGA_GLOS=1
build/kmod/radeon.o: $(KMOD_RADEON_SRCS:%=build/kmod/obj/rgpu/%.o) build/kmod/obj/gfx/radeon_kmod.c.o \
                     build/kmod/obj/gfx/radeon_own.c.o
	$(Q)echo "  KMODLD  $@"
	$(Q)ld -m elf_i386 -r -S -o $@ $^
-include $(KMOD_RADEON_SRCS:%.c=build/kmod/obj/rgpu/%.c.d)
build/kmod/obj/gfx/sis_kmod.c.o: KCFLAGS += -DMGA_GLOS=1
build/kmod/sis.o: $(KMOD_SIS_SRCS:%=build/kmod/obj/rgpu/%.o) build/kmod/obj/gfx/sis_kmod.c.o
	$(Q)echo "  KMODLD  $@"
	$(Q)ld -m elf_i386 -r -S -o $@ $^
-include $(KMOD_SIS_SRCS:%.c=build/kmod/obj/rgpu/%.c.d)
build/kmod/obj/gfx/nv_own.c.o: KCFLAGS += -DMGA_GLOS=1
build/kmod/nvidia.o: $(KMOD_NVIDIA_SRCS:%=build/kmod/obj/rgpu/%.o) build/kmod/obj/gfx/nv_own.c.o
	$(Q)echo "  KMODLD  $@"
	$(Q)ld -m elf_i386 -r -S -o $@ $^
-include $(KMOD_NVIDIA_SRCS:%.c=build/kmod/obj/rgpu/%.c.d)
build/kmod/obj/gfx/rage_own.c.o: KCFLAGS += -DMGA_GLOS=1
build/kmod/rage.o: $(KMOD_RAGE_SRCS:%=build/kmod/obj/rgpu/%.o) build/kmod/obj/gfx/rage_own.c.o
	$(Q)echo "  KMODLD  $@"
	$(Q)ld -m elf_i386 -r -S -o $@ $^
-include $(KMOD_RAGE_SRCS:%.c=build/kmod/obj/rgpu/%.c.d)
KMOD_OBJS := $(foreach k,$(NET_KMODS) $(SND_KMODS) $(GFX_KMODS),build/kmod/$(word 1,$(subst :, ,$(k))).o)
KMOD_ARGS := $(foreach k,$(NET_KMODS),$(word 1,$(subst :, ,$(k))):net:$(word 2,$(subst :, ,$(k))):build/kmod/$(word 1,$(subst :, ,$(k))).o) \
             $(foreach k,$(SND_KMODS),$(word 1,$(subst :, ,$(k))):sound:$(word 2,$(subst :, ,$(k))):build/kmod/$(word 1,$(subst :, ,$(k))).o) \
             $(foreach k,$(GFX_KMODS),$(word 1,$(subst :, ,$(k))):gfx:$(word 2,$(subst :, ,$(k))):build/kmod/$(word 1,$(subst :, ,$(k))).o)
build/kernel/kpack.bin: $(KMOD_OBJS) tools/mkpack.py kernel/kexports.list
	$(Q)python3 tools/mkpack.py pack $@ --exports kernel/kexports.list $(KMOD_ARGS) >/dev/null
build/kernel/kpack-net.bin: $(KMOD_OBJS) tools/mkpack.py kernel/kexports.list
	$(Q)python3 tools/mkpack.py pack $@ --kinds net --names mga --exports kernel/kexports.list $(KMOD_ARGS) >/dev/null
-include $(wildcard build/kmod/obj/drv/*.d)

# Touched only when the build id (git describe) changes, so the loader is
# rebuilt with the new id and otherwise left alone.
build/build_id: FORCE
	@mkdir -p build
	@echo '$(BUILD_ID)' | cmp -s - $@ || echo '$(BUILD_ID)' > $@
# Every object built with KCFLAGS depends on build/kflags (2026-12-21): the flags as expanded, then every line of the
# makefiles that names KCFLAGS (a per-object -Os, a recipe's own -D; api2.c's $(BUILD_ID) as written, so a new commit
# alone makes no more than api2.c again), rewritten only when that text changes. A change to any kernel object's flags
# makes them all again: until now an object kept the flags it was built with, and GLOS-gate's long-lived tree on
# devserver kept five objects -O2 after they were made -Os here (gate15b's loopa-floppy: the 1.2 MB floppy full there,
# 1172 KB of 1200 in a fresh tree), as build/sdk/gloswrap.opt had kept its old lines (101eb7ef).
KFLAGS_LINES = $(shell awk '{ if (sub(/\\$$/, "")) { b = b $$0; next } l = b $$0; b = ""; \
                 if (l ~ /KCFLAGS/ && l !~ /^[ \t]*\#/) print l }' Makefile config.mk $(wildcard config.local.mk))
build/kflags: FORCE
	@mkdir -p build
	$(file >build/kflags.new,$(KCFLAGS) | $(KFLAGS_LINES))
	@cmp -s build/kflags.new $@ && rm -f build/kflags.new || mv -f build/kflags.new $@
FORCE:
.PHONY: FORCE

# M2's exit: the HX tools' lines with and without GLOS, and the hostile
# programs killed (tests/loopa/jobs.py; JOBS runs at once).
JOBS ?= 3
loopa-m2: all dos-tests check-deps
	$(Q)$(DEV) python3 tests/loopa/jobs.py m2 -j $(JOBS)
loopa-hostile: all dos-tests check-deps
	$(Q)$(DEV) python3 tests/loopa/jobs.py hostile -j $(JOBS)
loopa-sched: all dos-tests check-deps
	$(Q)$(DEV) python3 tests/loopa/jobs.py sched -j $(JOBS)
# API 2.0's conformance (phase B): APITEST as an app (GLOS.EXE /RUN's, in the cases' words), every case of the areas
# built so far.
loopa-api: all build/dj/APITEST.EXE build/dj/JOBTOOL.EXE build/dj/GDBME.EXE doslfn check-deps
	$(Q)$(DEV) python3 tests/loopa/jobs.py api -j $(JOBS)
# The shared toolkit's step S2 (docs/v1/shared-toolkit-plan.md): GUI.SHL in GLOS's folder, SHLTEST (linked with the
# stub) and APITEST's MODULES cases over SSH, in the system VM and in a machine: one copy mapped by many. S4's
# shlib-two: CALC and NOTEPAD at once on a desktop, shared and then static (build/apps/static, below), their frames
# counted. S5's versions, with the test library 1.(n+1) (make shlib-next) and SHLNEXT: shlib-old (CALC as built, on
# 1.(n+1), against its goldens), shlib-refuse (SHLNEXT on 1.n), shlib-update (GUI.SHL replaced while CALC runs).
# S8's batches (the migration), three apps at once as shlib-two's two: shlib-batch1a (MIXER, RECORDER and MONITOR)
# and shlib-batch1b (HELP, SKI and BENCH), what Help and the Monitor read beside them; shlib-batch2a (PAINT, PLAYER and
# IMAGES) and shlib-batch2b (STUDIO, GAMES and MONITOR), on the native suite's files (tests/gui/drives/C);
# shlib-batch3a (CHAT, WEB and TERM) and shlib-batch3b (PDF, TERM and MONITOR: the bf6 alone, the PDF Viewer's floor a
# Pentium), with no network, PDFFONTS.DAT beside the PDF Viewer; shlib-batch4a (DISKS, PKG and CONTROL) and
# shlib-batch4b (CONTROL, DISKS and MONITOR), no setting and no disk changed, PKG with no source it can reach;
# shlib-batch5a (FILES, the desktop's shell, CONTROLS and MONITOR) and shlib-batch5b (FILES, DISKS and TERM: the system
# VM's three), Files' Start menu and a folder's window, nothing restarted.
# S6's shlib-crash (SHLTEST faulting inside the library: its report's lib line, symcrash.py naming gui_checked from
# GUI.COF, the desktop's REPORTS, static, offering it) and shlib-gdb (a breakpoint in the library's gui_button: the
# program debugged stops, another app with buttons runs on; SKIP on a kernel without gdb's private page); S7's
# shlib-machine (CALC in a machine and NOTEPAD in the system VM, one copy, both orders; the load's via=).
# SHLIB_ONLY=s2, two, old, refuse, update, prv, crash, gdb, machine, batch1a, batch1b, batch2a, batch2b, batch3a,
# batch3b, batch4a, batch4b, batch5a, batch5b (s4: two; s5: the three; s6: crash and gdb; s7: machine; batch1 to batch5:
# each batch's two; s8: all S8's), with jobs.py shlib run directly: those alone.
loopa-shlib: all build/dj/SHLTEST.EXE build/dj/SHLNEXT.EXE build/dj/APITEST.EXE build/apps/CALC.EXE build/apps/NOTEPAD.EXE \
             build/apps/REPORTS.EXE build/apps/REPORT.EXE build/sdk/next/GUI.SHL gui-goldens check-deps
	$(Q)$(DEV) python3 tests/loopa/jobs.py shlib -j $(JOBS)
# An app's own threads (phase B step 4): THRTEST through the agent.
loopa-ndos: all dos-tests build/dj/JOBTOOL.EXE build/dj/DPMICONF.EXE build/dj/THRTEST.EXE build/dj/VESALFB.EXE build/dj/VDSTEST.EXE build/dj/XMSMAP.EXE \
            build/dj/PROFCHK.EXE build/dj/GLWCHK.EXE build/dj/RUNTEST.EXE build/apps/TERM.EXE build/dj/APITEST.EXE \
            dosgl-inputs check-deps
	$(Q)$(DEV) python3 tests/loopa/jobs.py ndos -j $(JOBS)
# What tools/floppy/install.py ships (its "not built" list): every suite that installs GLOS builds it all, never
# leaning on another suite's build in the same tree (the gate of 2026-12-17: UPDATE.EXE, built by loopa-pkg alone,
# missing for nboot, floppy and cdrom on devserver).
GLOS_SHIPPED := apps native-loader build/apps/FETCH.EXE build/apps/REPORT.EXE build/apps/UPDATE.EXE build/apps/PKG.EXE \
                build/glos/CPURATE.EXE build/glos/CERTS.DAT build/glos/KEYS/PKG/GLOS.PUB
loopa-nboot: all native-loader dos-tests build/dj/DOSCALLS.EXE build/kernel/GLOSK.PAK build/apps/EDIT.EXE build/ow/SETUP.EXE \
             $(GLOS_SHIPPED) check-deps
	$(Q)$(DEV) python3 tests/loopa/jobs.py nboot -j $(JOBS)
# N4's CD-ROM (docs/v1/native-dos.md, C1-C7), native: a disc in 86Box's drive (RetroGPU's run.py --cdrom), its
# audio, and images as drives (glos cdrom mount); CDTEST's MSCDEX checks, DISKRD's DJGPP read.
loopa-cdrom: all native-loader dos-tests build/dj/DISKRD.EXE $(GLOS_SHIPPED) check-deps
	$(Q)$(DEV) python3 tests/loopa/jobs.py cdrom -j $(JOBS)
loopa-thr: all dos-tests build/dj/THRTEST.EXE check-deps
	$(Q)$(DEV) python3 tests/loopa/jobs.py thr -j $(JOBS)
# The disk cache (docs/disk-cache.md C3): needs MGA-Glide's run.py --scratch-hdd.
loopa-cache: all dos-tests build/dj/DSKTORT.EXE build/dj/DISKRD.EXE build/dj/LAZYCHK.EXE build/dj/DCACHE.EXE check-deps
	$(Q)$(DEV) python3 tests/loopa/jobs.py cache -j $(JOBS)
loopa-net: all check-deps
	$(Q)$(DEV) python3 tests/loopa/jobs.py net -j $(JOBS)
# On the host: ssh is not in the dev container; jobs.py starts Loop A through it.
# (the member cases copy FETCH.EXE and NETTEST.EXE to the cable's far PC: built here, not by another suite's
# target first, or a gate in a fresh checkout finds them missing: gate 46, 2026-11-23)
loopa-ssh: all dos-tests build/dj/PROFCHK.EXE build/glos/CPURATE.EXE build/dj/APPTEST.EXE build/dj/DEVLIST.EXE build/apps/FETCH.EXE build/dj/NETTEST.EXE build/apps/EDIT.EXE check-deps
	$(Q)python3 tests/loopa/jobs.py ssh -j $(JOBS)
# M3's exit: the ssh suite (its 486DX2 + NE2000 and bf6 + RTL8029 cases).
loopa-m3: loopa-ssh
# glos shot in every video mode (M5 A2): SHOTTEST's pictures on the Matrox and S3 VBE BIOSes and a 486.
loopa-shot: all dos-tests build/dj/SHOTDJ.EXE check-deps
	$(Q)python3 tests/loopa/jobs.py shot -j $(JOBS)
# M5's exit: a job driven entirely over SSH against its --keys/--shots twin.
loopa-m5exit: all build/dj/SHOTDJ.EXE check-deps
	$(Q)python3 tests/loopa/jobs.py m5exit -j $(JOBS)
# glos gdb (M5 A7): the host's gdb through ssh -W on a DJGPP program.
loopa-gdbprog: all build/dj/GDBME.EXE build/dj/SHLTEST.EXE check-deps
	$(Q)python3 tests/loopa/jobs.py gdb -j $(JOBS)
# glos key, type and mouse (M5 A4) against the same input from Loop A's --keys.
# GLOS apps (M6 step A): APPTESTs at once, beside a spinning one, a session and a crash.
loopa-apps: all dos-tests djtst build/dj/APPTEST.EXE build/apps/REPORT.EXE check-deps
	$(Q)$(DEV) python3 tests/loopa/jobs.py apps -j $(JOBS)
# The desktop's screen and the 2D library (M6 step C): the test card on the S3 and the G200 against the host's.
loopa-display: all dos-tests build/dj/APPTEST.EXE host-test check-deps
	$(Q)python3 tests/loopa/jobs.py display -j $(JOBS)
# The desktop (M6 step D): the demonstration's windows on the S3 and the G200 against the host's composition.
# (2026-12-31) WINTEST: a window shown blank.
loopa-desk: all dos-tests apps host-test build/dj/WINTEST.EXE check-deps
	$(Q)python3 tests/loopa/jobs.py desk -j $(JOBS)
# Windows, input and the API (M6 steps E and F): WINTESTs on the desktop, driven with glos key and glos mouse.
loopa-win: all dos-tests build/dj/WINTEST.EXE build/apps/CONTROL.EXE build/apps/MIXER.EXE check-deps
	$(Q)python3 tests/loopa/jobs.py win -j $(JOBS)
# The GPU lock and apps' VRAM (M8 steps B and C): GPUTESTs drawing with the engine beside the desktop.
loopa-gpu: all dos-tests build/dj/GPUTEST.EXE check-deps
	$(Q)python3 tests/loopa/jobs.py gpu -j $(JOBS)
# GLOS's mixer (M8 step E): AUDTESTs through the SB16, recorded.
# The virtual game port (docs/gamepad.md J1): glos joy's stick read by JOYTEST three ways on bf6 and the 486.
loopa-joy: all dos-tests build/dj/JOYTEST.EXE check-deps
	$(Q)$(DEV) python3 tests/loopa/jobs.py joy -j $(JOBS)
loopa-audio: all dos-tests build/dj/AUDTEST.EXE build/dj/MPUSTEP.EXE build/apps/MIXER.EXE build/apps/RECORDER.EXE build/apps/PLAYER.EXE build/apps/STUDIO.EXE \
             check-deps
	$(Q)python3 tests/loopa/jobs.py audio -j $(JOBS)
# Windowed DOS-GL (M8 step D): DOS-GL's conformance EXEs (from DOSGL_DIR's build) full-screen on plain DOS and
# windowed on GLOS desktops, their frames identical.
dosgl-inputs:
	@test -f $(DOSGL_DIR)/build/exe/conform/T01.EXE || { echo "dosgl-inputs: no DOS-GL build in $(DOSGL_DIR) (make conform-dos there)" >&2; exit 1; }
	@mkdir -p build/dosgl/conform
	$(Q)cp $(DOSGL_DIR)/build/exe/conform/T*.EXE build/dosgl/conform/
	@mkdir -p build/dosgl/sdl
	$(Q)for e in SDLINFO SDLKEYS SDLBEEP SDLGL SDLCRASH TEXCUBE; do \
	    test -f $(DOSGL_DIR)/build/exe/$$e.EXE && cp $(DOSGL_DIR)/build/exe/$$e.EXE build/dosgl/sdl/ || true; done
	$(Q)git -C $(DOSGL_DIR) log -1 --format="dosgl-inputs: DOS-GL %h %s" 2>/dev/null || true
loopa-glwin: all dos-tests dosgl-inputs check-deps
	$(Q)python3 tests/loopa/jobs.py glwin -j $(JOBS)
# The games windowed (M8 step G): Fifth Wheel (FIFTHWHEEL_DIR, built against DOS-GL unchanged), PrBoom-plus
# (DOSPORTS_DIR's tools/doom/build.sh) and JFDuke3D (DOSPORTS_DIR's make duke3d; its shareware data from
# tools/duke3d/fixtures.py in the fixture cache), on plain DOS and in windows on GLOS desktops.
games-inputs:
	@test -f $(FIFTHWHEEL_DIR)/build/dos/FWHEEL.EXE || { echo "games-inputs: no FWHEEL.EXE in $(FIFTHWHEEL_DIR)" >&2; exit 1; }
	@test -f $(DOSPORTS_DIR)/build/doom/PRBOOMP.EXE || { echo "games-inputs: no PRBOOMP.EXE in $(DOSPORTS_DIR) (make doom there)" >&2; exit 1; }
	@mkdir -p build/games
	$(Q)cp $(FIFTHWHEEL_DIR)/build/dos/FWHEEL.EXE $(FIFTHWHEEL_DIR)/build/data/WORLD.PAK build/games/
	$(Q)cp $(DOSPORTS_DIR)/build/doom/PRBOOMP.EXE $(DOSPORTS_DIR)/build/doom/PRBOOM.WAD $(DOSPORTS_DIR)/tools/doom/games.json build/games/
	@test -f $(DOSPORTS_DIR)/build/duke3d/DUKEDGL.EXE || { echo "games-inputs: no DUKEDGL.EXE in $(DOSPORTS_DIR) (make duke3d there)" >&2; exit 1; }
	$(Q)cp $(DOSPORTS_DIR)/build/duke3d/DUKEDGL.EXE build/games/
	$(Q)cp $(DOSPORTS_DIR)/tools/duke3d/games.json build/games/duke3d.json
loopa-games: all dos-tests games-inputs check-deps
	$(Q)python3 tests/loopa/jobs.py games -j $(JOBS)
# SDL3 windowed (M8 step F): DOS-GL's SDL examples (SDL patches 0008-0009) on GLOS desktops.
loopa-sdlwin: all dos-tests dosgl-inputs check-deps
	$(Q)python3 tests/loopa/jobs.py sdlwin -j $(JOBS)
# M8's exit (docs/milestones-m8.md step H): the four checks are in glwin (windowed = full-screen, the same EXEs
# on plain DOS, the hang), games (no underrun) and gpu (the watchdog).
loopa-m8: loopa-gpu loopa-audio loopa-glwin loopa-sdlwin loopa-games
# The toolkit (M9 step A): GUITEST's scripts (tests/gui) on the desktop against the host's goldens (gui-goldens).
# GUI_SHARED=1: with GUITESTS.EXE, the shared toolkit's (shared-toolkit-plan.md S3), the same goldens.
loopa-gui: all dos-tests build/dj/GUITEST.EXE build/dj/GUITESTS.EXE gui-goldens check-deps
	$(Q)python3 tests/loopa/jobs.py gui -j $(JOBS)
loopa-gui-1 loopa-gui-2: all dos-tests build/dj/GUITEST.EXE build/dj/GUITESTS.EXE gui-goldens check-deps
	$(Q)GUI_PARTS=2 GUI_PART=$(subst loopa-gui-,,$@) python3 tests/loopa/jobs.py gui -j $(JOBS)
# The native apps (M9 steps D-G): their scripts (tests/gui) on the desktop against the host's goldens.
loopa-native: all dos-tests apps gui-goldens check-deps
	$(Q)python3 tests/loopa/jobs.py native -j $(JOBS)
# ... in two halves, for the merge gate's lanes (tools/merge-gate.sh; the owner, 2026-11-26): the VBE machines (the
# bf6 and the 486, 29 and 42 minutes), then the bf6's G200 and G400 (34, 36). Whole, its 75 minutes held one lane
# past all the others.
loopa-native-a: all dos-tests apps gui-goldens check-deps
	$(Q)GUI_ONLY=vbe python3 tests/loopa/jobs.py native -j $(JOBS)
loopa-native-b: all dos-tests apps gui-goldens check-deps
	$(Q)GUI_ONLY=g200,g400 python3 tests/loopa/jobs.py native -j $(JOBS)
# ... and in parts (speed-up 2, 2026-12-06): every machine's scripts in NATIVE_PARTS parts of about the same cost
# (jobs.py gui_parts), each part a suite of its own so the gate's lanes share them out (DEFRAG's with the last).
loopa-native-1 loopa-native-2 loopa-native-3: all dos-tests apps gui-goldens check-deps
	$(Q)NATIVE_PARTS=3 GUI_PART=$(subst loopa-native-,,$@) python3 tests/loopa/jobs.py native -j $(JOBS)
# The settings (M9 step B): every setting set over ssh, the file kept and written, a new start reading it.
loopa-config: all check-deps
	$(Q)python3 tests/loopa/jobs.py config -j $(JOBS)
# Programs started by apps and console jobs (M9 step C): RUNTEST, CONIN, PMVGA.
loopa-console: all dos-tests build/dj/RUNTEST.EXE build/dj/PMVGA.EXE check-deps
	$(Q)python3 tests/loopa/jobs.py console -j $(JOBS)
# The Control Panel (M9 step G): every setting changed by keys alone, a screen mode kept and one let go back.
loopa-control: all apps check-deps
	$(Q)python3 tests/loopa/jobs.py control -j $(JOBS)
# The clock (M10 step A): SNTP from an NTP server on the host, the zone, the RTC and DOS, names.
loopa-time: all dos-tests check-deps
	$(Q)python3 tests/loopa/jobs.py time -j $(JOBS)
# M10 step B: an app's TCP connections (NETTEST) against an echo server on the host; an app killed with some open.
# The smoke tier (tests/loopa/smoke.py): one boot per profile, six side by side, the suites' own test programs
# as steps in that boot; about ten minutes, after every change. The merge gate stays for the rest.
loopa-smoke: all apps dos-tests native-loader build/kernel/GLOSK.PAK gui-goldens build/dj/NETTEST.EXE build/dj/APITEST.EXE \
             build/dj/AUDTEST.EXE build/apps/RECORDER.EXE build/glos/KEYS/PKG/GLOS.PUB build/apps/EDIT.EXE \
             build/ow/SETUP.EXE check-deps
	$(Q)python3 tests/loopa/smoke.py
loopa-netapp: all build/dj/NETTEST.EXE check-deps
	$(Q)python3 tests/loopa/jobs.py netapp -j $(JOBS)
# M10 step C: HTTPS (FETCH) against servers on the host with a test CA, refusals, GitHub and a FreeDOS mirror.
loopa-https: all build/apps/FETCH.EXE build/apps/WEB.EXE build/dj/IRCTEST.EXE build/host/mkcerts build/glos/CERTS.DAT check-deps
	$(Q)python3 tests/loopa/jobs.py https -j $(JOBS)
# M10 step F: VNC through an SSH tunnel with a stock client (vncdotool: tests/vnc), and glos rec.
# U5 (docs/v1/usb-plan.md): GLOS's USB storage in QEMU (tools/qemu/usbtest.py): UHCI, OHCI and EHCI, a stick on
# each, read, written, pulled out and put back. QEMU and KVM are the build host's (devserver has neither): one of
# merge-gate.sh's HERE_SUITES.
loopa-qemu-usb: all build/dj/APITEST.EXE
	@mkdir -p build/qemu
	@[ -f build/qemu/qkey ] || ssh-keygen -q -t ed25519 -N "" -C qemu-test -f build/qemu/qkey
	$(Q)$(DEV) $(MAKE) -s RETROGPU=$(RETROGPU) usb-stick FLOPPY_AUTHKEYS=build/qemu/qkey.pub USB_HOST=qemu GLOSBENCH_DIR=
	$(Q)r=0; for c in uhci ohci ehci; do python3 tools/qemu/usbtest.py $$c 0 || r=1; done; exit $$r
# U9 (docs/v1/usb-plan.md): a USB RS232 adapter in QEMU (tools/qemu/sertest.py): QEMU's usb-serial (an FTDI FT232)
# on UHCI and on OHCI, bytes both ways at 9600 and 115,200, pulled out and put back. The build host's, as above.
# U10 (docs/v1/usb-plan.md): a USB network adapter in QEMU (tools/qemu/nettest.py): QEMU's usb-net (CDC-ECM in its
# second configuration) as the PC's only card on UHCI and OHCI: DHCP, SSH and 1 MB by SFTP each way through it, pulled out
# and put back. The build host's, as above.
# SSE in DPMI programs (tools/qemu/ssetest.py, 2026-12-11): SSETEST in QEMU with KVM on a Pentium III (SSE, FXSR),
# a Pentium II (FXSR alone) and a 486 (FNSAVE's switch): no SIGILL, each machine's XMM registers, MXCSR and x87
# control word kept across switches, #XM a program's end. 86Box has no CPU with SSE; the build host's, as above.
loopa-qemu-sse: all build/dj/SSETEST.EXE
	@mkdir -p build/qemu
	@[ -f build/qemu/qkey ] || ssh-keygen -q -t ed25519 -N "" -C qemu-test -f build/qemu/qkey
	$(Q)$(DEV) $(MAKE) -s RETROGPU=$(RETROGPU) usb-stick FLOPPY_AUTHKEYS=build/qemu/qkey.pub USB_HOST=qemu GLOSBENCH_DIR=
	$(Q)r=0; for c in pentium3 pentium2 486; do python3 tools/qemu/ssetest.py $$c 0 || r=1; done; exit $$r
# DRAW's CACHE for a machine's own DOS memory (tools/qemu/cachetest.py, N6g.6c 2026-12-12): APITEST machine's m-cache
# in QEMU with KVM, on a Pentium III (the PAT's write-combining), a Pentium II without its PAT (the fixed ranges,
# on frames the system VM lends) and a 486 (neither: GLOS_E_FUNCTION).
loopa-qemu-cache: all build/dj/APITEST.EXE
	@mkdir -p build/qemu
	@[ -f build/qemu/qkey ] || ssh-keygen -q -t ed25519 -N "" -C qemu-test -f build/qemu/qkey
	$(Q)$(DEV) $(MAKE) -s RETROGPU=$(RETROGPU) usb-stick FLOPPY_AUTHKEYS=build/qemu/qkey.pub USB_HOST=qemu GLOSBENCH_DIR=
	$(Q)r=0; for c in pentium3 pentium2 486; do python3 tools/qemu/cachetest.py $$c 0 || r=1; done; exit $$r
loopa-qemu-net: all
	@mkdir -p build/qemu
	@[ -f build/qemu/qkey ] || ssh-keygen -q -t ed25519 -N "" -C qemu-test -f build/qemu/qkey
	$(Q)$(DEV) $(MAKE) -s RETROGPU=$(RETROGPU) usb-stick FLOPPY_AUTHKEYS=build/qemu/qkey.pub USB_HOST=qemu GLOSBENCH_DIR=
	$(Q)r=0; for c in uhci ohci; do python3 tools/qemu/nettest.py $$c 0 || r=1; done; exit $$r
loopa-qemu-serial: all apps build/ow/dos/SERECHO.EXE
	@mkdir -p build/qemu
	@[ -f build/qemu/qkey ] || ssh-keygen -q -t ed25519 -N "" -C qemu-test -f build/qemu/qkey
	$(Q)$(DEV) $(MAKE) -s RETROGPU=$(RETROGPU) usb-stick FLOPPY_AUTHKEYS=build/qemu/qkey.pub USB_HOST=qemu GLOSBENCH_DIR=
	$(Q)r=0; for c in uhci ohci; do python3 tools/qemu/sertest.py $$c 0 || r=1; done; exit $$r

loopa-vnc: all apps check-deps
	$(Q)python3 tests/loopa/jobs.py vnc -j $(JOBS)
# M10 step E: packages from a signed source on the host (tools/pkg), and FreeDOS's.
loopa-pkg: all build/apps/PKG.EXE build/apps/UPDATE.EXE build/host/mkcerts build/glos/CERTS.DAT \
           build/glos/KEYS/PKG/GLOS.PUB dos-tests $(GLOS_SHIPPED) check-deps
	$(Q)python3 tests/loopa/jobs.py pkg -j $(JOBS)
# M10 step D: the terminal's ssh, sftp and ssh-keygen against OpenSSH in a container (tests/sshd).
loopa-sshc: all build/apps/TERM.EXE build/apps/FILES.EXE build/apps/DISKS.EXE check-deps     # (and SSH_EXES: below)
	$(Q)python3 tests/loopa/jobs.py sshc -j $(JOBS)
# M9's exit: the toolkit, the settings, console jobs, the apps, the Control Panel.
loopa-m9: loopa-gui loopa-config loopa-console loopa-native loopa-control
loopa-m10: loopa-time loopa-netapp loopa-https loopa-sshc loopa-pkg loopa-vnc loopa-gui
loopa-input: all dos-tests build/dj/DIRTEST.EXE check-deps
	$(Q)python3 tests/loopa/jobs.py input -j $(JOBS)
# M4a: the DPMI host's checks (DPMIMINI, DPMICONF-32 against CWSDPMI and HDPMI32i).
loopa-dpmi: all dos-tests build/dj/DPMICONF.EXE build/dj/LAZYCHK.EXE build/dj/CACHEWC.EXE build/dj/RMDEEP.EXE build/dj/IFTEST.EXE \
            build/dj/LARPROBE.EXE check-deps
	$(Q)$(DEV) python3 tests/loopa/jobs.py dpmi -j $(JOBS)
loopa-m4a: loopa-dpmi
# M4b: DJGPP 2.05's tests and CRASHME against CWSDPMI; MGA-Glide's STACKPG, MOUSETST, JOYTEST, SBBEEP.
loopa-djtst: all dos-tests djtst check-deps
	$(Q)$(DEV) python3 tests/loopa/jobs.py djtst -j $(JOBS)
loopa-dpmitools: all check-deps
	$(Q)$(DEV) python3 tests/loopa/jobs.py dpmitools -j $(JOBS)
loopa-m4b: loopa-dpmi loopa-djtst loopa-dpmitools
# M4c: HDPMI's suite (bf6, 486DX2) and lDebugX (all three profiles), raw boots, each against HDPMI32i;
# then the programs under GLOS as the shell.
loopa-hdpmireg: all dos-tests m4c-inputs check-deps
	$(Q)$(DEV) python3 tests/loopa/jobs.py hdpmireg --profile bf6 --profile 486dx2 --boot default -j $(JOBS)
loopa-ecm: all dos-tests m4c-inputs check-deps
	$(Q)$(DEV) python3 tests/loopa/jobs.py ecm --boot default -j $(JOBS)
loopa-m4c: loopa-m4b loopa-hdpmireg loopa-ecm
# M4d: DPMICONF-16 against HDPMI16 and HDPMI16i (all six profile and boot combinations), and TPX (Turbo
# Pascal 7's IDE on Borland's RTM) compiling and running a program, without GLOS and under it.
loopa-dpmi16: all dos-tests m4d-inputs check-deps
	$(Q)$(DEV) python3 tests/loopa/jobs.py dpmi16 -j $(JOBS)
loopa-tpx: all dos-tests m4d-inputs check-deps
	$(Q)$(DEV) python3 tests/loopa/jobs.py tpx --profile bf6 --profile 486dx2 --boot default -j $(JOBS)
loopa-m4d: loopa-m4c loopa-dpmi16 loopa-tpx
# M4e: exclusive sessions (on the host, as loopa-ssh: its agent cases use ssh).
loopa-sess: all dos-tests build/dj/PROFCHK.EXE build/dj/DIRTEST.EXE build/dj/djtst/ENABLE.EXE check-deps
	$(Q)python3 tests/loopa/jobs.py sess -j $(JOBS)
# M4e's exit: the gate (tools/gate/run.py). Its baselines are cached in $(MGA_CACHE)/glos/gate.
gate: all dos-tests djtst build/dj/DPMICONF.EXE build/dj/PROFCHK.EXE build/dj/DIRTEST.EXE build/dj/CRASHME.EXE \
      build/dj/LAZYCHK.EXE \
      m4c-inputs m4d-inputs check-deps
	$(Q)python3 tools/gate/run.py -j $(JOBS)

# The M0 survey's own probe (tests/dos/iftest.c): DJGPP, run under CWSDPMI and HDPMI.
DJENV := env LD_LIBRARY_PATH=$(DJGPP_PREFIX)/hostlib
DJCC  := $(DJENV) $(DJGPP_PREFIX)/bin/i586-pc-msdosdjgpp-gcc
# (DJGPP's strip and nm for tools/shipstrip.py, which strips the programs install.py, the USB stick, the CD, the setup
# floppy and pkg.py make ship: exported, so that tools/dev takes it into the dev container too)
export DJGPP_PREFIX
build/dj/IFTEST.EXE: tests/dos/iftest.c
	@mkdir -p $(dir $@)
	$(Q)echo "  DJCC    $<"
	$(Q)$(DJCC) -O1 -Wall -Werror -o $@ $<
survey-tools: build/dj/IFTEST.EXE
# DPMICONF-32 (tests/dos/dpmiconf.c, its handlers in dpmiconf_h.S): the DPMI host's conformance checks, DJGPP (M4a, M4b).
# LARPROBE (tests/dos/larprobe.c): every LDT selector probed by LAR and LSL, as DOS/4GW's start does (2026-12-17)
build/dj/LARPROBE.EXE: tests/dos/larprobe.c
	@mkdir -p $(dir $@)
	$(Q)echo "  DJCC    $<"
	$(Q)$(DJCC) -O1 -Wall -Werror -o $@ $<
build/dj/DPMICONF.EXE: tests/dos/dpmiconf.c tests/dos/dpmiconf_h.S
	@mkdir -p $(dir $@)
	$(Q)echo "  DJCC    $<"
	$(Q)$(DJCC) -O1 -Wall -Werror -o $@ $^
# VESALFB (tests/dos/vesalfb.c): VESA by its linear frame buffer from a DPMI client in a native machine (N6f.4).
build/dj/VESALFB.EXE: tests/dos/vesalfb.c
	@mkdir -p $(dir $@)
	$(Q)echo "  DJCC    $<"
	$(Q)$(DJCC) -O1 -Wall -Werror -o $@ $<
# VDSTEST (tests/dos/vdstest.c): VDS (INT 4Bh) in a native machine, by DPMI 0300h as DOS-GL calls it; its physical
# addresses checked from the system VM (docs/v1/native-dos.md, "VDS").
build/dj/VDSTEST.EXE: tests/dos/vdstest.c
	@mkdir -p $(dir $@)
	$(Q)echo "  DJCC    $<"
	$(Q)$(DJCC) -O1 -Wall -Werror -o $@ $<
# RMCBBENCH (tests/dos/rmcbbench.c): a real-mode callback's cost from real mode (12-29).
build/dj/RMCBBENCH.EXE: tests/dos/rmcbbench.c
	@mkdir -p $(dir $@)
	$(Q)echo "  DJCC    $<"
	$(Q)$(DJCC) -O1 -Wall -Werror -o $@ $<
# XMSMAP (tests/dos/xmsmap.c): an XMS block locked and mapped by 0800h, a card's DMA ring's way (12-25).
build/dj/XMSMAP.EXE: tests/dos/xmsmap.c
	@mkdir -p $(dir $@)
	$(Q)echo "  DJCC    $<"
	$(Q)$(DJCC) -O1 -Wall -Werror -o $@ $<
# PROFCHK (tests/dos/profchk.c): what a profile gives a program, its environment and memory (M4e).
build/dj/PROFCHK.EXE: tests/dos/profchk.c
	@mkdir -p $(dir $@)
	$(Q)echo "  DJCC    $<"
	$(Q)$(DJCC) -O1 -Wall -Werror -o $@ $<
# ... and GLWCHK, the same with DOS-GL's mark in its .data ("GLOS-GLW"): a DOS-GL program to GLOS (exe.c's
# dos_exe_glos_kind), with no memory cap but its profile's (2026-12-08: ndos's memcap case)
build/dj/GLWCHK.EXE: tests/dos/profchk.c
	@mkdir -p $(dir $@)
	$(Q)echo "  DJCC    $< (GLWCHK)"
	$(Q)$(DJCC) -O1 -Wall -Werror -DGLW_MARK -o $@ $<
# MODELOOP (tests/dos/modeloop.c): a VBE mode set and text mode again, over and over: for a bench that stood dead
# at a mode set (docs/v1-route.md). Built by name: make build/dj/MODELOOP.EXE
build/dj/MODELOOP.EXE: tests/dos/modeloop.c
	@mkdir -p $(dir $@)
	$(Q)echo "  DJCC    $<"
	$(Q)$(DJCC) -O1 -Wall -Werror -o $@ $<
# VBEGLOS (tests/dos/vbeglos.c): GLOS's own modes in a DPMI program's VBE (display modes M7): one found in 4F00h's
# list by size and depth, set, drawn, 4F03h/4F06h/4F07h; the display suite's dosvbe cases.
build/dj/VBEGLOS.EXE: tests/dos/vbeglos.c
	@mkdir -p $(dir $@)
	$(Q)echo "  DJCC    $<"
	$(Q)$(DJCC) -O1 -Wall -Werror -o $@ $<
dos-tests: build/dj/VBEGLOS.EXE
# VBELIST (tests/dos/vbelist.c): the video BIOS's VESA modes as it describes them, read only (4F00h, 4F01h), with
# a count by depth: which cards offer 24 bits a pixel (the owner, 2026-12-16).
build/dj/VBELIST.EXE: tests/dos/vbelist.c
	@mkdir -p $(dir $@)
	$(Q)echo "  DJCC    $<"
	$(Q)$(DJCC) -O1 -Wall -Werror -o $@ $<
dos-tests: build/dj/VBELIST.EXE
# DEVLIST (tests/dos/devlist.c): SYS's STAT GLOS_STAT_DEVICES to COM1 (API 2.12), for runs with no SSH.
build/dj/DEVLIST.EXE: tests/dos/devlist.c build/sdk/libglos.a tools/glosmark.py
	@mkdir -p build/dj
	$(Q)echo "  DJCC    $<"
	$(Q)$(DJCC) -O1 -Wall -Werror -Iinclude -o $@ $< build/sdk/libglos.a
	$(Q)python3 tools/glosmark.py $@
# CACHEWC (tests/dos/cachewc.c): GLOS_FN_CACHE, write-combining conventional memory (API 1.4).
build/dj/CACHEWC.EXE: tests/dos/cachewc.c build/sdk/libglos.a tools/glosmark.py
	@mkdir -p build/dj
	$(Q)echo "  DJCC    $<"
	$(Q)$(DJCC) -O1 -Wall -Werror -Iinclude -o $@ $< build/sdk/libglos.a
	$(Q)python3 tools/glosmark.py $@
# NESTRM (tests/dos/nestrm.c): a client three levels deep, for the host's real-mode stacks in upper memory (U3).
build/dj/NESTRM.EXE: tests/dos/nestrm.c
	@mkdir -p $(dir $@)
	$(Q)echo "  DJCC    $<"
	$(Q)$(DJCC) -O1 -Wall -Werror -o $@ $<
# RMDEEP (tests/dos/rmdeep.c): real-mode calls nested eight deep on the host's own real-mode stack.
build/dj/RMDEEP.EXE: tests/dos/rmdeep.c
	@mkdir -p $(dir $@)
	$(Q)echo "  DJCC    $<"
	$(Q)$(DJCC) -O1 -Wall -Werror -o $@ $<
# LAZYCHK (tests/dos/lazychk.c): DPMI memory backed when first touched (M4e).
build/dj/LAZYCHK.EXE: tests/dos/lazychk.c
	@mkdir -p $(dir $@)
	$(Q)echo "  DJCC    $<"
	$(Q)$(DJCC) -O1 -Wall -Werror -o $@ $<
# SHOTDJ (tests/dos/shottest.c as a DPMI client): a known picture in each video mode, for glos shot (M5).
build/dj/SHOTDJ.EXE: tests/dos/shottest.c
	@mkdir -p $(dir $@)
	$(Q)echo "  DJCC    $<"
	$(Q)$(DJCC) -O1 -Wall -Werror -o $@ $<
# LFBSPEED (tests/dos/lfbspeed.c): frames written to a VBE linear framebuffer a second, for the write-combining
# trial (glos mtrr lfb on).
build/dj/LFBSPEED.EXE: tests/dos/lfbspeed.c
	@mkdir -p $(dir $@)
	$(Q)echo "  DJCC    $<"
	$(Q)$(DJCC) -O2 -Wall -Werror -o $@ $<
# GDBME (tests/dos/gdbme.c): a program for glos gdb, and its symbols' addresses for the host's gdb, which
# reads no DJGPP executable (M5).
build/dj/GDBME.EXE: tests/dos/gdbme.c
	@mkdir -p $(dir $@)
	$(Q)echo "  DJCC    $<"
	$(Q)$(DJCC) -O0 -g -Wall -Werror -o $@ $<
	$(Q)$(DJENV) $(DJGPP_PREFIX)/bin/i586-pc-msdosdjgpp-nm $@ > build/dj/GDBME.sym
# DIRTEST (tests/dos/dirtest.c): a program at IOPL 3 and what GLOS takes back from it (M4e).
# libglos (sdk/libglos, include/glos/glos.h and api.h): the GLOS API for DJGPP programs. With it: the 2D
# library (the kernel's own code, kernel/gfx, built for the program), the settings' schema, time zones and code
# pages (sdk/config), and sockets (glos/net.h). And APITEST, the API's conformance suite (tests/api, make loopa-api).
LIBGLOS_GFX := kernel/gfx/gfx.c kernel/gfx/pal.c kernel/gfx/font.c kernel/gfx/region.c \
               kernel/gfx/fonts/ui.c kernel/gfx/fonts/bold.c kernel/gfx/fonts/mono.c kernel/gfx/fonts/small.c
LIBGLOS_SRCS := sdk/libglos/glos.c sdk/libglos/glosthr.c sdk/libglos/gloswrap.c sdk/libglos/socket.c
LIBGLOS_CFG := sdk/config/cfg.c sdk/config/tz.c sdk/config/cp.c sdk/config/cp_tables.c sdk/config/assoc.c  # (assoc: 2026-12-11, apps' glos/assoc.h)
LIBGLOS_VGA := sdk/vga/vgapix.c          # (N6e: a machine's picture made RGB, the kernel's own code: the Terminal's)
# (2026-12-20) libglos's wrappers round the C library, one object each (sdk/libglos/gwone.c built with GW_<name>):
# a program links only those its calls reach. __exit's is gloswrap.c's.
LIBGLOS_GW := $(filter-out __exit,$(shell grep -v '^\#' sdk/libglos/wrap.list))
LIBGLOS_OBJS := $(patsubst sdk/libglos/%.c,build/sdk/glos/%.o,$(LIBGLOS_SRCS)) \
                 $(foreach n,$(LIBGLOS_GW),build/sdk/glos/gw_$(n).o) \
                 $(patsubst sdk/config/%.c,build/sdk/glos/%.o,$(LIBGLOS_CFG)) \
                 $(patsubst sdk/vga/%.c,build/sdk/glos/%.o,$(LIBGLOS_VGA)) \
                 $(foreach f,$(LIBGLOS_GFX),build/sdk/glos/gfx_$(basename $(notdir $(f))).o)
build/sdk/libglos.a: $(LIBGLOS_SRCS) include/glos/glos.h include/glos/api.h include/glos/gfx.h include/glos/net.h \
                      $(LIBGLOS_GFX) $(CFG_SRCS) $(CP_SRCS) include/glos/config.h include/glos/tz.h include/glos/cp.h \
                      $(LIBGLOS_VGA) include/glos/vgapix.h sdk/config/assoc.c include/glos/assoc.h \
                      sdk/libglos/gwone.c sdk/libglos/gwfns.h sdk/libglos/wrap.list
	@mkdir -p build/sdk/glos
	$(Q)rm -f $@
	$(Q)echo "  DJCC    sdk/libglos/gwone.c ($(words $(LIBGLOS_GW)) wrappers)"
	$(Q)set -e; for n in $(LIBGLOS_GW); do \
	  $(DJCC) -O2 -Wall -Wextra -Werror -Iinclude -DGW_$$n -c -o build/sdk/glos/gw_$$n.o sdk/libglos/gwone.c; done
	$(Q)set -e; for f in $(LIBGLOS_SRCS); do echo "  DJCC    $$f"; \
	  $(DJCC) -O2 -Wall -Wextra -Werror -Iinclude -c -o build/sdk/glos/$$(basename $$f .c).o $$f; done
	$(Q)set -e; for f in $(LIBGLOS_CFG) $(LIBGLOS_VGA); do \
	  $(DJCC) -O2 -Wall -Werror -Iinclude -c -o build/sdk/glos/$$(basename $$f .c).o $$f; done
	$(Q)set -e; for f in $(LIBGLOS_GFX); do \
	  $(DJCC) -O2 -Wall -Werror -ffreestanding -Iinclude -Ikernel/include -c -o build/sdk/glos/gfx_$$(basename $$f .c).o $$f; done
	$(Q)$(DJENV) $(DJGPP_PREFIX)/bin/i586-pc-msdosdjgpp-ar rcs $@ $(LIBGLOS_OBJS)
# GLOS's FM synthesiser for DOS programs (include/glos/fmsynth.h, 2026-11-26: Echoes' music on plain DOS and in a
# GLOS session sounds as GLOS's MIDI ports do): the kernel's FM driver, its instruments and its queue compiled
# again (freestanding, with the kernel's headers), beside sdk/fm's program half. FMSYNTH (tests/dos/fmsynth.c)
# plays a General MIDI flute's F sharp through it (the audio suite).
FMSYNTH_K := kernel/drv/fm.c kernel/drv/fmbank.c kernel/drv/fmtab.c kernel/drv/midiq.c sdk/fm/fmq.c
build/sdk/libfmsynth.a: $(FMSYNTH_K) sdk/fm/fmsynth.c include/glos/fmsynth.h kernel/include/fm.h kernel/include/midiq.h
	@mkdir -p build/sdk/fm
	$(Q)rm -f $@
	$(Q)set -e; for f in $(FMSYNTH_K); do echo "  DJCC    $$f"; \
	  $(DJCC) -O2 -Wall -Werror -ffreestanding -Iinclude -Ikernel/include -Ikernel/include/libc \
	  -c -o build/sdk/fm/$$(basename $$f .c).o $$f; done
	$(Q)echo "  DJCC    sdk/fm/fmsynth.c"
	$(Q)$(DJCC) -O2 -Wall -Wextra -Werror -Iinclude -c -o build/sdk/fm/fmsynth.o sdk/fm/fmsynth.c
	$(Q)$(DJENV) $(DJGPP_PREFIX)/bin/i586-pc-msdosdjgpp-ar rcs $@ build/sdk/fm/fm.o build/sdk/fm/fmbank.o build/sdk/fm/fmtab.o \
	  build/sdk/fm/midiq.o build/sdk/fm/fmq.o build/sdk/fm/fmsynth.o
build/dj/FMSYNTH.EXE: tests/dos/fmsynth.c build/sdk/libfmsynth.a include/glos/fmsynth.h
	@mkdir -p build/dj
	$(Q)echo "  DJCC    $<"
	$(Q)$(DJCC) -O2 -Wall -Wextra -Werror -Iinclude -o $@ $< build/sdk/libfmsynth.a
dos-tests: build/dj/FMSYNTH.EXE
# D4GHI (tests/dos/d4ghi.c): a DOS/4GW program, Open Watcom's 32-bit C bound to DOS4GW.EXE's stub as the games that
# use it are, and Open Watcom's DOS4GW.EXE beside it (jobs.py's dos4g_case: in a machine and the system VM, 2026-12-10).
build/ow/dos4g/D4GHI.EXE: tests/dos/d4ghi.c
	@mkdir -p build/ow/dos4g/obj
	$(Q)echo "  WCC386  $<"
	$(Q)$(OWENV) $(OWBIN)/wcc386 -bt=dos -zq -we -fo=build/ow/dos4g/obj/d4ghi.obj $<
	$(Q)$(WLINK) system dos4g option quiet name $@ file build/ow/dos4g/obj/d4ghi.obj
build/ow/dos4g/DOS4GW.EXE: $(WATCOM)/binw/dos4gw.exe
	@mkdir -p build/ow/dos4g
	$(Q)cp $< $@
dos-tests: build/ow/dos4g/D4GHI.EXE build/ow/dos4g/DOS4GW.EXE
# PRNDJ (tests/dos/prndj.c): a DJGPP program's stdio to a printer's DOS device, as the toolkit's printing (2026-12-11).
build/dj/PRNDJ.EXE: tests/dos/prndj.c
	@mkdir -p build/dj
	$(Q)echo "  DJCC    $<"
	$(Q)$(DJCC) -O2 -Wall -Wextra -Werror -o $@ $<
dos-tests: build/dj/PRNDJ.EXE
# MPUSTEP (tests/dos/mpustep.c): one MPU-401 step a run, for the P3's resets at 330h (2026-11-26).
build/dj/MPUSTEP.EXE: tests/dos/mpustep.c
	@mkdir -p build/dj
	$(Q)echo "  DJCC    $<"
	$(Q)$(DJCC) -O2 -Wall -Wextra -Werror -o $@ $<
dos-tests: build/dj/MPUSTEP.EXE
# SSETEST (tests/dos/ssetest.c): SSE in a DPMI program, its registers kept across switches, #XM (2026-12-11).
build/dj/SSETEST.EXE: tests/dos/ssetest.c
	@mkdir -p build/dj
	$(Q)echo "  DJCC    $<"
	$(Q)$(DJCC) -O2 -Wall -Wextra -Werror -o $@ $<
dos-tests: build/dj/SSETEST.EXE
# The linker's options for a program with threads (glos_thread: include/glos/glos.h): --wrap for each of the C
# library's functions libglos puts its lock round (sdk/libglos/wrap.list). Used as @build/sdk/gloswrap.opt.
# (2026-12-20) Then libglos.a and the C library as a group: the library's own files call wrappers (doprnt's
# __wrap_putc), and with each wrapper an object of its own (sdk/libglos/gwone.c) those are found only by scanning
# libglos.a again after the C library's files that need them.
build/sdk/gloswrap.opt: sdk/libglos/wrap.list Makefile     # (Makefile: the group's line is here; 12-20's gate1220
                                                # ran with every tree's old file, without it, and linked nothing)
	@mkdir -p build/sdk
	$(Q)grep -v '^#' $< | sed 's/^/-Wl,--wrap=/' > $@
	$(Q)printf '%s\n' -Wl,--start-group build/sdk/libglos.a -lc -Wl,--end-group >> $@
build/dj/APITEST.EXE: tests/api/apitest.c build/sdk/libglos.a tools/glosmark.py
	@mkdir -p build/dj
	$(Q)echo "  DJCC    $<"
	$(Q)$(DJCC) -O1 -Wall -Wextra -Werror -Iinclude -o $@ $< build/sdk/libglos.a
	$(Q)python3 tools/glosmark.py $@
# THRTEST (tests/api/thrtest.c; phase B step 4): an app's own threads. Its link map is checked: every wrapped C
# library function is reached through libglos's lock, from the library's own files too (tools/wrapcheck.py).
build/dj/JOBTOOL.EXE: tests/api/jobtool.c
	@mkdir -p build/dj
	$(Q)echo "  DJCC    $<"
	$(Q)$(DJCC) -O1 -Wall -Wextra -Werror -o $@ $<
build/dj/THRTEST.EXE: tests/api/thrtest.c build/sdk/libglos.a build/sdk/gloswrap.opt tools/glosmark.py tools/wrapcheck.py
	@mkdir -p build/dj
	$(Q)echo "  DJCC    $<"
	$(Q)$(DJCC) -O1 -Wall -Wextra -Werror -Iinclude -o $@ $< build/sdk/libglos.a @build/sdk/gloswrap.opt \
	  -Wl,-Map,build/dj/THRTEST.map -Wl,--cref
	$(Q)python3 tools/wrapcheck.py sdk/libglos/wrap.list build/dj/THRTEST.map
	$(Q)python3 tools/glosmark.py $@
# SHLTEST (tests/dos/shltest.c; docs/v1/shared-toolkit-plan.md step S2's tests): linked as an app of the shared
# toolkit is (plan 7, SHARED_APPS's way): build/sdk/libguis.a, the stub, in place of libgui.a, libglos's lock
# (@build/sdk/gloswrap.opt) and its map checked, libglos.a after them.
# (S5: with the stub's guishl.h, its minor and its slots, for `SHLTEST next`, which calls the test library's new export
# by the address of the first slot past its own)
build/dj/SHLTEST.EXE: tests/dos/shltest.c tests/dos/shlib/next.h build/sdk/libguis.a build/sdk/libglos.a build/sdk/gloswrap.opt \
                      tools/glosmark.py tools/wrapcheck.py
	@mkdir -p build/dj
	$(Q)echo "  DJCC    $<"
	$(Q)$(DJCC) -O1 -Wall -Wextra -Werror -Iinclude -I$(SHLIB_DIR) -Itests/dos/shlib -o $@ $< build/sdk/libguis.a \
	  build/sdk/libglos.a @build/sdk/gloswrap.opt -Wl,-Map,build/dj/SHLTEST.map -Wl,--cref
	$(Q)python3 tools/wrapcheck.py sdk/libglos/wrap.list build/dj/SHLTEST.map
	$(Q)$(DJENV) $(DJGPP_PREFIX)/bin/i586-pc-msdosdjgpp-nm $@ > build/dj/SHLTEST.sym     # (gdbshl's main, S6)
	$(Q)python3 tools/glosmark.py $@
# SHLNEXT (S5): SHLTEST built needing the test library 1.(n+1) (SHLTEST_NEXT; build/sdk/next's stub, its guishl.h):
# refused on the toolkit's GUI.SHL (shlib-refuse), and the test library's new export called by its symbol on it
# (shlib-old).
build/dj/SHLNEXT.EXE: tests/dos/shltest.c tests/dos/shlib/next.h build/sdk/next/libguis.a build/sdk/libglos.a \
                      build/sdk/gloswrap.opt tools/glosmark.py tools/wrapcheck.py
	@mkdir -p build/dj
	$(Q)echo "  DJCC    $< (SHLNEXT: the test library 1.(n+1)'s)"
	$(Q)$(DJCC) -O1 -Wall -Wextra -Werror -DSHLTEST_NEXT -Iinclude -I$(SHLNEXT_DIR)/shlib -Itests/dos/shlib -o $@ $< \
	  $(SHLNEXT_DIR)/libguis.a build/sdk/libglos.a @build/sdk/gloswrap.opt -Wl,-Map,build/dj/SHLNEXT.map -Wl,--cref
	$(Q)python3 tools/wrapcheck.py sdk/libglos/wrap.list build/dj/SHLNEXT.map
	$(Q)python3 tools/glosmark.py $@
dos-tests: build/dj/SHLTEST.EXE build/dj/SHLNEXT.EXE
# BearSSL 0.6 (third_party/bearssl, MIT; THIRD_PARTY.md; M10 step C): build/sdk/libbearssl.a for DJGPP. Its own
# guesses at the platform are set aside: no SSE2, AES-NI or RDRAND (a 486 has none, and a Pentium no SSE2), no
# /dev/urandom or Unix time (the TLS layer seeds it from GLOS_FN_RANDOM and gives it GLOS_FN_TIME's time).
BEARSSL_SRCS := $(sort $(wildcard third_party/bearssl/src/*/*.c))
BEARSSL_OBJS := $(patsubst third_party/bearssl/src/%.c,build/sdk/bearssl/%.o,$(BEARSSL_SRCS))
BEARSSL_FLAGS := -O2 -Ithird_party/bearssl/inc -Ithird_party/bearssl/src -DBR_SSE2=0 -DBR_AES_X86NI=0 -DBR_RDRAND=0 \
                 -DBR_USE_URANDOM=0 -DBR_USE_UNIX_TIME=0 -DBR_USE_WIN32_RAND=0 -DBR_USE_WIN32_TIME=0 -DBR_POWER8=0
build/sdk/bearssl/%.o: third_party/bearssl/src/%.c $(wildcard third_party/bearssl/src/*.h third_party/bearssl/inc/*.h)
	@mkdir -p $(dir $@)
	$(Q)$(DJCC) $(BEARSSL_FLAGS) -c -o $@ $<
build/sdk/libbearssl.a: $(BEARSSL_OBJS)
	$(Q)echo "  AR      $@"
	$(Q)rm -f $@
	$(Q)$(DJENV) $(DJGPP_PREFIX)/bin/i586-pc-msdosdjgpp-ar rcs $@ $(BEARSSL_OBJS)
# ... and for the host (tools/certs/mkcerts, tests/host/tls_test), with its own guesses.
BEARSSL_HOST_OBJS := $(patsubst third_party/bearssl/src/%.c,build/host/bearssl/%.o,$(BEARSSL_SRCS))
build/host/bearssl/%.o: third_party/bearssl/src/%.c $(wildcard third_party/bearssl/src/*.h third_party/bearssl/inc/*.h)
	@mkdir -p $(dir $@)
	$(Q)$(HOST_CC) -O2 -Ithird_party/bearssl/inc -Ithird_party/bearssl/src -c -o $@ $<
build/host/libbearssl.a: $(BEARSSL_HOST_OBJS)
	$(Q)echo "  AR      $@"
	$(Q)rm -f $@
	$(Q)ar rcs $@ $(BEARSSL_HOST_OBJS)
# TLS and HTTP for apps (sdk/tls, sdk/http; include/glos/tls.h, http.h; M10 step C).
build/sdk/libtls.a: sdk/tls/tls.c sdk/tls/anchors.c include/glos/tls.h include/glos/api.h include/glos/glos.h
	@mkdir -p build/sdk/tls
	$(Q)echo "  DJCC    sdk/tls"
	$(Q)rm -f $@
	$(Q)$(DJCC) -O2 -Wall -Werror -Iinclude -Ithird_party/bearssl/inc -c -o build/sdk/tls/tls.o sdk/tls/tls.c
	$(Q)$(DJCC) -O2 -Wall -Werror -Iinclude -Ithird_party/bearssl/inc -c -o build/sdk/tls/anchors.o sdk/tls/anchors.c
	$(Q)$(DJENV) $(DJGPP_PREFIX)/bin/i586-pc-msdosdjgpp-ar rcs $@ build/sdk/tls/tls.o build/sdk/tls/anchors.o
build/sdk/libhttp.a: sdk/http/http.c include/glos/http.h include/glos/tls.h include/glos/net.h include/glos/api.h include/glos/glos.h
	@mkdir -p build/sdk/http
	$(Q)echo "  DJCC    sdk/http"
	$(Q)rm -f $@
	$(Q)$(DJCC) -O2 -Wall -Werror -Wno-format-truncation -Iinclude -c -o build/sdk/http/http.o sdk/http/http.c
	$(Q)$(DJENV) $(DJGPP_PREFIX)/bin/i586-pc-msdosdjgpp-ar rcs $@ build/sdk/http/http.o
# The SSH and SFTP client (sdk/sshc, glos/sshc.h, glos/sftpc.h; M10 step D): its own code, the kernel's wire
# encoding and key parser (kernel/ssh/sshbuf.c, sshkeys.c), TinySSH's crypto, randombytes() from GLOS_FN_RANDOM.
build/sdk/libsshc.a: $(SSHC_SRCS) sdk/sshc/random.c $(TINYSSH_SRCS) $(MLKEM_SRCS) include/glos/sshc.h include/glos/sftpc.h \
                     kernel/ssh/sshbuf.h include/glos/api.h include/glos/glos.h
	@mkdir -p build/sdk/sshc
	$(Q)echo "  DJCC    sdk/sshc"
	$(Q)rm -f $@ build/sdk/sshc/*.o
	$(Q)for f in $(SSHC_SRCS) sdk/sshc/random.c; do \
	    $(DJCC) -O2 -Wall -Werror -Wno-format-truncation $(SSHC_FLAGS) -c -o build/sdk/sshc/$$(basename $$f .c).o $$f || exit 1; \
	  done
	$(Q)for f in $(TINYSSH_SRCS); do \
	    $(DJCC) -O2 $(SSHC_FLAGS) -c -o build/sdk/sshc/ts_$$(basename $$f .c).o $$f || exit 1; \
	  done
	$(Q)for f in $(MLKEM_SRCS); do \
	    $(DJCC) -O2 $(SSHC_FLAGS) -c -o build/sdk/sshc/mk_$$(basename $$f .c).o $$f || exit 1; \
	  done
	$(Q)$(DJENV) $(DJGPP_PREFIX)/bin/i586-pc-msdosdjgpp-ar rcs $@ build/sdk/sshc/*.o
# ... on the host, against OpenSSH's sshd (one of the user's own, on a free port): make sshc-test.
build/host/sshc_test: tests/host/sshc_test.c $(SSHC_SRCS) $(TINYSSH_SRCS) $(MLKEM_SRCS) include/glos/sshc.h include/glos/sftpc.h
	@mkdir -p build/host
	$(Q)echo "  CC      $@"
	$(Q)gcc -O2 -g -Wall -Wextra -Wno-format-truncation $(SSHC_FLAGS) -o $@ tests/host/sshc_test.c $(SSHC_SRCS) \
	  $(TINYSSH_SRCS) $(MLKEM_SRCS)
sshc-test: build/host/sshc_test
	$(Q)tests/host/sshc_test.sh build/host/sshc_test
NET_LIBS := build/sdk/libhttp.a build/sdk/libtls.a build/sdk/libbearssl.a build/sdk/libglos.a
# FETCH (apps/fetch): a file over HTTPS or HTTP, for the terminal and SSH.
build/apps/FETCH.EXE: apps/fetch/fetch.c $(NET_LIBS) tools/glosmark.py
	@mkdir -p build/apps
	$(Q)echo "  DJCC    apps/fetch"
	$(Q)$(DJCC) -O2 -Wall -Werror -Wno-format-truncation -Iinclude -Ithird_party/bearssl/inc -o $@ $< $(NET_LIBS)
	$(Q)python3 tools/glosmark.py $@
# REPORT (docs/v1/update-plan.md 5: reports sent by hand to updates.nulph.dev): FETCH's libraries.
build/apps/REPORT.EXE: apps/report/report.c $(NET_LIBS) tools/glosmark.py
	@mkdir -p build/apps
	$(Q)echo "  DJCC    apps/report"
	$(Q)$(DJCC) -O2 -Wall -Werror -Wno-format-truncation -Iinclude -Ithird_party/bearssl/inc -o $@ $< $(NET_LIBS)
	$(Q)python3 tools/glosmark.py $@
# EDIT.EXE (apps/edit; docs/v1/edit.md, C2): GLOS's text editor, a program run at a terminal (API 2.1's
# GLOS_INIT_TERMINAL), its core (ed.c) the host test's too (tests/host/editapp_test.c).
build/apps/EDIT.EXE: apps/edit/edit.c apps/edit/ed.c apps/edit/ed.h build/sdk/libglos.a tools/glosmark.py
	@mkdir -p build/apps
	$(Q)echo "  DJCC    apps/edit"
	$(Q)$(DJCC) -O2 -Wall -Werror -Wno-format-truncation -Iinclude -o $@ apps/edit/edit.c apps/edit/ed.c \
	  build/sdk/libglos.a
	$(Q)python3 tools/glosmark.py $@     # (#84: GLOS_INIT_TERMINAL in a machine: its session's terminal)
# SSH.EXE, SFTP.EXE and SSHKEY.EXE (apps/ssh; docs/v1/shell.md, S2c): the SSH client as programs run at a
# terminal (API 2.1's GLOS_INIT_TERMINAL), one source built three ways.
SSH_EXES := build/apps/SSH.EXE build/apps/SFTP.EXE build/apps/SSHKEY.EXE build/apps/TELNET.EXE build/apps/SERIAL.EXE
loopa-sshc: $(SSH_EXES)                # (here, after SSH_EXES is set: a rule's prerequisites are expanded as make
                                        # reads them, so above it was empty and a fresh tree's suite had no SSH.EXE)
# TELNET.EXE and SERIAL.EXE (phase F): the same terminal (cli.c) with Telnet's client in the SSH client's place,
# built twice: a computer's port, or a COM port.
define telnet_exe
build/apps/$(1).EXE: apps/ssh/cli.c apps/ssh/telnetc.c apps/ssh/cli.h apps/shared/telnet.c apps/shared/telnet.h \
    apps/shared/oscfilt.c apps/shared/oscfilt.h \
    apps/shared/sessions.c apps/shared/sessions.h apps/shared/sesslog.c apps/shared/sesslog.h build/sdk/libglos.a \
    tools/glosmark.py
	@mkdir -p build/apps
	$$(Q)echo "  DJCC    apps/ssh ($(1))"
	$$(Q)$$(DJCC) -O2 -Wall -Werror -Wno-format-truncation -DCLI_WHICH=$(2) -Iinclude -o $$@ \
	  apps/ssh/cli.c apps/ssh/telnetc.c apps/shared/telnet.c apps/shared/sessions.c apps/shared/sesslog.c \
	  apps/shared/oscfilt.c \
	  build/sdk/libglos.a
	$$(Q)python3 tools/glosmark.py $$@     # (#84: GLOS_INIT_TERMINAL in a machine: the
	# terminal of the session that started its machine)
endef
$(eval $(call telnet_exe,TELNET,3))
$(eval $(call telnet_exe,SERIAL,4))
define ssh_exe
build/apps/$(1).EXE: apps/ssh/cli.c apps/ssh/ssh.c apps/ssh/cli.h apps/shared/sessions.c apps/shared/sessions.h \
    apps/shared/sesslog.c apps/shared/sesslog.h apps/shared/oscfilt.c apps/shared/oscfilt.h apps/shared/termsig.c \
    apps/shared/termsig.h build/sdk/libsshc.a \
    build/sdk/libglos.a tools/glosmark.py
	@mkdir -p build/apps
	$$(Q)echo "  DJCC    apps/ssh ($(1))"
	$$(Q)$$(DJCC) -O2 -Wall -Werror -Wno-format-truncation -DCLI_WHICH=$(2) -Iinclude -o $$@ \
	  apps/ssh/cli.c apps/ssh/ssh.c apps/shared/sessions.c apps/shared/sesslog.c apps/shared/oscfilt.c \
	  apps/shared/termsig.c build/sdk/libsshc.a build/sdk/libglos.a
	$$(Q)python3 tools/glosmark.py $$@     # (#84: GLOS_INIT_TERMINAL in a machine: the
	# terminal of the session that started its machine)
endef
$(eval $(call ssh_exe,SSH,0))
$(eval $(call ssh_exe,SFTP,1))
$(eval $(call ssh_exe,SSHKEY,2))
# PKG (apps/pkg; M10 step E): packages from signed sources. Its zips through stb_image's inflater, signatures with
# TinySSH's Ed25519 (in libsshc), downloads with sdk/http. Not one of APPS (include paths and libraries of its own):
# its rules are pkg_exe's, below SHARED_APPS, which it is in (S8, the fourth batch); its host build, build/host/pkg's
# (its window's scripts), below app_host's.
# UPDATE (docs/v1/update-plan.md 2-3, UP1): GLOS's releases from updates.nulph.dev, checked with PKG's keys.
build/apps/UPDATE.EXE: apps/update/update.c apps/shared/sigcheck.c apps/shared/sigcheck.h $(NET_LIBS) \
    build/sdk/libsshc.a tools/glosmark.py
	@mkdir -p build/apps
	$(Q)echo "  DJCC    apps/update"
	$(Q)$(DJCC) -O2 -Wall -Werror -Wno-format-truncation -Iinclude -Ithird_party/bearssl/inc -Ikernel/ssh \
	  -Ithird_party/tinyssh -Ithird_party/tinyssh/cryptoint -Iapps/shared -o $@ apps/update/update.c \
	  apps/shared/sigcheck.c build/sdk/libhttp.a build/sdk/libtls.a build/sdk/libbearssl.a build/sdk/libsshc.a \
	  build/sdk/libglos.a -lm
	$(Q)python3 tools/glosmark.py $@
# C:\GLOS\CERTS.DAT: the trust anchors, from curl's cacert.pem (pinned in tools/setup/versions.mk).
build/host/mkcerts: tools/certs/mkcerts.c sdk/tls/anchors.c include/glos/tls.h build/host/libbearssl.a
	@mkdir -p build/host
	$(Q)echo "  CC      $@"
	$(Q)$(HOST_CC) -O2 -Wall -Werror -Iinclude -Ithird_party/bearssl/inc -o $@ tools/certs/mkcerts.c sdk/tls/anchors.c \
	  build/host/libbearssl.a
build/glos/CERTS.DAT: build/host/mkcerts tools/setup/versions.mk
	@mkdir -p build/glos
	$(Q)tools/setup/fetch.sh $(CACERT_URL) $(CACERT_SHA256) $(MGA_CACHE)/dl/$(notdir $(CACERT_URL))
	$(Q)build/host/mkcerts $@ $(MGA_CACHE)/dl/$(notdir $(CACERT_URL))
# C:\GLOS\KEYS\PKG\GLOS.PUB: the owner's package key (PRD D58; made offline with tools/pkg/pkg.py keygen, the
# private half never on a build host), which the GLOS source's INDEX.SIG must be signed by.
build/glos/KEYS/PKG/GLOS.PUB: tools/pkg/GLOS.PUB
	@mkdir -p build/glos/KEYS/PKG
	$(Q)python3 -c "import base64,sys; w=open(sys.argv[1]).read().split(); \
	  sys.exit(0 if w[0] == 'glos-pkg-ed25519' and len(base64.b64decode(w[1], validate=True)) == 32 else 'bad key')" $<
	$(Q)cp $< $@
# GLOS's setup floppy (docs/floppy.md; tools/ndos/nfloppy.py): build/floppy/glos$(FLOPPY_SIZE).img (FLOPPY_SIZE=1440 or
# 1200), a disk that starts GLOS by its own loader, no DOS on it (hosted mode's end, #67, 2026-12-11: FreeDOS's
# kernel and GLOS.EXE are gone from it), with its network and SSH; SETUP at its prompt, or tools/floppy/install.py
# from this computer, then puts the whole system on the PC's hard disk. Its host key is made once (build/floppy/keys,
# kept from one image to the next); who may log in is FLOPPY_AUTHKEYS, an ed25519 public key (or a file of them).
# native-floppy: the same (its name before #67).
FLOPPY_HOST ?= glos-setup
FLOPPY_SIZE ?= 1440
# FLOPPY_CABLE="client LPT1": the PC is reached over a serial or parallel cable, with or without a network card
# (docs/cable.md)
FLOPPY_CABLE ?=
FLOPPY_AUTHKEYS ?= $(firstword $(wildcard $(HOME)/.ssh/glos_bench.pub $(HOME)/.ssh/id_ed25519.pub))
build/floppy/keys/HOSTKEY:
	@mkdir -p build/floppy/keys
	$(Q)ssh-keygen -q -t ed25519 -N "" -C "$(FLOPPY_HOST)" -f $@
floppy: all native-loader build/kernel/GLOSK.PAK build/apps/EDIT.EXE build/floppy/keys/HOSTKEY check-deps
	@[ -n "$(FLOPPY_AUTHKEYS)" ] && grep -q '^ssh-ed25519 ' "$(FLOPPY_AUTHKEYS)" \
	  || { echo "floppy: FLOPPY_AUTHKEYS=FILE, an ed25519 public key (ssh-keygen -t ed25519): none found"; exit 1; }
	$(Q)grep '^ssh-ed25519 ' "$(FLOPPY_AUTHKEYS)" > build/floppy/keys/AUTHKEYS
	$(Q)$(DEV) python3 tools/ndos/nfloppy.py build/floppy/glos$(FLOPPY_SIZE).img --keys build/floppy/keys \
	  --name $(FLOPPY_HOST) --size $(FLOPPY_SIZE) $(if $(FLOPPY_CABLE),--cable "$(FLOPPY_CABLE)")
	@echo "floppy: build/floppy/glos$(FLOPPY_SIZE).img for $(FLOPPY_HOST).local; then SETUP at its prompt, or" \
	  "tools/floppy/install.py $(FLOPPY_HOST).local --new-disk (or --free)"
native-floppy: floppy
# A USB stick that starts GLOS with no DOS on it (tools/ndos/stick.py; docs/v1/native-dos.md, the BIOS's disks):
# build/usb/glos-usb.img, the whole system, with a host key of its own and FLOPPY_AUTHKEYS as who may log in; then
# DOS-GL's CPU rating program (RetroGPU's gl/src/dgl/cpurate.c, `make -C $(RETROGPU)/gl cpurate`): GLOS runs it from
# its folder at a PC's first start (kernel/core/cpurate.c); install.py, the stick and the CD ship it.
build/glos/CPURATE.EXE: $(RETROGPU)/gl/build/exe/CPURATE.EXE
	@mkdir -p $(dir $@)
	$(Q)cp $< $@
$(RETROGPU)/gl/build/exe/CPURATE.EXE:
	@echo "CPURATE.EXE: not built in $(RETROGPU): make -C $(RETROGPU)/gl cpurate"; exit 1

# written to the stick with dd, as stick.py says. USB_HOST: the PC's name; USB_MB: the image's size.
USB_HOST ?= glos-usb
USB_MB ?= 128
build/usb/keys/HOSTKEY:
	@mkdir -p build/usb/keys
	$(Q)ssh-keygen -q -t ed25519 -N "" -C "$(USB_HOST)" -f $@
usb-stick: all apps native-loader build/ow/SETUP.EXE build/glos/CPURATE.EXE build/apps/FETCH.EXE build/apps/REPORT.EXE build/apps/UPDATE.EXE build/apps/PKG.EXE build/glos/CERTS.DAT build/glos/KEYS/PKG/GLOS.PUB build/usb/keys/HOSTKEY check-deps
	@[ -n "$(FLOPPY_AUTHKEYS)" ] && grep -q '^ssh-ed25519 ' "$(FLOPPY_AUTHKEYS)" \
	  || { echo "usb-stick: FLOPPY_AUTHKEYS=FILE, an ed25519 public key (ssh-keygen -t ed25519): none found"; exit 1; }
	$(call glosbench_whole,usb-stick)
	$(Q)grep '^ssh-ed25519 ' "$(FLOPPY_AUTHKEYS)" > build/usb/keys/AUTHKEYS
	$(Q)$(DEV) python3 tools/ndos/stick.py build/usb/glos-usb.img --keys build/usb/keys --name $(USB_HOST) --mb $(USB_MB)
# GLOS's boot CD (tools/ndos/cdimage.py; docs/v1/native-dos.md, N4's C8): build/cd/glos.iso, the setup floppy as
# its El Torito image and the whole system in \GLOS for SETUP to install, with a host key of its own and
# FLOPPY_AUTHKEYS as who may log in. CD_HOST: the installed PC's name (SETUP asks for it).
CD_HOST ?= glos
build/cd/keys/HOSTKEY:
	@mkdir -p build/cd/keys
	$(Q)ssh-keygen -q -t ed25519 -N "" -C "$(CD_HOST)" -f $@
cd-image: all apps native-loader build/glos/CPURATE.EXE build/kernel/GLOSK.PAK build/apps/FETCH.EXE build/apps/REPORT.EXE build/apps/UPDATE.EXE build/apps/PKG.EXE build/glos/CERTS.DAT build/glos/KEYS/PKG/GLOS.PUB build/cd/keys/HOSTKEY check-deps
	@[ -n "$(FLOPPY_AUTHKEYS)" ] && grep -q '^ssh-ed25519 ' "$(FLOPPY_AUTHKEYS)" \
	  || { echo "cd-image: FLOPPY_AUTHKEYS=FILE, an ed25519 public key (ssh-keygen -t ed25519): none found"; exit 1; }
	$(call glosbench_whole,cd-image)
	$(Q)grep '^ssh-ed25519 ' "$(FLOPPY_AUTHKEYS)" > build/cd/keys/AUTHKEYS
	$(Q)$(DEV) python3 tools/ndos/cdimage.py build/cd/glos.iso --keys build/cd/keys --name $(CD_HOST)
# ... in Loop A (tests/loopa/jobs.py floppy): a 486 with no network card, a parallel cable and a blank disk starts
# the setup floppy (nfloppy.py's, with the cable link), install.py --new-disk does its work over the cable, and the PC
# then starts GLOS from the disk alone (nboot_setup_case: its NE2000 half is the nboot suite's); the MBR's, the BIOS
# disk's, DISK INSTALL's and GLOS's FAT boot code's cases (FreeDOS's kernel started by it, from FreeDOS's own boot
# floppy: fdboot-volumes.sh).
# The disk for the MBR boot code's test (tests/host/mbrdisk.c): made in the dev container, as the host tests are.
build/host/mbrdisk: tests/host/mbrdisk.c tests/host/mbrstub.S kernel/disk/mbr.c kernel/disk/mbrboot.S kernel/disk/disk.h
	@mkdir -p build/host
	$(Q)echo "  HOSTCC  $@"
	$(Q)$(DEV) $(HOST_CC) -m32 -O1 -g -Wall -Wextra -Werror -Wl,-z,noexecstack -o $@ tests/host/mbrdisk.c tests/host/mbrstub.S \
	  kernel/disk/mbr.c kernel/disk/mbrboot.S
# The volumes for the test of GLOS's FAT boot code (tests/host/fdbootdisk.c).
build/host/fdbootdisk: tests/host/fdbootdisk.c kernel/disk/mbr.c kernel/disk/fatfmt.c kernel/disk/mbrboot.S kernel/disk/fdboot.S kernel/disk/disk.h
	@mkdir -p build/host
	$(Q)echo "  HOSTCC  $@"
	$(Q)$(DEV) $(HOST_CC) -m32 -D_FILE_OFFSET_BITS=64 -O1 -g -Wall -Wextra -Werror -Wl,-z,noexecstack -o $@ tests/host/fdbootdisk.c \
	  kernel/disk/mbr.c kernel/disk/fatfmt.c kernel/disk/mbrboot.S kernel/disk/fdboot.S
loopa-floppy: all native-loader $(GLOS_SHIPPED) build/kernel/GLOSK.PAK build/apps/EDIT.EXE apps build/glos/CPURATE.EXE build/apps/FETCH.EXE build/apps/PKG.EXE build/glos/CERTS.DAT build/glos/KEYS/PKG/GLOS.PUB build/host/mbrdisk build/host/fdbootdisk check-deps
	@mkdir -p out/floppy-keys out/fdboot
	$(Q)$(DEV) build/host/mbrdisk out/floppy-mbr.img 20160
	$(Q)cp tests/keys/hostkey out/floppy-keys/HOSTKEY && cp tests/keys/hostkey.pub out/floppy-keys/HOSTKEY.pub \
	  && cp tests/keys/AUTHKEYS out/floppy-keys/AUTHKEYS
	@# (the 1.2 MB floppy is made, not started: the packed kernel's and the loader's room on it, nfloppy's size check)
	$(Q)$(DEV) python3 tools/ndos/nfloppy.py out/floppy-test-1200.img --keys out/floppy-keys --name glos-setup --size 1200
	$(Q)$(DEV) env FREEDOS_FLOPPY_URL=$(FREEDOS_FLOPPY_URL) FREEDOS_FLOPPY_SHA256=$(FREEDOS_FLOPPY_SHA256) \
	  tests/loopa/fdboot-volumes.sh out/fdboot
	$(Q)python3 tests/loopa/jobs.py floppy -j $(JOBS)
# The toolkit (sdk/gui, include/glos/gui.h; M9): build/sdk/libgui.a, linked before libglos.a.
# (sdk/config's templates, mask.c: the toolkit's fields', parity plan V2; the host's builds have it in CFG_SRCS)
GUI_CFG_SRCS := sdk/config/mask.c
build/sdk/libgui.a: $(GUI_SRCS) $(GUI_CFG_SRCS) $(GUI_WM_DEPS) sdk/gui/guiint.h sdk/gui/vlistint.h sdk/gui/menuint.h include/glos/gui.h include/glos/api.h \
                    include/glos/glos.h include/glos/gfx.h include/glos/config.h include/glos/ttf.h sdk/gui/rtint.h sdk/gui/piece.h \
                    sdk/gui/richint.h
	@mkdir -p build/sdk/gui
	$(Q)echo "  DJCC    sdk/gui"
	$(Q)rm -f $@ build/sdk/gui/*.o
	$(Q)for f in $(GUI_SRCS) $(GUI_CFG_SRCS); do \
	    $(DJCC) -O2 -Wall -Werror -Iinclude -c -o build/sdk/gui/$$(basename $$f .c).o $$f || exit 1; \
	  done
	$(Q)for f in $(GUI_WM_SRCS); do \
	    $(DJCC) -O2 -Wall -Werror -Iinclude -Ikernel/include -c -o build/sdk/gui/wm_$$(basename $$f .c).o $$f || exit 1; \
	  done
	$(Q)$(DJENV) $(DJGPP_PREFIX)/bin/i586-pc-msdosdjgpp-ar rcs $@ build/sdk/gui/*.o
# The shared toolkit (docs/v1/shared-toolkit-plan.md 3.2 and 7; step S1). build/sdk/GUI.SHL, the library GLOS maps
# into apps (its header, include/glos/shlib.h, then its code and initialised data), and build/sdk/GUI.COF, the same
# link with its symbols (gdb's add-symbol-file, symcrash.py); build/sdk/libguis.a, the stub an app links in place of
# libgui.a (abs.o: each slot's and exported variable's absolute address; each exported function's thunk, a member of
# its own, thunks/NAME.o; stub.o: the import table, the binding at the program's first toolkit call, the thunks'
# resolver, gui_init). The library's objects: libgui.a's sources and libglos's drawing and code pages compiled as for
# those, with -fdata-sections (each exported variable a section of its own, which sdk/gui/shlib.ld puts at its
# place), and sdk/gui/shlib.c. tools/mkshlib.py generates the tables and the link's fragments from sdk/gui/exports.list
# and imports.list (--generate), links, checks the link and packs (--link). `make shlib`, in make all; SHARED_APPS and
# GUITESTS link the stub (S3). (The plan's "As built (S1)" and "As built (S3)" say what was decided on the way.)
SHLIB_DIR := build/sdk/shlib
# (GUI_PRIVATE_SRCS: libglos's settings' schema and checks, linked into the library as its own private code, in neither
# list: tools/mkshlib.py's PRIVATE_MEMBERS, the plan's As built (S3). GUI.SHL ships with the kernel: its schema is the
# running GLOS's.)
GUI_PRIVATE_SRCS := sdk/config/cfg.c sdk/config/tz.c
SHLIB_OBJS := $(patsubst sdk/gui/%.c,$(SHLIB_DIR)/gui/%.o,$(GUI_SRCS)) \
              $(foreach f,$(LIBGLOS_GFX),$(SHLIB_DIR)/gfx/$(basename $(notdir $(f))).o) \
              $(patsubst sdk/config/%.c,$(SHLIB_DIR)/cp/%.o,$(CP_SRCS) $(GUI_CFG_SRCS) $(GUI_PRIVATE_SRCS)) $(SHLIB_DIR)/shlib.o \
              $(patsubst sdk/gui/fb/%.c,$(SHLIB_DIR)/fb/%.o,$(wildcard sdk/gui/fb/*.c)) \
              $(patsubst kernel/wm/%.c,$(SHLIB_DIR)/wm/%.o,$(GUI_WM_SRCS))
shlib: build/sdk/GUI.SHL build/sdk/libguis.a build/sdk/gloswrap.opt    # (the opt: shlib_test links GUITEST with it)
$(SHLIB_DIR)/gui/%.o: sdk/gui/%.c sdk/gui/guiint.h sdk/gui/vlistint.h sdk/gui/menuint.h include/glos/gui.h include/glos/api.h include/glos/glos.h include/glos/gfx.h \
                      include/glos/ttf.h
	@mkdir -p $(dir $@)
	$(Q)$(DJCC) -O2 -Wall -Werror -fdata-sections -Iinclude -c -o $@ $<
$(SHLIB_DIR)/gfx/%.o: kernel/gfx/%.c include/glos/gfx.h
	@mkdir -p $(dir $@)
	$(Q)$(DJCC) -O2 -Wall -Werror -ffreestanding -fdata-sections -Iinclude -Ikernel/include -c -o $@ $<
$(SHLIB_DIR)/gfx/%.o: kernel/gfx/fonts/%.c include/glos/gfx.h
	@mkdir -p $(dir $@)
	$(Q)$(DJCC) -O2 -Wall -Werror -ffreestanding -fdata-sections -Iinclude -Ikernel/include -c -o $@ $<
$(SHLIB_DIR)/gui/mdi.o: $(GUI_WM_DEPS)
$(SHLIB_DIR)/gui/rtext.o $(SHLIB_DIR)/gui/rtfile.o $(SHLIB_DIR)/gui/code.o $(SHLIB_DIR)/gui/piece.o: sdk/gui/rtint.h sdk/gui/piece.h
$(SHLIB_DIR)/gui/rich.o $(SHLIB_DIR)/gui/rdoc.o $(SHLIB_DIR)/gui/rlay.o: sdk/gui/richint.h
$(SHLIB_DIR)/gui/rtview.o: sdk/gui/richint.h sdk/gui/rtint.h sdk/gui/piece.h
$(SHLIB_DIR)/wm/%.o: kernel/wm/%.c $(GUI_WM_DEPS) include/glos/gfx.h include/glos/api.h
	@mkdir -p $(dir $@)
	$(Q)$(DJCC) -O2 -Wall -Werror -fdata-sections -Iinclude -Ikernel/include -c -o $@ $<
$(SHLIB_DIR)/cp/%.o: sdk/config/%.c include/glos/cp.h include/glos/config.h include/glos/tz.h
	@mkdir -p $(dir $@)
	$(Q)$(DJCC) -O2 -Wall -Werror -fdata-sections -Iinclude -c -o $@ $<
# (the libglos imports' fallbacks, sdk/gui/fb/NAME.c: the library's own __gui_fb_NAME over glos_call, the app's; none
# yet: only an import after 1.0 names one, tools/mkshlib.py)
$(SHLIB_DIR)/fb/%.o: sdk/gui/fb/%.c include/glos/glos.h include/glos/api.h
	@mkdir -p $(dir $@)
	$(Q)$(DJCC) -O2 -Wall -Wextra -Werror -fdata-sections -Iinclude -c -o $@ $<
# (the library's start runs before its imports are there: nothing in it may become a call of memcpy)
$(SHLIB_DIR)/shlib.o: sdk/gui/shlib.c
	@mkdir -p $(dir $@)
	$(Q)$(DJCC) -O2 -Wall -Wextra -Werror -ffreestanding -fno-tree-loop-distribute-patterns -Iinclude -c -o $@ $<
$(SHLIB_DIR)/gen.stamp: sdk/gui/exports.list sdk/gui/imports.list include/glos/shlib.h tools/mkshlib.py
	@mkdir -p $(dir $@)
	$(Q)python3 tools/mkshlib.py --generate --out $(SHLIB_DIR) > /dev/null
	$(Q)touch $@
build/sdk/GUI.SHL: $(SHLIB_OBJS) $(SHLIB_DIR)/gen.stamp sdk/gui/shlib.ld build/sdk/libglos.a   # (libglos: fallbacks)
	$(Q)python3 tools/mkshlib.py --link --out $(SHLIB_DIR) --shl $@ $(SHLIB_OBJS)
build/sdk/GUI.COF: build/sdk/GUI.SHL ;
build/sdk/libguis.a: sdk/gui/stub.c $(SHLIB_DIR)/gen.stamp build/sdk/GUI.SHL include/glos/gui.h include/glos/glos.h include/glos/api.h \
                     include/glos/gfx.h include/glos/shlib.h
	$(Q)echo "  DJCC    sdk/gui/stub.c"
	$(Q)$(DJCC) -c -o $(SHLIB_DIR)/abs.o $(SHLIB_DIR)/abs.s
	$(Q)$(DJCC) -O2 -Wall -Wextra -Werror -Iinclude -I$(SHLIB_DIR) -c -o $(SHLIB_DIR)/stub.o sdk/gui/stub.c
	$(Q)cd $(SHLIB_DIR)/thunks && $(DJCC) -c *.s
	$(Q)rm -f $@
	$(Q)$(DJENV) $(DJGPP_PREFIX)/bin/i586-pc-msdosdjgpp-ar rcs $@ $(SHLIB_DIR)/abs.o $(SHLIB_DIR)/stub.o \
	  $(SHLIB_DIR)/thunks/*.o
# The shared toolkit's step S5 (versions): a test library 1.(n+1), build/sdk/next/GUI.SHL (with GUI.COF and GUI.map),
# one minor past the toolkit's lists whatever they are: the same objects as GUI.SHL's plus one export
# (tests/dos/shlib/next.c: gui_next_probe) and one import with its fallback (glos_time, libglos's: the library's own
# tests/dos/shlib/fb_glos_time.c over glos_call), its lists the tree's with tests/dos/shlib/next.list's lines
# appended at 1.(n+1) (tests/dos/shlib/mknext.py, into build/sdk/next/lists; tools/mkshlib.py --lists links from
# them). Its stub, build/sdk/next/libguis.a, is SHLNEXT's: SHLTEST built needing 1.(n+1). Never installed: the shlib
# suite's shlib-old, shlib-refuse and shlib-update put it on the disk as GUINEXT.SHL. `make shlib-next` (host-test-run
# builds it; SHLNEXT.EXE wants it).
SHLNEXT_DIR := build/sdk/next
SHLNEXT_OBJS := $(SHLNEXT_DIR)/obj/next.o $(SHLNEXT_DIR)/obj/fb_glos_time.o
.PHONY: shlib-next
shlib-next: $(SHLNEXT_DIR)/GUI.SHL $(SHLNEXT_DIR)/libguis.a
$(SHLNEXT_DIR)/lists/exports.list: sdk/gui/exports.list sdk/gui/imports.list tests/dos/shlib/next.list tests/dos/shlib/mknext.py \
                                   tools/mkshlib.py
	$(Q)python3 tests/dos/shlib/mknext.py $(SHLNEXT_DIR)/lists > /dev/null
	$(Q)touch $@ $(SHLNEXT_DIR)/lists/imports.list
$(SHLNEXT_DIR)/lists/imports.list: $(SHLNEXT_DIR)/lists/exports.list ;
$(SHLNEXT_DIR)/obj/%.o: tests/dos/shlib/%.c tests/dos/shlib/next.h include/glos/glos.h include/glos/api.h
	@mkdir -p $(dir $@)
	$(Q)$(DJCC) -O2 -Wall -Wextra -Werror -fdata-sections -Iinclude -Itests/dos/shlib -c -o $@ $<
$(SHLNEXT_DIR)/GUI.SHL: $(SHLIB_OBJS) $(SHLNEXT_OBJS) $(SHLNEXT_DIR)/lists/exports.list $(SHLNEXT_DIR)/lists/imports.list \
                        sdk/gui/shlib.ld include/glos/shlib.h tools/mkshlib.py
	$(Q)python3 tools/mkshlib.py --lists $(SHLNEXT_DIR)/lists --link --out $(SHLNEXT_DIR)/shlib --work $(SHLNEXT_DIR)/work \
	  --shl $@ $(SHLIB_OBJS) $(SHLNEXT_OBJS) > $(SHLNEXT_DIR)/link.log || { cat $(SHLNEXT_DIR)/link.log; exit 1; }
$(SHLNEXT_DIR)/GUI.COF: $(SHLNEXT_DIR)/GUI.SHL ;
$(SHLNEXT_DIR)/libguis.a: sdk/gui/stub.c $(SHLNEXT_DIR)/GUI.SHL include/glos/gui.h include/glos/glos.h include/glos/api.h \
                          include/glos/gfx.h include/glos/shlib.h
	$(Q)echo "  DJCC    sdk/gui/stub.c (the test library 1.(n+1)'s)"
	$(Q)$(DJCC) -c -o $(SHLNEXT_DIR)/shlib/abs.o $(SHLNEXT_DIR)/shlib/abs.s
	$(Q)$(DJCC) -O2 -Wall -Wextra -Werror -Iinclude -I$(SHLNEXT_DIR)/shlib -c -o $(SHLNEXT_DIR)/shlib/stub.o sdk/gui/stub.c
	$(Q)cd $(SHLNEXT_DIR)/shlib/thunks && $(DJCC) -c *.s
	$(Q)rm -f $@
	$(Q)$(DJENV) $(DJGPP_PREFIX)/bin/i586-pc-msdosdjgpp-ar rcs $@ $(SHLNEXT_DIR)/shlib/abs.o $(SHLNEXT_DIR)/shlib/stub.o \
	  $(SHLNEXT_DIR)/shlib/thunks/*.o
build/dj/PMVGA.EXE: tests/dos/pmvga.c
	@mkdir -p build/dj
	$(Q)echo "  DJCC    $<"
	$(Q)$(DJCC) -O1 -Wall -Werror -o $@ $<
# GLOSLOG (tests/dos/gloslog.c): GLOS's log at the DOS prompt, for a bench PC with no serial cable or network.
build/dj/GLOSLOG.EXE: tests/dos/gloslog.c build/sdk/libglos.a tools/glosmark.py
	@mkdir -p build/dj
	$(Q)echo "  DJCC    $<"
	$(Q)$(DJCC) -O1 -Wall -Werror -Iinclude -o $@ $< build/sdk/libglos.a
	$(Q)python3 tools/glosmark.py $@
# NETTEST (tests/dos/nettest.c; M10 step B): an app's connections, and the sockets on them.
build/dj/NETTEST.EXE: tests/dos/nettest.c build/sdk/libglos.a tools/glosmark.py
	@mkdir -p build/dj
	$(Q)echo "  DJCC    $<"
	$(Q)$(DJCC) -O1 -Wall -Werror -Iinclude -o $@ $< build/sdk/libglos.a
	$(Q)python3 tools/glosmark.py --system $@     # (N6g.6b: the system VM's: a program that is not an app on the network: the system VM's one session)
# IRCTEST (phase F): Chat's connection and its IRC with no window, for the https suite's IRC server on the host.
build/dj/IRCTEST.EXE: tests/dos/irctest.c apps/shared/irc.c apps/shared/irc.h apps/shared/ircnet.c apps/shared/ircnet.h \
                      build/sdk/libtls.a build/sdk/libbearssl.a build/sdk/libglos.a build/sdk/gloswrap.opt tools/glosmark.py
	@mkdir -p build/dj
	$(Q)echo "  DJCC    $<"
	$(Q)$(DJCC) -O1 -Wall -Wextra -Werror -Wno-format-truncation -Iinclude -o $@ tests/dos/irctest.c apps/shared/irc.c \
	  apps/shared/ircnet.c build/sdk/libtls.a build/sdk/libbearssl.a build/sdk/libglos.a @build/sdk/gloswrap.opt
	$(Q)python3 tools/glosmark.py $@
build/dj/RUNTEST.EXE: tests/dos/runtest.c build/sdk/libglos.a tools/glosmark.py
	@mkdir -p build/dj
	$(Q)echo "  DJCC    $<"
	$(Q)$(DJCC) -O1 -Wall -Werror -Iinclude -o $@ $< build/sdk/libglos.a
	$(Q)python3 tools/glosmark.py $@
# (It uses the toolkit's tasks, so it has threads: linked with libglos's lock round the C library, and checked.)
build/dj/GUITEST.EXE: tests/dos/guitest.c build/sdk/libgui.a build/sdk/libglos.a build/sdk/gloswrap.opt tools/glosmark.py tools/wrapcheck.py
	@mkdir -p build/dj
	$(Q)echo "  DJCC    $<"
	$(Q)$(DJCC) -O2 -Wall -Werror -Iinclude -o $@ $< build/sdk/libgui.a build/sdk/libglos.a @build/sdk/gloswrap.opt \
	  -Wl,-Map,build/dj/GUITEST.map -Wl,--cref
	$(Q)python3 tools/wrapcheck.py sdk/libglos/wrap.list build/dj/GUITEST.map
	$(Q)python3 tools/glosmark.py $@
# RTBENCH (tests/dos/rtbench.c): the parity plan's step R3 measured first on the 486 bench (scaled glyphs, rich.c's
# layout of a 300 KB document, gui_rtext's inserts, typing in a window). Linked static with libgui.a, as GUITEST is, so
# it runs on any GLOS 2.x kernel and measures this tree's toolkit; --wrap=gui_open_beside: PDFFONTS.DAT from -f PATH.
build/dj/RTBENCH.EXE: tests/dos/rtbench.c build/sdk/libgui.a build/sdk/libglos.a build/sdk/gloswrap.opt tools/glosmark.py tools/wrapcheck.py
	@mkdir -p build/dj
	$(Q)echo "  DJCC    $<"
	$(Q)$(DJCC) -O2 -Wall -Werror -Iinclude -o $@ $< build/sdk/libgui.a build/sdk/libglos.a @build/sdk/gloswrap.opt \
	  -Wl,--wrap=gui_open_beside -Wl,-Map,build/dj/RTBENCH.map -Wl,--cref
	$(Q)python3 tools/wrapcheck.py sdk/libglos/wrap.list build/dj/RTBENCH.map
	$(Q)python3 tools/glosmark.py $@
# ... and on the host with the shim (numbers to compare; `build/host/rtbench` runs it: a script of one `run` line)
build/host/rtbench: tests/dos/rtbench.c $(GUI_SRCS) sdk/gui/guiint.h sdk/gui/richint.h include/glos/gui.h tests/host/glosshim.c $(LIBGLOS_GFX) \
                    $(GUI_WM_DEPS) $(CFG_SRCS) $(CP_SRCS)
	@mkdir -p build/host
	$(Q)$(GUI_HOST) -O2 -Dmain=app_main -c -o build/host/rtbench-app.o tests/dos/rtbench.c
	$(Q)$(GUI_HOST) -O2 -o $@ build/host/rtbench-app.o tests/host/glosshim.c $(GUI_SRCS) $(LIBGLOS_GFX) kernel/lib/png.c \
	  $(CFG_SRCS) $(CP_SRCS) -Wl,--wrap=gui_open_beside
# GUITESTS: the same program with the shared toolkit (docs/v1/shared-toolkit-plan.md S3): the stub, build/sdk/libguis.a,
# in place of libgui.a, as SHARED_APPS are linked. The gui suite runs its scripts with it when GUI_SHARED=1, against
# the same goldens.
build/dj/GUITESTS.EXE: tests/dos/guitest.c build/sdk/libguis.a build/sdk/libglos.a build/sdk/gloswrap.opt tools/glosmark.py \
                       tools/wrapcheck.py
	@mkdir -p build/dj
	$(Q)echo "  DJCC    $< (shared)"
	$(Q)$(DJCC) -O2 -Wall -Werror -Iinclude -o $@ $< build/sdk/libguis.a build/sdk/libglos.a @build/sdk/gloswrap.opt \
	  -Wl,-Map,build/dj/GUITESTS.map -Wl,--cref
	$(Q)python3 tools/wrapcheck.py sdk/libglos/wrap.list build/dj/GUITESTS.map
	$(Q)python3 tools/glosmark.py $@
# The native apps for DOS: build/apps/NAME.EXE.
APP_EXES := $(foreach a,$(APPS),build/apps/$(shell echo $(a) | tr a-z A-Z).EXE)
# An app with threads of its own (the toolkit's tasks: Files' copying, Images' filmstrip, Notepad's Find in Files, the Games
# Library's scan) is linked with the C library's lock
# (@build/sdk/gloswrap.opt, as GUITEST is), and its map is checked for callers that went round the lock.
APP_DEPS_files := build/sdk/gloswrap.opt tools/wrapcheck.py
APP_LINK_files := @build/sdk/gloswrap.opt -Wl,-Map,build/apps/FILES.map -Wl,--cref
APP_MARK_files := --system              # (N6g.6b: the desktop's shell, SHELL's DESKTOP: the system VM's always)
APP_AFTER_files := python3 tools/wrapcheck.py sdk/libglos/wrap.list build/apps/FILES.map
APP_DEPS_notepad := build/sdk/gloswrap.opt tools/wrapcheck.py
APP_LINK_notepad := @build/sdk/gloswrap.opt -Wl,-Map,build/apps/NOTEPAD.map -Wl,--cref
APP_AFTER_notepad := python3 tools/wrapcheck.py sdk/libglos/wrap.list build/apps/NOTEPAD.map
APP_DEPS_player := build/sdk/gloswrap.opt tools/wrapcheck.py
APP_LINK_player := @build/sdk/gloswrap.opt -Wl,-Map,build/apps/PLAYER.map -Wl,--cref
APP_AFTER_player := python3 tools/wrapcheck.py sdk/libglos/wrap.list build/apps/PLAYER.map
APP_DEPS_studio := build/sdk/gloswrap.opt tools/wrapcheck.py
APP_LINK_studio := @build/sdk/gloswrap.opt -Wl,-Map,build/apps/STUDIO.map -Wl,--cref
APP_AFTER_studio := python3 tools/wrapcheck.py sdk/libglos/wrap.list build/apps/STUDIO.map
APP_DEPS_images := build/sdk/gloswrap.opt tools/wrapcheck.py
APP_LINK_images := @build/sdk/gloswrap.opt -Wl,-Map,build/apps/IMAGES.map -Wl,--cref
APP_AFTER_images := python3 tools/wrapcheck.py sdk/libglos/wrap.list build/apps/IMAGES.map
APP_DEPS_games := build/sdk/gloswrap.opt tools/wrapcheck.py
APP_LINK_games := @build/sdk/gloswrap.opt -Wl,-Map,build/apps/GAMES.map -Wl,--cref
APP_AFTER_games := python3 tools/wrapcheck.py sdk/libglos/wrap.list build/apps/GAMES.map
# The apps linked with the shared toolkit (docs/v1/shared-toolkit-plan.md 7, steps S3 on; grown one app at a time,
# S8): build/sdk/libguis.a, the stub, in place of libgui.a (the toolkit is GLOS's GUI.SHL, mapped at the app's start),
# with libglos's lock round the C library (@build/sdk/gloswrap.opt: the stub's import table names the app's malloc,
# so it is the lock's) and the link's map checked (wrapcheck.py); libglos.a after them, as for every app.
SHARED_APPS := calc notepad mixer monitor recorder help ski bench paint studio player images games pdf chat web term disks control pkg controls files \
               dash                     # (the games dashboard, D1: docs/v1/apps/dashboard-plan.md; a new app, shared from
                                        # its start)
# (S4) Each app's way of linking in a stamp, build/apps/NAME.link ("shared" or "static"), rewritten only when it changes:
# an app moved into SHARED_APPS (or out) is linked again, though its EXE is newer than libguis.a. (PKG's too: S8.)
$(shell mkdir -p build/apps; $(foreach a,$(APPS) pkg,h=$(if $(filter $(a),$(SHARED_APPS)),shared,static); \
  echo $$h | cmp -s - build/apps/$(a).link || echo $$h > build/apps/$(a).link;))
# (S4) The SHARED_APPS linked static as well, on the side: build/apps/static/NAME.EXE, as the app was linked before it
# joined (libgui.a, its own link options: the lock only where the app has it of its own; a map of its own beside it).
# Never installed: the shlib suite's shlib-two and S8's batches compare them with the shared ones (the plan's 8.2,
# "today").
# `make shared-statics`.
SHARED_STATICS := $(foreach a,$(SHARED_APPS),build/apps/static/$(shell echo $(a) | tr a-z A-Z).EXE)
SHARED_EXES := $(foreach a,$(SHARED_APPS),build/apps/$(shell echo $(a) | tr a-z A-Z).EXE)
define shared_app
APP_LINK_STATIC_$(1) := $$(subst build/apps/$(2).map,build/apps/static/$(2).map,$$(APP_LINK_$(1)))
APP_AFTER_STATIC_$(1) := $$(subst build/apps/$(2).map,build/apps/static/$(2).map,$$(APP_AFTER_$(1)))
APP_GUI_$(1) := build/sdk/libguis.a
APP_DEPS_$(1) += build/sdk/gloswrap.opt tools/wrapcheck.py
# (S8, third batch) libgui.a out of its own libraries too: the PDF Viewer's and the Terminal's name it again after their
# shared code (pdffont.c's TrueType reader, rpane.c's tasks), for a static link. Shared, the stub's abs.o defines every
# export, so nothing of libgui.a is linked today; left on the line, a toolkit function the library doesn't export,
# called from that code, would be linked from it, a second copy with data of its own beside the library's. Without it
# that is an undefined symbol and the link stops. (lazy-map, 2026-12-31) And the stub after them again: each exported
# function's thunk is a member of its own, linked by a call, so one called only by that code (pdffont.c's ttf_*) is
# found there, not nowhere, nor (a gfx_ or cp_ one) in libglos.a: a second copy of the library's code in the app.
APP_SLIBS_$(1) = $$(filter-out build/sdk/libgui.a,$$(APP_LIBS_$(1))) build/sdk/libguis.a
ifeq ($$(findstring gloswrap.opt,$$(APP_LINK_$(1))),)
APP_LINK_$(1) += @build/sdk/gloswrap.opt -Wl,-Map,build/apps/$(2).map -Wl,--cref
APP_AFTER_$(1) := python3 tools/wrapcheck.py sdk/libglos/wrap.list build/apps/$(2).map
endif
endef
# (the SHARED_APPS that are APPS: PKG's rules are its own, pkg_exe's below)
$(foreach a,$(filter $(APPS),$(SHARED_APPS)),$(eval $(call shared_app,$(a),$(shell echo $(a) | tr a-z A-Z))))
define app_exe
build/apps/$(1).EXE: $$(wildcard apps/$(2)/*.c apps/$(2)/*.h) $$(or $$(APP_GUI_$(2)),build/sdk/libgui.a) build/sdk/libglos.a tools/glosmark.py \
                     $$(if $$(APP_GUI_$(2)),$$(APP_SLIBS_$(2)),$$(APP_LIBS_$(2))) $$(APP_DEPS_$(2)) build/apps/$(2).link
	@mkdir -p build/apps
	$$(Q)echo "  DJCC    apps/$(2)$$(if $$(APP_GUI_$(2)), (shared))"
	$$(Q)$$(DJCC) -O2 -Wall -Werror -Wno-format-truncation -Iinclude -Ithird_party/stb $$(APP_CFLAGS_$(2)) -o $$@ $$(wildcard apps/$(2)/*.c) $$(or $$(APP_GUI_$(2)),build/sdk/libgui.a) \
	  $$(if $$(APP_GUI_$(2)),$$(APP_SLIBS_$(2)),$$(APP_LIBS_$(2))) build/sdk/libglos.a -lm $$(APP_LINK_$(2))
	$$(Q)$$(or $$(APP_AFTER_$(2)),true)
	$$(Q)python3 tools/glosmark.py $$(APP_MARK_$(2)) $$@
endef
$(foreach a,$(APPS),$(eval $(call app_exe,$(shell echo $(a) | tr a-z A-Z),$(a))))
define static_app
build/apps/static/$(1).EXE: $$(wildcard apps/$(2)/*.c apps/$(2)/*.h) build/sdk/libgui.a build/sdk/libglos.a tools/glosmark.py $$(APP_LIBS_$(2)) \
                            $$(APP_DEPS_$(2))
	@mkdir -p build/apps/static
	$$(Q)echo "  DJCC    apps/$(2) (static, on the side)"
	$$(Q)$$(DJCC) -O2 -Wall -Werror -Wno-format-truncation -Iinclude -Ithird_party/stb $$(APP_CFLAGS_$(2)) -o $$@ $$(wildcard apps/$(2)/*.c) build/sdk/libgui.a \
	  $$(APP_LIBS_$(2)) build/sdk/libglos.a -lm $$(APP_LINK_STATIC_$(2))
	$$(Q)$$(or $$(APP_AFTER_STATIC_$(2)),true)
	$$(Q)python3 tools/glosmark.py $$(APP_MARK_$(2)) $$@
endef
$(foreach a,$(filter $(APPS),$(SHARED_APPS)),$(eval $(call static_app,$(shell echo $(a) | tr a-z A-Z),$(a))))
# PKG (its words above): its own link, as it always was, with the toolkit's library in libgui.a's place on the line.
# In SHARED_APPS (S8, the fourth batch): the stub, the lock and the map's check, as shared_app gives the APPS; and its
# static link on the side (make shared-statics). Its window's work runs on a toolkit task's worker thread (apps/pkg/win.c,
# 2026-12-20: closing the window during a Refresh, an Install, a Remove or an Upgrade used freed widgets), so the lock
# and the map's check in each of its links, static too.
# $(1) the EXE, $(2) the toolkit's library, $(3) a word said.
PKG_DEPS := $(wildcard apps/pkg/*.c apps/pkg/*.h) apps/shared/sigcheck.c apps/shared/sigcheck.h $(NET_LIBS) \
            build/sdk/libsshc.a tools/glosmark.py
PKG_LINK = @build/sdk/gloswrap.opt -Wl,-Map,$(1:.EXE=.map) -Wl,--cref
PKG_CHECK = python3 tools/wrapcheck.py sdk/libglos/wrap.list $(1:.EXE=.map)
define pkg_exe
$(1): $$(PKG_DEPS) $(2) build/sdk/gloswrap.opt tools/wrapcheck.py $(if $(findstring static/,$(1)),,build/apps/pkg.link)
	@mkdir -p $$(dir $$@)
	$$(Q)echo "  DJCC    apps/pkg$(3)"
	$$(Q)$$(DJCC) -O2 -Wall -Werror -Wno-format-truncation -Iinclude -Ithird_party/bearssl/inc -Ithird_party/stb \
	  -Ikernel/ssh -Ithird_party/tinyssh -Ithird_party/tinyssh/cryptoint -Iapps/shared -o $$@ $$(wildcard apps/pkg/*.c) \
	  apps/shared/sigcheck.c \
	  build/sdk/libhttp.a build/sdk/libtls.a build/sdk/libbearssl.a build/sdk/libsshc.a $(2) \
	  build/sdk/libglos.a -lm $(call PKG_LINK,$(1))
	$$(Q)$(call PKG_CHECK,$(1))
	$$(Q)python3 tools/glosmark.py $$@
endef
ifneq ($(filter pkg,$(SHARED_APPS)),)
$(eval $(call pkg_exe,build/apps/PKG.EXE,build/sdk/libguis.a, (shared)))
$(eval $(call pkg_exe,build/apps/static/PKG.EXE,build/sdk/libgui.a, (static, on the side)))
else
$(eval $(call pkg_exe,build/apps/PKG.EXE,build/sdk/libgui.a,))
endif
.PHONY: shared-statics
shared-statics: $(SHARED_STATICS)
loopa-shlib: $(SHARED_STATICS) $(SHARED_EXES) build/apps/HELP.DAT build/apps/PCIIDS.DAT build/apps/USBIDS.DAT \
             build/apps/PDFFONTS.DAT
                                                # (shlib-two and S8's batches: their apps both ways, PKG's too,
                                                # what Help, the Monitor, the Control Panel and the PDF Viewer read
                                                # beside them)
# The savers (phase D, D6; apps/savers): GLOS apps that draw with RetroGPU's DOS-GL as it is built there (no copy
# of it), each NAME.SCR in GLOS's folder (kernel/wm/saver.c). (DJGPP's linker makes a DOS program of a name that
# ends .EXE only: built as one, then named.)
SAVERS := stars pipes text objects maze
SAVER_SCRS := $(foreach s,$(SAVERS),build/apps/$(shell echo $(s) | tr a-z A-Z).SCR)
define saver_scr
build/apps/$(1).SCR: apps/savers/$(2).c apps/savers/saver.h build/sdk/libglos.a tools/glosmark.py $$(DOSGL_DIR)/build/lib/libGL.a
	@mkdir -p build/apps build/savers
	$$(Q)echo "  DJCC    apps/savers/$(2).c"
	$$(Q)$$(DJCC) -O2 -Wall -Werror -Iinclude -I$$(DOSGL_DIR)/include -o build/savers/$(1).EXE apps/savers/$(2).c \
	  $$(DOSGL_DIR)/build/lib/libGL.a build/sdk/libglos.a -lm
	$$(Q)python3 tools/glosmark.py build/savers/$(1).EXE
	$$(Q)cp build/savers/$(1).EXE $$@
endef
$(foreach s,$(SAVERS),$(eval $(call saver_scr,$(shell echo $(s) | tr a-z A-Z),$(s))))
savers: $(SAVER_SCRS)
apps: $(APP_EXES) $(SSH_EXES) $(SAVER_SCRS) build/apps/EDIT.EXE
# GLOS Bench (apps/bench; the owner's plan of 2026-12-09, step G6): BENCH.EXE is an app of the list above; the program
# that runs its tests, GLBENCH.EXE, and the scenes' packs are GLOSBench's (GLOSBENCH_DIR, config.mk), as they are built
# there (`make -o deps glbench`: nothing is built there from here): GLBENCH.EXE to build/glos beside GLOS's other
# programs from elsewhere, the packs to build/glos/BENCH (GLOS's BENCH folder: install.py, the stick and the CD carry
# all four, the native floppy none). Without them, a line says so and nothing is copied:
# BENCH then says that GLBENCH.EXE isn't there, and a scene whose pack isn't, that it isn't installed.
GLOSBENCH_PACKS := GCANY GTOWN GHARB GFORS
glosbench:
	@if [ -f "$(GLOSBENCH_DIR)/build/dos/GLBENCH.EXE" ]; then \
	  mkdir -p build/glos/BENCH && cp -pu "$(GLOSBENCH_DIR)/build/dos/GLBENCH.EXE" build/glos/GLBENCH.EXE || exit 1; \
	  none=; for p in $(GLOSBENCH_PACKS); do \
	    if [ -f "$(GLOSBENCH_DIR)/build/data/$$p.PAK" ]; then cp -pu "$(GLOSBENCH_DIR)/build/data/$$p.PAK" build/glos/BENCH/ || exit 1; \
	    else none="$$none $$p.PAK"; fi; \
	  done; [ -z "$$none" ] || echo "glosbench: not in $(GLOSBENCH_DIR)/build/data, so not copied:$$none"; \
	else echo "glosbench: no GLBENCH.EXE in $(GLOSBENCH_DIR)/build/dos (GLOSBench's build): GLOS Bench's program and packs not copied"; fi
apps: glosbench
# The stick and the CD (make usb-stick, cd-image) carry GLOS Bench whole: without it they fail, not go without (GLOS,
# 2026-12-16: a stick that quietly lacked GLBENCH.EXE and its scenes, GLOSBench's build not visible inside tools/dev,
# where only the tree is mounted). GLOSBENCH_DIR's GLBENCH.EXE must be visible here and it and all four packs copied
# to build/glos. GLOSBENCH_DIR= (empty) leaves GLOS Bench off on purpose: the QEMU suites' sticks.
define glosbench_whole
	@if [ -n "$(GLOSBENCH_DIR)" ]; then \
	  for f in "$(GLOSBENCH_DIR)/build/dos/GLBENCH.EXE" build/glos/GLBENCH.EXE $(GLOSBENCH_PACKS:%=build/glos/BENCH/%.PAK); do \
	    [ -f "$$f" ] || { echo "$(1): GLOS Bench's $$f isn't there: GLOSBENCH_DIR ($(GLOSBENCH_DIR)) not built, or not visible here (inside tools/dev only the tree is mounted: export GLOSBENCH_DIR=<GLOSBench checkout> for tools/dev to mount it; or build it without GLOS Bench on purpose: make $(1) GLOSBENCH_DIR=)"; exit 1; }; \
	  done; \
	fi
endef
# The hovercraft game (phase F): its truth (apps/shared/hv*.c) and a picture drawn with RetroGPU's DOS-GL, as the
# savers draw (no copy of it). Not a toolkit program: its window is DOS-GL's.
HVCRAFT_SRCS := apps/hover/hvcraft.c apps/hover/hvsound.c apps/hover/hvlink.c apps/hover/lobby.c apps/shared/hvarena.c apps/shared/hvgame.c \
    apps/shared/hvarenas.c apps/shared/hvnet.c
build/apps/HVCRAFT.EXE: $(HVCRAFT_SRCS) apps/shared/hvarena.h apps/shared/hvgame.h apps/shared/hvarenas.h apps/shared/hvbasin.h \
                        apps/hover/hvsound.h apps/hover/hvlink.h apps/hover/lobby.h apps/shared/hvnet.h \
                        build/sdk/libgui.a build/sdk/libglos.a tools/glosmark.py \
                        $(DOSGL_DIR)/build/lib/libGL.a
	@mkdir -p build/apps
	$(Q)echo "  DJCC    apps/hover"
	$(Q)$(DJCC) -O2 -Wall -Werror -Iinclude -I$(DOSGL_DIR)/include -o $@ $(HVCRAFT_SRCS) $(DOSGL_DIR)/build/lib/libGL.a \
	  build/sdk/libgui.a build/sdk/libglos.a -lm
	$(Q)python3 tools/glosmark.py $@
apps: build/apps/HVCRAFT.EXE
build/dj/APPTEST.EXE: tests/dos/apptest.c build/sdk/libglos.a tools/glosmark.py
	@mkdir -p build/dj
	$(Q)echo "  DJCC    $<"
	$(Q)$(DJCC) -O1 -Wall -Werror -Iinclude -o $@ $< build/sdk/libglos.a
	$(Q)python3 tools/glosmark.py --system $@     # (N6g.6b: the system VM's: the system VM's app model (sessions pause it, the BIOS's tick) and GLOS_INIT_TERMINAL)
# WINTEST (tests/dos/wintest.c): an app with a window, for the win suite (M6 steps E and F).
build/dj/WINTEST.EXE: tests/dos/wintest.c build/sdk/libglos.a tools/glosmark.py
	@mkdir -p build/dj
	$(Q)echo "  DJCC    $<"
	$(Q)$(DJCC) -O1 -Wall -Werror -Iinclude -o $@ $< build/sdk/libglos.a
	$(Q)python3 tools/glosmark.py --system $@     # (N6g.6b: the system VM's: an app beside the system VM's sessions: its keys, ports, mouse and turns)
# GPUTEST (tests/dos/gputest.c): an app that draws with the Matrox engine from its own copy of the HAL (M8). (Its
# list as RetroGPU's HAL_DJGPP: since RetroGPU 37ef59a pci.c maps a frame buffer through sys_wc_fb, mtrr_fb.c's.)
GPUTEST_HAL := $(addprefix $(MGAHAL)/,src/pci.c src/chip.c src/fifo.c src/engine.c src/blit.c src/debug/serial.c \
               port/djgpp.c src/mtrr.c src/mtrr_fb.c)
build/dj/GPUTEST.EXE: tests/dos/gputest.c build/sdk/libglos.a $(GPUTEST_HAL) tools/glosmark.py
	@mkdir -p build/dj
	$(Q)echo "  DJCC    $<"
	$(Q)$(DJCC) -O1 -Wall -Werror -DMGA_DJGPP=1 -Iinclude -I$(MGAHAL)/include -o $@ $< $(GPUTEST_HAL) build/sdk/libglos.a
	$(Q)python3 tools/glosmark.py --system $@     # (N6g.6b: the system VM's: an app on the GPU's API without DOS-GL: the engine is the system VM's)
# AUDTEST (tests/dos/audtest.c): a tone through GLOS's mixer (M8 step E).
build/dj/AUDTEST.EXE: tests/dos/audtest.c build/sdk/libglos.a tools/glosmark.py
	@mkdir -p build/dj
	$(Q)echo "  DJCC    $<"
	$(Q)$(DJCC) -O1 -Wall -Werror -Iinclude -o $@ $< build/sdk/libglos.a -lm
	$(Q)python3 tools/glosmark.py $@
build/dj/DIRTEST.EXE: tests/dos/dirtest.c
	@mkdir -p $(dir $@)
	$(Q)echo "  DJCC    $<"
	$(Q)$(DJCC) -O1 -Wall -Werror -o $@ $<
# How fast a DJGPP program reads the disk (docs/disk-cache.md: the bench's numbers, the cache suite).
# Whether GLOS can place a display card's ranges where the BIOS couldn't (bench C's PCI G450, 2026-11-26).
# ... and the card started from DOS: its BIOS run (the first try, before GLOS does it itself).
build/dj/CARD2.EXE: tests/dos/card2.c kernel/drv/pcialloc.c kernel/drv/pcialloc.h
	@mkdir -p $(dir $@)
	$(Q)echo "  DJCC    $<"
	$(Q)$(DJCC) -O2 -Wall -Werror -o $@ $< kernel/drv/pcialloc.c
# ... and why such a card sends no picture: its CRTC and DAC read (bench C's G450, 2026-11-26).
build/dj/G450OUT.EXE: tests/dos/g450out.c
	@mkdir -p $(dir $@)
	$(Q)echo "  DJCC    $<"
	$(Q)$(DJCC) -O2 -Wall -Werror -o $@ $<
build/dj/PCIPLACE.EXE: tests/dos/pciplace.c
	@mkdir -p $(dir $@)
	$(Q)echo "  DJCC    $<"
	$(Q)$(DJCC) -O2 -Wall -Werror -o $@ $<
build/dj/DISKRD.EXE: tests/dos/diskrd.c
	@mkdir -p $(dir $@)
	$(Q)echo "  DJCC    $<"
	$(Q)$(DJCC) -O2 -Wall -Werror -o $@ $<
# What is in the upper memory area, read-only (docs/upper-memory.md U0).
build/dj/UMAPROBE.EXE: tests/dos/umaprobe.c
	@mkdir -p $(dir $@)
	$(Q)echo "  DJCC    $<"
	$(Q)$(DJCC) -O1 -Wall -Werror -o $@ $<
# The game port as a DOS program sees it, as a DPMI client or an app (docs/gamepad.md J1).
build/dj/JOYTEST.EXE: tests/dos/joytest.c build/sdk/libglos.a tools/glosmark.py
	@mkdir -p build/dj
	$(Q)echo "  DJCC    $<"
	$(Q)$(DJCC) -O1 -Wall -Werror -Iinclude -o $@ $< build/sdk/libglos.a
	$(Q)python3 tools/glosmark.py $@
# What a DOS call costs a DJGPP program, plain and as an app (phase E: Files' jobs on a 486). Built by name.
build/dj/DOSCALLS.EXE: tests/dos/doscalls.c build/sdk/libglos.a
	@mkdir -p build/dj
	$(Q)echo "  DJCC    $<"
	$(Q)$(DJCC) -O1 -Wall -Werror -Iinclude -o $@ $< build/sdk/libglos.a
# Every UHCI USB controller's state as the BIOS left it, read-only (docs/gamepad.md J0).
build/dj/USBPEEK.EXE: tests/dos/usbpeek.c
	@mkdir -p $(dir $@)
	$(Q)echo "  DJCC    $<"
	$(Q)$(DJCC) -O1 -Wall -Werror -o $@ $<
# The disk cache's torture test (docs/disk-cache.md C3), on run.py --scratch-hdd's blank disk.
build/dj/DSKTORT.EXE: tests/dos/dsktort.c
	@mkdir -p $(dir $@)
	$(Q)echo "  DJCC    $<"
	$(Q)$(DJCC) -O1 -Wall -Werror -o $@ $<
# DCACHE (tests/dos/dcache.c): the disk cache in a direct-mode session (jobs.py's cache suite, cachedirect).
build/dj/DCACHE.EXE: tests/dos/dcache.c include/glos/api.h
	@mkdir -p $(dir $@)
	$(Q)echo "  DJCC    $<"
	$(Q)$(DJCC) -O1 -Wall -Werror -Iinclude -o $@ $<
# CRASHME (tests/dos/crashme.c): a fault with no handler, for the crash report (M4b); (2026-12-20) the desk suite's
# REPORTS that crashes too (repguard), so with the DOS tests.
dos-tests: build/dj/CRASHME.EXE
build/dj/CRASHME.EXE: tests/dos/crashme.c
	@mkdir -p $(dir $@)
	$(Q)echo "  DJCC    $<"
	$(Q)$(DJCC) -O1 -g -Wall -Werror -o $@ $<

# DJGPP 2.05's own tests (djtst205.zip, pinned in tools/setup/versions.mk), built
# from the cached archive: NAME:path under tests/libc (M4b's exit, jobs.py djtst).
include tools/setup/versions.mk
MGA_CACHE ?= $(HOME)/.cache/mga-glide
DJTST := FAULT:go32/fault NULL:crt0/null FPU:go32/fpu RAISE:go32/raise INFOBLK:go32/infoblk BRK:crt0/brk \
         MULTISPN:crt0/multispn NEAR:pc_hw/nearptr/near NEAR2:pc_hw/nearptr/near2 NEAR3:pc_hw/nearptr/near3 \
         ENABLE:pc_hw/hwint/enable GETOCW:pc_hw/fpu/getocw STAT:pc_hw/fpu/stat TIMER:go32/timer HANG:go32/hang \
         CTRLC:go32/ctrlc SIGNALS:go32/signals UCLOCK:pc_hw/timer/uclock
DJTST_EXES := $(foreach t,$(DJTST),build/dj/djtst/$(word 1,$(subst :, ,$(t))).EXE)
build/dj/djtst/.unpacked: tools/setup/versions.mk
	@mkdir -p build/dj/djtst/src
	$(Q)tools/setup/fetch.sh $(DJTST_URL) $(DJTST_SHA256) $(MGA_CACHE)/dl/djtst205.zip
	$(Q)unzip -qo $(MGA_CACHE)/dl/djtst205.zip -d build/dj/djtst/src
	$(Q)touch $@
define djtst_rule
build/dj/djtst/$(1).EXE: build/dj/djtst/.unpacked
	$$(Q)echo "  DJCC    djtst $(2)"
	$$(Q)$$(DJCC) -O2 -w -o $$@ build/dj/djtst/src/tests/libc/$(2).c -lm
endef
$(foreach t,$(DJTST),$(eval $(call djtst_rule,$(word 1,$(subst :, ,$(t))),$(word 2,$(subst :, ,$(t))))))
djtst: $(DJTST_EXES) build/dj/CRASHME.EXE build/ow/dos/RUNOUT.EXE

# HDPMI's regression tests and ecm's lDebugX tests (M4c; pinned in versions.mk).
build/hdpmireg/.unpacked: tools/setup/versions.mk
	@mkdir -p build/hdpmireg
	$(Q)tools/setup/fetch.sh $(HDPMIREG_URL) $(HDPMIREG_SHA256) $(MGA_CACHE)/dl/hdpmi-regression-f2276db9accf.zip
	$(Q)unzip -qoL $(MGA_CACHE)/dl/hdpmi-regression-f2276db9accf.zip -d build/hdpmireg
	$(Q)touch $@
build/ecm/.unpacked: tools/setup/versions.mk
	@mkdir -p build/ecm
	$(Q)tools/setup/fetch.sh $(ECMTEST_URL) $(ECMTEST_SHA256) $(MGA_CACHE)/dl/ecm-test-20210127.zip
	$(Q)unzip -qoL $(MGA_CACHE)/dl/ecm-test-20210127.zip -d build/ecm
	$(Q)touch $@
m4c-inputs: build/hdpmireg/.unpacked build/ecm/.unpacked build/ow/dos/RUNOUT.EXE
# HDPMI16 and HDPMI16i, DPMICONF-16's baselines, from the pinned HX runtime (M4d).
GLOS_HX := $(MGA_CACHE)/glos/hx
$(GLOS_HX)/.hdpmi16: tools/setup/versions.mk
	@mkdir -p $(GLOS_HX)
	$(Q)tools/setup/fetch.sh $(HXRT_URL) $(HXRT_SHA256) $(MGA_CACHE)/dl/HXRT223.zip
	$(Q)unzip -p $(MGA_CACHE)/dl/HXRT223.zip BIN/HDPMI16.EXE > $(GLOS_HX)/HDPMI16.EXE
	$(Q)unzip -p $(MGA_CACHE)/dl/HXRT223.zip BIN/HDPMI16i.EXE > $(GLOS_HX)/HDPMI16I.EXE
	$(Q)touch $@
# DOSLFN and its code page table, from FreeDOS's pinned package (phase B step 7's long-name tests).
GLOS_LFN := $(MGA_CACHE)/glos/doslfn
.PHONY: doslfn
doslfn: $(GLOS_LFN)/.unpacked
$(GLOS_LFN)/.unpacked: tools/setup/versions.mk
	@mkdir -p $(GLOS_LFN)
	$(Q)tools/setup/fetch.sh $(DOSLFN_URL) $(DOSLFN_SHA256) $(MGA_CACHE)/dl/doslfn-041f.zip
	$(Q)unzip -p $(MGA_CACHE)/dl/doslfn-041f.zip BIN/DOSLFN.COM > $(GLOS_LFN)/DOSLFN.COM
	$(Q)unzip -p $(MGA_CACHE)/dl/doslfn-041f.zip BIN/CP437UNI.TBL > $(GLOS_LFN)/CP437UNI.TBL
	$(Q)touch $@
# TPX (Turbo Pascal 7's protected-mode IDE) and its RTM, from $(BORLAND_DIR) (private: copied into the
# cache, which the dev container mounts, and never into the repository).
GLOS_BORLAND := $(MGA_CACHE)/glos/borland
TPX_FILES := TPX.EXE RTM.EXE DPMI16BI.OVL TURBO.TPL
$(GLOS_BORLAND)/.tpx: $(addprefix $(BORLAND_DIR)/TP7/,$(TPX_FILES))
	@mkdir -p $(GLOS_BORLAND)
	$(Q)cp $^ $(GLOS_BORLAND)/
	$(Q)touch $@
m4d-inputs: $(GLOS_HX)/.hdpmi16 build/ow/dos/DPMI16.EXE build/dj/DPMICONF.EXE $(GLOS_BORLAND)/.tpx

# Ralf Brown's Interrupt List (tools/setup/versions.mk) unpacked in the cache, and native GLOS's DOS checklist
# made from it with the census's results (docs/v1/native-dos.md, N0).
GLOS_RBIL := $(MGA_CACHE)/glos/rbil
$(GLOS_RBIL)/.rbil: tools/setup/versions.mk
	@mkdir -p $(GLOS_RBIL)
	$(Q)tools/setup/fetch.sh $(RBIL_A_URL) $(RBIL_A_SHA256) $(MGA_CACHE)/dl/inter61a.zip
	$(Q)tools/setup/fetch.sh $(RBIL_B_URL) $(RBIL_B_SHA256) $(MGA_CACHE)/dl/inter61b.zip
	$(Q)tools/setup/fetch.sh $(RBIL_C_URL) $(RBIL_C_SHA256) $(MGA_CACHE)/dl/inter61c.zip
	$(Q)tools/setup/fetch.sh $(RBIL_D_URL) $(RBIL_D_SHA256) $(MGA_CACHE)/dl/inter61d.zip
	$(Q)for z in a b c d; do unzip -o -q $(MGA_CACHE)/dl/inter61$$z.zip -d $(GLOS_RBIL); done
	@touch $@
rbil: $(GLOS_RBIL)/.rbil
	$(Q)python3 tools/census/rbil.py --rbil $(GLOS_RBIL)

clean:
	rm -rf build out
